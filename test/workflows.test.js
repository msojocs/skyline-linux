'use strict';

// CI workflow hygiene: third-party actions run with the repository token, so
// every `uses:` is pinned to a full commit, with the release tag as a comment
// for readers and update tools.

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const workflowsDir = path.resolve(__dirname, '..', '.github', 'workflows');

test('workflows: every action is pinned to a commit', () => {
  const unpinned = [];
  for (const name of fs.readdirSync(workflowsDir).filter(file => /\.ya?ml$/.test(file))) {
    const lines = fs.readFileSync(path.join(workflowsDir, name), 'utf8').split('\n');
    lines.forEach((line, index) => {
      const match = line.match(/^\s*(?:-\s*)?uses:\s*(\S+)(.*)$/);
      if (!match || match[1].startsWith('./')) return;
      if (!/@[0-9a-f]{40}$/.test(match[1]) || !/^\s*#\s*v\d+\.\d+\.\d+\s*$/.test(match[2])) {
        unpinned.push(`${name}:${index + 1}: ${line.trim()}`);
      }
    });
  }
  assert.deepEqual(unpinned, []);
});
