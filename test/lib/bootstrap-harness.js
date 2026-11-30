'use strict';

// Evaluates the assembled bootstrap in a VM context with a minimal
// `__skylineNative` mock.  Options:
//
//   window  becomes the context's `window` (the DevTools page world)
//   native  overrides merged into the native mock
//
// The returned sinks capture what the bootstrap registered with the addon;
// `logs` collects every `native.log(message, level)` line.

const vm = require('node:vm');
const { loadBootstrapSource } = require('./bootstrap-source');

const bootstrapSource = loadBootstrapSource();

function loadBootstrap(options = {}) {
  const sink = { value: null };
  const widgetSink = { value: null };
  const jsonSink = { value: null };
  const httpSink = { value: null };
  const httpCompletions = [];
  const calls = [];
  const appliedOps = [];
  const logs = [];
  const native = {
    log(message, level) { logs.push({ message, level: level || 'info' }); },
    debugInfo() { return {}; },
    setCallback() {},
    applyPageOps(windowId, json) { appliedOps.push({ windowId, json }); },
    getNodeRect() { return { left: 0, top: 0, width: 0, height: 0 }; },
    scrollNodeTo() {},
    dispatchTouch() {},
    dispatchWheel() {},
    onWindowRasterized() {},
    setScrollSink(callback) { sink.value = callback; },
    setWidgetEventSink(callback) { widgetSink.value = callback; },
    setJsonEventSink(callback) { jsonSink.value = callback; },
    setHttpRequestSink(callback) { httpSink.value = callback; },
    httpRequestComplete(requestId, bytes) {
      httpCompletions.push({ requestId, length: bytes ? bytes.length : 0 });
    },
    swiperTo(...args) { calls.push(['swiperTo', ...args]); },
    pickerColumnSetCurrent(...args) {
      calls.push(['pickerColumnSetCurrent', ...args]);
    },
    inputFocus(...args) { calls.push(['inputFocus', ...args]); },
    addIntersectionObserver(...args) {
      calls.push(['addIntersectionObserver', ...args]);
    },
    removeIntersectionObserver(...args) {
      calls.push(['removeIntersectionObserver', ...args]);
    },
    selectionSetRange(...args) { calls.push(['selectionSetRange', ...args]); },
    refresherTriggered(...args) {
      calls.push(['refresherTriggered', ...args]);
    },
    setNavigateBackInterception(...args) {
      calls.push(['setNavigateBackInterception', ...args]);
    },
    setAccessibility(...args) { calls.push(['setAccessibility', ...args]); },
    accessibilityState() { return 3; },
    dumpElementTree(...args) { calls.push(['dumpElementTree', ...args]); },
    dumpRenderTree(...args) { calls.push(['dumpRenderTree', ...args]); },
    collectGarbage(...args) { calls.push(['collectGarbage', ...args]); },
    sendMessageToRunner(...args) {
      calls.push(['sendMessageToRunner', ...args]);
    },
    takeAppSnapshot(...args) { calls.push(['takeAppSnapshot', ...args]); },
    snapshotNode(...args) { calls.push(['snapshotNode', ...args]); },
    setUserGesture(...args) { calls.push(['setUserGesture', ...args]); },
    navigatorPop(...args) { calls.push(['navigatorPop', ...args]); },
    startUserGesture(...args) { calls.push(['startUserGesture', ...args]); },
    stopUserGesture(...args) { calls.push(['stopUserGesture', ...args]); },
    updateAnimationController(...args) {
      calls.push(['updateAnimationController', ...args]);
    },
    relaunchApp(...args) { calls.push(['relaunchApp', ...args]); },
    shutdownApplication(...args) {
      calls.push(['shutdownApplication', ...args]);
    },
    ...options.native,
  };
  const sandbox = {
    __skylineNative: native,
    console,
    // Run scheduled work immediately: the bootstrap only uses timers for
    // coalescing flushes and the setData render callback.
    setTimeout(callback) { callback(); return 0; },
    clearTimeout() {},
    setInterval() { return { unref() {} }; },
    clearInterval() {},
  };
  if (options.window) sandbox.window = options.window;
  vm.createContext(sandbox);
  vm.runInContext(bootstrapSource, sandbox, { filename: 'bootstrap.js' });
  return {
    sandbox, sink, widgetSink, jsonSink, httpSink, httpCompletions, calls,
    appliedOps, logs,
  };
}

module.exports = { loadBootstrap };
