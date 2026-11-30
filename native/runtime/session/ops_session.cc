// Page-op replay shared by recorded fixtures and the live DevTools bridge.

#include "session/ops_session.hh"

#include "internal/skyline_runtime_module.hh"
#ifdef SKYLINE_RUNTIME_DEMO
#include "demo/demo_pages.hh"
#endif

namespace appservice {

namespace {

// The places where the batch origins still behave differently.
struct BatchPolicy {
  // Recorded `updates` batches sync list/grid builders in place
  // (SyncAppServiceBuilders) and skip the page update for changes the sync
  // already applied; the live bridge updates the page instead.
  bool sync_builders = false;
  // A live flush also updates the page after it materialized a route.  A
  // recorded batch that created a route built its final tree already.
  bool update_after_route = false;
  // The first batch of a recorded fixture renders its root even when the
  // attach failed.
  bool retry_attach = false;
};

BatchPolicy PolicyFor(BatchOrigin origin) {
  BatchPolicy policy;
  switch (origin) {
    case BatchOrigin::kRecorded:
      policy.retry_attach = true;
      break;
    case BatchOrigin::kRecordedUpdate:
      policy.sync_builders = true;
      break;
    case BatchOrigin::kLive:
      policy.update_after_route = true;
      break;
  }
  return policy;
}

// Hoists detached root-portal content under the tree at `root_id` and
// flattens fragments that were spliced before their children arrived.  True
// when the tree changed.
bool PrepareTree(uint32_t root_id) {
  AppNode* root = FindNode(root_id);
  if (root == nullptr) return false;
  const bool portal_changed = AttachDetachedPortalContent(root);
  return FlattenFragments(root) || portal_changed;
}

// The renderer's route requests: drive the Dart page stack once a page
// exists.  A pending open type belongs to the next `attach` only.
void NotifyNavigateBack(const RuntimeCallbacks& cb) {
  if (g_page->page_count > 0 && cb.navigate_back != nullptr) {
    cb.navigate_back(g_page->pending_back_delta,
                     g_page->pending_back_animated ? 1 : 0, 0);
    SKY_LOG(kInfo, kLogRuntime, "NavigateBack: delta=%d animated=%d",
            g_page->pending_back_delta, g_page->pending_back_animated ? 1 : 0);
  }
  g_page->pending_open_type.reset();
}

void NotifySwitchTab(const RuntimeCallbacks& cb) {
  if (g_page->page_count > 0 && cb.switch_tab != nullptr) {
    cb.switch_tab(g_page->pending_page_id, 0);
    SKY_LOG(kInfo, kLogRuntime, "SwitchTab: page=%d", g_page->pending_page_id);
  }
  g_page->pending_open_type.reset();
}

// Ops that neither change the page nor need a flush.
bool IsPassiveOpKind(const char* kind) {
  return kind[0] == '\0' || std::strcmp(kind, "startRender") == 0 ||
         std::strcmp(kind, "dispatchTouch") == 0 || IsAutomationOpKind(kind);
}

// True when the op targets a node inside a list/grid builder.
bool TargetsBuilderSubtree(const rapidjson::Value& op) {
  const AppNode* target = FindNode(MemberUint(op, "id", 0));
  return target != nullptr && IsBuilderSubtree(target);
}

bool g_startup_page_created = false;

}  // namespace

void OpsSession::ResetPage() {
  g_page = new OpPage();
  ClearTransitions();
  g_page->holder = holder_;
  RememberUiRunner();
  g_next_rule_order = 0;
  g_next_address = kNodeAddressBase;
  g_builders_by_address.clear();
  g_image_nodes.clear();
  g_scroll_view_ids.clear();
  g_swiper_ids.clear();
  g_picker_column_ids.clear();
  g_selection_ids.clear();
  g_node_address_ids.clear();
  g_intersection_unique_nodes.clear();
  g_intersection_node_observers.clear();
}

BatchResult OpsSession::ApplyBatch(const rapidjson::Value& ops,
                                   BatchOrigin origin) {
  SKY_DCHECK_UI_THREAD();
  const BatchPolicy policy = PolicyFor(origin);
  const RuntimeCallbacks& cb = CallbacksOf(holder_);
  BatchResult result;
  bool general_dirty = false;
  // With `sync_builders`: every structural op stayed inside a builder.
  bool builder_structural_only = true;
  bool attach_pending = false;
  bool app_bar_pending = false;
  for (const rapidjson::Value& op : ops.GetArray()) {
    ApplyOperation(op);
    const char* kind = MemberText(op, "op");
    if (std::strcmp(kind, "attach") == 0) {
      attach_pending = true;
    } else if (std::strcmp(kind, "attachAppBar") == 0) {
      // App-bar contexts are window overlays, not routes.
      app_bar_pending = true;
    } else if (std::strcmp(kind, "notifyNavigateBack") == 0) {
      NotifyNavigateBack(cb);
    } else if (std::strcmp(kind, "notifySwitchTab") == 0) {
      NotifySwitchTab(cb);
    } else if (!IsPassiveOpKind(kind)) {
      result.needs_flush = true;
      if (IsStructuralOpKind(kind)) {
        result.structural = true;
        if (policy.sync_builders && std::strcmp(kind, "createElement") != 0 &&
            !TargetsBuilderSubtree(op)) {
          builder_structural_only = false;
        }
      } else if (!policy.sync_builders || !TargetsBuilderSubtree(op)) {
        // Builder sync applies builder-subtree changes by itself.
        general_dirty = true;
      }
    }
  }

  if (attach_pending) {
    // The whole batch is applied now, including a trailing
    // `attachCustomRoute`, so a custom route sees its config and host.
    PrepareTree(g_page->root_id);
    const RouteOpenType open_type = g_page->pending_open_type.value_or(
        g_page->page_count == 0 ? RouteOpenType::kAppLaunch
                                : RouteOpenType::kNavigateTo);
    const int32_t page_id = g_page->pending_page_id != 0
                                ? g_page->pending_page_id
                                : (g_page->page_count == 0 ? 0 : 1);
    if (MaterializeAttachedPage(holder_, cb, g_page->root_id, open_type,
                                page_id, g_page->pending_callback_id)) {
      result.created_route = true;
    }
    g_page->pending_open_type.reset();
    g_page->pending_page_id = 0;
    g_page->pending_callback_id = 0;
  }
  if (policy.retry_attach && g_page->page_count == 0 && g_page->root_id != 0) {
    PrepareTree(g_page->root_id);
    if (MaterializeAttachedPage(holder_, cb, g_page->root_id,
                                RouteOpenType::kAppLaunch, 0, 0)) {
      result.created_route = true;
    }
  }
  if (app_bar_pending) {
    PrepareTree(g_page->appbar_root_id);
    MaterializeAppBar(holder_, cb);
  }

  const bool synced = policy.sync_builders && SyncAppServiceBuilders(holder_);
  if (g_page->force_rebuild) {
    result.structural = true;
    g_page->force_rebuild = false;
  }
  if (result.structural && builder_structural_only && synced) {
    result.structural = false;
  }
  // Fragments spliced before their children were appended become real
  // children only now; flattening changes the tree, so rebuild structurally.
  if (g_page->root_id != 0 && PrepareTree(g_page->root_id)) {
    result.needs_flush = true;
    result.structural = true;
  }

  const bool app_bar_batch =
      g_page->appbar_context_id != 0 &&
      g_page->active_context_id == g_page->appbar_context_id;
  const bool update_page =
      result.needs_flush && g_page->page_count > 0 &&
      (policy.update_after_route || !result.created_route) &&
      (result.structural || general_dirty || !synced);
  if (app_bar_batch) {
    // setData/animated-style updates from the app-bar context rebuild the
    // overlay; the page route is untouched.
    if (result.needs_flush && !app_bar_pending) MaterializeAppBar(holder_, cb);
  } else if (update_page) {
    if (result.structural) {
      ClearTransitions();
    } else {
      StartTransitions(g_page->root_id);
    }
    SchedulePendingAnimatedStyles(holder_);
    FlushAppServicePage(holder_, result.structural);
  }
  DumpLayoutSnapshot();
  return result;
}

namespace {

bool HasPageCallbacks(const RuntimeCallbacks& cb) {
  return cb.new_yg_node != nullptr && cb.new_yg_connector != nullptr &&
         cb.create_page_route != nullptr && cb.new_text != nullptr &&
         cb.new_text_span != nullptr && cb.new_decorated_box != nullptr &&
         cb.new_opacity != nullptr;
}

// Parses `descriptor` into g_ops_document and returns its `ops` array, or
// null after logging why (`what` prefixes the messages).  `dump` writes the
// raw batch to SKYLINE_DUMP_OPS first.
const rapidjson::Value* ParseOpsDocument(const char* descriptor,
                                         const char* what, bool dump) {
  std::string json;
  if (!ReadDescriptor(descriptor, &json)) {
    SKY_LOG(kWarning, kLogRuntime, "%s: cannot read %s", what, descriptor);
    return nullptr;
  }
  // Diagnostic: dump every live batch so a live page can be replayed as a
  // host fixture (`SKYLINE_DUMP_OPS=<dir>` in the DevTools environment).
  const std::string& dump_dir = config::String(config::kDumpOps);
  if (dump && !dump_dir.empty()) {
    static int dump_index = 0;
    char name[1024];
    std::snprintf(name, sizeof(name), "%s/ops-%03d.json", dump_dir.c_str(),
                  dump_index++);
    if (FILE* dump = std::fopen(name, "wb")) {
      std::fwrite(json.data(), 1, json.size(), dump);
      std::fclose(dump);
    }
  }
  g_ops_document = std::make_unique<rapidjson::Document>();
  rapidjson::Document& doc = *g_ops_document;
  doc.Parse(json.c_str());
  if (doc.HasParseError() || !doc.IsObject()) {
    SKY_LOG(kWarning, kLogRuntime, "%s: parse error at %zu", what,
            static_cast<size_t>(doc.GetErrorOffset()));
    return nullptr;
  }
  const auto ops = doc.FindMember("ops");
  if (ops == doc.MemberEnd() || !ops->value.IsArray()) {
    SKY_LOG(kWarning, kLogRuntime, "%s: missing ops array", what);
    return nullptr;
  }
  return &ops->value;
}

// @font-face requests go through the real Dart font pipeline:
// LoadFontFace -> ResourceLoader.loadResourceAsync -> LoadResourceAsync ->
// NotifyResourceLoad -> Flutter FontLoader -> NotifyFontFaceLoad.
void LoadFontFaces(const RuntimeCallbacks& cb) {
  auto* load_font_face = cb.load_font_face;
  static int32_t font_callback_id = 0;
  for (const FontFaceRequest& font : g_page->fonts) {
    if (load_font_face == nullptr) break;
    Dart_Handle family = Dart_NewStringFromCString(font.family.c_str());
    Dart_Handle urls = Dart_NewList(1);
    Dart_Handle url = Dart_NewStringFromCString(font.url.c_str());
    if (Dart_IsError(family) || Dart_IsError(urls) || Dart_IsError(url)) {
      continue;
    }
    Dart_ListSetAt(urls, 0, url);
    SKY_LOG(kInfo, kLogRuntime, "appservice font face: %s -> %s",
            font.family.c_str(), font.url.c_str());
    const int32_t callback_id = ++font_callback_id;
    g_font_callback_families[static_cast<uint32_t>(callback_id)] = font.family;
    g_font_status[font.family] = -1;
    load_font_face(family, urls, 1000, callback_id);
  }
}

// `updates` batches replay the appservice flush loop: each one is applied on
// the UI task runner after its `afterMs` delay.
void ScheduleRecordedUpdates(RuntimeHolder* holder,
                             const rapidjson::Document& doc) {
  const auto updates = doc.FindMember("updates");
  if (updates == doc.MemberEnd() || !updates->value.IsArray()) return;
  auto task_runner = UiTaskRunner();
  for (const rapidjson::Value& batch : updates->value.GetArray()) {
    if (!batch.IsObject()) continue;
    const auto ops_member = batch.FindMember("ops");
    if (ops_member == batch.MemberEnd() || !ops_member->value.IsArray()) {
      continue;
    }
    const int delay_ms =
        static_cast<int>(MemberNumber(batch, "afterMs", 300.0f));
    const rapidjson::Value* ops = &ops_member->value;
    if (!task_runner) continue;
    task_runner->PostDelayedTask(
        [holder, ops]() {
          if (g_page == nullptr ||
              (Dart_CurrentIsolate() == nullptr && g_isolate == nullptr)) {
            return;
          }
          DartApiScope scope;
          OpsSession(holder).ApplyBatch(*ops, BatchOrigin::kRecordedUpdate);
        },
        fml::TimeDelta::FromMilliseconds(delay_ms));
    SKY_LOG(kDebug, kLogRuntime, "appservice update in %d ms (%u ops)",
            delay_ms, static_cast<unsigned>(ops->GetArray().Size()));
  }
}

}  // namespace

void ApplyOpsPage(RuntimeHolder* holder, const char* descriptor) {
  SKY_DCHECK_UI_THREAD();
  const RuntimeCallbacks& cb = CallbacksOf(holder);
  if (!HasPageCallbacks(cb)) {
    SKY_LOG(kWarning, kLogRuntime, "appservice ops: callbacks not registered");
    return;
  }
  const rapidjson::Value* ops =
      ParseOpsDocument(descriptor, "appservice ops", false);
  if (ops == nullptr) return;

  OpsSession session(holder);
  session.ResetPage();
  session.ApplyBatch(*ops, BatchOrigin::kRecorded);
  if (g_page->page_count == 0) {
    SKY_LOG(kInfo, kLogRuntime, "appservice ops: no attach root (root=%u)",
            g_page->root_id);
    return;
  }
  SchedulePendingAnimatedStyles(holder);
  if (SKY_LOG_ENABLED(kDebug)) {
    DebugDumpNode(FindNode(g_page->root_id), 0);
  }
  SKY_LOG(kInfo, kLogRuntime,
          "appservice ops: %d ops, %u nodes -> CreatePageRoute (%d page(s))",
          g_page->applied_ops, static_cast<unsigned>(g_page->nodes.size()),
          g_page->page_count);
  LoadFontFaces(cb);
  ScheduleRecordedUpdates(holder, *g_ops_document);
}

// The SkylineGlobal.PageContext bridge flushes deltas: the first batches may
// only create elements, a later batch attaches the tree, and subsequent
// batches update it.  Rebuilding from each batch (as a recorded fixture's
// first batch does) would lose the nodes created by earlier batches, so the
// page persists across calls and routes materialize when `attach` arrives.
void ApplyLiveOpsBatch(RuntimeHolder* holder, const char* descriptor) {
  SKY_DCHECK_UI_THREAD();
  if (!HasPageCallbacks(CallbacksOf(holder))) {
    SKY_LOG(kWarning, kLogRuntime, "live ops: callbacks not registered");
    return;
  }
  const rapidjson::Value* ops = ParseOpsDocument(descriptor, "live ops", true);
  if (ops == nullptr) return;

  OpsSession session(holder);
  const bool first_batch = g_page == nullptr;
  if (first_batch) session.ResetPage();
  const BatchResult result = session.ApplyBatch(*ops, BatchOrigin::kLive);
  SKY_LOG(kDebug, kLogRuntime,
          "live ops: %u ops (first=%d structural=%d flush=%d route=%d pages=%d "
          "ctx=%llu appbar_ctx=%llu",
          static_cast<unsigned>(ops->GetArray().Size()), first_batch ? 1 : 0,
          result.structural ? 1 : 0, result.needs_flush ? 1 : 0,
          result.created_route ? 1 : 0, g_page->page_count,
          static_cast<unsigned long long>(g_page->active_context_id),
          static_cast<unsigned long long>(g_page->appbar_context_id));
}

// The DevTools sets neither SKYLINE_APP_SERVICE_OPS nor SKYLINE_STUB_PAGE and
// drives the page through the live bridge instead.
void CreateStartupPage(RuntimeHolder* holder) {
  const char* ops_descriptor =
      config::IsSet(config::kAppServiceOps)
          ? config::String(config::kAppServiceOps).c_str()
          : nullptr;
  const char* stub_page = config::IsSet(config::kStubPage)
                              ? config::String(config::kStubPage).c_str()
                              : nullptr;
  if (ops_descriptor == nullptr && stub_page == nullptr) return;
  if (g_startup_page_created || holder == nullptr) return;
  if (Dart_CurrentIsolate() == nullptr && g_isolate == nullptr) {
    SKY_LOG(kWarning, kLogRuntime, "demo page: no isolate available");
    return;
  }
  DartApiScope scope;
  const RuntimeCallbacks& cb = CallbacksOf(holder);
  if (cb.new_decorated_box == nullptr || cb.new_yg_node == nullptr ||
      cb.create_page_route == nullptr) {
    SKY_LOG(kWarning, kLogRuntime,
            "demo page callbacks not registered (decorated=%p yg=%p route=%p)",
            reinterpret_cast<void*>(cb.new_decorated_box),
            reinterpret_cast<void*>(cb.new_yg_node),
            reinterpret_cast<void*>(cb.create_page_route));
    return;
  }
  g_startup_page_created = true;
  if (ops_descriptor != nullptr) {
    ApplyOpsPage(holder, ops_descriptor);
    return;
  }
#ifdef SKYLINE_RUNTIME_DEMO
  CreateStubPage(holder, stub_page);
#else
  SKY_LOG(kWarning, kLogRuntime,
          "SKYLINE_STUB_PAGE needs a debug engine (no synthetic pages here)");
#endif
}

bool ReadDescriptor(const char* descriptor, std::string* out) {
  if (descriptor[0] != '@') {
    *out = descriptor;
    return true;
  }
  std::ifstream file(descriptor + 1);
  if (!file) {
    return false;
  }
  out->assign(std::istreambuf_iterator<char>(file),
              std::istreambuf_iterator<char>());
  return true;
}

}  // namespace appservice
