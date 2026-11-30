// Bootstrap logging (`ctx.log`).  Lines go to the addon log through
// `native.log(message, level)`: info and above reach the addon log file,
// warnings also reach stderr (see SKYLINE_LOG_LEVEL / SKYLINE_ADDON_LOG).
//
// The bootstrap never throws into the SDK, so many calls guard SDK or DOM
// access with try/catch.  Instead of an empty catch they report the error to
// `swallow(category, error)`, which keeps a count per category and logs the
// first few occurrences and then every hundredth.
function createBootstrapLog(native) {
  const SWALLOW_LOG_FIRST = 3;
  const SWALLOW_LOG_EVERY = 100;
  const swallowedCounts = Object.create(null);

  function write(level, message) {
    if (typeof native.log === 'function') native.log(String(message), level);
  }

  function describe(error) {
    try {
      if (error && typeof error.message === 'string') return error.message;
      return String(error);
    } catch (_describeError) {
      return 'unprintable error';
    }
  }

  return {
    swallowedCounts,
    debug(message) { write('debug', message); },
    info(message) { write('info', message); },
    warn(message) { write('warning', message); },
    swallow(category, error) {
      const count = (swallowedCounts[category] || 0) + 1;
      swallowedCounts[category] = count;
      if (count <= SWALLOW_LOG_FIRST || count % SWALLOW_LOG_EVERY === 0) {
        write('info', `swallowed ${category} #${count}: ${describe(error)}`);
      }
    },
  };
}
