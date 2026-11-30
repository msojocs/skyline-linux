'use strict';

// Runtime behaviour of the bootstrap that is not tied to one widget: error
// reporting through ctx.log and the on-demand scheduler (P5 of
// docs/refactoring-plan.md).

const test = require('node:test');
const assert = require('node:assert/strict');
const { loadBootstrap } = require('./lib/bootstrap-harness');

function failingApplyPageOps() {
  throw new Error('replay rejected the batch');
}

test('bootstrap: a failed PageContext flush is logged as a warning', () => {
  const { sandbox, logs } = loadBootstrap({
    native: { applyPageOps: failingApplyPageOps },
  });
  const context = new sandbox.SkylineGlobal.PageContext(4, 4);
  context.getRootNode();
  assert.throws(() => context.startRender(), /replay rejected the batch/,
    'flush still reports the failure to its caller');
  const warnings = logs.filter((entry) => entry.level === 'warning');
  assert.equal(warnings.length, 1);
  assert.match(warnings[0].message,
    /PageContext\.flush applyPageOps failed window=4 ops=\d+ kinds=createContext,.*replay rejected/);
});

test('bootstrap: a failed route notification is logged and not thrown', () => {
  const { sandbox, logs } = loadBootstrap({
    native: { applyPageOps: failingApplyPageOps },
  });
  const shell = new sandbox.SkylineShell();
  assert.doesNotThrow(() => shell.notifyNavigateTo(4, 7, 12));
  const warnings = logs.filter((entry) => entry.level === 'warning');
  assert.deepEqual(warnings.map((entry) => entry.message), [
    'applyPageOps notifyNavigateTo failed window=4: replay rejected the batch',
  ]);
});

test('bootstrap: swallowed errors are counted and logged with a rate limit', () => {
  const { sandbox, logs } = loadBootstrap();
  const shared = sandbox.SkylineGlobal.ReanimatedModule.makeMutable(0);
  shared.addListener(() => { throw new Error('listener failed'); });
  for (let i = 1; i <= 250; i += 1) shared.value = i;
  assert.equal(shared.value, 250, 'a throwing listener does not break the update');
  // Spread: the VM realm's objects have another Object.prototype.
  assert.deepEqual({ ...sandbox.__skylineDebug.swallowed }, { 'worklet.listener': 250 });
  const lines = logs
    .filter((entry) => entry.message.startsWith('swallowed worklet.listener'))
    .map((entry) => entry.message);
  assert.deepEqual(lines, [1, 2, 3, 100, 200].map(
    (count) => `swallowed worklet.listener #${count}: listener failed`));
});

// A DevTools page world with one render frame: the frame pump, the console
// filter and the worklet module injection all have work to do.
function devtoolsWindow() {
  const frameWindow = { console: { error() {} } };
  return {
    frameWindow,
    window: {
      __global: {
        contextFrameMaps: new Map([
          ['app_sub_render', {
            name: 'app_sub_render',
            iframe: { contentWindow: frameWindow },
          }],
        ]),
      },
    },
  };
}

function loadDevtoolsBootstrap() {
  const { frameWindow, window } = devtoolsWindow();
  const presents = { value: null };
  const loaded = loadBootstrap({
    window,
    timers: 'manual',
    native: {
      createWindow() { return true; },
      destroyWindow() { return true; },
      onWindowRasterized(windowId, callback) { presents.value = callback; },
    },
  });
  return { ...loaded, frameWindow, presents };
}

function createWindow(shell, windowId) {
  shell.createWindow(windowId, 'bundle', 375, 667, 2, false, null, 'addon',
                     new Uint8Array(16));
}

test('bootstrap: one scheduler timer drives the recurring work', () => {
  const { sandbox, timers, presents, appliedOps } = loadDevtoolsBootstrap();
  const shell = new sandbox.SkylineShell();
  createWindow(shell, 1);
  timers.advance(1);
  assert.deepEqual([...sandbox.__skylineDebug.scheduler.active],
    ['consoleFilter', 'workletModules'], 'the injection retry windows run');
  assert.equal(timers.pending(), 1, 'both retry windows share the pump timer');

  // Frame replay: native presents keep the rasterized callback pumping and
  // it idles out 250 ms after the last present.
  let replays = 0;
  shell.onWindowRasterized(1, () => { replays += 1; });
  presents.value({ window_id: 1 });
  timers.advance(100);
  assert.ok(replays > 5, `the pump replays the rasterized callback (${replays})`);
  timers.advance(400);
  const settled = replays;
  timers.advance(1000);
  assert.equal(replays, settled, 'the pump stops after the idle timeout');

  // Live flush: a mutation of a rendered context is flushed on the next tick.
  const context = new sandbox.SkylineGlobal.PageContext(4, 1);
  const root = context.getRootNode();
  context.startRender();
  const flushed = appliedOps.length;
  root.setClass('changed');
  assert.equal(appliedOps.length, flushed, 'the mutation is batched');
  timers.advance(16);
  assert.equal(appliedOps.length, flushed + 1, 'the live flush sent it');
  assert.match(appliedOps[appliedOps.length - 1].json, /"op":"setClass"/);

  // Animation frames: a timing animation advances once per frame.
  const shared = sandbox.SkylineGlobal.ReanimatedModule.makeMutable(0);
  const animation = function () {
    return {
      current: 0,
      onFrame(descriptor) {
        descriptor.current += 1;
        return descriptor.current >= 3;
      },
    };
  };
  animation.__worklet = true;
  shared.value = animation;
  timers.advance(16);
  assert.equal(shared.value, 1, 'one frame per tick');
  timers.advance(32);
  assert.equal(shared.value, 3, 'the animation finishes');

  // A cancelled worklet frame never runs.
  let framed = false;
  const id = sandbox.workletUIModule.requestFrame(() => { framed = true; });
  sandbox.workletUIModule.cancelFrame(id);
  timers.advance(32);
  assert.equal(framed, false);
});

test('bootstrap: an idle page holds no timers', () => {
  const { sandbox, timers, presents, frameWindow } = loadDevtoolsBootstrap();
  const shell = new sandbox.SkylineShell();
  createWindow(shell, 1);
  shell.onWindowRasterized(1, () => {});
  presents.value({ window_id: 1 });
  const context = new sandbox.SkylineGlobal.PageContext(4, 1);
  context.getRootNode().setClass('page');
  context.startRender();
  const shared = sandbox.SkylineGlobal.ReanimatedModule.makeMutable(0);
  sandbox.SkylineGlobal.workletModule.startMapper(
    '.missing', function () {}, [shared], [], {});

  // The injection retry windows last 20 s after the latest window or page.
  timers.advance(25000);
  assert.equal(timers.pending(), 0, 'no resident timer remains');
  const idle = sandbox.__skylineDebug.scheduler;
  assert.deepEqual([...idle.active], []);
  assert.equal(idle.frameCallbacks, 0);
  assert.equal(idle.armed, false);
  assert.equal(typeof frameWindow.workletUIModule, 'object',
    'the worklet module reached the render frame');
  assert.equal(frameWindow.console.error.__skylineNativeViewNoticeFilter, true,
    'the console filter reached the render frame');

  // A new page context restarts the retry windows, which end again.
  const next = new sandbox.SkylineGlobal.PageContext(5, 1);
  next.getRootNode();
  assert.ok(timers.pending() > 0);
  timers.advance(25000);
  assert.equal(timers.pending(), 0);
});
