'use strict';

// docs/conformance-gaps.md is the committed conformance-gap baseline
// (tools/conformance-gaps.js).  The sections built from committed inputs
// (Windows oracle, symbol inventory, runtime wiring) must match it; L5 pixels
// and the real-example scan need the debug engine and ../awesome-skyline and
// are left to `npm run gaps:check`.

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

const {
  SECTION,
  compareSections,
  mergeSections,
  splitSections,
} = require('../tools/conformance-gaps');

const repoRoot = path.resolve(__dirname, '..');
const tool = path.join(repoRoot, 'tools', 'conformance-gaps.js');

const escape = (text) => text.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');

const sample = [
  '# Report',
  '',
  'intro',
  '',
  `## ${SECTION.oracle}`,
  '',
  'oracle 1',
  '',
  `## ${SECTION.l5}`,
  '',
  'l5 old',
  '',
].join('\n');

test('conformance gaps: committed sections match docs/conformance-gaps.md', () => {
  const missing = path.join(os.tmpdir(), 'skyline-no-examples');
  const result = spawnSync(process.execPath,
    [tool, '--check', '--no-l5', '--examples', missing], { encoding: 'utf8' });
  assert.equal(result.status, 0,
    `docs/conformance-gaps.md is stale; run npm run gaps:update\n${result.stdout}${result.stderr}`);
  for (const title of [SECTION.oracle, SECTION.wiring, SECTION.next]) {
    assert.match(result.stdout, new RegExp(`^ok ${escape(title)}$`, 'm'));
  }
  for (const title of [SECTION.l5, SECTION.examples]) {
    assert.match(result.stdout, new RegExp(`^skip ${escape(title)}: `, 'm'));
  }
});

test('conformance gaps: sections split at level-2 headings only', () => {
  const sections = splitSections(sample + '### sub\n');
  assert.deepEqual(sections.map((section) => section.title), ['', SECTION.oracle, SECTION.l5]);
  assert.equal(sections[0].text, '# Report\n\nintro\n\n');
  assert.match(sections[2].text, /### sub\n$/);
});

test('conformance gaps: check reports changed, skipped and added sections', () => {
  const changed = sample.replace('oracle 1', 'oracle 2') + `## ${SECTION.wiring}\n\nnew\n`;
  const incomplete = new Map([[SECTION.l5, 'disabled with --no-l5']]);
  const results = compareSections(sample, changed.replace('l5 old', 'l5 new'), incomplete);
  const byTitle = Object.fromEntries(results.map((result) => [result.title, result]));
  assert.equal(byTitle[''].status, 'ok');
  assert.equal(byTitle[SECTION.oracle].status, 'changed');
  assert.deepEqual(byTitle[SECTION.oracle].diff, ['- oracle 1', '+ oracle 2']);
  assert.equal(byTitle[SECTION.l5].status, 'skipped');
  assert.equal(byTitle[SECTION.wiring].status, 'added');
});

test('conformance gaps: write keeps sections it cannot compute', () => {
  const incomplete = new Map([[SECTION.l5, 'disabled with --no-l5']]);
  const merged = mergeSections(sample, sample.replace('oracle 1', 'oracle 2').replace('l5 old', 'l5 new'), incomplete);
  assert.match(merged, /oracle 2/);
  assert.match(merged, /l5 old/);
  assert.doesNotMatch(merged, /l5 new/);
  assert.throws(() => mergeSections(null, sample, incomplete), /baseline has no copy/);
});

test('conformance gaps: the report has no run-dependent text', () => {
  const text = fs.readFileSync(path.join(repoRoot, 'docs', 'conformance-gaps.md'), 'utf8');
  assert.doesNotMatch(text, /\d{4}-\d{2}-\d{2}T\d{2}:/, 'no timestamps');
  assert.doesNotMatch(text, new RegExp(escape(repoRoot)), 'no absolute paths');
});
