#pragma once
// Page-op replay: recorded fixtures and the live DevTools bridge feed their
// batches through one implementation.
#include "internal/skyline_runtime_appservice.hh"

namespace appservice {

// Where a batch of page ops came from.  A recorded fixture is its first batch
// followed by the `updates` batches, the same sequence of flushes the live
// bridge delivers; the origins only differ where the replay relies on it (see
// BatchPolicy in ops_session.cc).
enum class BatchOrigin {
  kRecorded,        // the `ops` of a recorded fixture (SKYLINE_APP_SERVICE_OPS)
  kRecordedUpdate,  // one of its `updates` batches
  kLive,            // one SkylineApplyLiveOps flush
};

// What a batch changed (diagnostics).
struct BatchResult {
  bool structural = false;
  bool needs_flush = false;
  bool created_route = false;
};

class OpsSession {
 public:
  explicit OpsSession(RuntimeHolder* holder) : holder_(holder) {}

  // Starts the page owned by `holder_`.  Runs once per process (the startup
  // replay or the first live batch), so `g_page` lives as long as the runtime.
  void ResetPage();

  // Applies `ops` (a JSON array) to the page, then brings the Flutter tree up
  // to date: `attach`/`attachAppBar` materialize once the whole batch is
  // applied (the SDK emits `attachCustomRoute` after `attach`), and the
  // remaining changes go through a targeted update or a page rebuild.
  BatchResult ApplyBatch(const rapidjson::Value& ops, BatchOrigin origin);

 private:
  RuntimeHolder* holder_;
};

// Replays a recorded fixture: the first batch now, the `updates` batches at
// their `afterMs` delays.
void ApplyOpsPage(RuntimeHolder* holder, const char* descriptor);
// Applies one live bridge flush to the persistent page.
void ApplyLiveOpsBatch(RuntimeHolder* holder, const char* descriptor);
// The page a host asked for at startup (SKYLINE_APP_SERVICE_OPS or, on debug
// engines, SKYLINE_STUB_PAGE).
void CreateStartupPage(RuntimeHolder* holder);
// `descriptor` is JSON text or `@<path>`.
bool ReadDescriptor(const char* descriptor, std::string* out);

}  // namespace appservice
