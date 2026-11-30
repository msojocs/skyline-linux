function installShellPrototype(ctx) {
  const { native, state, api, events, log } = ctx;
  const {
    rasterizedCallbacks, opsByWindow, windowSizes, attachedRoots,
    attachedRootStack,
  } = state;
  const shellCallbacks = ctx.shell.callbacks;

  // Argument checks, error messages, method order and descriptors come from
  // shell-definitions.js, shared with reference/skyline-node.js; the bodies
  // below run once a call passed its check.
  const shellDefinitions = skylineShellDefinitions();

  function setter(method) {
    return function (callback) {
      shellCallbacks[method] = callback;
      native.setCallback(method, callback);
      if (method === 'setNotifyBootstrapDoneCallback') {
        // The engine is ready as soon as the addon loads.  Notify synchronously:
        // the DevTools sends the `appLaunch` route right after createWindow, and
        // its route handler is gated on this flag.  Deferring with setTimeout(0)
        // can drop the route and make the simulator time out after 10 s.
        shellCallbacks.setNotifyBootstrapDoneCallback();
      }
      return undefined;
    };
  }

  function dispatch(name) {
    return function (...args) {
      return native.dispatch(name, args);
    };
  }

  // Touch events are forwarded to the Flutter engine as pointer events so the
  // simulator's scroll views and tap gestures work.  They are also dispatched
  // to the appservice's glass-easel tree (bindtap / catch:touchstart handlers)
  // through the touch callback registered by Skyline RuntimeCore.
  const TOUCH_EVENT_TYPES = {
    start: 'touchstart', move: 'touchmove', end: 'touchend', cancel: 'touchcancel',
  };
  function dispatchTouch(kind) {
    return function (...args) {
      const windowId = args.length > 0 ? args[0] : 0;
      const x = args.length > 1 ? args[1] : 0;
      const y = args.length > 2 ? args[2] : 0;
      const result = native.dispatchTouch(kind, windowId, x, y);
      // SkylineJS gesture handlers (`<pan-gesture-handler>` & friends) consume
      // the same pointer stream as the appservice DOM events.
      try {
        api.dispatchGestureTouch(windowId, kind, x, y);
      } catch (error) {
        log.info(`gesture dispatch failed: ${error && error.message}`);
      }
      const domType = TOUCH_EVENT_TYPES[kind];
      if (domType) {
        try {
          api.dispatchDomTouchEvent(windowId, domType, x, y);
        } catch (error) {
          log.info(`dom touch dispatch failed: ${error && error.message}`);
        }
      }
      return result;
    };
  }

  const SkylineShell = shellDefinitions.defineShellClass({
    setNotifyBootstrapDoneCallback: setter('setNotifyBootstrapDoneCallback'),
    createWindow(...args) {
      api.installCreateWindowResponseGate();
      // The official devtools_shell.cc applies Number() to the numeric
      // arguments; the DevTools passes some of them as strings.
      const normalized = args.slice();
      for (const index of [0, 2, 3, 4]) {
        const value = normalized[index];
        if (typeof value === 'string' && value.trim() !== '') {
          const number = Number(value);
          if (Number.isFinite(number)) normalized[index] = number;
        }
      }
      const created = native.createWindow(normalized);
      const windowId = normalized[0];
      if (Number.isFinite(normalized[2]) && Number.isFinite(normalized[3]) &&
          normalized[2] > 0 && normalized[3] > 0) {
        windowSizes.set(windowId, { width: normalized[2], height: normalized[3] });
      }
      events.emit('window-created', windowId);
      // Resolve the extension's createWindow promise immediately so it emits
      // requireRenderContext; the response gate holds CREATE_WINDOW_RESPONSE
      // until the app_sub_render frame is ready.
      setTimeout(() => {
        if (typeof shellCallbacks.setNotifyWindowReadyCallback === 'function') {
          shellCallbacks.setNotifyWindowReadyCallback(windowId);
        }
      }, 0);
      return created;
    },
    destroyWindow(value) {
      // Match the official module: an unknown id is an error rather than a
      // silent no-op.
      const windowId = shellDefinitions.windowIdArgument(value);
      if (!windowSizes.has(windowId)) throw shellDefinitions.windowNotFound(windowId);
      windowSizes.delete(windowId);
      rasterizedCallbacks.delete(windowId);
      if (rasterizedCallbacks.size === 0) api.stopFramePump();
      return native.destroyWindow(windowId);
    },
    onWindowRasterized(windowId, callback) {
      if (typeof callback !== 'function') {
        return native.onWindowRasterized(windowId, callback);
      }
      const entry = { callback, lastPresent: Date.now() };
      rasterizedCallbacks.set(windowId, entry);
      // Native uses this wrapper for real presents; the pump calls `callback`
      // directly so its own messages do not keep the pump alive.
      const nativeCallback = function (event) {
        entry.lastPresent = Date.now();
        api.ensureFramePump();
        return callback(event);
      };
      try {
        const result = native.onWindowRasterized(windowId, nativeCallback);
        api.ensureFramePump();
        return result;
      } catch (error) {
        rasterizedCallbacks.delete(windowId);
        if (rasterizedCallbacks.size === 0) api.stopFramePump();
        throw error;
      }
    },
    setNotifyWindowReadyCallback: setter('setNotifyWindowReadyCallback'),
    setNotifyRouteDoneCallback: setter('setNotifyRouteDoneCallback'),
    setNavigateBackCallback: setter('setNavigateBackCallback'),
    setNavigateBackDoneCallback: setter('setNavigateBackDoneCallback'),
    setLoadResourceCallback: setter('setLoadResourceCallback'),
    setLoadResourceAsyncCallback: setter('setLoadResourceAsyncCallback'),
    setHttpRequestCallback: setter('setHttpRequestCallback'),
    setSendLogCallback: setter('setSendLogCallback'),
    setSafeAreaEdgeInsets(...args) {
      log.info(`setSafeAreaEdgeInsets ${args.join(',')}`);
      // The DevTools passes (left, top, right, bottom); the native addon takes
      // (top, right, bottom, left).
      return native.setSafeArea(args[1], args[2], args[3], args[0]);
    },
    notifyResourceLoad(...args) { return native.notify('notifyResourceLoad', args); },
    notifyHttpRequestComplete(...args) {
      const [requestId, errno, status, headers, buffer] = args;
      log.info(`notifyHttpRequestComplete ${requestId} ` +
        `len=${buffer && typeof buffer.length === 'number' ? buffer.length : 0}`);
      if (typeof native.httpRequestComplete === 'function') {
        return native.httpRequestComplete(requestId,
          buffer || new Uint8Array(0));
      }
      return native.notify('notifyHttpRequestComplete',
        [requestId, errno, status, headers, buffer]);
    },
    dispatchTouchStartEvent: dispatchTouch('start'),
    dispatchTouchMoveEvent: dispatchTouch('move'),
    dispatchTouchEndEvent: dispatchTouch('end'),
    dispatchTouchOverEvent: dispatchTouch('over'),
    dispatchTouchCancelEvent: dispatchTouch('cancel'),
    dispatchWheelEvent(...args) {
      return native.dispatchWheel(args[0], args[1], args[2], args[3], args[4]);
    },
    dispatchCharEvent: dispatch('dispatchCharEvent'),
    dispatchKeyboardEvent: dispatch('dispatchKeyboardEvent'),
    notifyNavigateTo(...args) {
      api.sendNotifyOp('notifyNavigateTo', args);
      log.info(`notifyNavigateTo window=${args[0]} page=${args[1]} task=${args[2]}`);
      api.completeRoute(args[2]);
      return undefined;
    },
    notifyRedirectTo(...args) {
      api.sendNotifyOp('notifyRedirectTo', args);
      log.info(`notifyRedirectTo window=${args[0]} page=${args[1]} task=${args[2]}`);
      api.completeRoute(args[2]);
      return undefined;
    },
    notifyNavigateBack(...args) {
      api.sendNotifyOp('notifyNavigateBack', args);
      // Mirror the native page-stack pop so the hit test uses the page that is
      // visible again after the back animation.
      try {
        const windowId = typeof args[0] === 'number' ? args[0] : 0;
        const delta = typeof args[2] === 'number' && args[2] > 0 ? args[2] : 1;
        const stack = attachedRootStack.get(windowId);
        if (stack && stack.length > 1) {
          for (let i = 0; i < delta && stack.length > 1; i += 1) stack.pop();
          attachedRoots.set(windowId, stack[stack.length - 1]);
        }
      } catch (error) {
        log.swallow('route.backStack', error);
      }
      log.info(`notifyNavigateBack window=${args[0]} page=${args[1]} task=${args[4]}`);
      api.completeRoute(args[4]);
      return undefined;
    },
    notifyAppLaunch(...args) {
      api.sendNotifyOp('notifyAppLaunch', args);
      log.info(`notifyAppLaunch window=${args[0]} page=${args[1]}`);
      // The first onAppRoute is dispatched before the SDK subscribes; make
      // sure the launch page exists (replaying the route only when the
      // native dispatch was dropped), then complete the DevTools handshake so
      // its routeDone finds the created page.  appLaunch routes use taskId 0.
      api.ensureLaunchPage(args[0], args[1]).then(() => api.completeRoute(0));
      // Fallback: if the launch route initialised the app but produced no
      // page, replay it once through the SDK after the route has settled.
      setTimeout(() => api.retryLaunchIfNoPage(0), 1500);
      return undefined;
    },
    notifyReLaunch(...args) {
      api.sendNotifyOp('notifyReLaunch', args);
      log.info(`notifyReLaunch window=${args[0]} page=${args[1]}`);
      api.completeRoute(0);
      return undefined;
    },
    notifyAutoReLaunch(...args) {
      api.sendNotifyOp('notifyAutoReLaunch', args);
      api.completeRoute(0);
      return undefined;
    },
    notifySwitchTab(...args) {
      api.sendNotifyOp('notifySwitchTab', args);
      log.info(`notifySwitchTab window=${args[0]} page=${args[1]}`);
      api.completeRoute(0);
      return undefined;
    },
    onPlatformBrightnessChanged(value) {
      return native.brightness(value);
    },
  });

  // ---------------------------------------------------------------------------
  // Live SkylineGlobal bridge
  //
  // The miniprogram's Skyline render context builds the page tree through
  // `SkylineGlobal.PageContext`.  We record the same element operations the
  // recorder captures and hand the finished page to the native runtime, which
  // applies them through the existing appservice page builder.  Its state
  // (ops, JS values, compiled style sheets, window sizes, live contexts) lives
  // in createBootstrapState().
  // ---------------------------------------------------------------------------

  function windowSize(windowId) {
    return windowSizes.get(windowId === undefined ? 0 : windowId) || null;
  }

  function zeroRect() {
    return { left: 0, top: 0, right: 0, bottom: 0, width: 0, height: 0 };
  }

  // Returns the node's viewport rect, or null when the layout snapshot has not
  // been published yet (the page build runs on the engine UI thread, so an
  // `attached()` selector query can race it).
  function nodeRect(windowId, viewTag) {
    if (typeof native.getNodeRect !== 'function') return null;
    try {
      const rect = native.getNodeRect(windowId, viewTag);
      return rect && typeof rect.width === 'number' ? rect : null;
    } catch (_error) {
      return null;
    }
  }

  function bridgeOps(windowId) {
    const key = windowId === undefined || windowId === null ? 0 : windowId;
    let ops = opsByWindow.get(key);
    if (!ops) {
      ops = [];
      opsByWindow.set(key, ops);
    }
    return ops;
  }

  ctx.provide({ SkylineShell, windowSize, zeroRect, nodeRect, bridgeOps });
}
