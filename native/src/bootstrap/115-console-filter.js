function installConsoleFilter(ctx) {
  const { state, scheduler, events, sdk, log } = ctx;

  // The DevTools simulator does not implement Skyline native views (map,
  // canvas, video, camera).  The mini-program base library reports that
  // expected simulator limitation from the `<map>` / `<canvas>` component
  // `created` hooks with a plain `console.error`.  The node is still laid out
  // and hit-tested as a placeholder, so the notice is not a mini-program
  // error; keep it out of the simulator console while forwarding every other
  // error unchanged.  The render context is an `app_sub_render` iframe and its
  // console object may be replaced when the frame reloads, so re-check the
  // context frames for a while after start-up and after every window or page
  // context creation, re-wrapping only when the marker is gone.
  const DEVTOOLS_NATIVE_VIEW_NOTICE =
    '开发者工具暂未支持 Skyline 下的 canvas 组件调试';
  const FILTER_RETRY_MS = 250;
  const FILTER_RETRY_WINDOW_MS = 20000;

  function installConsoleNoticeFilter(target) {
    let cons = null;
    try {
      cons = target && target.console;
    } catch (_error) {
      return false;
    }
    if (!cons || typeof cons.error !== 'function') return false;
    if (cons.error.__skylineNativeViewNoticeFilter) return true;
    const originalError = cons.error;
    function filteredError(...args) {
      if (typeof args[0] === 'string' &&
          args[0].indexOf(DEVTOOLS_NATIVE_VIEW_NOTICE) !== -1) {
        if (!state.suppressedNativeViewNotice) {
          state.suppressedNativeViewNotice = true;
          log.info(`suppressed devtools native-view notice: ${args[0]}`);
        }
        return undefined;
      }
      return originalError.apply(this, args);
    }
    filteredError.__skylineNativeViewNoticeFilter = true;
    try {
      cons.error = filteredError;
    } catch (_error) {
      // Cross-origin frames (there should be none here) are left untouched.
      return false;
    }
    return cons.error === filteredError;
  }

  function installConsoleNoticeFilters() {
    try {
      let installed = false;
      for (const frame of sdk.contextFrames()) {
        if (frame.window && installConsoleNoticeFilter(frame.window)) installed = true;
      }
      if (installed && !state.consoleNoticeFilterLogged) {
        state.consoleNoticeFilterLogged = true;
        log.info('console notice filter installed');
      }
    } catch (error) {
      // The context map is populated asynchronously during startup.
      log.swallow('consoleFilter.frames', error);
    }
  }

  const restartConsoleNoticeFilters = scheduler.repeatFor('consoleFilter',
    FILTER_RETRY_MS, FILTER_RETRY_WINDOW_MS, installConsoleNoticeFilters);
  events.on('window-created', restartConsoleNoticeFilters);
  events.on('page-context-created', restartConsoleNoticeFilters);
  restartConsoleNoticeFilters();
}
