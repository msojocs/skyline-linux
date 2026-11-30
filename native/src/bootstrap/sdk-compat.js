// SDK compatibility layer (`ctx.sdk`).
//
// The bridge relies on DevTools and base-library internals that are no public
// contract: the appservice page globals and their context frames, the
// createWindow response command, the exparser back-reference on backend
// elements, glass-easel's backend accessor and the worklet closure.  They are
// named here only, so a DevTools or base library upgrade has one place to
// check.  `probe()` runs when the first page context exists: it records the
// base library version and which of these hooks the page world offers, and
// warns once if the version is not one the bridge was verified against.  The
// hooks are still used on a best-effort basis after the warning.
function createSdkCompat(log) {
  // Base library versions the bridge was verified against: the vendor library
  // of the pinned DevTools (WXLIB_VERSION in native/engine/REVISION) and the
  // versions the awesome-skyline examples ran on in the real DevTools.
  const VERIFIED_VERSIONS = ['2.25.3', '3.16.2', '3.17.6', '3.18.1'];
  // DevTools message command that answers createWindow
  // (SKYLINE_CREATE_WINDOW_RESPONSE).
  const CREATE_WINDOW_RESPONSE = 'SAC6';
  // contextFrameMaps entries: the logic-layer app frame and the Skyline
  // render frame.
  const APP_FRAME = 'app';
  const RENDER_FRAME = 'app_sub_render';
  let probed = null;

  function pageWindow() {
    return typeof window !== 'undefined' ? window : null;
  }

  // The DevTools page world publishes its global as `__global` and/or
  // `__global__`.  Without a window (unit harness, native tests) the context's
  // own global stands in.
  function globalsOf(host) {
    const globals = [];
    if (!host) return globals;
    try {
      for (const value of [host.__global, host.__global__]) {
        if (value && globals.indexOf(value) < 0) globals.push(value);
      }
    } catch (error) {
      log.swallow('sdk.pageGlobal', error);
    }
    return globals;
  }

  function pageGlobals() {
    return globalsOf(pageWindow() || globalThis);
  }

  function pageGlobal() {
    return pageGlobals()[0] || null;
  }

  // The page global of another window (the appservice instance frame).
  function pageGlobalOf(win) {
    return globalsOf(win)[0] || null;
  }

  function contextFrameMaps() {
    for (const pageGlobal of pageGlobals()) {
      const maps = pageGlobal.contextFrameMaps;
      if (maps && typeof maps.forEach === 'function') return maps;
    }
    return null;
  }

  // The DevTools message channel whose `send` carries CREATE_WINDOW_RESPONSE.
  function messager() {
    for (const pageGlobal of pageGlobals()) {
      if (pageGlobal.__messager__) return pageGlobal.__messager__;
    }
    return null;
  }

  // The appservice main engine window (`instanceframe`), as a promise; null
  // outside the DevTools.
  function instanceWindow() {
    for (const pageGlobal of pageGlobals()) {
      if (typeof pageGlobal.getInstanceWindow === 'function') {
        return Promise.resolve(pageGlobal.getInstanceWindow());
      }
    }
    return null;
  }

  // contextFrameMaps entries as `{ name, window, ready }`.  A window that
  // cannot be reached is null; DevTools marks a frame `_ready` once its base
  // library has loaded.
  function contextFrames() {
    const maps = contextFrameMaps();
    const frames = [];
    if (!maps) return frames;
    maps.forEach((frame) => {
      if (!frame) return;
      let win = null;
      try {
        win = (frame.iframe && frame.iframe.contentWindow) || null;
      } catch (error) {
        log.swallow('sdk.frameWindow', error);
      }
      frames.push({ name: frame.name, window: win, ready: frame._ready === true });
    });
    return frames;
  }

  function frameWindow(name) {
    for (const frame of contextFrames()) {
      if (frame.name === name && frame.window) return frame.window;
    }
    return null;
  }

  // The render frame's Skyline engine (`getRuntime().allWindows`).
  function skylineEngine(win) {
    return (win && win.__skylineEngine__) || null;
  }

  // The exparser element the SDK links to a backend element.
  function wxElementOf(node) {
    return (node && node.__wxElement) || null;
  }

  // The backend element of a glass-easel element (`$$` getter over
  // `_$backendElement`).
  function backendElementOf(element) {
    if (!element || typeof element !== 'object') return null;
    return element.$$ || element._$backendElement || null;
  }

  // Worklet functions carry their captured values in `_closure`; calling with
  // it as `this` reproduces the UI-thread invocation.
  function isWorklet(fn) {
    return typeof fn === 'function' && !!(fn.__worklet || fn._closure);
  }

  function callWorklet(worklet, ...args) {
    return worklet.call(worklet._closure || undefined, ...args);
  }

  function readVersion(target) {
    try {
      const info = target && target.__libVersionInfo__;
      return info && typeof info.version === 'string' ? info.version : null;
    } catch (error) {
      log.swallow('sdk.version', error);
      return null;
    }
  }

  // Records the base library version (`__libVersionInfo__`, a global of the
  // frames that run the base library) and the hooks above.  Outside the
  // DevTools appservice (no context frames, no version) there is nothing to
  // verify and nothing is reported.  Later calls return the first result.
  function probe() {
    if (probed) return probed;
    const frames = contextFrames();
    frames.sort((a, b) => (b.name === RENDER_FRAME) - (a.name === RENDER_FRAME));
    let version = null;
    const targets = frames.map((frame) => frame.window)
      .concat(pageGlobals(), [pageWindow(), globalThis]);
    for (const target of targets) {
      version = readVersion(target);
      if (version) break;
    }
    const hooks = {
      contextFrameMaps: contextFrameMaps() !== null,
      appFrame: frames.some((frame) => frame.name === APP_FRAME && !!frame.window),
      renderFrame: frames.some((frame) => frame.name === RENDER_FRAME && !!frame.window),
      messager: messager() !== null,
      instanceWindow: pageGlobals().some(
        (pageGlobal) => typeof pageGlobal.getInstanceWindow === 'function'),
    };
    const verified = version !== null && VERIFIED_VERSIONS.indexOf(version) >= 0;
    probed = { version, verified, hooks };
    if (!verified && (version !== null || hooks.contextFrameMaps)) {
      const missing = Object.keys(hooks).filter((name) => !hooks[name]);
      log.warn(`base library ${version === null ? '(version not found)' : version} ` +
        `is not verified with the Skyline bridge (verified: ` +
        `${VERIFIED_VERSIONS.join(', ')}); missing hooks: ` +
        `${missing.length ? missing.join(', ') : 'none'}`);
    }
    return probed;
  }

  // Debug view (`__skylineDebug.sdk`).
  function snapshot() {
    return {
      verifiedVersions: VERIFIED_VERSIONS.slice(),
      probed: probed !== null,
      version: probed ? probed.version : null,
      verified: probed ? probed.verified : false,
      hooks: probed ? Object.assign({}, probed.hooks) : null,
    };
  }

  return {
    CREATE_WINDOW_RESPONSE, APP_FRAME, RENDER_FRAME,
    pageGlobal, pageGlobalOf, contextFrameMaps, messager, instanceWindow,
    contextFrames, frameWindow, skylineEngine, wxElementOf, backendElementOf,
    isWorklet, callWorklet, probe, snapshot,
  };
}
