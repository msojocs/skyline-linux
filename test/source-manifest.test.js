'use strict';

// The embedded bootstrap is assembled from the files in parts.txt, wrapped by
// the entry.js template (CMake and the tests consume the same manifest).  Each
// part only declares top-level functions: the installers receive their state
// and each other's exports through `ctx` instead of shared closure variables.
// These checks keep that contract.

const test = require('node:test');
const assert = require('node:assert/strict');
const childProcess = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const {
  bootstrapPartNames,
  entryName,
  loadBootstrapParts,
  loadBootstrapSource,
  partsDir,
  partsMarker,
} = require('./lib/bootstrap-source');

test('bootstrap manifest: every part is listed and exists', () => {
  const names = bootstrapPartNames();
  assert.ok(names.length > 0, 'parts.txt is not empty');
  const listed = new Set(names);
  assert.equal(listed.size, names.length, 'no part is listed twice');
  for (const name of names) {
    assert.ok(fs.existsSync(path.join(partsDir, name)), `missing part: ${name}`);
  }
  assert.equal(listed.has(entryName), false, 'the entry template is not a part');
  const actual = fs.readdirSync(partsDir)
    .filter((name) => name.endsWith('.js') && name !== entryName)
    .sort();
  assert.deepEqual(actual, [...listed].sort(),
    'every bootstrap *.js except the entry template is listed in parts.txt');
  const template = fs.readFileSync(path.join(partsDir, entryName), 'utf8');
  assert.equal(template.split(partsMarker).length, 2,
    'entry.js contains the parts marker exactly once');
});

test('bootstrap manifest: the assembled script keeps the single-IIFE invariants', () => {
  const source = loadBootstrapSource();
  assert.ok(source.startsWith("'use strict';"), 'the script starts with use strict');
  assert.ok(/^'use strict';\n[\s\S]*?\n\(\(\) => \{\n/.test(source),
    'the parts are wrapped in one IIFE');
  assert.ok(/}\)\(\);\s*$/.test(source), 'the script ends by closing the IIFE');
  assert.equal(source.includes(partsMarker), false, 'the marker was replaced');
  assert.equal(source.includes(')SKYLINEJS"'), false,
    'no part contains the bootstrap_js.h raw-string terminator');
  assert.equal(source.includes('require('), false,
    'the bootstrap still has no require() calls');
  assert.equal(source.includes('module.exports'), false,
    'the bootstrap still has no module references');
});

test('bootstrap manifest: the assembled script compiles', () => {
  // A syntax error would otherwise only show up when skyline.node is loaded
  // (napi_run_script); compiling does not run the script.
  assert.doesNotThrow(
    () => new vm.Script(loadBootstrapSource(), { filename: 'skyline-bootstrap.js' }),
    'native/src/bootstrap parts do not compile as one script');
});

test('bootstrap manifest: every part compiles on its own in strict mode', () => {
  for (const part of loadBootstrapParts()) {
    assert.doesNotThrow(
      () => new vm.Script(`'use strict';${part.text}`, { filename: part.name }),
      `${part.name} does not compile on its own`);
  }
});

test('bootstrap manifest: every part passes node --check', () => {
  for (const name of [entryName, ...bootstrapPartNames()]) {
    const result = childProcess.spawnSync(process.execPath,
      ['--check', path.join(partsDir, name)], { encoding: 'utf8' });
    assert.equal(result.status, 0, `${name}: ${result.stderr}`);
  }
});

test('bootstrap manifest: no part has an empty catch', (t) => {
  // Errors the bootstrap absorbs go through ctx.log.swallow(category, error).
  const emptyCatch = /catch\s*(\([^)]*\))?\s*\{\s*\}|\.catch\(\s*\(\s*\)\s*=>\s*\{\s*\}\s*\)/;
  for (const part of loadBootstrapParts()) {
    assert.doesNotMatch(part.text, emptyCatch, `${part.name} has an empty catch`);
  }
  // The AST check also finds catch blocks that only hold a comment.
  const report = analyzeBootstrap(t);
  if (!report) return;
  for (const part of report.parts) {
    assert.deepEqual(part.emptyCatches, [], `${part.name}: empty catch at these lines`);
  }
});

// Identifiers the parts may read from the global object.  Anything else must
// be declared by a part (installers and factories) or come through `ctx`.
const KNOWN_GLOBALS = new Set([
  'Array', 'ArrayBuffer', 'Boolean', 'Date', 'Error', 'Infinity', 'JSON',
  'Map', 'Math', 'NaN', 'Number', 'Object', 'Promise', 'Proxy', 'Set',
  'String', 'TextDecoder', 'Uint8Array', 'WeakMap', 'WeakSet', 'atob',
  'clearInterval', 'clearTimeout', 'setInterval', 'setTimeout', 'undefined',
  'global', 'globalThis', 'window', 'WeixinJSBridge', 'getCurrentPages',
]);

function analyzeBootstrap(t) {
  const result = childProcess.spawnSync(process.execPath,
    ['--expose-internals', path.join(__dirname, 'lib', 'bootstrap-analysis.js')],
    { encoding: 'utf8' });
  if (result.status !== 0 && /internal\/deps\/acorn/.test(result.stderr)) {
    t.skip('Node does not expose its bundled acorn');
    return null;
  }
  assert.equal(result.status, 0, result.stderr);
  return JSON.parse(result.stdout);
}

test('bootstrap manifest: parts only declare top-level functions', (t) => {
  const report = analyzeBootstrap(t);
  if (!report) return;
  const owner = new Map();
  for (const part of report.parts) {
    for (const statement of part.topLevel) {
      assert.equal(statement.type, 'FunctionDeclaration',
        `${part.name}: top-level ${statement.type} ${statement.name || ''}`);
      assert.equal(owner.has(statement.name), false,
        `${statement.name} is declared by ${owner.get(statement.name)} and ${part.name}`);
      owner.set(statement.name, part.name);
    }
  }
});

test('bootstrap manifest: ctx, state and api references resolve', (t) => {
  const report = analyzeBootstrap(t);
  if (!report) return;
  const stateKeys = new Set(report.stateKeys);
  const contextKeys = new Set(report.contextKeys);
  assert.ok(stateKeys.size > 0 && contextKeys.size > 0, 'state and ctx keys found');
  const provided = new Map();
  for (const part of report.parts) {
    for (const name of part.provided) {
      assert.equal(provided.has(name), false,
        `api.${name} is provided by ${provided.get(name)} and ${part.name}`);
      provided.set(name, part.name);
    }
  }
  const consumed = new Set();
  for (const part of report.parts) {
    for (const name of part.api) {
      consumed.add(name);
      assert.ok(provided.has(name), `${part.name}: api.${name} is never provided`);
    }
    for (const name of part.state) {
      assert.ok(stateKeys.has(name), `${part.name}: state.${name} is not declared`);
    }
    for (const { name, from } of part.destructured) {
      const keys = from === 'state' ? stateKeys : contextKeys;
      assert.ok(keys.has(name), `${part.name}: ${from} has no ${name}`);
    }
    assert.deepEqual(part.unusedDestructured, [],
      `${part.name}: destructured but unused`);
  }
  for (const [name, part] of provided) {
    assert.ok(consumed.has(name), `${part} provides api.${name} but nothing uses it`);
  }
});

test('bootstrap manifest: parts only read known globals', (t) => {
  const report = analyzeBootstrap(t);
  if (!report) return;
  const declared = new Set(report.parts.flatMap(
    (part) => part.topLevel.map((statement) => statement.name)));
  for (const part of report.parts) {
    const unknown = part.free.filter(
      (name) => !declared.has(name) && !KNOWN_GLOBALS.has(name));
    assert.deepEqual(unknown, [], `${part.name} reads undeclared identifiers`);
  }
});
