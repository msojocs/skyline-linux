// Bootstrap lifecycle events (`ctx.events`).  Parts announce moments such as
// 'window-created' or 'page-context-created' without knowing who reacts; a
// throwing listener is reported through `log.swallow('event.<name>')`.
function createEventBus(log) {
  const listeners = new Map();
  return {
    on(name, listener) {
      let list = listeners.get(name);
      if (!list) {
        list = [];
        listeners.set(name, list);
      }
      list.push(listener);
    },
    emit(name, detail) {
      for (const listener of listeners.get(name) || []) {
        try {
          listener(detail);
        } catch (error) {
          log.swallow(`event.${name}`, error);
        }
      }
    },
  };
}
