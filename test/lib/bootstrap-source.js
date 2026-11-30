'use strict';

// The embedded bootstrap is split into files under `native/src/bootstrap/`.
// Each file listed in `parts.txt` declares top-level functions only (the
// installers and their factories); `entry.js` is the template that wraps them
// in one IIFE and starts the bootstrap.  CMake and the bootstrap tests both
// substitute the template marker with the parts in manifest order.

const fs = require('node:fs');
const path = require('node:path');

const repoRoot = path.resolve(__dirname, '..', '..');
const partsDir = path.join(repoRoot, 'native', 'src', 'bootstrap');
const entryName = 'entry.js';
const partsMarker = '/* @@BOOTSTRAP_PARTS@@ */';

function bootstrapPartNames() {
  return fs.readFileSync(path.join(partsDir, 'parts.txt'), 'utf8')
    .split(/\r?\n/)
    .map((line) => line.trim())
    .filter(Boolean);
}

function loadBootstrapParts() {
  return bootstrapPartNames().map((name) => ({
    name,
    text: fs.readFileSync(path.join(partsDir, name), 'utf8'),
  }));
}

function loadBootstrapSource() {
  const template = fs.readFileSync(path.join(partsDir, entryName), 'utf8');
  const parts = loadBootstrapParts().map((part) => part.text).join('');
  // A replacer function keeps `$&`-style patterns in the parts literal.
  return template.replace(partsMarker, () => parts);
}

module.exports = {
  bootstrapPartNames,
  entryName,
  loadBootstrapParts,
  loadBootstrapSource,
  partsDir,
  partsMarker,
};
