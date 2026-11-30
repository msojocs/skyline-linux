// Scroll/swiper/picker/refresher/intersection/selection callbacks.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_gesture.hh"

namespace appservice {


// -- widget materialization --------------------------------------------------

// Yoga metrics are written before widget construction, so allocate every
// node's 9-float buffer up front and register the stable data pointer.
// Native scroll callbacks.  The static page does not need content-size
// estimation or scroll notifications yet, but `newScrollView` calls
// `asFunction()` on every pointer unconditionally, so they must be valid.
const char kScrollVerticalTag[] = "skyline-scroll-vertical";
const char kScrollHorizontalTag[] = "skyline-scroll-horizontal";
const char kSwiperHorizontalTag[] = "skyline-swiper-horizontal";
const char kSwiperVerticalTag[] = "skyline-swiper-vertical";

// GestureType.kVerticalDrag == 6, kHorizontalDrag == 7 in package:skyline.
// The handler id is the node id, so `ShouldGestureResponse(handler_id)` can
// look the node up and the JS gesture-handler proxy (host node viewTag) can
// find its `shouldResponseOnMove` worklet.
NativeGestureRecognizerNative MakeScrollGestureRecognizer(uint32_t handler_id,
                                                          bool horizontal) {
  return NativeGestureRecognizerNative{
      handler_id, horizontal ? 7u : 6u,
      horizontal ? kScrollHorizontalTag : kScrollVerticalTag, nullptr, 0u};
}

NativeGestureRecognizerNative MakeSwiperGestureRecognizer(uint32_t handler_id,
                                                          bool vertical) {
  return NativeGestureRecognizerNative{
      handler_id, vertical ? 6u : 7u,
      vertical ? kSwiperVerticalTag : kSwiperHorizontalTag, nullptr, 0u};
}

extern "C" double ScrollNoopContentSize(intptr_t, int32_t, int32_t, double,
                                       double) {
  return std::nan("");
}

// The node id registered for a widget callback's `ptr` (0 when unknown).
uint32_t WidgetNodeId(
    std::unordered_map<intptr_t, uint32_t> CallbackTargets::*ids,
    intptr_t ptr) {
  if (g_page == nullptr) return 0;
  const auto& map = g_page->targets.*ids;
  const auto found = map.find(ptr);
  return found == map.end() ? 0 : found->second;
}

// Shared scroll-report path.  Updates the persisted `scrollTop` so a following
// rebuild (the address-book highlight calls setData on every scroll) keeps the
// list at the user's position, then forwards the event to the addon when one
// is installed.
void DispatchScrollEvent(intptr_t ptr, int32_t phase, double top, double left,
                         double width, double height, double dx, double dy,
                         uint8_t drag, double velocity) {
  if (SKY_LOG_ENABLED(kDebug)) {
    if (phase == kScrollPhaseScroll) {
      SKY_LOG(kDebug, kLogRuntime,
              "scroll: top=%g left=%g delta=(%g,%g) drag=%u velocity=%g", top,
              left, dx, dy, static_cast<unsigned>(drag), velocity);
    } else {
      SKY_LOG(kDebug, kLogRuntime,
              "scroll start/end: top=%g left=%g size=%gx%g drag=%u", top, left,
              width, height, static_cast<unsigned>(drag));
    }
  }
  const uint32_t node_id = WidgetNodeId(&CallbackTargets::scroll_views, ptr);
  if (node_id != 0 && g_page != nullptr) {
    DomNode* node = FindNode(node_id);
    if (node != nullptr && !node->released) {
      char buffer[64];
      std::snprintf(buffer, sizeof(buffer), "%g", top);
      node->attrs.Set("scroll-top", buffer);
      std::snprintf(buffer, sizeof(buffer), "%g", left);
      node->attrs.Set("scroll-left", buffer);
      // Content extents: the edge check in ShouldGestureResponse compares
      // scrollTop + viewport against these (they are the ScrollEvent's
      // scrollWidth/scrollHeight arguments, not the viewport size).
      std::snprintf(buffer, sizeof(buffer), "%g", width);
      node->attrs.Set("scroll-width", buffer);
      std::snprintf(buffer, sizeof(buffer), "%g", height);
      node->attrs.Set("scroll-height", buffer);
      // Published rects are viewport coordinates; republish so hit testing and
      // selector queries follow the scroll (grid cards must stay tappable).
      PublishNodeRects();
    }
  }
  SkylineScrollEventSink sink = SharedState().scroll_sink.load();
  if (sink != nullptr) {
    sink(node_id, phase, top, left, width, height, dx, dy, drag, velocity);
  }
}

extern "C" void ScrollStartEvent(intptr_t ptr, double top, double left,
                                 double width, double height, uint8_t drag) {
  DispatchScrollEvent(ptr, kScrollPhaseStart, top, left, width, height, 0.0,
                      0.0, drag, 0.0);
}
extern "C" void ScrollEndEvent(intptr_t ptr, double top, double left,
                               double width, double height, uint8_t drag) {
  DispatchScrollEvent(ptr, kScrollPhaseEnd, top, left, width, height, 0.0, 0.0,
                      drag, 0.0);
}
extern "C" void ScrollEvent(intptr_t ptr, double top, double left, double width,
                            double height, double dx, double dy, uint8_t drag,
                            double velocity) {
  DispatchScrollEvent(ptr, kScrollPhaseScroll, top, left, width, height, dx, dy,
                      drag, velocity);
}
extern "C" void ScrollNoopPtr(intptr_t) {}

// Register the native callbacks through the `ScrollViewUpdateOnScroll*` FFI
// entry points.  NewScrollView already accepts the same pointers, but the
// appservice pipeline updates scroll callbacks after creation; wiring both
// paths keeps the contracts in sync and matches the official renderer.
void InstallScrollCallbacks(DomNode* node) {
  if (node == nullptr || HandlesOf(node).scroll_view_p == nullptr ||
      g_page == nullptr || g_page->holder == nullptr) {
    return;
  }
  g_page->targets.scroll_views[node->address] = node->id;
  const RuntimeCallbacks& cb = PageCallbacks();
  Dart_Handle handle = Dart_HandleFromPersistent(HandlesOf(node).scroll_view_p);
  bool start = false;
  bool scroll = false;
  bool end = false;
  if (cb.scroll_view_update_on_scroll_start != nullptr) {
    cb.scroll_view_update_on_scroll_start(
        handle, reinterpret_cast<void*>(&ScrollStartEvent));
    start = true;
  }
  if (cb.scroll_view_update_on_scroll != nullptr) {
    cb.scroll_view_update_on_scroll(handle,
                                    reinterpret_cast<void*>(&ScrollEvent));
    scroll = true;
  }
  if (cb.scroll_view_update_on_scroll_end != nullptr) {
    cb.scroll_view_update_on_scroll_end(
        handle, reinterpret_cast<void*>(&ScrollEndEvent));
    end = true;
  }
  SKY_LOG(kDebug, kLogRuntime,
          "scroll callbacks installed #%u (start=%d scroll=%d end=%d)",
          node->id, start ? 1 : 0, scroll ? 1 : 0, end ? 1 : 0);
}

// -- swiper / picker-view / input native widget channel ----------------------

void EmitWidgetEvent(uint32_t node_id, int32_t kind, double value,
                     double extra, uint8_t flag) {
  SkylineWidgetEventSink sink = SharedState().widget_sink.load();
  if (sink != nullptr) sink(node_id, kind, value, extra, flag);
}

extern "C" void SwiperOnChange(intptr_t ptr, uint32_t page, uint8_t reason) {
  const uint32_t id = WidgetNodeId(&CallbackTargets::swipers, ptr);
  SKY_LOG(kDebug, kLogRuntime, "swiper change: id=%u page=%u reason=%u", id,
          page, static_cast<unsigned>(reason));
  if (id != 0) {
    DomNode* node = FindNode(id);
    if (node != nullptr && !node->released) {
      char buffer[32];
      std::snprintf(buffer, sizeof(buffer), "%u", page);
      node->attrs.Set("current", buffer);
    }
  }
  EmitWidgetEvent(id, kWidgetSwiperChange, static_cast<double>(page),
                  static_cast<double>(reason), 0);
}

extern "C" void SwiperOnScroll(intptr_t ptr, double translate_pixels,
                               uint8_t state, uint32_t current) {
  // 0/1 = drag start/update, 2 = settle.  Rebuilds are held until settle so an
  // image response cannot replace the Swiper while the user is swiping it.
  SetSwiperGestureActive(state != 2);
  const uint32_t id = WidgetNodeId(&CallbackTargets::swipers, ptr);
  SKY_LOG(kDebug, kLogRuntime,
          "swiper scroll: id=%u offset=%g state=%u current=%u", id,
          translate_pixels, static_cast<unsigned>(state), current);
  EmitWidgetEvent(id, kWidgetSwiperScroll, translate_pixels,
                  static_cast<double>(state),
                  static_cast<uint8_t>(current > 255 ? 255 : current));
}

extern "C" void PickerColumnOnChange(intptr_t ptr, int32_t index,
                                     int32_t reason) {
  const uint32_t id = WidgetNodeId(&CallbackTargets::picker_columns, ptr);
  SKY_LOG(kDebug, kLogRuntime, "picker change: id=%u index=%d reason=%d", id,
          index, reason);
  if (id != 0) {
    DomNode* node = FindNode(id);
    if (node != nullptr && !node->released) {
      char buffer[32];
      std::snprintf(buffer, sizeof(buffer), "%d", index);
      node->attrs.Set("value", buffer);
    }
  }
  EmitWidgetEvent(id, kWidgetPickerChange, static_cast<double>(index),
                  static_cast<double>(reason), 0);
}

extern "C" void PickerColumnOnStart(intptr_t ptr) {
  const uint32_t id = WidgetNodeId(&CallbackTargets::picker_columns, ptr);
  SKY_LOG(kDebug, kLogRuntime, "picker start: id=%u", id);
  EmitWidgetEvent(id, kWidgetPickerStart, 0.0, 0.0, 0);
}

extern "C" void PickerColumnOnEnd(intptr_t ptr) {
  const uint32_t id = WidgetNodeId(&CallbackTargets::picker_columns, ptr);
  SKY_LOG(kDebug, kLogRuntime, "picker end: id=%u", id);
  EmitWidgetEvent(id, kWidgetPickerEnd, 0.0, 0.0, 0);
}

void InstallSwiperCallbacks(DomNode* node) {
  if (node == nullptr || HandlesOf(node).swiper_p == nullptr ||
      g_page == nullptr || g_page->holder == nullptr) {
    return;
  }
  g_page->targets.swipers[node->address] = node->id;
  const RuntimeCallbacks& cb = PageCallbacks();
  Dart_Handle handle = Dart_HandleFromPersistent(HandlesOf(node).swiper_p);
  bool change = false;
  bool scroll = false;
  if (cb.swiper_update_on_change != nullptr) {
    cb.swiper_update_on_change(handle,
                               reinterpret_cast<void*>(&SwiperOnChange));
    change = true;
  }
  if (cb.swiper_update_on_scroll != nullptr) {
    cb.swiper_update_on_scroll(handle,
                               reinterpret_cast<void*>(&SwiperOnScroll));
    scroll = true;
  }
  SKY_LOG(kDebug, kLogRuntime,
          "swiper callbacks installed #%u (onChange=%d onScroll=%d)", node->id,
          change ? 1 : 0, scroll ? 1 : 0);
}

void InstallPickerColumnCallbacks(DomNode* node) {
  if (node == nullptr || HandlesOf(node).picker_column_p == nullptr ||
      g_page == nullptr || g_page->holder == nullptr) {
    return;
  }
  g_page->targets.picker_columns[node->address] = node->id;
  const RuntimeCallbacks& cb = PageCallbacks();
  Dart_Handle handle =
      Dart_HandleFromPersistent(HandlesOf(node).picker_column_p);
  bool change = false;
  bool start = false;
  bool end = false;
  if (cb.picker_view_column_update_on_change != nullptr) {
    cb.picker_view_column_update_on_change(
        handle, reinterpret_cast<void*>(&PickerColumnOnChange));
    change = true;
  }
  if (cb.picker_view_column_update_on_start != nullptr) {
    cb.picker_view_column_update_on_start(
        handle, reinterpret_cast<void*>(&PickerColumnOnStart));
    start = true;
  }
  if (cb.picker_view_column_update_on_end != nullptr) {
    cb.picker_view_column_update_on_end(
        handle, reinterpret_cast<void*>(&PickerColumnOnEnd));
    end = true;
  }
  SKY_LOG(kDebug, kLogRuntime,
          "picker callbacks installed #%u (onChange=%d onStart=%d onEnd=%d)",
          node->id, change ? 1 : 0, start ? 1 : 0, end ? 1 : 0);
}

// UI-thread programmatic updates.  These run on the engine UI task runner
// (exported wrappers below hop there from the addon thread).

void AnimateSwiperTo(uint32_t node_id, uint32_t page, bool animated) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || g_page->holder == nullptr) return;
  DomNode* node = FindNode(node_id);
  if (node == nullptr || HandlesOf(node).swiper_p == nullptr) return;
  // Flutter asserts `duration > Duration.zero` inside DrivenScrollActivity;
  // `<swiper duration="0">` must therefore be a jump, not an animation.
  const bool use_animation =
      animated && node->attrs.Number("duration", 500.0) > 0.0;
  const RuntimeCallbacks& cb = PageCallbacks();
  auto* callback =
      use_animation ? cb.swiper_animate_to_page : cb.swiper_jump_to_page;
  if (callback == nullptr) return;
  callback(Dart_HandleFromPersistent(HandlesOf(node).swiper_p), page);
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%u", page);
  node->attrs.Set("current", buffer);
  SKY_LOG(kDebug, kLogRuntime, "swiperTo #%u page=%u animated=%d", node_id,
          page, use_animation ? 1 : 0);
}

void SetPickerColumnCurrent(uint32_t node_id, uint32_t current) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || g_page->holder == nullptr) return;
  DomNode* node = FindNode(node_id);
  if (node == nullptr || HandlesOf(node).picker_column_p == nullptr) return;
  auto* callback = PageCallbacks().picker_view_column_update_current;
  if (callback == nullptr) return;
  callback(Dart_HandleFromPersistent(HandlesOf(node).picker_column_p), current);
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%u", current);
  node->attrs.Set("value", buffer);
  SKY_LOG(kDebug, kLogRuntime, "pickerTo #%u current=%u", node_id, current);
}

void SetInputFocus(uint32_t node_id, bool focus) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || g_page->holder == nullptr) return;
  DomNode* node = FindNode(node_id);
  if (node == nullptr) return;
  if (focus) {
    g_page->input.focused_input_id = node_id;
  } else if (g_page->input.focused_input_id == node_id) {
    g_page->input.focused_input_id = 0;
  }
  if (HandlesOf(node).input_widget_p == nullptr) {
    SKY_LOG(kDebug, kLogRuntime, "input %s #%u: no input widget",
            focus ? "focus" : "blur", node_id);
    return;
  }
  const RuntimeCallbacks& cb = PageCallbacks();
  auto* callback = focus ? cb.input_focus_manually : cb.input_blur_manually;
  if (callback == nullptr) return;
  callback(Dart_HandleFromPersistent(HandlesOf(node).input_widget_p));
  SKY_LOG(kDebug, kLogRuntime, "Input%sManually: id=%u",
          focus ? "Focus" : "Blur", node_id);
  EmitWidgetEvent(node_id, focus ? kWidgetInputFocus : kWidgetInputBlur, 0.0,
                  0.0, 0);
}

// -- refresher callbacks -----------------------------------------------------

extern "C" void RefresherPulling(intptr_t ptr, double dy) {
  const uint32_t id = WidgetNodeId(&CallbackTargets::scroll_views, ptr);
  SKY_LOG(kDebug, kLogRuntime, "refresher pulling: id=%u dy=%g", id, dy);
  EmitWidgetEvent(id, kWidgetRefresherPulling, dy, 0.0, 0);
}
extern "C" void RefresherWillRefresh(intptr_t ptr, double dy) {
  const uint32_t id = WidgetNodeId(&CallbackTargets::scroll_views, ptr);
  SKY_LOG(kDebug, kLogRuntime, "refresher willRefresh: id=%u dy=%g", id, dy);
  EmitWidgetEvent(id, kWidgetRefresherWillRefresh, dy, 0.0, 0);
}
extern "C" void RefresherRefresh(intptr_t ptr, double dy) {
  const uint32_t id = WidgetNodeId(&CallbackTargets::scroll_views, ptr);
  SKY_LOG(kDebug, kLogRuntime, "refresher refresh: id=%u dy=%g", id, dy);
  EmitWidgetEvent(id, kWidgetRefresherRefresh, dy, 0.0, 0);
}
extern "C" void RefresherRestore(intptr_t ptr, double dy) {
  const uint32_t id = WidgetNodeId(&CallbackTargets::scroll_views, ptr);
  SKY_LOG(kDebug, kLogRuntime, "refresher restore: id=%u dy=%g", id, dy);
  EmitWidgetEvent(id, kWidgetRefresherRestore, dy, 0.0, 0);
}
extern "C" void RefresherAbort(intptr_t ptr, double dy) {
  const uint32_t id = WidgetNodeId(&CallbackTargets::scroll_views, ptr);
  SKY_LOG(kDebug, kLogRuntime, "refresher abort: id=%u dy=%g", id, dy);
  EmitWidgetEvent(id, kWidgetRefresherAbort, dy, 0.0, 0);
}
extern "C" void RefresherStatusChange(intptr_t ptr, int32_t mode, double yy) {
  const uint32_t id = WidgetNodeId(&CallbackTargets::scroll_views, ptr);
  SKY_LOG(kDebug, kLogRuntime, "refresher status: id=%u mode=%d dy=%g", id,
          mode, yy);
  EmitWidgetEvent(id, kWidgetRefresherStatus, static_cast<double>(mode), yy, 0);
}

void SetRefresherTriggered(uint32_t node_id, bool open, bool two_level) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || g_page->holder == nullptr) return;
  DomNode* node = FindNode(node_id);
  if (node == nullptr || HandlesOf(node).scroll_view_p == nullptr) return;
  const RuntimeCallbacks& cb = PageCallbacks();
  auto* callback = two_level ? cb.scroll_view_request_refresher_two_level
                             : cb.scroll_view_request_refresher_refresh;
  if (callback == nullptr) return;
  Dart_Handle easing = Dart_NewStringFromCString("default");
  callback(Dart_HandleFromPersistent(HandlesOf(node).scroll_view_p),
           open ? 1 : 0, 300, easing);
  char buffer[16];
  std::snprintf(buffer, sizeof(buffer), "%d", open ? 1 : 0);
  node->attrs.Set("refresher-triggered", buffer);
  SKY_LOG(kInfo, kLogRuntime, "refresher trigger: id=%u open=%d twoLevel=%d",
          node_id, open ? 1 : 0, two_level ? 1 : 0);
}

// -- IntersectionObserver ----------------------------------------------------

void RegisterIntersectionObserver(uint32_t node_id, uint32_t unique_id,
                                  uint32_t root_node_id, double top,
                                  double right, double bottom, double left,
                                  std::vector<double> thresholds) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || g_page->holder == nullptr) return;
  DomNode* node = FindNode(node_id);
  if (node == nullptr || HandlesOf(node).yoga_node_p == nullptr) {
    SKY_LOG(kInfo, kLogRuntime, "intersection add: no yoga node #%u", node_id);
    return;
  }
  auto* callback = PageCallbacks().yg_node_add_intersection_observer;
  if (callback == nullptr) return;
  Dart_Handle yoga = Dart_HandleFromPersistent(HandlesOf(node).yoga_node_p);
  Dart_Handle root = Dart_Null();
  DomNode* root_node = root_node_id != 0 ? FindNode(root_node_id) : nullptr;
  if (root_node != nullptr && HandlesOf(root_node).yoga_node_p != nullptr) {
    root = Dart_HandleFromPersistent(HandlesOf(root_node).yoga_node_p);
  }
  Dart_Handle list = Dart_NewList(static_cast<intptr_t>(thresholds.size()));
  for (size_t i = 0; i < thresholds.size(); i++) {
    Dart_ListSetAt(list, static_cast<intptr_t>(i), Dart_NewDouble(thresholds[i]));
  }
  callback(yoga, unique_id, root, top, right, bottom, left, list);
  g_page->intersections.unique_nodes[unique_id] = node_id;
  g_page->intersections.node_observers[node_id].insert(unique_id);
  SKY_LOG(kInfo, kLogRuntime,
          "intersection add: node=#%u id=%u root=#%u thresholds=%zu", node_id,
          unique_id, root_node_id, thresholds.size());
}

void UnregisterIntersectionObserver(uint32_t node_id, uint32_t unique_id) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || g_page->holder == nullptr) return;
  DomNode* node = FindNode(node_id);
  auto* callback = PageCallbacks().yg_node_remove_intersection_observer;
  if (node != nullptr && HandlesOf(node).yoga_node_p != nullptr &&
      callback != nullptr) {
    callback(Dart_HandleFromPersistent(HandlesOf(node).yoga_node_p), unique_id);
  }
  g_page->intersections.unique_nodes.erase(unique_id);
  auto found = g_page->intersections.node_observers.find(node_id);
  if (found != g_page->intersections.node_observers.end()) {
    found->second.erase(unique_id);
    if (found->second.empty())
      g_page->intersections.node_observers.erase(found);
  }
  SKY_LOG(kInfo, kLogRuntime, "intersection remove: node=#%u id=%u", node_id,
          unique_id);
}

void EmitIntersection(uint32_t node_id, uint32_t unique_id, double b_top,
                      double b_right, double b_bottom, double b_left,
                      double i_top, double i_right, double i_bottom,
                      double i_left, double root_top, double root_right,
                      double root_bottom, double root_left, double ratio,
                      bool intersecting) {
  char buffer[1024];
  std::snprintf(
      buffer, sizeof(buffer),
      "{\"type\":\"intersection\",\"nodeId\":%u,\"uniqueId\":%u,"
      "\"boundingClientRect\":{\"top\":%.6g,\"right\":%.6g,\"bottom\":%.6g,"
      "\"left\":%.6g},\"intersectionRect\":{\"top\":%.6g,\"right\":%.6g,"
      "\"bottom\":%.6g,\"left\":%.6g},\"rootBounds\":{\"top\":%.6g,"
      "\"right\":%.6g,\"bottom\":%.6g,\"left\":%.6g},"
      "\"intersectionRatio\":%.6g,\"isIntersecting\":%s}",
      node_id, unique_id, b_top, b_right, b_bottom, b_left, i_top, i_right,
      i_bottom, i_left, root_top, root_right, root_bottom, root_left, ratio,
      intersecting ? "true" : "false");
  SKY_LOG(kDebug, kLogRuntime,
          "intersection trigger: node=#%u id=%u ratio=%g intersecting=%d",
          node_id, unique_id, ratio, intersecting ? 1 : 0);
  EmitJsonEvent(buffer);
}

void TriggerIntersectionForNode(uint32_t node_id, int32_t unique_id,
                                double b_top, double b_right, double b_bottom,
                                double b_left, double i_top, double i_right,
                                double i_bottom, double i_left, double root_top,
                                double root_right, double root_bottom,
                                double root_left, double ratio,
                                bool intersecting) {
  if (g_page == nullptr) return;
  auto found = g_page->intersections.node_observers.find(node_id);
  if (found == g_page->intersections.node_observers.end()) return;
  if (unique_id >= 0) {
    const uint32_t uid = static_cast<uint32_t>(unique_id);
    if (found->second.count(uid) != 0) {
      EmitIntersection(node_id, uid, b_top, b_right, b_bottom, b_left, i_top,
                       i_right, i_bottom, i_left, root_top, root_right,
                       root_bottom, root_left, ratio, intersecting);
    }
    return;
  }
  for (uint32_t uid : found->second) {
    EmitIntersection(node_id, uid, b_top, b_right, b_bottom, b_left, i_top,
                     i_right, i_bottom, i_left, root_top, root_right,
                     root_bottom, root_left, ratio, intersecting);
  }
}

// -- Selection ---------------------------------------------------------------

extern "C" void SelectionOnChangeCallback(intptr_t ptr, double left, double top,
                                          double right, double bottom,
                                          Dart_Handle selected) {
  const uint32_t id = WidgetNodeId(&CallbackTargets::selections, ptr);
  std::string text;
#ifdef SKYLINE_EMBEDDED
  if (selected != nullptr && Dart_IsString(selected)) {
    const char* utf8 = nullptr;
    if (!Dart_IsError(Dart_StringToCString(selected, &utf8)) &&
        utf8 != nullptr) {
      text = utf8;
    }
  }
#else
  (void)selected;
#endif
  SKY_LOG(kDebug, kLogRuntime,
          "selection change: id=%u rect=(%g,%g,%g,%g) text=\"%s\"", id, left,
          top, right, bottom, text.c_str());
  std::string json =
      "{\"type\":\"selection\",\"nodeId\":" + std::to_string(id) +
      ",\"left\":" + std::to_string(left) + ",\"top\":" + std::to_string(top) +
      ",\"right\":" + std::to_string(right) +
      ",\"bottom\":" + std::to_string(bottom) +
      ",\"selectedString\":\"" + JsonEscapeString(text) + "\"}";
  EmitJsonEvent(json);
}

void InstallSelectionCallbacks(DomNode* node) {
  if (node == nullptr || HandlesOf(node).selection_p == nullptr ||
      g_page == nullptr || g_page->holder == nullptr) {
    return;
  }
  g_page->targets.selections[node->address] = node->id;
  auto* callback = PageCallbacks().selection_update_on_selection_change;
  if (callback != nullptr) {
    callback(Dart_HandleFromPersistent(HandlesOf(node).selection_p),
             node->address,
             reinterpret_cast<void*>(&SelectionOnChangeCallback));
  }
  SKY_LOG(kInfo, kLogRuntime, "selection callbacks installed #%u", node->id);
}

void SetSelectionRange(uint32_t selection_id, uint32_t start_id,
                       int32_t start_offset, uint32_t end_id,
                       int32_t end_offset) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || g_page->holder == nullptr) return;
  DomNode* selection = FindNode(selection_id);
  DomNode* start = FindNode(start_id);
  DomNode* end = FindNode(end_id != 0 ? end_id : start_id);
  if (selection == nullptr || HandlesOf(selection).selection_p == nullptr ||
      start == nullptr || end == nullptr) {
    SKY_LOG(
        kWarning, kLogRuntime,
        "selection setRange: missing node (selection=#%u start=#%u end=#%u)",
        selection_id, start_id, end_id);
    return;
  }
  auto* callback = PageCallbacks().selection_set_range;
  if (callback == nullptr) return;
  callback(Dart_HandleFromPersistent(HandlesOf(selection).selection_p),
           start->address, start_offset, end->address, end_offset);
  SKY_LOG(kDebug, kLogRuntime,
          "selection setRange: selection=#%u start=#%u:%d end=#%u:%d",
          selection_id, start_id, start_offset, end_id != 0 ? end_id : start_id,
          end_offset);
}

// -- navigate-back interception ---------------------------------------------

namespace {
// Back interception per page id, mirrored into the Dart route config.  It can
// be set before the page's ops arrive, so it is not part of PageState.
std::unordered_map<int32_t, bool> g_navigate_back_interception;
}  // namespace

void SetPageNavigateBackInterception(int32_t page_id, bool enabled) {
  SKY_DCHECK_UI_THREAD();
  g_navigate_back_interception[page_id] = enabled;
  if (auto* callback = PageCallbacks().set_navigate_back_interception) {
    callback(page_id, enabled ? 1 : 0);
  }
  SKY_LOG(kInfo, kLogRuntime, "navigate back interception: page=%d enabled=%d",
          page_id, enabled ? 1 : 0);
}

void TriggerNavigateBackIntercept(int32_t page_id) {
  bool enabled = false;
  const auto found = g_navigate_back_interception.find(page_id);
  if (found != g_navigate_back_interception.end()) enabled = found->second;
  SKY_LOG(kInfo, kLogRuntime, "OnNavigateBackIntercept: page=%d enabled=%d",
          page_id, enabled ? 1 : 0);
  char buffer[256];
  std::snprintf(buffer, sizeof(buffer),
                "{\"type\":\"navigateBack\",\"pageId\":%d,\"enabled\":%s}",
                page_id, enabled ? "true" : "false");
  EmitJsonEvent(buffer);
}


}  // namespace appservice

