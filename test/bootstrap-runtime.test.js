'use strict';

// Runtime behaviour of the bootstrap that is not tied to one widget: error
// reporting through ctx.log (P5 of docs/refactoring-plan.md).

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
