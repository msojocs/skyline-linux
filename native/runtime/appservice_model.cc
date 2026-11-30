// Replay data-model state and shared helpers (appservice_model.cc).

#include "internal/skyline_runtime_module.hh"

namespace appservice {

FontState& Fonts() {
  static auto* fonts = new FontState();  // never destroyed
  return *fonts;
}

// Decoded image cache shared by <image>, CSS backgrounds and SVG results.
// Deliberately leaked: DlImageGPU created with a null unref queue asserts when
// destroyed, and the replay runtime lives for the process lifetime.
std::unordered_map<std::string, sk_sp<flutter::DlImage>>& ImageCache() {
  static auto* cache =
      new std::unordered_map<std::string, sk_sp<flutter::DlImage>>();
  return *cache;
}

// Replaced images are retired instead of destroyed: DlImageGPU holds a
// SkiaGPUObject with a null unref queue, and its destructor asserts.
std::vector<sk_sp<flutter::DlImage>>& RetiredImages() {
  static auto* retired = new std::vector<sk_sp<flutter::DlImage>>();
  return *retired;
}

void CacheImage(const std::string& key, const sk_sp<flutter::DlImage>& image) {
  auto& cache = ImageCache();
  if (image && cache.find(key) == cache.end()) cache.emplace(key, image);
}

// `position: fixed` nodes are collected during the page build and appended to
// the page root connector, so an ancestor scroll does not move them.
std::vector<DomNode*> g_deferred_fixed_nodes;
std::unordered_set<DomNode*> g_deferred_fixed_set;
bool g_collect_fixed_nodes = false;
// The attach-root node whose connector receives promoted fixed nodes.
DomNode* g_fixed_root_node = nullptr;

void ResetDeferredFixedNodes() {
  g_deferred_fixed_nodes.clear();
  g_deferred_fixed_set.clear();
  g_fixed_root_node = nullptr;
}

// Returns true when the child was promoted out of its parent's connector.
bool DeferFixedChild(DomNode* child) {
  if (!g_collect_fixed_nodes || child == nullptr ||
      child->style.position != CssPosition::kFixed) {
    return false;
  }
  if (g_deferred_fixed_set.insert(child).second) {
    g_deferred_fixed_nodes.push_back(child);
  }
  return true;
}

PageState* g_page = nullptr;

NodeHandles::~NodeHandles() {
  if (Dart_CurrentIsolate() == nullptr) return;
  for (Dart_PersistentHandle* handle :
       {&layout_buffer_p, &decorated_box_p, &opacity_widget_p, &clip_widget_p,
        &text_widget_p, &text_span_p, &texture_widget_p, &yoga_node_p,
        &scroll_view_p, &swiper_p, &picker_column_p, &selection_p, &semantics_p,
        &snapshot_p, &hero_p, &transform_p, &image_widget_p, &input_widget_p}) {
    DeletePersistent(handle);
  }
}

uint32_t NodeIdAt(intptr_t address) {
  if (g_page == nullptr) return 0;
  const auto found = g_page->targets.node_ids.find(address);
  return found == g_page->targets.node_ids.end() ? 0 : found->second;
}

NodeHandles& HandlesOf(const DomNode* node) {
  return g_page->handles[node->id];
}

NodeHandles* FindHandles(const DomNode* node) {
  if (g_page == nullptr) return nullptr;
  const auto found = g_page->handles.find(node->id);
  return found == g_page->handles.end() ? nullptr : &found->second;
}

NodeImage& ImageOf(const DomNode* node) { return g_page->images[node->id]; }

NodeImage* FindImage(const DomNode* node) {
  if (g_page == nullptr) return nullptr;
  const auto found = g_page->images.find(node->id);
  return found == g_page->images.end() ? nullptr : &found->second;
}

NodeInput& InputOf(const DomNode* node) {
  return g_page->input.nodes[node->id];
}

NodeBuilder& BuilderOf(const DomNode* node) {
  return g_page->builders.nodes[node->id];
}

NodeBuilder* FindBuilder(const DomNode* node) {
  if (g_page == nullptr) return nullptr;
  const auto found = g_page->builders.nodes.find(node->id);
  return found == g_page->builders.nodes.end() ? nullptr : &found->second;
}

void EmitJsonEvent(const std::string& json) {
  SkylineJsonEventSink sink = SharedState().json_sink.load();
  if (sink != nullptr) sink(json.c_str());
}

// Scroll views translate their content at paint time; the C++ layout keeps
// content coordinates.  Selector queries and the mirror hit test need viewport
// coordinates, so subtract every scrolling ancestor's persisted offset (kept
// current by the native scroll callbacks).  `position: fixed` boxes and sticky
// headers are anchored differently, so leave them in their laid-out frame.
bool IsScrollAnchored(const DomNode* node) {
  for (const DomNode* current = node; current != nullptr;
       current = current->parent) {
    if (current->style.position == CssPosition::kFixed ||
        current->style.position == CssPosition::kSticky) {
      return true;
    }
  }
  return false;
}

void ScrollAncestorOffset(const DomNode* node, float* dx, float* dy) {
  *dx = 0.0f;
  *dy = 0.0f;
  for (const DomNode* ancestor = node->parent; ancestor != nullptr;
       ancestor = ancestor->parent) {
    // Only real scroll widgets translate their content.  A `<scroll-view>`
    // component wrapper can mirror the same `scrollTop` attribute without
    // owning a scrollable; counting it would shift the rect twice.
    const NodeHandles* handles = FindHandles(ancestor);
    if (handles == nullptr || handles->scroll_view_p == nullptr) continue;
    if (const std::string* top = ancestor->attrs.Find("scroll-top")) {
      *dy += static_cast<float>(std::atof(top->c_str()));
    }
    if (const std::string* left = ancestor->attrs.Find("scroll-left")) {
      *dx += static_cast<float>(std::atof(left->c_str()));
    }
  }
}

namespace {

// The widgets BuildWidget materialized for `node`, as snapshot list items.
std::string SnapshotWidgets(const DomNode* node) {
  std::string widgets;
  auto widget = [&widgets](bool present, const char* name) {
    if (!present) return;
    widgets += widgets.empty() ? "\"" : ",\"";
    widgets += name;
    widgets += '"';
  };
  static const NodeHandles kNoHandles;
  const NodeHandles* found = FindHandles(node);
  const NodeHandles& handles = found != nullptr ? *found : kNoHandles;
  const NodeBuilder* builder = FindBuilder(node);
  widget(handles.decorated_box_p != nullptr, "box");
  widget(handles.opacity_widget_p != nullptr, "opacity");
  widget(handles.clip_widget_p != nullptr, "clip");
  widget(handles.text_span_p != nullptr, "text");
  widget(handles.image_widget_p != nullptr, "image");
  widget(handles.texture_widget_p != nullptr, "texture");
  widget(handles.scroll_view_p != nullptr, "scroll");
  widget(handles.swiper_p != nullptr, "swiper");
  widget(handles.picker_column_p != nullptr, "picker");
  widget(handles.selection_p != nullptr, "selection");
  widget(handles.input_widget_p != nullptr, "input");
  widget(builder != nullptr && builder->builder_p != nullptr, "builder");
  widget(handles.semantics_p != nullptr, "semantics");
  widget(handles.hero_p != nullptr, "hero");
  return widgets;
}

}  // namespace

// Test hook: SKYLINE_LAYOUT_DUMP=<file> appends one JSON line per distinct
// layout state of the page (test/golden/layout compares them), so refactors
// can be checked structurally instead of through pixels.  Called whenever node
// rects are published and at the end of every applied op batch.
void DumpLayoutSnapshot() {
  const std::string& path = config::String(config::kLayoutDump);
  if (path.empty() || g_page == nullptr) return;
  const std::string body = LayoutSnapshot(*g_page, SnapshotWidgets);
  static std::string last;
  if (body == last) return;
  last = body;
  static int sequence = 0;
  FILE* file = std::fopen(path.c_str(), "a");
  if (file == nullptr) return;
  std::fprintf(file, "{\"seq\":%d,\"nodes\":[%s]}\n", sequence++, body.c_str());
  std::fclose(file);
}

void PublishNodeRects() {
  SKY_DCHECK_UI_THREAD();
  RuntimeState& state = SharedState();
  std::lock_guard<std::mutex> lock(state.rect_mutex);
  state.rects.clear();
  if (g_page == nullptr) return;
  const bool debug = SKY_LOG_ENABLED(kDebug);
  for (auto& entry : g_page->nodes) {
    const DomNode* node = entry.second;
    if (node == nullptr || node->released) continue;
    // Publish the painted position: translation transforms move the box, and
    // the appservice hit test / selector queries must see the same geometry a
    // browser's getBoundingClientRect would (the album image is centred with
    // `translate(-50%, -50%)`, so its layout box alone misses taps).
    const AppStyle& style = node->style;
    float tx = style.transform[12];
    float ty = style.transform[13];
    if (!std::isnan(style.translate_percent_x)) {
      tx += style.translate_percent_x * node->measured_w;
    }
    if (!std::isnan(style.translate_percent_y)) {
      ty += style.translate_percent_y * node->measured_h;
    }
    float scroll_x = 0.0f;
    float scroll_y = 0.0f;
    if (!IsScrollAnchored(node)) {
      ScrollAncestorOffset(node, &scroll_x, &scroll_y);
    }
    const float left = node->abs_x + tx - scroll_x;
    const float top = node->abs_y + ty - scroll_y;
    state.rects[node->id] =
        NodeRectSnapshot{left,
                         top,
                         node->measured_w,
                         node->measured_h,
                         static_cast<float>(style.z_index),
                         style.pointer_events_none ? 1.0f : 0.0f};
    if (debug) {
      SKY_LOG(kDebug, kLogOps, "rect #%u left=%g top=%g w=%g h=%g", node->id,
              static_cast<double>(left), static_cast<double>(top),
              static_cast<double>(node->measured_w),
              static_cast<double>(node->measured_h));
    }
  }
  DumpLayoutSnapshot();
}

}  // namespace appservice

// -- shared runtime state
// ------------------------------------------------------

RuntimeState& SharedState() {
  static auto* state = new RuntimeState();  // never destroyed
  return *state;
}

fml::RefPtr<fml::TaskRunner> SharedUiRunner() {
  RuntimeState& state = SharedState();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.ui_runner;
}

void RememberUiRunner() {
  auto runner = UiTaskRunner();
  RuntimeState& state = SharedState();
  std::lock_guard<std::mutex> lock(state.mutex);
  state.ui_runner = runner;
}

appservice::MediaEnvironment SharedMedia() {
  RuntimeState& state = SharedState();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.media;
}

bool OnUiThread() {
  auto runner = SharedUiRunner();
  return !runner || runner->RunsTasksOnCurrentThread();
}

#ifndef NDEBUG
void DcheckUiThread(const char* function) {
  if (OnUiThread()) return;
  static std::mutex mutex;
  static std::unordered_set<std::string> reported;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (!reported.insert(function).second) return;
  }
  SKY_LOG(kError, kLogRuntime,
          "UI-thread check failed: %s ran on another thread", function);
}
#endif
