#pragma once
// Replay data model shared by the appservice modules.
#include "core/dom.hh"
#include "core/environment.hh"
#include "core/strings.hh"
#include "skyline_runtime_abi.hh"
#include "skyline_runtime_dart_enums.hh"
#include "skyline_runtime_ffi.hh"

// Page-route configuration passed to CreatePageRoute.  Used by the synthetic
// demo pages (global scope) and the appservice route materializer.
struct SkylinePageConfig {
  uint32_t backgroundColorContent;
  void* pageUrl;
};

namespace appservice {

// Per-node runtime state lives in side tables next to the DOM (keyed by node
// id, owned by PageState), so DomNode stays plain data.

// Dart objects materialized for a node.
struct NodeHandles {
  NodeHandles() = default;
  NodeHandles(const NodeHandles&) = delete;
  NodeHandles& operator=(const NodeHandles&) = delete;
  // Deletes the persistent handles (when an isolate is current; the page
  // state normally lives for the whole process).
  ~NodeHandles();

  // Widget handles produced during the current materialization (local scope).
  Dart_Handle widget = nullptr;
  Dart_Handle layout_buffer = nullptr;
  Dart_Handle connector = nullptr;
  Dart_Handle decorated_box = nullptr;
  Dart_Handle text_widget = nullptr;
  Dart_Handle texture_widget = nullptr;
  Dart_Handle opacity_widget = nullptr;
  Dart_Handle clip_widget = nullptr;
  Dart_Handle semantics_widget = nullptr;
  Dart_Handle snapshot_widget = nullptr;
  Dart_Handle hero_widget = nullptr;
  Dart_Handle input_widget = nullptr;

  // Native view (`tag == "texture"`) identity and pointer-event routing.
  int texture_view_id = -1;
  std::string texture_type;

  // Persistent handles keep the attached tree addressable across update tasks.
  Dart_PersistentHandle layout_buffer_p = nullptr;
  Dart_PersistentHandle decorated_box_p = nullptr;
  Dart_PersistentHandle opacity_widget_p = nullptr;
  Dart_PersistentHandle clip_widget_p = nullptr;
  Dart_PersistentHandle text_widget_p = nullptr;
  Dart_PersistentHandle text_span_p = nullptr;
  Dart_PersistentHandle texture_widget_p = nullptr;
  Dart_PersistentHandle yoga_node_p = nullptr;
  Dart_PersistentHandle scroll_view_p = nullptr;
  Dart_PersistentHandle swiper_p = nullptr;
  Dart_PersistentHandle picker_column_p = nullptr;
  Dart_PersistentHandle selection_p = nullptr;
  // D10: accessibility wrapper (`<view aria-label=...>`) and snapshot widgets.
  Dart_PersistentHandle semantics_p = nullptr;
  Dart_PersistentHandle snapshot_p = nullptr;
  // `<share-element>` Hero widget (SkylineHero).  The frame callback drives
  // the `onFrame-<viewTag>` worklet while a route transition animates.
  Dart_PersistentHandle hero_p = nullptr;
  // Float64List(16) backing YGNodeSetupTransform while the Matrix4 reads it.
  Dart_PersistentHandle transform_p = nullptr;
  // Direct-render widget currently materialized for this node.  Kept so a
  // late image response can mark the *existing* widget dirty; a page rebuild
  // only refreshes the current route, so covered pages would keep their white
  // placeholders (visible while a non-opaque route transitions).
  Dart_PersistentHandle image_widget_p = nullptr;
  Dart_PersistentHandle input_widget_p = nullptr;
};

// The decoded images of an `<image>` (or a CSS background-image) and where
// their load stands.
struct NodeImage {
  // Backs the direct-render paint callback.
  sk_sp<flutter::DlImage> image;
  // Painted by the decorated box.
  sk_sp<flutter::DlImage> background_image;
  std::string source;
  uint32_t request_id = 0;
  bool target_background = false;
  bool loaded = false;
  bool failed = false;
  bool pending = false;
};

// Synthetic edit state of an `input` node.  Indices are UTF-8 codepoint
// offsets (the replay text model, not Dart UTF-16 offsets).
struct NodeInput {
  int cursor = 0;
  int selection_start = 0;
  int selection_end = 0;
  bool hold_keyboard = false;
  std::string composition_text;
  int composition_start = 0;
  int composition_end = 0;
  bool composing = false;
  std::string composition_base_text;
};

// List/grid builder state (NewListBuilder/NewGridBuilder).  Items are
// materialized on demand from the captured node table when Flutter's sliver
// asks for an index via the onBuildChild callback.
struct NodeBuilder {
  Dart_PersistentHandle builder_p = nullptr;
  uint8_t kind = 0;  // 0 = list, 1 = grid
  int child_count = 0;
  int cross_axis_count = 1;
  float child_height = 0.0f;
  float main_spacing = 0.0f;
  float cross_spacing = 0.0f;
  float max_cross_extent = 0.0f;
  uint32_t background = 0u;
  // index -> materialized SkylineListBuilderItem/SkylineGridBuilderItem.
  std::unordered_map<int, Dart_PersistentHandle> items;
  std::unordered_map<int, DomNode*> item_nodes;
  std::unordered_set<int> pending;
  // Indexes asked of JS (`builderBuildChild`) whose item node has not arrived
  // yet, and indexes Flutter disposed whose node JS has not removed yet.
  std::unordered_set<int> requested;
  std::unordered_set<int> disposed;
  // Last synced metadata and content signature, used for fine-grained updates.
  int synced_child_count = 0;
  float synced_child_height = 0.0f;
  int synced_cross_axis_count = 1;
  float synced_main_spacing = 0.0f;
  float synced_cross_spacing = 0.0f;
  float synced_max_cross_extent = 0.0f;
  uint32_t synced_background = 0u;
  std::unordered_map<int, uint64_t> item_signatures;
};

// Keyboard focus and the edit state of every input node.
struct InputState {
  // Synthetic input focus used by the host keyboard channel.
  uint32_t focused_input_id = 0;
  double keyboard_height = 0.0;
  std::unordered_map<uint32_t, NodeInput> nodes;
};

// Materialized list/grid builders.
struct BuilderState {
  std::unordered_map<uint32_t, NodeBuilder> nodes;
  // Builder nodes by YGNode address: the Dart item callbacks only pass that.
  std::unordered_map<intptr_t, DomNode*> by_address;
};

// One sampled frame of a JS `addAnimatedStyle` worklet.  The recorder stores
// declarations (CSS syntax) so the replay runtime can apply them without a V8.
struct PendingAnimatedStyle {
  uint32_t node_id = 0;
  int at_ms = 0;
  std::string declarations;
};
// One running CSS transition.
struct ActiveTransition {
  DomNode* node = nullptr;
  AppStyle from;
  AppStyle to;
  uint32_t mask = 0;
  double start_ms = 0.0;
  double duration_ms = 1.0;
  int easing = 0;
};

// Style animation: CSS transitions and the JS `addAnimatedStyle` frames.
struct AnimationState {
  // Collected from the op stream; the first `scheduled` are posted already.
  std::vector<PendingAnimatedStyle> styles;
  size_t scheduled = 0;
  std::vector<ActiveTransition> transitions;
  // Styles written over the cascade result while a transition or an animated
  // style runs (sparse: animating nodes only).  ResolveStyles keeps them
  // instead of the cascade target, and children inherit from them.
  std::unordered_map<uint32_t, AppStyle> overrides;
};

// The style (and normalized text) a node was last materialized or updated
// with: targeted updates diff against it and transitions start from it.
struct StyleBaseline {
  AppStyle style;
  std::string text;
};

// Nodes by the identity Dart passes back to native callbacks: widget
// callbacks receive the `ptr` (node address), native views their view id.
struct CallbackTargets {
  std::unordered_map<intptr_t, uint32_t> node_ids;  // every node
  std::unordered_map<intptr_t, DomNode*> images;
  std::unordered_map<intptr_t, DomNode*> background_images;
  std::unordered_map<intptr_t, uint32_t> scroll_views;
  std::unordered_map<intptr_t, uint32_t> swipers;
  std::unordered_map<intptr_t, uint32_t> picker_columns;
  std::unordered_map<intptr_t, uint32_t> selections;
  std::unordered_map<int, DomNode*> textures;  // `<texture>` by viewId
};

// IntersectionObserver registrations.
struct IntersectionState {
  // unique id -> observed node id.
  std::unordered_map<uint32_t, uint32_t> unique_nodes;
  // node id -> its observers' unique ids.
  std::unordered_map<uint32_t, std::unordered_set<uint32_t>> node_observers;
};

// The replayed page: its document (node table and stylesheet) and route
// stack, plus the per-node side tables of the runtime modules.  UI thread
// only.
struct PageState : DomDocument {
  uint32_t root_id = 0;
  // App-bar contexts (`app.json#appBar`) attach a full-window overlay instead
  // of a page route.  `appbar_context_id` is captured from the `attachAppBar`
  // batch so later updates rebuild the overlay rather than the page.
  uint32_t appbar_root_id = 0;
  uint64_t appbar_context_id = 0;
  Dart_PersistentHandle appbar_widget = nullptr;
  int applied_ops = 0;
  bool started = false;
  bool force_rebuild = false;
  // navigateBack (op or gesture) revealed a covered page.  Its own batches
  // were not applied to its widgets while covered, so the next batch rebuilds
  // it even when that batch changes nothing on screen.
  bool page_revealed = false;

  // Route stack replay: `notifyNavigateTo`/`notifySwitchTab` record the open
  // type used by the next `attach`; each attach materializes one page route.
  std::optional<RouteOpenType> pending_open_type;
  int32_t pending_page_id = 0;
  int32_t pending_callback_id = 0;
  // Root id that was active before the current `attach` op replaced root_id.
  uint32_t attach_previous_root_id = 0;
  // Custom routes attach a `host` wrapper that contains the page root.  The
  // host is the animation carrier handed to `CreatePageRoute`; the content
  // root stays the node that incremental updates rebuild.
  uint32_t attach_host_id = 0;
  // `attachCustomRoute` precedes `attach`; the config configures the
  // CreatePageRoute call for the page being attached.
  struct CustomRouteConfig {
    bool pending = false;
    bool is_custom = false;
    bool opaque = true;
    bool maintain_state = true;
    int transition_ms = 0;
    int reverse_transition_ms = 0;
    bool barrier_dismissible = false;
    bool has_barrier_color = false;
    uint32_t barrier_color = 0;
    std::string barrier_label;
    bool can_transition_to = true;
    bool can_transition_from = true;
    std::string animation_hash;
    std::string secondary_animation_hash;
  };
  CustomRouteConfig custom_route;
  int pending_back_delta = 1;
  bool pending_back_animated = true;
  int page_count = 0;
  // Page id of the route currently materialized (used to ignore a second
  // didPop for the same gesture).
  int32_t current_page_id = 0;

  // Attached page identity, used to push incremental updates.
  Dart_PersistentHandle root_node = nullptr;
  Dart_PersistentHandle root_connector = nullptr;
  // Previously attached pages, most recent last.  Skyline keeps covered pages
  // alive while `navigateTo` pushes a new route; `navigateBack` restores the
  // covered page's root/connector so rebuilds target the route that becomes
  // visible again (without this the top page's connector is reused and the
  // revealed page stays blank).
  struct PageEntry {
    uint32_t root_id = 0;
    Dart_PersistentHandle root_node = nullptr;
    Dart_PersistentHandle root_connector = nullptr;
    int32_t page_id = 0;
  };
  std::vector<PageEntry> page_stack;
  RuntimeHolder* holder = nullptr;

  // Side tables (see NodeHandles).
  std::unordered_map<uint32_t, NodeHandles> handles;
  std::unordered_map<uint32_t, NodeImage> images;
  InputState input;
  BuilderState builders;
  AnimationState animation;
  std::unordered_map<uint32_t, StyleBaseline> baselines;
  CallbackTargets targets;
  IntersectionState intersections;
  // Share-elements whose subtree buffers hold a Hero shuttle layout instead of
  // the page layout (LayoutHeroShuttle).
  std::unordered_set<uint32_t> shuttle_layouts;
};

// @font-face loads in flight and their outcome.  Process-wide like the Dart
// font registry (UI thread).
struct FontState {
  // Families FontFace.load() registered while their request is in flight.
  std::unordered_set<std::string> pending;
  // LoadFontFace callback id -> family.
  std::unordered_map<uint32_t, std::string> callback_families;
  // Last observed status per family (-1 while loading).
  std::unordered_map<std::string, int> status;
};
FontState& Fonts();

// The side-table entries of `node` (created on first use) and lookups that
// never create one.  `node` belongs to g_page.
// The id of the node whose address Dart passed back (0 when unknown).
uint32_t NodeIdAt(intptr_t address);
NodeHandles& HandlesOf(const DomNode* node);
NodeHandles* FindHandles(const DomNode* node);
NodeImage& ImageOf(const DomNode* node);
NodeImage* FindImage(const DomNode* node);
NodeInput& InputOf(const DomNode* node);
NodeBuilder& BuilderOf(const DomNode* node);
NodeBuilder* FindBuilder(const DomNode* node);
// The DevTools addon installs sinks (skyline/runtime_api.h) that forward
// scroll, widget and JSON events to the appservice JS.  The standalone host
// leaves them null and only writes diagnostics.
enum : int32_t {
  kScrollPhaseStart = SKYLINE_SCROLL_PHASE_START,
  kScrollPhaseScroll = SKYLINE_SCROLL_PHASE_SCROLL,
  kScrollPhaseEnd = SKYLINE_SCROLL_PHASE_END,
};
enum : int32_t {
  kWidgetSwiperChange = SKYLINE_WIDGET_SWIPER_CHANGE,
  kWidgetSwiperScroll = SKYLINE_WIDGET_SWIPER_SCROLL,
  kWidgetPickerChange = SKYLINE_WIDGET_PICKER_CHANGE,
  kWidgetPickerStart = SKYLINE_WIDGET_PICKER_START,
  kWidgetPickerEnd = SKYLINE_WIDGET_PICKER_END,
  kWidgetInputFocus = SKYLINE_WIDGET_INPUT_FOCUS,
  kWidgetInputBlur = SKYLINE_WIDGET_INPUT_BLUR,
  kWidgetRefresherPulling = SKYLINE_WIDGET_REFRESHER_PULLING,
  kWidgetRefresherWillRefresh = SKYLINE_WIDGET_REFRESHER_WILL_REFRESH,
  kWidgetRefresherRefresh = SKYLINE_WIDGET_REFRESHER_REFRESH,
  kWidgetRefresherRestore = SKYLINE_WIDGET_REFRESHER_RESTORE,
  kWidgetRefresherAbort = SKYLINE_WIDGET_REFRESHER_ABORT,
  kWidgetRefresherStatus = SKYLINE_WIDGET_REFRESHER_STATUS,
};
// UI-thread globals (appservice_model.cc).  `g_page` owns the replayed page
// and its side tables; a module keeps state that only it uses to itself.
// The deferred-fixed list is scratch state of one BuildWidget pass:
// `position: fixed` nodes skipped by their parents are built at the root.
extern std::vector<DomNode*> g_deferred_fixed_nodes;
extern std::unordered_set<DomNode*> g_deferred_fixed_set;
extern bool g_collect_fixed_nodes;
extern DomNode* g_fixed_root_node;

extern PageState* g_page;
// Callbacks registered by the page's runtime holder (none before a page
// exists).
inline const RuntimeCallbacks& PageCallbacks() {
  return CallbacksOf(g_page != nullptr ? g_page->holder : nullptr);
}
// DevTools automation also works before a page exists: it falls back to the
// holder the live bridge uses.
inline const RuntimeCallbacks& AutomationCallbacks() {
  if (g_page != nullptr && g_page->holder != nullptr &&
      g_page->holder->ffi_table != nullptr) {
    return g_page->holder->ffi_table->callbacks;
  }
  return CallbacksOf(&g_fallback_holder);
}

// -- shared state helpers (defined in appservice_model.cc) -------------------
bool DeferFixedChild(DomNode* child);
std::unordered_map<std::string, sk_sp<flutter::DlImage>>& ImageCache();
std::vector<sk_sp<flutter::DlImage>>& RetiredImages();
void CacheImage(const std::string& key, const sk_sp<flutter::DlImage>& image);
void EmitJsonEvent(const std::string& json);
void PublishNodeRects();
void DumpLayoutSnapshot();
void ResetDeferredFixedNodes();

}  // namespace appservice
