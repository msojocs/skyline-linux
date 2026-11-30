function installTail(ctx) {
  const { api, scheduler, events, sdk, log } = ctx;

  // The worklet UI module has to reach every realm the SDK runs worklets in,
  // and the frames appear while windows and pages are created.  Retry the
  // injection for a while after start-up and after each of those events.
  const restartWorkletModules = scheduler.repeatFor('workletModules', 100,
    20000, api.installWorkletUIModules);
  events.on('window-created', restartWorkletModules);
  events.on('page-context-created', restartWorkletModules);
  restartWorkletModules();

  // The render frame has loaded the base library by the time it creates a
  // page context: check its version then (ctx.sdk warns once if unverified).
  events.on('page-context-created', () => sdk.probe());

  const gateInstalled = api.installCreateWindowResponseGate();
  log.info(`createWindow response gate installed=${gateInstalled}`);
  // Electron loads native modules through the preload/native bridge; the
  // DevTools extensions read these globals from the page world, so publish
  // them on window/globalThis as well as the module's own global.
  const targets = [];
  if (typeof globalThis !== 'undefined') targets.push(globalThis);
  if (typeof window !== 'undefined' && window !== globalThis) targets.push(window);
  if (typeof global !== 'undefined' && global !== globalThis && global !== window) {
    targets.push(global);
  }
  for (const target of targets) {
    target.SkylineShell = api.SkylineShell;
    target.SkylineDebugInfo = api.debugInfo;
    target.SkylineGlobal = api.SkylineGlobal;
  }
}
