'use strict';

// Reference implementation of the JS-visible contract of the official
// `skyline.node` module.  It contains no rendering engine: `createWindow`
// reports that the engine backend is not attached.  Its purpose is to serve as
// an executable specification and as the API layer that a native (or
// Wine-backed) backend can be plugged into.
//
// Contract source: spec/skyline-node.win32.json (recorded from the official
// Windows module under Wine).  Run:
//   SKYLINE_LINUX_SKYLINE_ADDON=reference/skyline-node.js npm run test:contract

const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const DEBUG_INFO = {
  skyline_git_rev: 'ef3edf6c94265dfe314f9197ff4e100f99aac070',
  flutter_engine_git_rev: '6b917cf86ebe1b9ff148310504a736d667527e8b',
  skyline_version: '1.4.21',
};

// Method order, argument checks, error messages and descriptors are shared
// with the embedded bootstrap (native/src/bootstrap/shell-definitions.js).
// That file declares one top-level function; it is evaluated in strict mode
// as the bootstrap does, with its own file name in stack traces.
function loadShellDefinitions() {
  const filename = path.join(__dirname, '..', 'native', 'src', 'bootstrap', 'shell-definitions.js');
  const source = fs.readFileSync(filename, 'utf8');
  const factory = vm.runInThisContext(
    `'use strict';\n(function () {\n${source}\nreturn skylineShellDefinitions;\n})`,
    { filename, lineOffset: -2 });
  return factory()();
}

function createShellClass() {
  const shellDefinitions = loadShellDefinitions();
  const windows = new Map();
  const callbacks = new Map();

  function setter(method) {
    return function (callback) {
      callbacks.set(method, callback);
    };
  }

  function unattached() {
    return undefined;
  }

  const SkylineShell = shellDefinitions.defineShellClass({
    setNotifyBootstrapDoneCallback: setter('setNotifyBootstrapDoneCallback'),
    createWindow() {
      throw new Error('Skyline engine backend is not attached (reference implementation)');
    },
    destroyWindow(value) {
      const windowId = shellDefinitions.windowIdArgument(value);
      if (!windows.has(windowId)) throw shellDefinitions.windowNotFound(windowId);
      windows.delete(windowId);
    },
    onWindowRasterized(windowId, callback) {
      if (!windows.has(windowId)) throw shellDefinitions.windowNotFound(windowId);
      windows.get(windowId).rasterized = callback;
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
      for (const value of args) Number(value);
    },
    notifyResourceLoad: unattached,
    notifyHttpRequestComplete: unattached,
    dispatchTouchStartEvent: unattached,
    dispatchTouchMoveEvent: unattached,
    dispatchTouchEndEvent: unattached,
    dispatchTouchOverEvent: unattached,
    dispatchTouchCancelEvent: unattached,
    dispatchWheelEvent: unattached,
    dispatchCharEvent: unattached,
    dispatchKeyboardEvent: unattached,
    notifyNavigateTo: unattached,
    notifyRedirectTo: unattached,
    notifyNavigateBack: unattached,
    notifyAppLaunch: unattached,
    notifyReLaunch: unattached,
    notifyAutoReLaunch: unattached,
    notifySwitchTab: unattached,
    onPlatformBrightnessChanged: unattached,
  });

  return { SkylineShell };
}

const { SkylineShell } = createShellClass();

const SkylineDebugInfo = { ...DEBUG_INFO };

global.SkylineShell = SkylineShell;
global.SkylineDebugInfo = SkylineDebugInfo;

module.exports = {};
