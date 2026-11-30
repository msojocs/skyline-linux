'use strict';

// Documentation consistency: relative Markdown links resolve and every
// `npm run <script>` the docs mention exists in package.json.

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { execFileSync } = require('node:child_process');

const repoRoot = path.resolve(__dirname, '..');
const scripts = require('../package.json').scripts;

// The refactoring plan quotes commands it proposed; its status notes record
// which ones were built under another name or dropped.
const PROPOSALS = new Set(['docs/refactoring-plan.md']);

function markdownFiles() {
  return execFileSync('git', ['ls-files', '--cached', '--others', '--exclude-standard', '*.md', '*.MD'], {
    cwd: repoRoot,
    encoding: 'utf8',
  }).split('\n').filter(Boolean).filter(file => fs.existsSync(path.join(repoRoot, file)));
}

// Fenced code blocks may contain link-like text that is not a link.
function withoutFences(text) {
  return text.replace(/^```[\s\S]*?^```/gm, '');
}

test('docs: relative Markdown links resolve', () => {
  const broken = [];
  for (const file of markdownFiles()) {
    const text = withoutFences(fs.readFileSync(path.join(repoRoot, file), 'utf8'));
    for (const [, target] of text.matchAll(/\]\(([^)\s]+)\)/g)) {
      if (/^[a-z][a-z0-9+.-]*:/i.test(target) || target.startsWith('#')) continue;
      const rel = decodeURIComponent(target.replace(/#.*$/, ''));
      if (!fs.existsSync(path.resolve(repoRoot, path.dirname(file), rel))) broken.push(`${file}: ${target}`);
    }
  }
  assert.deepEqual(broken, []);
});

test('docs: every `npm run` script exists in package.json', () => {
  const missing = [];
  for (const file of markdownFiles().filter(file => !PROPOSALS.has(file))) {
    const text = fs.readFileSync(path.join(repoRoot, file), 'utf8');
    for (const [, name] of text.matchAll(/npm run ([a-z0-9][a-z0-9:_-]*[a-z0-9])/gi)) {
      if (!Object.hasOwn(scripts, name)) missing.push(`${file}: npm run ${name}`);
    }
  }
  assert.deepEqual(missing, []);
});
