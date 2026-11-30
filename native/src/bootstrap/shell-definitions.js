// SkylineShell's JS-visible contract, shared by the bootstrap
// (10-shell-prototype.js) and reference/skyline-node.js, which evaluates this
// file on its own.  It pins what the official module exposes and the contract
// tests compare against the recorded Windows oracle: the prototype's method
// order, each method's argument check with its exact error message, and the
// property descriptors of the class.  A target only supplies what every
// method does once its arguments passed the check.
function skylineShellDefinitions() {
  const CREATE_WINDOW_ARITY_MESSAGE = 'shell.run expects 8 arguments: window_id bundle_path, width, height, device_pixel_ratio, hide_window, array_buffer, skyline_addon_path[, electron_array_buffer]';

  function arity(count, message) {
    return (args) => {
      if (args.length !== count) throw new Error(message);
    };
  }

  function dispatchArity(name, count) {
    return arity(count, `${name} expects ${count} arguments`);
  }

  function callbackArgument(args, name) {
    if (args.length !== 1 || typeof args[0] !== 'function') {
      throw new Error(`${'Set' + name.slice(3)} expects a function argument`);
    }
  }

  function createWindowArguments(args) {
    if (args.length < 8 || (args.length < 9 && !args[8])) {
      throw new Error(CREATE_WINDOW_ARITY_MESSAGE);
    }
    const handle = args[8];
    // Windows passes a 16-byte pointer/size descriptor (typed array; the
    // official module also accepts a shorter one); the Linux DevTools passes
    // the external ArrayBuffer from setMemory().
    if (handle !== undefined && handle !== null &&
        !ArrayBuffer.isView(handle) && !(handle instanceof ArrayBuffer)) {
      throw new Error('invalid shared memory handle');
    }
  }

  function unchecked() {}

  // Definition order is part of the contract: the official prototype returns
  // this exact order from Object.getOwnPropertyNames(), with `constructor`
  // last (the native implementation defines it after the methods).
  const methods = [
    ['setNotifyBootstrapDoneCallback', callbackArgument],
    ['createWindow', createWindowArguments],
    ['destroyWindow', arity(1, 'shell.destroy expects 1 arguments: windowId, ')],
    ['onWindowRasterized', arity(2, 'shell.OnWindowRasterized expects 2 arguments: windowId, callback')],
    ['setNotifyWindowReadyCallback', callbackArgument],
    ['setNotifyRouteDoneCallback', callbackArgument],
    ['setNavigateBackCallback', callbackArgument],
    ['setNavigateBackDoneCallback', callbackArgument],
    ['setLoadResourceCallback', callbackArgument],
    ['setLoadResourceAsyncCallback', callbackArgument],
    ['setHttpRequestCallback', callbackArgument],
    ['setSendLogCallback', callbackArgument],
    ['setSafeAreaEdgeInsets', arity(4, 'SetSafeAreaEdgeInsets expects 4 arguments')],
    ['notifyResourceLoad', unchecked],
    ['notifyHttpRequestComplete', unchecked],
    ['dispatchTouchStartEvent', dispatchArity('dispatchTouchStartEvent', 3)],
    ['dispatchTouchMoveEvent', dispatchArity('dispatchTouchMoveEvent', 3)],
    ['dispatchTouchEndEvent', dispatchArity('dispatchTouchEndEvent', 3)],
    ['dispatchTouchOverEvent', dispatchArity('dispatchTouchOverEvent', 3)],
    ['dispatchTouchCancelEvent', dispatchArity('dispatchTouchCancelEvent', 1)],
    ['dispatchWheelEvent', dispatchArity('dispatchWheelEvent', 5)],
    ['dispatchCharEvent', dispatchArity('dispatchCharEvent', 2)],
    ['dispatchKeyboardEvent', dispatchArity('dispatchKeyboardEvent', 5)],
    ['notifyNavigateTo', unchecked],
    ['notifyRedirectTo', unchecked],
    ['notifyNavigateBack', unchecked],
    ['notifyAppLaunch', unchecked],
    ['notifyReLaunch', unchecked],
    ['notifyAutoReLaunch', unchecked],
    ['notifySwitchTab', unchecked],
    ['onPlatformBrightnessChanged', arity(1, 'OnPlatformBrightnessChanged expects 1 argument')],
  ];

  // The official module applies Number() to a window id; NaN reports as 0.
  function windowIdArgument(value) {
    const numeric = Number(value);
    return Number.isFinite(numeric) ? numeric : 0;
  }

  function windowNotFound(windowId) {
    return new Error(`window_id: ${windowId} not found`);
  }

  function checked(name, check, implementation) {
    return function (...args) {
      check(args, name);
      return implementation.apply(this, args);
    };
  }

  // Builds the SkylineShell constructor.  `implementations` maps every method
  // name to the function that runs after the method's argument check.
  function defineShellClass(implementations) {
    function SkylineShell(...args) {
      if (!new.target) return undefined;
      // The native object has no own properties.
    }
    const prototype = SkylineShell.prototype;
    for (const [name, check] of methods) {
      const implementation = implementations[name];
      if (typeof implementation !== 'function') {
        throw new Error(`SkylineShell.${name} has no implementation`);
      }
      Object.defineProperty(prototype, name, {
        value: checked(name, check, implementation),
        enumerable: true,
        writable: true,
        configurable: false,
      });
    }
    for (const name of Object.keys(implementations)) {
      if (!methods.some((method) => method[0] === name)) {
        throw new Error(`SkylineShell.${name} is not part of the contract`);
      }
    }

    delete prototype.constructor;
    Object.defineProperty(prototype, 'constructor', {
      value: SkylineShell,
      enumerable: false,
      writable: true,
      configurable: true,
    });
    Object.defineProperty(SkylineShell, 'name', { value: '' });
    Object.defineProperty(SkylineShell, 'length', { value: 0 });
    // Native (non-strict) function objects also have own `arguments`/`caller`
    // properties; strict-mode function declarations do not.
    Object.defineProperty(SkylineShell, 'arguments', { value: null, writable: false, enumerable: false, configurable: false });
    Object.defineProperty(SkylineShell, 'caller', { value: null, writable: false, enumerable: false, configurable: false });
    return SkylineShell;
  }

  return {
    methodNames: methods.map((method) => method[0]),
    windowIdArgument,
    windowNotFound,
    defineShellClass,
  };
}
