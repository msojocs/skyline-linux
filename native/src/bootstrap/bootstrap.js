// Bootstrap driver.  Every numbered part is an installer `installXxx(ctx)`
// that receives one shared context:
//
//   native   the addon bridge (globalThis.__skylineNative)
//   state    createBootstrapState(): every mutable collection and scalar
//   shell    { callbacks }: the callbacks the DevTools registered through
//            SkylineShell's set*Callback methods
//   api      functions and classes provided by the installers.  The parts call
//            each other in both directions, so they read it late
//            (`api.name(...)`) instead of destructuring it at install time.
//   provide  publishes an installer's exports into `api`
//   log      createBootstrapLog(): info/warn/debug lines and `swallow` for
//            errors the bootstrap absorbs instead of throwing into the SDK
//   scheduler createFramePump(): the one on-demand pump for recurring work
//            (frame replay, live flush, mappers, animation frames, retries)
//   events   createEventBus(): lifecycle events between the parts
//   sdk      createSdkCompat(): the DevTools / base library internals the
//            bridge relies on, and the base library version probe
function runSkylineBootstrap(native) {
  if (!native) throw new Error('native Skyline bridge is missing');
  const ctx = createBootstrapContext(native);
  installShell(ctx);
  installShellPrototype(ctx);
  installGestures(ctx);
  installOps(ctx);
  installWorkletCore(ctx);
  installWorkletBridge(ctx);
  installBridgeElement(ctx);
  installPageContext(ctx);
  installScroll(ctx);
  installJsonDispatch(ctx);
  installGlobal(ctx);
  installConsoleFilter(ctx);
  globalThis.__skylineDebug = createSkylineDebug(ctx);
  installTail(ctx);
}

function createBootstrapContext(native) {
  const api = Object.create(null);
  const log = createBootstrapLog(native);
  return {
    native,
    log,
    scheduler: createFramePump(log),
    events: createEventBus(log),
    sdk: createSdkCompat(log),
    state: createBootstrapState(),
    shell: { callbacks: Object.create(null) },
    api,
    provide(exports) {
      for (const name of Object.keys(exports)) {
        if (name in api) throw new Error(`bootstrap: ${name} is provided twice`);
        api[name] = exports[name];
      }
    },
  };
}
