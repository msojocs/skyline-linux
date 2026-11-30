// Debug handle for CDP inspection and the bootstrap tests
// (`globalThis.__skylineDebug`).  Every state entry is exposed through a
// getter, so the collections stay live but cannot be replaced from outside;
// the remaining members are aliases and thin wrappers over the native addon.
function createSkylineDebug(ctx) {
  const { native, state, api, scheduler, sdk, log } = ctx;
  const debug = {};
  for (const name of Object.keys(state)) {
    Object.defineProperty(debug, name, {
      get() { return state[name]; },
      enumerable: true,
    });
  }
  const aliases = {
    touchCallbacks: () => state.runtimeTouchCallbacks,
    resolveWorkletNodes: () => api.workletSelectorNodes,
    rect: () => api.nodeRect,
    hit: () => api.hitTestElement,
    // Per-category counts of the errors ctx.log.swallow absorbed.
    swallowed: () => Object.assign({}, log.swallowedCounts),
    // The scheduler's woken tasks; empty once the page is idle.
    scheduler: () => scheduler.snapshot(),
    // The base library version probe and the SDK hooks it found.
    sdk: () => sdk.snapshot(),
  };
  for (const name of Object.keys(aliases)) {
    Object.defineProperty(debug, name, { get: aliases[name], enumerable: true });
  }
  Object.assign(debug, {
    selectionSetRange(windowId, selectionId, start, startOffset, end, endOffset) {
      if (typeof native.selectionSetRange === 'function') {
        return native.selectionSetRange(windowId, selectionId, start,
                                        startOffset, end, endOffset);
      }
      return undefined;
    },
    refresherTriggered(windowId, nodeId, open, twoLevel) {
      if (typeof native.refresherTriggered === 'function') {
        return native.refresherTriggered(windowId, nodeId, !!open, !!twoLevel);
      }
      return undefined;
    },
    setNavigateBackInterception(windowId, pageId, enabled) {
      if (typeof native.setNavigateBackInterception === 'function') {
        return native.setNavigateBackInterception(windowId, pageId, !!enabled);
      }
      return undefined;
    },
    swiperTo(windowId, nodeId, page, animated) {
      if (typeof native.swiperTo === 'function') {
        return native.swiperTo(windowId, nodeId, page, animated !== false);
      }
      return undefined;
    },
    pickerColumnSetCurrent(windowId, nodeId, current) {
      if (typeof native.pickerColumnSetCurrent === 'function') {
        return native.pickerColumnSetCurrent(windowId, nodeId, current);
      }
      return undefined;
    },
    inputFocus(windowId, nodeId, focus) {
      if (typeof native.inputFocus === 'function') {
        return native.inputFocus(windowId, nodeId, !!focus);
      }
      return undefined;
    },
    scrollTo(windowId, nodeId, top) {
      log.info(`scroll-into-view node=${nodeId} top=${top}`);
      if (typeof native.scrollNodeTo === 'function') {
        native.scrollNodeTo(windowId, nodeId, top);
      }
    },
    // -- D10: accessibility + DevTools automation ---------------------------
    setAccessibility(windowId, enabled) {
      if (typeof native.setAccessibility === 'function') {
        return native.setAccessibility(windowId, !!enabled);
      }
      return undefined;
    },
    accessibilityState() {
      return typeof native.accessibilityState === 'function'
        ? native.accessibilityState()
        : 0;
    },
    dumpElementTree(windowId) {
      if (typeof native.dumpElementTree === 'function') {
        return native.dumpElementTree(windowId);
      }
      return undefined;
    },
    dumpRenderTree(windowId) {
      if (typeof native.dumpRenderTree === 'function') {
        return native.dumpRenderTree(windowId);
      }
      return undefined;
    },
    collectGarbage(windowId) {
      if (typeof native.collectGarbage === 'function') {
        return native.collectGarbage(windowId);
      }
      return undefined;
    },
    sendMessageToRunner(windowId, message) {
      if (typeof native.sendMessageToRunner === 'function') {
        return native.sendMessageToRunner(windowId, String(message));
      }
      return undefined;
    },
    takeAppSnapshot(windowId, requestId, scale, compressed) {
      if (typeof native.takeAppSnapshot === 'function') {
        return native.takeAppSnapshot(windowId, requestId,
          typeof scale === 'number' ? scale : 1,
          compressed !== false);
      }
      return undefined;
    },
    snapshotNode(windowId, nodeId, format, requestId) {
      if (typeof native.snapshotNode === 'function') {
        return native.snapshotNode(windowId, nodeId,
          typeof format === 'number' ? format : 4,
          typeof requestId === 'number' ? requestId : nodeId);
      }
      return undefined;
    },
    setUserGesture(windowId, active) {
      if (typeof native.setUserGesture === 'function') {
        return native.setUserGesture(windowId, !!active);
      }
      return undefined;
    },
    relaunchApp(windowId, openType) {
      if (typeof native.relaunchApp === 'function') {
        return native.relaunchApp(windowId, openType || 0);
      }
      return undefined;
    },
    shutdownApplication(windowId) {
      if (typeof native.shutdownApplication === 'function') {
        return native.shutdownApplication(windowId);
      }
      return undefined;
    },
    log(message) {
      log.info(message);
    },
  });
  return Object.freeze(debug);
}
