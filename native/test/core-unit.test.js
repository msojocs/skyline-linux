'use strict';

// The runtime/core C++ unit tests (native/test/core, doctest).  They need only
// the standalone CMake build, not the engine, so they run in CI.  Cases in
// known_divergences_test.cc document CSS differences and are expected to fail;
// doctest counts them as passed.

const test = require('node:test');
const assert = require('node:assert/strict');
const { spawnSync } = require('node:child_process');
const { paths, prerequisiteSkip } = require('../../test/lib/host');

test('core unit tests', { skip: prerequisiteSkip(['core-tests']) }, () => {
  const result = spawnSync(paths.coreTests, ['--minimal'], { encoding: 'utf8' });
  assert.equal(result.error, undefined);
  assert.equal(result.status, 0, `${paths.coreTests} failed:\n${result.stdout}${result.stderr}`);
});
