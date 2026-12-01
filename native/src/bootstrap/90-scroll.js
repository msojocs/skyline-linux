function installScroll(ctx) {
  const { state, sdk, log } = ctx;
  const {
    workletEventHandlers, scrollEventCallbacks, scrollStartEventCallbacks,
    scrollEndEventCallbacks, swiperScrollEventCallbacks, scrollOffsets,
    pickerEvents, inputEvents, refresherEvents, refresherPullingCallbacks,
    refresherWillRefreshCallbacks, refresherRefreshCallbacks,
    refresherRestoreCallbacks, refresherAbortCallbacks,
    refresherStatusCallbacks, bridgeElements, runtimeTouchCallbacks,
  } = state;

  function emitRuntimeTouch(event) {
    for (const callback of runtimeTouchCallbacks) {
      try {
        callback(event);
      } catch (error) {
        log.info(`touch callback failed: ${error && error.message}`);
      }
    }
  }

  // Native scroll callbacks (ScrollViewUpdateOnScroll*) arrive on the
  // appservice thread as `{nodeId, phase, scrollTop, ...}`.  Deliver them to
  // whichever registration the builtin scroll-view used: a worklet handler
  // (`onScroll-<tag>`) or the plain JS callback from `bindscroll`.
  function dispatchNativeScrollEvent(event) {
    if (!event) return;
    const tag = event.nodeId;
    if (!tag) return;
    const detail = {
      scrollTop: Number(event.scrollTop) || 0,
      scrollLeft: Number(event.scrollLeft) || 0,
      scrollWidth: Number(event.scrollWidth) || 0,
      scrollHeight: Number(event.scrollHeight) || 0,
      deltaX: Number(event.deltaX) || 0,
      deltaY: Number(event.deltaY) || 0,
    };
    scrollOffsets.set(tag, detail);
    const phase = Number(event.phase) || 0;
    const isStart = phase === 0;
    const isEnd = phase === 2;
    const eventName = isStart ? 'onScrollStart' : (isEnd ? 'onScrollEnd' : 'onScroll');
    const worklet = workletEventHandlers.get(`${eventName}-${tag}`);
    if (worklet) {
      const workletEvent = {
        type: isStart ? 'scrollstart' : (isEnd ? 'scrollend' : 'scroll'),
        detail,
        isDrag: !!event.isDrag,
        boundaryVelocity: Number(event.boundaryVelocity) || 0,
        timeStamp: Date.now(),
      };
      try {
        // Worklet factories capture shared values in their closure; calling
        // with it as `this` keeps `this._sharedX` references working on the
        // JS thread fallback.
        sdk.callWorklet(worklet, workletEvent);
      } catch (error) {
        log.info(`scroll worklet failed: ${error && error.message}`);
      }
    }
    const callbacks = isStart ? scrollStartEventCallbacks
      : (isEnd ? scrollEndEventCallbacks : scrollEventCallbacks);
    const callback = callbacks.get(tag);
    if (callback) {
      try {
        callback(detail.scrollTop, detail.scrollLeft, detail.scrollWidth,
                 detail.scrollHeight, detail.deltaX, detail.deltaY);
      } catch (error) {
        log.info(`scroll callback failed: ${error && error.message}`);
      }
    }
  }

  function mirrorAncestor(element, names) {
    let node = element ? element.parent : null;
    while (node) {
      if (names.indexOf(node.name) >= 0 || names.indexOf(node.tag) >= 0) {
        return node;
      }
      node = node.parent;
    }
    return null;
  }

  function pickerValues(root) {
    const values = [];
    if (!root) return values;
    for (const child of root.children || []) {
      if (!child) continue;
      const isColumn = child.name === 'picker-view-column' ||
        child.name === 'pickerviewcolumn' ||
        child.tag === 'picker-view-column' ||
        child.tag === 'pickerviewcolumn';
      if (!isColumn) continue;
      const raw = child.attrs && (child.attrs.value ?? child.attrs.current);
      values.push(Number(raw) || 0);
    }
    return values;
  }

  // Offscreen exparser dispatch for native components without a JS builtin
  // (picker-view) and input focus/blur.  Touch events use the RuntimeCore
  // callback instead; these nodes have no such callback.
  function dispatchMirrorEvent(element, type, detail) {
    const wxElement = sdk.wxElementOf(element);
    if (!wxElement || typeof wxElement.dispatchEvent !== 'function') {
      return false;
    }
    try {
      wxElement.dispatchEvent({
        type,
        detail,
        bubbles: true,
        cancelable: false,
        composed: true,
        timeStamp: Date.now(),
        target: wxElement,
        currentTarget: wxElement,
      });
      return true;
    } catch (error) {
      if (state.mirrorEventFailures < 5) {
        state.mirrorEventFailures += 1;
        log.info(`mirror ${type} event failed: ${error && error.message}`);
      }
      return false;
    }
  }

  // Swiper / picker-view-column / input events arrive from the native Dart
  // widgets as `{nodeId, kind, value, extra, flag}`.
  function dispatchNativeWidgetEvent(event) {
    if (!event) return;
    const tag = event.nodeId;
    if (!tag) return;
    const value = Number(event.value) || 0;
    const extra = Number(event.extra) || 0;
    const flag = Number(event.flag) || 0;
    const element = bridgeElements.get(tag);
    switch (Number(event.kind) || 0) {
      case 0: {  // swiper change
        if (element) element.attrs.current = String(value);
        if (element && typeof element.changeEventCallback === 'function') {
          try {
            element.changeEventCallback(value, extra);
          } catch (error) {
            log.info(`swiper change callback failed: ${error && error.message}`);
          }
        }
        const worklet = workletEventHandlers.get(`onChange-${tag}`);
        if (worklet) {
          try {
            sdk.callWorklet(worklet, {
              type: 'change',
              detail: {
                current: value,
                source: ['touch', 'autoplay', 'manual'][extra] || '',
              },
              timeStamp: Date.now(),
            });
          } catch (error) {
            log.info(`swiper change worklet failed: ${error && error.message}`);
          }
        }
        return;
      }
      case 1: {  // swiper scroll / transition
        const callback = swiperScrollEventCallbacks.get(tag);
        if (callback) {
          try {
            callback(value);
          } catch (error) {
            log.info(`swiper scroll callback failed: ${error && error.message}`);
          }
        }
        const vertical = !!(element && element.attrs &&
          (element.attrs.vertical === '1' || element.attrs.vertical === 'true'));
        const dx = vertical ? 0 : value;
        const dy = vertical ? value : 0;
        const stateName = ['onScrollStart', 'onScrollUpdate', 'onScrollEnd'][extra];
        const names = ['onTransition'];
        if (stateName) names.push(stateName);
        for (const name of names) {
          const worklet = workletEventHandlers.get(`${name}-${tag}`);
          if (!worklet) continue;
          try {
            sdk.callWorklet(worklet, {
              type: name === 'onTransition' ? 'transition' : 'scroll',
              // The compiled `onTransition` dispatcher reads `detail.state`
              // (then deletes it) to route to the start/update/end handlers.
              detail: { dx, dy, current: flag, state: extra },
              state: extra,
              timeStamp: Date.now(),
            });
          } catch (error) {
            log.info(`swiper ${name} worklet failed: ${error && error.message}`);
          }
        }
        return;
      }
      case 2:  // picker column change
      case 3:  // start
      case 4: {  // end
        const type = Number(event.kind) === 2 ? 'change'
          : (Number(event.kind) === 3 ? 'pickstart' : 'pickend');
        // Only the change carries the column index (start/end send 0).
        if (element && type === 'change') element.attrs.value = String(value);
        const parent = mirrorAncestor(element, ['picker-view', 'pickerview']);
        const detail = { value: pickerValues(parent || element && element.parent) };
        if (type === 'change') detail.column = value;
        pickerEvents.push({
          type, nodeId: tag, value, reason: extra, detail,
        });
        // The 3.16+ SDK column is a JS builtin: its callbacks re-emit the
        // event to the picker-view (`onChangeEvent(index, reason)` only for
        // touch, reason 0).  Older SDKs have no builtin, so the picker-view
        // receives the event directly.
        const callback = element && (type === 'change' ? element.changeEventCallback
          : (type === 'pickstart' ? element.startEventCallback : element.endEventCallback));
        if (typeof callback === 'function') {
          try {
            if (type === 'change') callback(value, extra);
            else callback();
          } catch (error) {
            log.info(`picker ${type} callback failed: ${error && error.message}`);
          }
        } else if (parent) {
          dispatchMirrorEvent(parent, type, detail);
        }
        return;
      }
      case 5:   // input focus
      case 6: { // input blur
        const type = Number(event.kind) === 5 ? 'focus' : 'blur';
        inputEvents.push({ type, nodeId: tag });
        if (element) dispatchMirrorEvent(element, type, {});
        return;
      }
      case 8:   // refresher pulling
      case 9:   // will refresh
      case 10:  // refresh
      case 11:  // restore
      case 12:  // abort
      case 13: { // status change
        const kind = Number(event.kind);
        const names = ['pulling', 'willRefresh', 'refresh', 'restore',
                       'abort', 'status'];
        const maps = [refresherPullingCallbacks, refresherWillRefreshCallbacks,
                      refresherRefreshCallbacks, refresherRestoreCallbacks,
                      refresherAbortCallbacks, refresherStatusCallbacks];
        const type = names[kind - 8];
        refresherEvents.push({ type, nodeId: tag, value, extra });
        const callback = maps[kind - 8].get(tag);
        if (callback) {
          try {
            if (type === 'status') callback(value, extra);
            else callback(value);
          } catch (error) {
            log.info(`refresher ${type} callback failed: ${error && error.message}`);
          }
        }
        return;
      }
      default:
        return;
    }
  }

  ctx.provide({
    emitRuntimeTouch, dispatchNativeScrollEvent,
    dispatchMirrorEvent, dispatchNativeWidgetEvent,
  });
}
