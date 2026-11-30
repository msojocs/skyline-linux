'use strict';

// Runtime behaviour of the bootstrap that is not tied to one widget: error
// reporting through ctx.log, the on-demand scheduler and the SDK version probe
// (P5 of docs/refactoring-plan.md).

const test = require('node:test');
const assert = require('node:assert/strict');
const { loadBootstrap } = require('./lib/bootstrap-harness');
const { revisionValue } = require('./lib/env');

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
// filter and the worklet module injection all have work to do.  `version`
// becomes the frame's base library version global.
function devtoolsWindow(version) {
  const frameWindow = { console: { error() {} } };
  if (version) frameWindow.__libVersionInfo__ = { version, updateTime: 'test' };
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

function loadDevtoolsBootstrap({ version } = {}) {
  const { frameWindow, window } = devtoolsWindow(version);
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

function warningsOf(logs) {
  return logs.filter((entry) => entry.level === 'warning')
    .map((entry) => entry.message);
}

test('bootstrap: the base library version is probed once a page context exists', () => {
  const { sandbox, logs } = loadDevtoolsBootstrap({ version: '2.25.3' });
  assert.equal(sandbox.__skylineDebug.sdk.probed, false,
    'nothing is probed before the render frame creates a page');
  new sandbox.SkylineGlobal.PageContext(4, 1).getRootNode();
  const sdk = sandbox.__skylineDebug.sdk;
  assert.equal(sdk.version, '2.25.3');
  assert.equal(sdk.verified, true);
  assert.deepEqual({ ...sdk.hooks }, {
    contextFrameMaps: true, appFrame: false, renderFrame: true,
    messager: false, instanceWindow: false,
  });
  assert.deepEqual(warningsOf(logs), [], 'a verified version is not reported');
});

test('bootstrap: an unverified base library version is reported once', () => {
  const { sandbox, logs } = loadDevtoolsBootstrap({ version: '3.13.0' });
  new sandbox.SkylineGlobal.PageContext(4, 1).getRootNode();
  new sandbox.SkylineGlobal.PageContext(5, 1).getRootNode();
  assert.equal(sandbox.__skylineDebug.sdk.verified, false);
  assert.deepEqual(warningsOf(logs), [
    'base library 3.13.0 is not verified with the Skyline bridge ' +
      '(verified: 2.25.3, 3.16.2, 3.17.6, 3.18.1); missing hooks: appFrame, ' +
      'messager, instanceWindow',
  ]);
});

test('bootstrap: a DevTools page world without a version global is reported', () => {
  const { sandbox, logs } = loadDevtoolsBootstrap();
  new sandbox.SkylineGlobal.PageContext(4, 1).getRootNode();
  assert.equal(sandbox.__skylineDebug.sdk.version, null);
  assert.equal(warningsOf(logs).length, 1);
  assert.match(warningsOf(logs)[0], /^base library \(version not found\) is not verified/);
});

test('bootstrap: outside the DevTools there is no version to verify', () => {
  const { sandbox, logs } = loadBootstrap();
  new sandbox.SkylineGlobal.PageContext(4, 4).getRootNode();
  const sdk = sandbox.__skylineDebug.sdk;
  assert.equal(sdk.probed, true);
  assert.equal(sdk.version, null);
  assert.deepEqual(warningsOf(logs), []);
});

test('bootstrap: the pinned base library is a verified SDK version', () => {
  const { sandbox } = loadBootstrap();
  assert.ok([...sandbox.__skylineDebug.sdk.verifiedVersions]
    .includes(revisionValue('WXLIB_VERSION')),
    'native/engine/REVISION WXLIB_VERSION must be listed in sdk-compat.js');
});

test('bootstrap: the createWindow response waits for the render frame', () => {
  const sent = [];
  const { window } = devtoolsWindow('2.25.3');
  window.__global__ = { __messager__: { send(...args) { sent.push(args); } } };
  const { sandbox, timers } = loadBootstrap({ window, timers: 'manual' });
  const messager = window.__global__.__messager__;
  messager.send('to', 'from', { command: 'OTHER' });
  messager.send('to', 'from', { command: 'SAC6', data: { windowId: 1 } });
  assert.deepEqual(sent.map((args) => args[2].command), ['OTHER'],
    'only the createWindow response is held');
  assert.equal(sandbox.__skylineDebug.heldWindowResponses.length, 1);
  // The render frame never reports ready here: the response is released at
  // the 8 s deadline rather than dropped.
  timers.advance(8100);
  assert.deepEqual(sent.map((args) => args[2].command), ['OTHER', 'SAC6']);
  assert.equal(sandbox.__skylineDebug.renderContextPolling, false);
  timers.advance(20000);
  assert.equal(timers.pending(), 0, 'the poll stopped with the release');
});
