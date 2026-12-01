'use strict';

// skyline_layout_cli against the layout goldens: the CLI replays every fixture
// through runtime/core alone (no engine, no widgets), and each layout state it
// prints must appear, in order and with `widgets` removed, in the fixture's
// golden (test/golden/layout).  This checks the materialization-independent
// part of the goldens wherever native/build exists, CI included.
//
// The engine also records states the CLI cannot produce (builder sync,
// PublishNodeRects after BuildWidget), so the CLI states are a subsequence of
// the golden, not equal to it.  The fixtures below depend on materialization
// for at least one of their states.

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const { execFileSync } = require('node:child_process');
const { paths, prerequisiteSkip } = require('../../test/lib/host');
const golden = require('../../tools/layout-golden');

const MATERIALIZED = new Map([
  ['appservice-builder-update',
    'the list builder\'s extent follows the items the engine materialized and synced'],
  ['appservice-picker-view',
    'building the picker column re-lays its rows out at the indicator height'],
  ['appservice-swiper',
    'the swiper widget applies the `current` change itself; the page is not laid out again'],
  ['appservice-transition',
    'transitions animate from the previous style (animation overrides), so the target style is never snapshotted'],
]);

const skip = prerequisiteSkip(['layout-cli']);

function withoutWidgets(nodes) {
  return JSON.stringify(nodes.map(({ widgets, ...node }) => node));
}

// The CLI states of `name` that do not appear in order in its golden.
function unmatchedStates(name) {
  const output = execFileSync(paths.layoutCli, [paths.fixture(name)], { encoding: 'utf8' });
  const states = output.split('\n').filter(Boolean).map(line => withoutWidgets(JSON.parse(line).nodes));
  const text = golden.readGolden(name);
  assert.ok(text !== null, `${name}: no golden`);
  const recorded = JSON.parse(text).snapshots.map(withoutWidgets);
  const unmatched = [];
  let next = 0;
  states.forEach((state, index) => {
    const found = recorded.indexOf(state, next);
    if (found < 0) {
      unmatched.push(index);
    } else {
      next = found + 1;
    }
  });
  return { states: states.length, unmatched };
}

test('layout cli: excluded fixtures exist', () => {
  const fixtures = golden.fixtureNames();
  for (const name of MATERIALIZED.keys()) assert.ok(fixtures.includes(name), `${name}: no such fixture`);
});

test('layout cli: core layout states appear in the goldens', { skip }, async t => {
  for (const name of golden.fixtureNames()) {
    await t.test(name, () => {
      const { states, unmatched } = unmatchedStates(name);
      assert.ok(states > 0, `${name}: the CLI printed no layout state`);
      if (MATERIALIZED.has(name)) {
        // Fails once the CLI agrees, so the exclusion is dropped with it.
        assert.ok(unmatched.length > 0,
          `${name} now matches its golden; remove it from MATERIALIZED`);
        return;
      }
      assert.deepEqual(unmatched, [],
        `${name}: CLI states ${unmatched.join(', ')} are not in test/golden/layout/${name}.json ` +
        `(compare with ${paths.layoutCli} ${paths.fixture(name)})`);
    });
  }
});
