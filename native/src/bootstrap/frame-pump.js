// On-demand scheduler for the bootstrap's recurring work (`ctx.scheduler`).
//
// Pageframe frame replay, live flush, worklet mappers, animation frames and
// the retry windows of the one-shot injections are tasks of one pump.  A task
// is woken when it has work, and its `run(now)` returns true while it needs
// another turn, so an idle page holds no timer at all.  One setTimeout fires
// at the earliest due task; tasks run in definition order and a throwing task
// is reported through `log.swallow('scheduler.<name>')`.
function createFramePump(log) {
  const FRAME_INTERVAL_MS = 16;
  // Marks the timer slot while setTimeout runs: the test harness may run the
  // callback synchronously, in which case `tick` has re-armed the pump itself.
  const ARMING = {};
  const tasks = new Map();
  const frameCallbacks = new Map();
  let nextFrameId = 0;
  let timer = null;
  let timerDue = Infinity;
  let running = false;

  function task(name) {
    const entry = tasks.get(name);
    if (!entry) throw new Error(`scheduler: unknown task ${name}`);
    return entry;
  }

  function cancelTimer() {
    if (timer !== null && timer !== ARMING) clearTimeout(timer);
    timer = null;
    timerDue = Infinity;
  }

  function arm() {
    if (running) return;
    let due = Infinity;
    for (const entry of tasks.values()) {
      if (entry.due < due) due = entry.due;
    }
    if (due === Infinity) {
      cancelTimer();
      return;
    }
    if (timer !== null && timerDue <= due) return;
    cancelTimer();
    timerDue = due;
    timer = ARMING;
    const handle = setTimeout(tick, Math.max(0, due - Date.now()));
    if (handle && typeof handle.unref === 'function') handle.unref();
    if (timer === ARMING) timer = handle;
  }

  function tick() {
    timer = null;
    timerDue = Infinity;
    running = true;
    const now = Date.now();
    try {
      for (const entry of tasks.values()) {
        if (entry.due > now) continue;
        entry.due = Infinity;
        let again = false;
        try {
          again = entry.run(now) === true;
        } catch (error) {
          log.swallow(`scheduler.${entry.name}`, error);
        }
        if (again && entry.due === Infinity) entry.due = now + entry.interval;
      }
    } finally {
      running = false;
    }
    arm();
  }

  // `run(now)` returns true to run again `intervalMs` later.
  function define(name, intervalMs, run) {
    if (tasks.has(name)) throw new Error(`scheduler: task ${name} is defined twice`);
    tasks.set(name, { name, interval: intervalMs, run, due: Infinity });
  }

  // Schedules the task one interval from now unless it is already scheduled.
  function wake(name) {
    const entry = task(name);
    if (entry.due !== Infinity) return;
    entry.due = Date.now() + entry.interval;
    arm();
  }

  function sleep(name) {
    task(name).due = Infinity;
    arm();
  }

  // Runs `fn` now and then every `intervalMs` until `durationMs` after the
  // latest restart.  Returns the restart function.
  function repeatFor(name, intervalMs, durationMs, fn) {
    let until = 0;
    define(name, intervalMs, (now) => {
      fn();
      return now < until;
    });
    return function restart() {
      until = Date.now() + durationMs;
      try {
        fn();
      } catch (error) {
        log.swallow(`scheduler.${name}`, error);
      }
      wake(name);
    };
  }

  // requestAnimationFrame stand-in: callbacks requested during a frame run on
  // the next one.
  define('frame', FRAME_INTERVAL_MS, (now) => {
    const callbacks = Array.from(frameCallbacks.values());
    frameCallbacks.clear();
    for (const callback of callbacks) {
      try {
        callback(now);
      } catch (error) {
        log.swallow('scheduler.frame', error);
      }
    }
    return false;
  });

  function requestFrame(callback) {
    const id = ++nextFrameId;
    frameCallbacks.set(id, callback);
    wake('frame');
    return id;
  }

  function cancelFrame(id) {
    frameCallbacks.delete(id);
    if (frameCallbacks.size === 0) sleep('frame');
  }

  // Debug view: the scheduled tasks and whether a timer is armed.
  function snapshot() {
    const active = [];
    for (const entry of tasks.values()) {
      if (entry.due !== Infinity) active.push(entry.name);
    }
    return { active, frameCallbacks: frameCallbacks.size, armed: timer !== null };
  }

  return { define, wake, sleep, repeatFor, requestFrame, cancelFrame, snapshot };
}
