'use strict';

// The embedded runtime is split into `appservice_*` translation units and the
// engine-independent `core/` library, all listed in `native/runtime/sources.txt`.
// CMake, the engine patch script and the conformance scanner all consume that
// manifest, so keep it exhaustive.

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { entryFile, nativeDir, readManifest, runtimeDir } = require('../tools/lib/runtime-manifest');

function manifest() {
  const sections = new Map();
  for (const entry of readManifest()) {
    if (!sections.has(entry.section)) sections.set(entry.section, []);
    sections.get(entry.section).push(entry.path);
  }
  return sections;
}

// Every .cc/.hh under native/runtime, as manifest paths.
function runtimeFiles(dir = runtimeDir, prefix = '') {
  const files = [];
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const relative = prefix ? path.posix.join(prefix, entry.name) : entry.name;
    if (entry.isDirectory()) {
      files.push(...runtimeFiles(path.join(dir, entry.name), relative));
    } else if (entry.isFile() && /\.(cc|hh)$/.test(entry.name)) {
      files.push(relative);
    }
  }
  return files.sort();
}

test('runtime manifest: every listed file exists and is listed once', () => {
  const entries = readManifest();
  const all = entries.map(entry => entry.path);
  assert.deepEqual([...new Set(all)].sort(), all.slice().sort(),
    'sources.txt lists a file more than once');
  for (const entry of entries) {
    assert.ok(fs.existsSync(entryFile(entry)), `missing runtime file: [${entry.section}] ${entry.path}`);
  }
});

test('runtime manifest: every runtime source is listed', () => {
  const sections = manifest();
  const listed = new Set(['common', 'core', 'embedded', 'demo'].flatMap(name => sections.get(name) ?? []));
  for (const file of runtimeFiles()) {
    assert.ok(listed.has(file), `${file} is not listed in sources.txt`);
  }
});

test('runtime manifest: common holds only the ABI entry TU', () => {
  const common = manifest().get('common') ?? [];
  assert.deepEqual(common.filter((file) => file.endsWith('.cc')), ['skyline_runtime_stub.cc']);
  const embedded = manifest().get('embedded') ?? [];
  assert.ok(embedded.filter((file) => file.endsWith('.cc')).length >= 10,
    'the embedded replay should be split into multiple modules');
});

test('runtime manifest: shared files live under native/include or native/common', () => {
  for (const file of manifest().get('shared') ?? []) {
    assert.match(file, /^(include\/skyline|common)\//, `unexpected shared path: ${file}`);
  }
});

// The engine compiles copies of the listed files only, so every shared header
// a runtime file includes must be listed too.
test('runtime manifest: shared headers included by the runtime are listed', () => {
  const entries = readManifest();
  const shared = new Set(entries.filter(entry => entry.section === 'shared').map(entry => entry.path));
  for (const entry of entries) {
    const text = fs.readFileSync(entryFile(entry), 'utf8');
    for (const match of text.matchAll(/^#include "(skyline\/[^"]+)"/gm)) {
      const included = path.posix.join('include', match[1]);
      assert.ok(fs.existsSync(path.join(nativeDir, included)), `${entry.path}: missing ${included}`);
      assert.ok(shared.has(included), `${entry.path} includes ${included}, which is not in [shared]`);
    }
  }
});

test('runtime manifest: every embedded module uses the shared declaration header', () => {
  for (const file of [...(manifest().get('embedded') ?? []), ...(manifest().get('demo') ?? [])]) {
    if (!file.endsWith('.cc')) continue;
    const source = fs.readFileSync(path.join(runtimeDir, file), 'utf8');
    assert.ok(source.includes('#include "internal/skyline_runtime_module.hh"'),
      `${file} does not include internal/skyline_runtime_module.hh`);
  }
});

// runtime/core also builds without the engine (skyline_core), so it may include
// only itself, the [shared] skyline/ headers, rapidjson and the standard
// library: not the embedded runtime (internal/, ffi/, session/), Dart or
// Flutter.
test('runtime manifest: core depends on neither the embedded runtime nor the engine', () => {
  const core = manifest().get('core') ?? [];
  assert.ok(core.length > 0, 'sources.txt has no [core] files');
  for (const file of core) {
    assert.match(file, /^core\//, `[core] file outside core/: ${file}`);
    const source = fs.readFileSync(path.join(runtimeDir, file), 'utf8');
    for (const match of source.matchAll(/^\s*#\s*include\s*([<"])([^>"]+)[>"]/gm)) {
      const [, delimiter, included] = match;
      if (delimiter === '"') {
        assert.match(included, /^(core|skyline|rapidjson)\//, `${file} includes "${included}"`);
      } else {
        assert.doesNotMatch(included, /[/.]/, `${file} includes <${included}>`);
      }
    }
  }
});

// Refactoring plan P4.8: split a hand-written runtime file before it grows past
// 1000 lines.  Generated files (ffi/) are exempt.
test('runtime manifest: hand-written runtime files stay under 1000 lines', () => {
  for (const file of runtimeFiles()) {
    const source = fs.readFileSync(path.join(runtimeDir, file), 'utf8');
    if (/^\/\/ Generated by /m.test(source.split('\n', 4).join('\n'))) continue;
    const lines = source.split('\n').length - (source.endsWith('\n') ? 1 : 0);
    assert.ok(lines <= 1000, `${file} has ${lines} lines`);
  }
});
