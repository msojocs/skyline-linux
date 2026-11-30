'use strict';

// The embedded bootstrap and reference/skyline-node.js build SkylineShell from
// the same native/src/bootstrap/shell-definitions.js.  The contract tests
// compare the reference (and the real addon) with the Windows oracle; these
// tests pin the bootstrap to the reference, so a change to either side's
// method table, argument checks or descriptors shows up offline.

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const { loadBootstrap } = require('./lib/bootstrap-harness');
const { specPath } = require('./lib/env');

require('../reference/skyline-node.js');

const referenceShell = global.SkylineShell;
const bootstrapShell = loadBootstrap().sandbox.SkylineShell;

const definitionsFile = path.resolve(__dirname, '..', 'native', 'src', 'bootstrap',
  'shell-definitions.js');

function loadDefinitions() {
  const source = fs.readFileSync(definitionsFile, 'utf8');
  return vm.runInNewContext(`'use strict';\n${source}\nskylineShellDefinitions();`, {},
    { filename: definitionsFile });
}

function describeFunction(fn) {
  return {
    type: typeof fn,
    name: fn.name,
    length: fn.length,
    ownKeys: Reflect.ownKeys(fn).map(String).sort(),
  };
}

function describePrototype(shell) {
  const prototype = shell.prototype;
  return Object.getOwnPropertyNames(prototype).map((name) => {
    const { value, enumerable, writable, configurable } =
      Object.getOwnPropertyDescriptor(prototype, name);
    return {
      name, enumerable, writable, configurable,
      value: name === 'constructor' ? value === shell : describeFunction(value),
    };
  });
}

function outcome(shell, name, args) {
  try {
    shell.prototype[name].apply(new shell(), args);
    return { threw: false };
  } catch (error) {
    return { threw: true, message: error.message };
  }
}

// Calls every target must reject in its argument check, before any backend
// work.  The expected arities are restated here on purpose: they are what the
// oracle recorded (spec/skyline-node.win32.json).
const ARITIES = {
  destroyWindow: 1,
  onWindowRasterized: 2,
  setSafeAreaEdgeInsets: 4,
  dispatchTouchStartEvent: 3,
  dispatchTouchMoveEvent: 3,
  dispatchTouchEndEvent: 3,
  dispatchTouchOverEvent: 3,
  dispatchTouchCancelEvent: 1,
  dispatchWheelEvent: 5,
  dispatchCharEvent: 2,
  dispatchKeyboardEvent: 5,
  onPlatformBrightnessChanged: 1,
};

function rejectedCalls(methodNames) {
  const calls = [];
  for (const name of methodNames) {
    if (/^set\w+Callback$/.test(name)) {
      calls.push([name, []], [name, [42]], [name, [null]], [name, [() => {}, 'extra']]);
    }
  }
  for (const [name, arity] of Object.entries(ARITIES)) {
    calls.push([name, []], [name, new Array(arity + 1).fill(0)]);
    if (arity > 1) calls.push([name, new Array(arity - 1).fill(0)]);
  }
  const createArgs = [1, 'bundle', 375, 667, 2, false, null, 'addon'];
  calls.push(
    ['createWindow', []],
    ['createWindow', createArgs],
    ['createWindow', [...createArgs, 0]],
    ['createWindow', [...createArgs, {}]],
    ['createWindow', [...createArgs, 'handle']],
  );
  return calls;
}

test('shell definitions: the bootstrap and the reference expose the same prototype', () => {
  assert.deepEqual(describePrototype(bootstrapShell), describePrototype(referenceShell));
});

test('shell definitions: the prototype order matches the oracle', (t) => {
  const file = specPath();
  if (!fs.existsSync(file)) {
    t.skip(`oracle spec missing: ${file}`);
    return;
  }
  const spec = JSON.parse(fs.readFileSync(file, 'utf8'));
  const recorded = spec.cases['class.prototype'];
  assert.equal(recorded.status, 'ok');
  assert.deepEqual(Object.getOwnPropertyNames(bootstrapShell.prototype),
    recorded.value.prototypeKeys);
  assert.deepEqual(Object.getOwnPropertyNames(referenceShell.prototype),
    recorded.value.prototypeKeys);
});

test('shell definitions: the bootstrap and the reference expose the same class', () => {
  assert.deepEqual(describeFunction(bootstrapShell), describeFunction(referenceShell));
  assert.deepEqual(describeFunction(bootstrapShell), {
    type: 'function',
    name: '',
    length: 0,
    ownKeys: ['arguments', 'caller', 'length', 'name', 'prototype'],
  });
  for (const shell of [bootstrapShell, referenceShell]) {
    assert.equal(shell(), undefined, 'calling without new returns undefined');
    assert.deepEqual(Reflect.ownKeys(new shell()), [], 'instances have no own keys');
  }
});

test('shell definitions: argument checks reject with the same messages', () => {
  const methodNames = Object.getOwnPropertyNames(referenceShell.prototype)
    .filter((name) => name !== 'constructor');
  const calls = rejectedCalls(methodNames);
  assert.ok(calls.length > 60);
  for (const [name, args] of calls) {
    const expected = outcome(referenceShell, name, args);
    const actual = outcome(bootstrapShell, name, args);
    assert.ok(expected.threw, `reference ${name}(${args.length} args) rejects`);
    assert.deepEqual(actual, expected, `${name} with ${args.length} argument(s)`);
  }
});

test('shell definitions: both targets report an unknown window the same way', () => {
  for (const id of [7, '7', 'x']) {
    const expected = outcome(referenceShell, 'destroyWindow', [id]);
    assert.deepEqual(outcome(bootstrapShell, 'destroyWindow', [id]), expected);
    assert.match(expected.message, /^window_id: (7|0) not found$/);
  }
});

test('shell definitions: a class needs exactly the contract methods', () => {
  const definitions = loadDefinitions();
  const implementations = {};
  for (const name of definitions.methodNames) implementations[name] = () => name;
  const Shell = definitions.defineShellClass(implementations);
  assert.equal(new Shell().dispatchCharEvent(1, 2), 'dispatchCharEvent');

  const missing = { ...implementations };
  delete missing.notifySwitchTab;
  assert.throws(() => definitions.defineShellClass(missing),
    /SkylineShell\.notifySwitchTab has no implementation/);
  assert.throws(() => definitions.defineShellClass({ ...implementations, extra() {} }),
    /SkylineShell\.extra is not part of the contract/);
});
