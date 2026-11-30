// Page-op replay shared by recorded fixtures and the live DevTools bridge.

#include "session/ops_session.hh"

#include "internal/skyline_runtime_module.hh"
#ifdef SKYLINE_RUNTIME_DEMO
#include "demo/demo_pages.hh"
#endif

namespace appservice {

namespace {

// Hoists detached root-portal content under the tree at `root_id` and
// flattens fragments that were spliced before their children arrived.  True
// when the tree changed.
bool PrepareTree(uint32_t root_id) {
  DomNode* root = FindNode(root_id);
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
  const DomNode* target = FindNode(MemberUint(op, "id", 0));
  return target != nullptr && IsBuilderSubtree(target);
}

const DomNode* TreeTop(const DomNode* node) {
  while (node != nullptr && node->parent != nullptr) node = node->parent;
  return node;
}

// True when `node` belongs to a tree the window currently renders: the
// current page (with a custom route's host above its root) or the app bar.
// Covered pages are rebuilt when navigateBack reveals them.
bool InShownTree(const DomNode* node) {
  const DomNode* top = TreeTop(node);
  if (top == nullptr) return false;
  for (uint32_t root_id : {g_page->root_id, g_page->appbar_root_id}) {
    if (root_id != 0 && TreeTop(FindNode(root_id)) == top) return true;
  }
  return false;
}

// True when a stylesheet of `context_id` can match nodes of a shown tree.
bool ContextShown(uint64_t context_id) {
  if (context_id == 0) return true;
  for (uint32_t root_id : {g_page->root_id, g_page->appbar_root_id}) {
    const DomNode* root = root_id != 0 ? FindNode(root_id) : nullptr;
    if (root != nullptr &&
        (root->context_id == 0 || root->context_id == context_id)) {
      return true;
    }
  }
  return false;
}

// True when the DOM op only touches nodes outside the shown trees, such as
// the next page built before its `attach` or the nodes of a popped page being
// released; it then needs no flush.  Evaluated before the op is applied, as
// removeChild / release detach their nodes.  Ops whose target is unknown, and
// other ops naming a node (addAnimatedStyle, ...), are treated as shown.
bool TouchesOnlyUnshownTrees(const rapidjson::Value& op, const char* kind) {
  if (!IsDomOpKind(kind)) return false;
  // A new element is detached until an append places it.
  if (std::strcmp(kind, "createElement") == 0) return true;
  // Only selects the context of the ops that follow.
  if (std::strcmp(kind, "createContext") == 0) return true;
  if (std::strcmp(kind, "appendStyleSheet") == 0) {
    return !ContextShown(g_page->active_context_id);
  }
  const DomNode* target = FindNode(MemberUint(op, "id", 0));
  if (target == nullptr || InShownTree(target)) return false;
  const DomNode* child = FindNode(MemberUint(op, "child", 0));
  if (child != nullptr && InShownTree(child)) return false;
  if (std::strcmp(kind, "splice") == 0) {
    const auto items = op.FindMember("items");
    if (items != op.MemberEnd() && items->value.IsArray()) {
      for (const rapidjson::Value& item : items->value.GetArray()) {
        const DomNode* node =
            item.IsUint() ? FindNode(item.GetUint()) : nullptr;
        if (node != nullptr && InShownTree(node)) return false;
      }
    }
  }
  return true;
}

bool g_startup_page_created = false;

// The parsed recorded fixture or live batch.  Recorded `updates` batches are
// applied later from this document, so it outlives ApplyOpsPage.
std::unique_ptr<rapidjson::Document> g_ops_document;

}  // namespace

void OpsSession::ResetPage() {
  g_page = new PageState();
  ClearTransitions();
  g_page->holder = holder_;
  SetImageSizeProvider(ImageSize);
  InstallTextMetrics();
  RememberUiRunner();
}

BatchResult OpsSession::ApplyBatch(const rapidjson::Value& ops) {
  SKY_DCHECK_UI_THREAD();
  const RuntimeCallbacks& cb = CallbacksOf(holder_);
  BatchResult result;
  bool general_dirty = false;
  // Every structural op stayed inside a builder.
  bool builder_structural_only = true;
  bool attach_pending = false;
  bool app_bar_pending = false;
  for (const rapidjson::Value& op : ops.GetArray()) {
    const char* kind = MemberText(op, "op");
    // Classified before the op runs: removeChild / release detach the nodes
    // they name.
    const bool passive = IsPassiveOpKind(kind) ||
                         (op.IsObject() && TouchesOnlyUnshownTrees(op, kind));
    const bool builder_target = !passive && TargetsBuilderSubtree(op);
    ApplyOperation(op);
    if (std::strcmp(kind, "attach") == 0) {
      attach_pending = true;
    } else if (std::strcmp(kind, "attachAppBar") == 0) {
      // App-bar contexts are window overlays, not routes.
      app_bar_pending = true;
    } else if (std::strcmp(kind, "notifyNavigateBack") == 0) {
      NotifyNavigateBack(cb);
    } else if (std::strcmp(kind, "notifySwitchTab") == 0) {
      NotifySwitchTab(cb);
    } else if (!passive) {
      result.needs_flush = true;
      if (IsStructuralOpKind(kind)) {
        result.structural = true;
        if (!builder_target) builder_structural_only = false;
      } else if (!builder_target) {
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
  if (app_bar_pending) {
    PrepareTree(g_page->appbar_root_id);
    MaterializeAppBar(holder_, cb);
  }

  // List/grid builders apply their metadata and item changes in place; the
  // page update below skips what the sync already applied.
  const bool synced = SyncAppServiceBuilders(holder_);
  if (g_page->force_rebuild) {
    result.structural = true;
    g_page->force_rebuild = false;
  }
  if (g_page->page_revealed) {
    result.needs_flush = true;
    result.structural = true;
    g_page->page_revealed = false;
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
  const bool update_page = result.needs_flush && g_page->page_count > 0 &&
                           (result.structural || general_dirty || !synced);
  if (app_bar_batch) {
    // setData/animated-style updates from the app-bar context rebuild the
    // overlay; the page route is untouched.
    if (result.needs_flush && !app_bar_pending) MaterializeAppBar(holder_, cb);
  } else if (result.created_route) {
    // The route was built once the whole batch was applied, so rebuilding it
    // would repeat the same tree; only its animated styles are still pending.
    SchedulePendingAnimatedStyles(holder_);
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
    Fonts().callback_families[static_cast<uint32_t>(callback_id)] = font.family;
    Fonts().status[font.family] = -1;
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
          OpsSession(holder).ApplyBatch(*ops);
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
  session.ApplyBatch(*ops);
  if (g_page->page_count == 0) {
    SKY_LOG(kInfo, kLogRuntime, "appservice ops: no attach root (root=%u)",
            g_page->root_id);
    return;
  }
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
  const BatchResult result = session.ApplyBatch(*ops);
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
