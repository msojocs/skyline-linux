// Page route materialization and live operation batches.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_page.hh"

namespace appservice {

namespace {

// Transition of a route without `attachCustomRoute`: the base library's
// default route config and Dart `CustomPageRouteConfig` both use 400 ms.  The
// Dart page stack drops it for appLaunch / reLaunch / switchTab / redirectTo
// and the home page, so only navigateTo / navigateBack animate.
constexpr uint32_t kDefaultRouteTransitionMs = 400;

}  // namespace

// The page element is the `wx-x name=page` node under the attach host.  Its
// resolved CSS background is the route's content background (WeChat applies
// the window default there).  `page { background-color: transparent }` has to
// reach `SkylineScaffold`, otherwise a non-opaque custom route paints an
// opaque white sheet behind its page and the covered route stays hidden while
// the page translates during a back gesture.
DomNode* FindPageElement(DomNode* node) {
  if (node == nullptr) return nullptr;
  if (node->name == "page" || node->tag == "page") return node;
  for (DomNode* child : node->children) {
    if (child == nullptr) continue;
    if (DomNode* found = FindPageElement(child)) return found;
  }
  return nullptr;
}

// Builds and pushes one page route for an `attach` operation.  Called while
// replaying the captured operation stream, so the node table already contains
// the page's final tree.
bool MaterializeAttachedPage(RuntimeHolder* holder, const RuntimeCallbacks& cb,
                             uint32_t root_id, RouteOpenType open_type,
                             int32_t page_id, int32_t callback_id) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || cb.create_page_route == nullptr) return false;
  DomNode* root = FindNode(root_id);
  if (root == nullptr) {
    SKY_LOG(kInfo, kLogRuntime, "appservice ops: no attach root (root=%u)",
            root_id);
    return false;
  }
  if (cb.new_yg_node == nullptr || cb.new_yg_connector == nullptr ||
      cb.new_text == nullptr || cb.new_text_span == nullptr ||
      cb.new_decorated_box == nullptr || cb.new_opacity == nullptr) {
    SKY_LOG(kWarning, kLogRuntime, "appservice ops: callbacks not registered");
    return false;
  }

  // Custom routes (`wx.router.addRouteBuilder` + `routeType`) attach a `host`
  // wrapper containing the page root.  `SkylineCupertinoPageTransition` casts
  // the host to a YGNode, replaces its connector children with the route
  // `child` (built from `root`), and registers the JS route builder's animation
  // worklets on the host view tag.  So the host widget is the animation carrier
  // and `root` stays the page tree that incremental updates rebuild.
  PageState::CustomRouteConfig& custom = g_page->custom_route;
  DomNode* host = custom.pending ? FindNode(g_page->attach_host_id) : nullptr;
  const bool is_custom = custom.pending && custom.is_custom && host != nullptr;

  // The host contains the root, so laying out the host also lays out the page.
  DomNode* layout_root = is_custom ? host : root;
  ResolveStyles(layout_root, nullptr);
  ComputeInlineWhitespace(layout_root);
  ClearSliverLayoutMarks();
  const MediaEnvironment media = SharedMedia();
  const float viewport_w = media.LayoutWidth();
  const float viewport_h = media.LayoutHeight();
  PrepareLayoutBuffers(layout_root);
  MeasureNode(layout_root, viewport_w, true, viewport_h, true);
  layout_root->measured_w = viewport_w;
  layout_root->measured_h = viewport_h;
  std::vector<NodeMetric> metrics;
  LayoutNode(layout_root, 0.0f, 0.0f, viewport_w, viewport_h, media, &metrics);
  WriteLayoutMetrics(metrics);

  Dart_Handle host_widget = Dart_Null();
  if (is_custom) {
    // Built first: the host connector must exist for the transition; the
    // route replaces its children with the (second) root build below.
    ResetDeferredFixedNodes();
    g_fixed_root_node = root;
    g_collect_fixed_nodes = true;
    host_widget = BuildWidget(host, cb, true);
    g_collect_fixed_nodes = false;
    ResetDeferredFixedNodes();
    if (host_widget == nullptr || Dart_IsError(host_widget)) {
      SKY_LOG(kWarning, kLogRuntime, "appservice ops: host build failed");
      return false;
    }
  }

  ResetDeferredFixedNodes();
  g_fixed_root_node = root;
  g_collect_fixed_nodes = true;
  Dart_Handle root_widget = BuildWidget(root, cb, true);
  g_collect_fixed_nodes = false;
  ResetDeferredFixedNodes();
  if (root_widget == nullptr || Dart_IsError(root_widget)) {
    SKY_LOG(kWarning, kLogRuntime, "appservice ops: build failed");
    return false;
  }

  static char page_url[] = "pages/appservice";
  // Dart's `createPageRoute` copies the config into Dart values during the
  // call (ffi_registry.dart), so each route gets its own short-lived value.
  SkylinePageConfig config{};
  uint32_t page_background = 0xFFFFFFFFu;
  if (DomNode* page_element = FindPageElement(layout_root)) {
    if (page_element->style.has_background) {
      page_background = page_element->style.background;
    }
  }
  config.backgroundColorContent = page_background;
  config.pageUrl = page_url;
  const uint32_t previous_root_id = g_page->attach_previous_root_id;
  const int32_t previous_page_id = g_page->current_page_id;
  Dart_Handle empty = Dart_NewStringFromCString("");
  Dart_Handle animation_hash = empty;
  Dart_Handle secondary_animation_hash = empty;
  Dart_Handle barrier_label = empty;
  uint32_t barrier_color = 0;
  uint8_t has_barrier_color = 0;
  if (is_custom) {
    if (!custom.animation_hash.empty()) {
      animation_hash = Dart_NewStringFromCString(custom.animation_hash.c_str());
    }
    if (!custom.secondary_animation_hash.empty()) {
      secondary_animation_hash =
          Dart_NewStringFromCString(custom.secondary_animation_hash.c_str());
    }
    if (!custom.barrier_label.empty()) {
      barrier_label = Dart_NewStringFromCString(custom.barrier_label.c_str());
    }
    barrier_color = custom.barrier_color;
    has_barrier_color = custom.has_barrier_color ? 1 : 0;
  }
  g_page->root_id = root->id;
  g_page->current_page_id = page_id;
  g_page->page_count++;
  SKY_LOG(kInfo, kLogRuntime,
          "appservice page %d -> CreatePageRoute (openType=%u, %gx%g, "
          "custom=%d, bg=%08x)",
          g_page->page_count, static_cast<unsigned>(open_type),
          static_cast<double>(viewport_w), static_cast<double>(viewport_h),
          is_custom ? 1 : 0, page_background);
  cb.create_page_route(
      callback_id, DartIndex(open_type), is_custom ? 1 : 0,
      open_type == RouteOpenType::kSwitchTab ? 1 : 0, page_id,
      is_custom ? (custom.opaque ? 1 : 0) : 1,
      is_custom ? (custom.maintain_state ? 1 : 0) : 1,
      is_custom ? static_cast<uint32_t>(custom.transition_ms)
                : kDefaultRouteTransitionMs,
      is_custom ? static_cast<uint32_t>(custom.reverse_transition_ms)
                : kDefaultRouteTransitionMs,
      barrier_color, has_barrier_color,
      is_custom && custom.barrier_dismissible ? 1 : 0, barrier_label,
      is_custom ? (custom.can_transition_to ? 1 : 0) : 1,
      is_custom ? (custom.can_transition_from ? 1 : 0) : 1,
      0 /* forceSecondaryAnimation */,
      is_custom ? 1 : 0 /* popGestureEnabled */,
      0 /* allowEnterRouteSnapshotting */, 0 /* allowExitRouteSnapshotting */,
      0 /* fullscreenDrag */, 0 /* dismissDirection (horizontal) */,
      animation_hash, secondary_animation_hash, host_widget, root_widget,
      &config);

  // The config only applies to the page being attached.
  custom = PageState::CustomRouteConfig();

  // Keep the covered page's widget handles so `navigateBack` can rebuild the
  // route that becomes visible again.  Only the newest page's handles are
  // cleared for the next materialize call.
  if (g_page->root_node != nullptr || g_page->root_connector != nullptr) {
    g_page->page_stack.push_back(
        PageState::PageEntry{previous_root_id, g_page->root_node,
                             g_page->root_connector, previous_page_id});
    g_page->root_node = nullptr;
    g_page->root_connector = nullptr;
  }
  g_page->root_node = Dart_NewPersistentHandle(root_widget);
  if (HandlesOf(root).connector != nullptr) {
    g_page->root_connector =
        Dart_NewPersistentHandle(HandlesOf(root).connector);
  }
  PublishNodeRects();
  RecordStyleBaseline(root);
  if (SKY_LOG_ENABLED(kDebug)) {
    DebugDumpNode(layout_root, 0);
    for (const NodeMetric& metric : metrics) {
      SKY_LOG(kDebug, kLogOps, "metrics #%u -> top=%g left=%g w=%g h=%g",
              metric.node->id, static_cast<double>(metric.y),
              static_cast<double>(metric.x), static_cast<double>(metric.w),
              static_cast<double>(metric.h));
    }
  }
  return true;
}

// Builds the app-bar context tree and installs/replaces it as a window
// overlay.  App bars (`app.json#appBar`) are not routes: the SDK attaches them
// through `SkylineGlobal.runtime.attachAppBar`, and Dart's
// `PageStackController.createAppBar` puts the widget into a full-screen
// OverlayEntry.  Re-materialising on every app-bar batch reproduces the SDK's
// setData/animated-style updates (the overlay entry is replaced).
bool MaterializeAppBar(RuntimeHolder* holder, const RuntimeCallbacks& cb) {
  if (g_page == nullptr || g_page->appbar_root_id == 0) return false;
  DomNode* root = FindNode(g_page->appbar_root_id);
  if (root == nullptr) return false;
  auto* createAppBar = cb.create_app_bar;
  if (createAppBar == nullptr || cb.new_yg_node == nullptr ||
      cb.new_yg_connector == nullptr || cb.new_text == nullptr ||
      cb.new_text_span == nullptr || cb.new_decorated_box == nullptr ||
      cb.new_opacity == nullptr) {
    SKY_LOG(kWarning, kLogRuntime, "app bar: callbacks not registered");
    return false;
  }
  ResolveStyles(root, nullptr);
  ComputeInlineWhitespace(root);
  ClearSliverLayoutMarks();
  // Release the previous overlay build's widget handles; the app-bar tree is
  // not part of the page route, so no page rebuild resets it.
  {
    std::unordered_set<DomNode*> empty;
    ResetNodeHandlesSkipping(root, true, empty);
  }
  const MediaEnvironment media = SharedMedia();
  const float viewport_w = media.LayoutWidth();
  const float viewport_h = media.LayoutHeight();
  PrepareLayoutBuffers(root);
  MeasureNode(root, viewport_w, true, viewport_h, true);
  root->measured_w = viewport_w;
  root->measured_h = viewport_h;
  std::vector<NodeMetric> metrics;
  LayoutNode(root, 0.0f, 0.0f, viewport_w, viewport_h, media, &metrics);
  WriteLayoutMetrics(metrics);

  ResetDeferredFixedNodes();
  g_fixed_root_node = root;
  g_collect_fixed_nodes = true;
  Dart_Handle widget = BuildWidget(root, cb, true);
  g_collect_fixed_nodes = false;
  ResetDeferredFixedNodes();
  if (widget == nullptr || Dart_IsError(widget)) {
    SKY_LOG(kWarning, kLogRuntime, "app bar: build failed");
    return false;
  }
  DeletePersistent(&g_page->appbar_widget);
  g_page->appbar_widget = Dart_NewPersistentHandle(widget);
  createAppBar(widget);
  PublishNodeRects();
  SKY_LOG(kInfo, kLogRuntime, "app bar -> CreateAppBar (root=%u, %gx%g)",
          g_page->appbar_root_id, static_cast<double>(viewport_w),
          static_cast<double>(viewport_h));
  return true;
}

// Synthetic keyboard input: append/delete text on the focused node and push
// the change through the normal fine-grained update path.
// Scrolls a materialized scroll view to `top` (UI thread).  Used by the
// DevTools `scroll-into-view` bridge once the appservice component property
// changes.
void ScrollNodeTo(uint32_t node_id, double top) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || g_page->holder == nullptr) return;
  DomNode* node = FindNode(node_id);
  if (node == nullptr || HandlesOf(node).scroll_view_p == nullptr) {
    SKY_LOG(kDebug, kLogRuntime, "scrollNodeTo #%u: %s", node_id,
            node == nullptr ? "no node" : "no scroll widget");
    return;
  }
  auto* update = PageCallbacks().scroll_view_update_scroll_top;
  if (update == nullptr) return;
  // Persist the requested offset: a following rebuild recreates the scroll
  // widget from `scrollTop`, and without this the page snapped back to the
  // top whenever the appservice batched a class/style update after the jump.
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%g", top);
  node->attrs.Set("scroll-top", buffer);
  SKY_LOG(kDebug, kLogRuntime, "scrollNodeTo #%u -> %g", node_id, top);
  update(Dart_HandleFromPersistent(HandlesOf(node).scroll_view_p), top);
  // The native scroll callback may not fire for a programmatic jump on every
  // host; republish the viewport rects here as well.
  PublishNodeRects();
}

// Scrolls a materialized scroll view until the target YGNode is visible.  The
// base library's scroll-view `scroll-into-view` property resolves the target
// element and calls this on the adapter scroll view; the Dart widget handles
// both axes and the center/start/end alignment policy.
void ScrollIntoView(uint32_t scroll_node_id, uint32_t target_node_id,
                    bool within_extent, bool animated, double offset,
                    uint8_t alignment) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || g_page->holder == nullptr) return;
  DomNode* scroll = FindNode(scroll_node_id);
  DomNode* target = FindNode(target_node_id);
  if (scroll == nullptr || target == nullptr ||
      HandlesOf(scroll).scroll_view_p == nullptr ||
      HandlesOf(target).yoga_node_p == nullptr) {
    SKY_LOG(kDebug, kLogRuntime,
            "scrollIntoView scroll=#%u target=#%u missing widget",
            scroll_node_id, target_node_id);
    return;
  }
  auto* update = PageCallbacks().scroll_view_update_scroll_into_view;
  if (update == nullptr) return;
  SKY_LOG(kDebug, kLogRuntime,
          "scrollIntoView scroll=#%u target=#%u within=%d animated=%d "
          "offset=%g align=%u",
          scroll_node_id, target_node_id, within_extent ? 1 : 0,
          animated ? 1 : 0, offset, static_cast<unsigned>(alignment));
  update(Dart_HandleFromPersistent(HandlesOf(scroll).scroll_view_p),
         Dart_HandleFromPersistent(HandlesOf(target).yoga_node_p),
         within_extent ? 1 : 0, animated ? 1 : 0, static_cast<float>(offset),
         alignment);
}

void HandleKeyInput(RuntimeHolder* holder, int32_t kind, uint32_t logical,
                    const std::string& text) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || kind == 1 /* key up */) return;
  DomNode* input = FindNode(g_page->input.focused_input_id);
  if (input == nullptr) {
    SKY_LOG(kDebug, kLogRuntime,
            "key event ignored: no focused input (kind=%d logical=%u)",
            static_cast<int>(kind), logical);
    return;
  }
  NodeInput& state = InputOf(input);
  ClampInputState(input);
  int start = state.selection_start;
  int end = state.selection_end;
  if (start > end) std::swap(start, end);
  if (start == end) start = end = state.cursor;
  const bool has_selection = start != end;
  const int length = Utf8CodepointCount(input->text);
  auto erase_selection = [&]() {
    if (has_selection) {
      Utf8Erase(&input->text, start, end);
      state.cursor = start;
    }
  };

  bool changed = false;
  bool handled = true;
  switch (logical) {
    case 0x00000008u:  // backspace
      if (has_selection) {
        erase_selection();
        changed = true;
      } else if (state.cursor > 0) {
        Utf8Erase(&input->text, state.cursor - 1, state.cursor);
        state.cursor--;
        changed = true;
      }
      break;
    case 46u:  // delete
      if (has_selection) {
        erase_selection();
        changed = true;
      } else if (state.cursor < length) {
        Utf8Erase(&input->text, state.cursor, state.cursor + 1);
        changed = true;
      }
      break;
    case 37u:  // left
      state.cursor = has_selection ? start : std::max(0, start - 1);
      changed = true;
      break;
    case 38u:  // up: move to the start of the value
      state.cursor = 0;
      changed = true;
      break;
    case 39u:  // right
      state.cursor = has_selection ? end : std::min(length, end + 1);
      changed = true;
      break;
    case 40u:  // down: move to the end of the value
      state.cursor = length;
      changed = true;
      break;
    case 36u:  // home
      state.cursor = 0;
      changed = true;
      break;
    case 35u:  // end
      state.cursor = length;
      changed = true;
      break;
    case 13u:  // enter
      if (!state.hold_keyboard) {
        if (HandlesOf(input).input_widget_p != nullptr &&
            g_page->holder != nullptr) {
          auto* focus = PageCallbacks().input_focus;
          if (focus != nullptr) {
            focus(Dart_HandleFromPersistent(HandlesOf(input).input_widget_p),
                  0);
          }
        }
        SKY_LOG(kDebug, kLogRuntime,
                "key input: id=%u confirm, InputHoldKeyboard hold=0",
                input->id);
        g_page->input.focused_input_id = 0;
        return;
      }
      changed = true;
      break;
    case 27u:  // escape
      g_page->input.focused_input_id = 0;
      return;
    default:
      if (!text.empty()) {
        erase_selection();
        const int position = state.cursor;
        Utf8Insert(&input->text, position, text);
        state.cursor = position + Utf8CodepointCount(text);
        state.composing = false;
        state.composition_base_text.clear();
        changed = true;
      } else {
        handled = false;
      }
      break;
  }
  if (!handled) return;
  CollapseInputSelection(input);
  ClampInputState(input);
  if (!changed) return;
  NotifyInputState(input);
  SKY_LOG(kDebug, kLogRuntime,
          "key input: id=%u value=\"%s\" cursor=%d selection=[%d,%d]",
          input->id, input->text.c_str(), state.cursor, state.selection_start,
          state.selection_end);
  FlushAppServicePage(holder, false);
}

}  // namespace appservice
