'use strict';

// Engine-free checks of the runtime's FFI surface against the official kernel
// (spec/kernel-symbols.json).
//
// tools/gen-ffi.js generates the registered callbacks (signatures, hashes,
// RuntimeCallbacks) and the lookupFunction signatures the exports are checked
// against.  A stale header, an export without SKYLINE_FFI_CHECK or a wrong
// hand-written hash only shows up at run time as a missing callback or a
// corrupted argument, so catch them here.

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { generate } = require('../tools/gen-ffi');
const { entryFile, readManifest } = require('../tools/lib/runtime-manifest');

const repoRoot = path.resolve(__dirname, '..');
const spec = JSON.parse(fs.readFileSync(path.join(repoRoot, 'spec', 'kernel-symbols.json'), 'utf8'));

// Hand-written runtime sources (the generated ffi/ headers excluded).
function handWrittenSources() {
  return readManifest()
    .filter(entry => entry.section !== 'shared' && !entry.path.startsWith('ffi/'))
    .map(entry => ({ path: entry.path, text: fs.readFileSync(entryFile(entry), 'utf8') }));
}

test('ffi: generated headers match spec/kernel-symbols.json', () => {
  for (const [file, text] of generate()) {
    const relative = path.relative(repoRoot, file);
    assert.ok(fs.existsSync(file), `${relative} is missing; run npm run ffi:gen`);
    assert.equal(fs.readFileSync(file, 'utf8'), text, `${relative} is stale; run npm run ffi:gen`);
  }
});

test('ffi: generated headers are listed in the runtime manifest', () => {
  const listed = new Set(readManifest().map(entry => entry.path));
  for (const file of generate().keys()) {
    const relative = path.relative(path.join(repoRoot, 'native', 'runtime'), file);
    assert.ok(listed.has(relative), `${relative} is not in native/runtime/sources.txt`);
  }
});

test('ffi: every lookupFunction symbol is checked against its Dart signature', () => {
  const checked = new Set();
  for (const { text } of handWrittenSources()) {
    for (const match of text.matchAll(/\bSKYLINE_FFI_CHECK\((\w+)\)/g)) checked.add(match[1]);
    // The stub macros check the symbol themselves.
    for (const match of text.matchAll(/^SKYLINE_(?:VOID|PTR)_STUB\((\w+)\)/gm)) checked.add(match[1]);
  }
  const missing = spec.ffi.lookupSymbols.map(entry => entry.name).filter(name => !checked.has(name));
  assert.deepEqual(missing, [], 'exports without SKYLINE_FFI_CHECK');
});

test('ffi: hand-written callback hashes match the official kernel', () => {
  const registered = new Map(spec.ffi.registeredCallbacks.map(entry => [entry.name, entry.hash]));
  const problems = [];
  for (const { path: file, text } of handWrittenSources()) {
    for (const match of text.matchAll(/constexpr\s+uint32_t\s+k(\w+)Hash\s*=\s*(\d+)u?\s*;/g)) {
      const [, name, value] = match;
      if (!registered.has(name)) {
        problems.push(`${file}: k${name}Hash has no registered callback "${name}"`);
      } else if (registered.get(name) !== Number(value)) {
        problems.push(`${file}: k${name}Hash = ${value}, kernel registers ${registered.get(name)}`);
      }
    }
  }
  assert.deepEqual(problems, []);
});

test('ffi: callbacks are called through RuntimeCallbacks, not looked up by hash', () => {
  const calls = [];
  for (const { path: file, text } of handWrittenSources()) {
    const lines = text.split('\n');
    lines.forEach((line, index) => {
      if (/\bFindCallback\(/.test(line) && !/^\s*(\/\/|void\* FindCallback)/.test(line)) {
        calls.push(`${file}:${index + 1}`);
      }
    });
  }
  // The DL-only build has no RuntimeCallbacks: NotifyFlutterReady keeps the
  // lookup for RunApplication.
  assert.ok(calls.length <= 5, `FindCallback is called in ${calls.length} places:\n${calls.join('\n')}`);
});

test('ffi: overrides.json only names registered callbacks and gives reasons', () => {
  const overrides = JSON.parse(fs.readFileSync(
    path.join(repoRoot, 'native', 'runtime', 'ffi', 'overrides.json'), 'utf8'));
  const registered = new Set(spec.ffi.registeredCallbacks.map(entry => entry.name));
  for (const [name, entry] of Object.entries(overrides)) {
    if (name === '$comment') continue;
    assert.ok(registered.has(name), `overrides.json: ${name} is not a registered callback`);
    assert.ok(entry.reason, `overrides.json: ${name} needs a reason`);
  }
});
