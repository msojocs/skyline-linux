'use strict';

// Virtual clock and timer queue for the bootstrap harness.  The bootstrap
// reads `Date.now()` for animation progress, frame-pump idling and poll
// deadlines, so `globals.Date` shares the clock with the timers.
//
//   auto    (default) a timer scheduled outside a running callback drains the
//           queue at once, advancing the clock to each due time; timers set
//           from a callback join the same drain instead of recursing.  The
//           tests stay synchronous, as with the old run-immediately stubs.
//   manual  nothing runs until `advance(ms)` or `runAll()`.
//
// `pending()` counts the live timeouts and intervals.

const START_TIME = Date.UTC(2026, 0, 1);

function createFakeTimers({ mode = 'auto', limit = 100000 } = {}) {
  if (mode !== 'auto' && mode !== 'manual') {
    throw new Error(`fake timers: unknown mode ${mode}`);
  }
  let now = START_TIME;
  let nextId = 1;
  let draining = false;
  const timers = new Map();

  function earliest(until) {
    let found = null;
    for (const timer of timers.values()) {
      if (timer.due <= until && (!found || timer.due < found.due)) found = timer;
    }
    return found;
  }

  function drain(until) {
    draining = true;
    let runs = 0;
    try {
      for (let timer = earliest(until); timer; timer = earliest(until)) {
        runs += 1;
        if (runs > limit) {
          throw new Error(`fake timers: more than ${limit} callbacks in one drain`);
        }
        now = Math.max(now, timer.due);
        if (timer.interval) {
          timer.due = now + timer.interval;
        } else {
          timers.delete(timer.id);
        }
        timer.callback(...timer.args);
      }
    } finally {
      draining = false;
    }
    if (until !== Infinity) now = Math.max(now, until);
  }

  function schedule(callback, delay, args, repeat) {
    const id = nextId;
    nextId += 1;
    const ms = Math.max(0, Number(delay) || 0);
    timers.set(id, {
      id, callback, args, due: now + ms, interval: repeat ? Math.max(1, ms) : 0,
    });
    if (mode === 'auto' && !draining) drain(Infinity);
    return id;
  }

  function clear(id) { timers.delete(id); }

  class FakeDate extends Date {
    constructor(...args) {
      if (args.length === 0) super(now); else super(...args);
    }

    static now() { return now; }
  }

  return {
    globals: {
      Date: FakeDate,
      setTimeout(callback, delay, ...args) { return schedule(callback, delay, args, false); },
      setInterval(callback, delay, ...args) { return schedule(callback, delay, args, true); },
      clearTimeout: clear,
      clearInterval: clear,
    },
    now() { return now; },
    pending() { return timers.size; },
    advance(ms) {
      if (draining) throw new Error('fake timers: advance() inside a timer callback');
      drain(now + ms);
    },
    runAll() {
      if (draining) throw new Error('fake timers: runAll() inside a timer callback');
      drain(Infinity);
    },
  };
}

module.exports = { createFakeTimers };
