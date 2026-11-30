// Style baselines, page rebuilds and transitions.  Targeted (in-place)
// updates live in appservice_update_targeted.cc.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_update.hh"

namespace appservice {

void DebugDumpNode(const DomNode* node, int depth) {
  if (node == nullptr) return;
  std::string dump_text;
  if (node->tag == "text") {
    dump_text = NodeNormalizedText(node);
    for (char& c : dump_text) {
      if (c == '\n' || c == '\r') c = ' ';
    }
  }
  SKY_LOG(kDebug, kLogOps,
          "%*s#%u tag=%s name=%s classes=%zu style(w=%g h=%g pctw=%g pcth=%g "
          "pad=%g,%g,%g,%g margin=%g,%g,%g,%g row=%d justify=%d align=%d "
          "bg=%08x border=%g font=%g) measured=%gx%g address=0x%lx text=\"%s\"",
          depth * 2, "", node->id, node->tag.c_str(), node->name.c_str(),
          node->classes.size(), static_cast<double>(node->style.width),
          static_cast<double>(node->style.height),
          static_cast<double>(node->style.width_percent),
          static_cast<double>(node->style.height_percent),
          static_cast<double>(node->style.padding[0]),
          static_cast<double>(node->style.padding[1]),
          static_cast<double>(node->style.padding[2]),
          static_cast<double>(node->style.padding[3]),
          static_cast<double>(node->style.margin[0]),
          static_cast<double>(node->style.margin[1]),
          static_cast<double>(node->style.margin[2]),
          static_cast<double>(node->style.margin[3]), node->style.row,
          node->style.justify, node->style.align,
          node->style.has_background ? node->style.background : 0u,
          static_cast<double>(node->style.border_width), node->style.font_size,
          static_cast<double>(node->measured_w),
          static_cast<double>(node->measured_h),
          static_cast<long>(node->address), dump_text.c_str());
  for (const DomNode* child : node->children) {
    if (child->released) continue;
    DebugDumpNode(child, depth + 1);
  }
}

void RecordStyleBaseline(DomNode* node) {
  if (node == nullptr) return;
  StyleBaseline& baseline = g_page->baselines[node->id];
  baseline.style = node->style;
  if (node->tag == "text") baseline.text = NodeNormalizedText(node);
  for (DomNode* child : node->children) RecordStyleBaseline(child);
}

bool IsStructuralOpKind(const char* kind) {  return std::strcmp(kind, "createElement") == 0 ||
         std::strcmp(kind, "appendChild") == 0 ||
         std::strcmp(kind, "insertBefore") == 0 ||
         std::strcmp(kind, "removeChild") == 0 ||
         std::strcmp(kind, "replaceChild") == 0 ||
         std::strcmp(kind, "splice") == 0 ||
         std::strcmp(kind, "setScrollTop") == 0 ||
         std::strcmp(kind, "release") == 0;
}

// Rebuilding the page while a swiper drag/animation is in flight replaces the
// Swiper widget mid-gesture, which resets its page and can leave the swiper
// painter blank.  Image responses and setData batches arrive continuously on
// this page, so defer those rebuilds until the swiper reports scroll end.
namespace {
bool g_swiper_gesture_active = false;
bool g_rebuild_after_gesture = false;
}  // namespace

void SetSwiperGestureActive(bool active) {
  g_swiper_gesture_active = active;
  if (active || !g_rebuild_after_gesture) return;
  g_rebuild_after_gesture = false;
  RuntimeHolder* holder = g_page != nullptr ? g_page->holder : nullptr;
  if (holder == nullptr) return;
  auto runner = UiTaskRunner();
  if (!runner) return;
  // Let SwiperOnChange update the node's `current` attribute before the
  // rebuilt Swiper reads its initial page.
  runner->PostDelayedTask(
      [holder]() {
        DartApiScope scope;
        RebuildAppServicePage(holder);
      },
      fml::TimeDelta::FromMilliseconds(120));
}

void RebuildAppServicePage(RuntimeHolder* holder) {
  SKY_DCHECK_UI_THREAD();
  if (g_swiper_gesture_active) {
    g_rebuild_after_gesture = true;
    return;
  }
  ClearTransitions();
  if (g_page == nullptr || g_page->root_node == nullptr ||
      g_page->root_connector == nullptr) {
    return;
  }
  DomNode* root = FindNode(g_page->root_id);
  if (root == nullptr) return;

  const RuntimeCallbacks& cb = CallbacksOf(holder);
  auto* updateChildren = cb.yg_connector_update_children;
  auto* markNeedsLayout = cb.mark_yg_node_needs_layout;
  if (cb.new_yg_node == nullptr || cb.new_yg_connector == nullptr ||
      cb.new_text == nullptr || cb.new_text_span == nullptr ||
      cb.new_decorated_box == nullptr || cb.new_opacity == nullptr ||
      updateChildren == nullptr) {
    SKY_LOG(kWarning, kLogRuntime, "appservice flush: callbacks missing");
    return;
  }

  ResolveStyles(root, nullptr);
  ComputeInlineWhitespace(root);
  ClearSliverLayoutMarks();
  const MediaEnvironment media = SharedMedia();
  const float viewport_w = media.LayoutWidth();
  const float viewport_h = media.LayoutHeight();
  // Only the page being rebuilt loses its materialized handles.  The node
  // table is shared with the routes kept alive under this one; resetting them
  // would drop the covered page's image registrations and its retained image
  // widgets would paint empty slots while a non-opaque transition reveals it.
  // Released nodes of this page are already detached from the root, so they
  // are excluded by walking the covered pages instead of the current root.
  std::unordered_set<DomNode*> covered;
  for (const auto& entry : g_page->page_stack) {
    CollectSubtreeNodes(FindNode(entry.root_id), &covered);
  }
  // The app-bar overlay lives outside the page route stack; keep its widget
  // handles (image downloads, text widgets) alive across page rebuilds.
  if (g_page->appbar_root_id != 0) {
    CollectSubtreeNodes(FindNode(g_page->appbar_root_id), &covered);
  }
  for (auto& entry : g_page->nodes) {
    if (covered.count(entry.second) != 0) continue;
    ResetNodeHandlesSkipping(entry.second, true, covered);
  }
  PrepareLayoutBuffers(root);
  MeasureNode(root, viewport_w, true, viewport_h, true);
  root->measured_w = viewport_w;
  root->measured_h = viewport_h;
  std::vector<NodeMetric> metrics;
  LayoutNode(root, 0.0f, 0.0f, viewport_w, viewport_h, media, &metrics);
  WriteLayoutMetrics(metrics);

  std::vector<Dart_Handle> widgets;
  ResetDeferredFixedNodes();
  g_fixed_root_node = root;
  g_collect_fixed_nodes = true;
  for (DomNode* child : root->children) {
    if (child->released || child->style.display_none) continue;
    if (DeferFixedChild(child)) continue;
    Dart_Handle widget = BuildWidget(child, cb, false);
    if (widget != nullptr && !Dart_IsError(widget)) widgets.push_back(widget);
  }
  for (size_t i = 0; i < g_deferred_fixed_nodes.size(); i++) {
    DomNode* fixed = g_deferred_fixed_nodes[i];
    if (fixed == nullptr || fixed->released || fixed->style.display_none) {
      continue;
    }
    std::vector<NodeMetric> fixed_metrics;
    fixed_metrics.push_back(NodeMetric{fixed, fixed->abs_x, fixed->abs_y,
                                       fixed->measured_w, fixed->measured_h});
    WriteLayoutMetrics(fixed_metrics);
    Dart_Handle widget = BuildWidget(fixed, cb, false);
    SKY_LOG(kDebug, kLogOps, "rebuild fixed #%u/%s widget=%s", fixed->id,
            fixed->name.c_str(),
            widget != nullptr && !Dart_IsError(widget) ? "ok" : "failed");
    if (widget != nullptr && !Dart_IsError(widget)) widgets.push_back(widget);
  }
  g_collect_fixed_nodes = false;
  ResetDeferredFixedNodes();
  Dart_Handle list = Dart_NewList(static_cast<intptr_t>(widgets.size()));
  for (size_t i = 0; i < widgets.size(); i++) {
    Dart_ListSetAt(list, static_cast<intptr_t>(i), widgets[i]);
  }
  Dart_Handle connector = Dart_HandleFromPersistent(g_page->root_connector);
  updateChildren(connector, 0, list);
  if (markNeedsLayout != nullptr) {
    for (Dart_Handle widget : widgets) markNeedsLayout(widget);
    Dart_Handle root_handle = Dart_HandleFromPersistent(g_page->root_node);
    markNeedsLayout(root_handle);
  }
  PublishNodeRects();
  RecordStyleBaseline(root);
  if (SKY_LOG_ENABLED(kDebug)) {
    DebugDumpNode(root, 0);
    for (const NodeMetric& metric : metrics) {
      SKY_LOG(kDebug, kLogOps, "rebuild metric #%u -> top=%g left=%g w=%g h=%g",
              metric.node->id, static_cast<double>(metric.y),
              static_cast<double>(metric.x), static_cast<double>(metric.w),
              static_cast<double>(metric.h));
    }
  }
  SKY_LOG(kDebug, kLogRuntime, "appservice flush: %zu children",
          widgets.size());
  if (widgets.empty()) {
    SKY_LOG(kDebug, kLogRuntime, "flush root=%u children=%zu connector=%p",
            g_page->root_id, root->children.size(),
            static_cast<void*>(g_page->root_connector));
    for (DomNode* child : root->children) {
      SKY_LOG(kDebug, kLogRuntime,
              "  child #%u tag=%s released=%d display_none=%d", child->id,
              child->tag.c_str(), child->released ? 1 : 0,
              child->style.display_none ? 1 : 0);
    }
  }
}

// Live-op batches that only need a rebuild because a style changed (e.g.
// `display:none` <-> `flex` for the A-Z bubble) are deferred briefly.  A quick
// tap flushes the press and release class updates milliseconds apart; merging
// them into one paint-only update avoids two full page rebuilds (each ~700 ms
// on the address-book page) and lets the selected highlight repaint at once.
// UI thread only.
int g_deferred_rebuild_generation = 0;
bool g_deferred_rebuild_pending = false;

void CancelDeferredRebuild() {
  g_deferred_rebuild_generation += 1;
  g_deferred_rebuild_pending = false;
}

void FlushAppServicePage(RuntimeHolder* holder, bool structural) {
  if (structural) {
    CancelDeferredRebuild();
    RebuildAppServicePage(holder);
    return;
  }
  if (ApplyTargetedUpdates(holder)) {
    CancelDeferredRebuild();
    return;
  }
  const int generation = ++g_deferred_rebuild_generation;
  g_deferred_rebuild_pending = true;
  auto runner = UiTaskRunner();
  if (!runner) {
    g_deferred_rebuild_pending = false;
    RebuildAppServicePage(holder);
    return;
  }
  runner->PostDelayedTask(
      [holder, generation]() {
        if (generation != g_deferred_rebuild_generation ||
            !g_deferred_rebuild_pending) {
          return;
        }
        if (Dart_CurrentIsolate() == nullptr && g_isolate == nullptr) {
          g_deferred_rebuild_pending = false;
          return;
        }
        DartApiScope scope;
        g_deferred_rebuild_pending = false;
        RebuildAppServicePage(holder);
      },
      fml::TimeDelta::FromMilliseconds(300));
}

// -- CSS transitions and animated styles ------------------------------------

double SteadyNowMs() {
  using clock = std::chrono::steady_clock;
  static const clock::time_point origin = clock::now();
  return std::chrono::duration<double, std::milli>(clock::now() - origin)
      .count();
}

double EaseTransition(int mode, double t) {
  if (t <= 0.0) return 0.0;
  if (t >= 1.0) return 1.0;
  switch (mode) {
    case 1:  // ease
      return t * t * (3.0 - 2.0 * t);
    case 2:  // ease-in
      return t * t;
    case 3:  // ease-out
      return 1.0 - (1.0 - t) * (1.0 - t);
    case 4:  // ease-in-out
      return t < 0.5 ? 2.0 * t * t : 1.0 - 2.0 * (1.0 - t) * (1.0 - t);
    default:
      return t;
  }
}

double LerpDouble(double a, double b, double t) { return a + (b - a) * t; }

uint32_t LerpColor(uint32_t a, uint32_t b, double t) {
  auto channel = [t](uint32_t x, uint32_t y, int shift) -> uint32_t {
    const double v = LerpDouble((x >> shift) & 0xFF, (y >> shift) & 0xFF, t);
    return static_cast<uint32_t>(std::lround(v)) & 0xFF;
  };
  return (channel(a, b, 24) << 24) | (channel(a, b, 16) << 16) |
         (channel(a, b, 8) << 8) | channel(a, b, 0);
}

uint32_t TransitionChangedMask(const AppStyle& before, const AppStyle& after,
                               uint32_t mask) {
  uint32_t changed = 0;
  if ((mask & kTransitionOpacity) != 0 &&
      std::fabs(before.opacity - after.opacity) > 0.001) {
    changed |= kTransitionOpacity;
  }
  if ((mask & kTransitionBackground) != 0 &&
      (before.has_background != after.has_background ||
       before.background != after.background)) {
    changed |= kTransitionBackground;
  }
  if ((mask & kTransitionColor) != 0 && before.color != after.color) {
    changed |= kTransitionColor;
  }
  if ((mask & kTransitionBorderColor) != 0 &&
      BorderSidesChanged(before, after)) {
    changed |= kTransitionBorderColor;
  }
  if ((mask & kTransitionTransform) != 0 &&
      (before.has_transform != after.has_transform ||
       std::memcmp(before.transform, after.transform,
                   sizeof(before.transform)) != 0)) {
    changed |= kTransitionTransform;
  }
  return changed;
}

void ResetTransitionProperties(AppStyle* style, const AppStyle& from,
                              uint32_t mask) {
  if ((mask & kTransitionOpacity) != 0) style->opacity = from.opacity;
  if ((mask & kTransitionBackground) != 0) {
    style->has_background = from.has_background;
    style->background = from.background;
  }
  if ((mask & kTransitionColor) != 0) style->color = from.color;
  if ((mask & kTransitionBorderColor) != 0) {
    style->border_color = from.border_color;
    style->border_width = from.border_width;
    for (int side = 0; side < 4; side++) {
      style->side_border_width[side] = EffectiveBorderWidth(from, side);
      style->side_border_color[side] = EffectiveBorderColor(from, side);
      style->side_border_color_set[side] = true;
    }
  }
  if ((mask & kTransitionTransform) != 0) {
    style->has_transform = from.has_transform;
    std::memcpy(style->transform, from.transform, sizeof(style->transform));
  }
}

AppStyle InterpolateTransition(const ActiveTransition& transition, double t) {
  AppStyle style = transition.to;
  const AppStyle& from = transition.from;
  const AppStyle& to = transition.to;
  const uint32_t mask = transition.mask;
  if ((mask & kTransitionOpacity) != 0) {
    style.opacity = LerpDouble(from.opacity, to.opacity, t);
  }
  if ((mask & kTransitionBackground) != 0) {
    style.has_background = from.has_background || to.has_background;
    style.background = LerpColor(from.background, to.background, t);
  }
  if ((mask & kTransitionColor) != 0) {
    style.color = LerpColor(from.color, to.color, t);
  }
  if ((mask & kTransitionBorderColor) != 0) {
    style.border_color = LerpColor(from.border_color, to.border_color, t);
    style.border_width =
        static_cast<float>(LerpDouble(from.border_width, to.border_width, t));
    for (int side = 0; side < 4; side++) {
      style.side_border_width[side] = static_cast<float>(LerpDouble(
          EffectiveBorderWidth(from, side), EffectiveBorderWidth(to, side), t));
      style.side_border_color[side] =
          LerpColor(EffectiveBorderColor(from, side),
                    EffectiveBorderColor(to, side), t);
      style.side_border_color_set[side] = true;
    }
  }
  if ((mask & kTransitionTransform) != 0) {
    style.has_transform = from.has_transform || to.has_transform;
    for (int i = 0; i < 16; i++) {
      style.transform[i] = static_cast<float>(
          LerpDouble(from.transform[i], to.transform[i], t));
    }
  }
  return style;
}

void ScheduleTransitionTick(RuntimeHolder* holder);
void AdvanceTransitions(RuntimeHolder* holder);
void SchedulePendingAnimatedStyles(RuntimeHolder* holder);

void ClearTransitions() {
  if (g_page == nullptr) return;
  AnimationState& animation = g_page->animation;
  for (ActiveTransition& transition : animation.transitions) {
    if (transition.node != nullptr) {
      animation.overrides.erase(transition.node->id);
    }
  }
  animation.transitions.clear();
}

void StartTransitions(uint32_t root_id) {
  if (g_page == nullptr || root_id == 0) return;
  DomNode* root = FindNode(root_id);
  if (root == nullptr) return;
  ResolveStyles(root, nullptr);
  AnimationState& animation = g_page->animation;

  std::vector<DomNode*> pending;
  pending.push_back(root);
  while (!pending.empty()) {
    DomNode* node = pending.back();
    pending.pop_back();
    for (DomNode* child : node->children) {
      if (!child->released) pending.push_back(child);
    }
    const auto baseline = g_page->baselines.find(node->id);
    if (baseline == g_page->baselines.end() ||
        animation.overrides.count(node->id) != 0) {
      continue;
    }
    const AppStyle& before = baseline->second.style;
    const AppStyle& after = node->style;
    if (after.transition_duration <= 0.0 && after.transition_delay <= 0.0) {
      continue;
    }
    const uint32_t mask =
        TransitionChangedMask(before, after, after.transition_mask);
    if (mask == 0) continue;

    ActiveTransition transition;
    transition.node = node;
    transition.from = before;
    transition.to = after;
    transition.mask = mask;
    transition.start_ms = SteadyNowMs() + after.transition_delay;
    transition.duration_ms = std::max(1.0, after.transition_duration);
    transition.easing = after.transition_easing;
    AppStyle& override_style = animation.overrides[node->id];
    override_style = after;
    ResetTransitionProperties(&override_style, before, mask);
    animation.transitions.push_back(transition);
    SKY_LOG(kDebug, kLogRuntime,
            "transition #%u start: mask=0x%x duration=%gms delay=%gms",
            node->id, mask, after.transition_duration, after.transition_delay);
  }
  if (!animation.transitions.empty() && g_page->holder != nullptr) {
    ScheduleTransitionTick(g_page->holder);
  }
}

void ScheduleTransitionTick(RuntimeHolder* holder) {
  if (g_page == nullptr || g_page->animation.transitions.empty()) return;
  auto runner = UiTaskRunner();
  if (!runner) return;
  runner->PostDelayedTask(
      [holder]() {
        if (Dart_CurrentIsolate() == nullptr && g_isolate == nullptr) return;
        DartApiScope scope;
        AdvanceTransitions(holder);
      },
      fml::TimeDelta::FromMilliseconds(16));
}

void AdvanceTransitions(RuntimeHolder* holder) {
  if (g_page == nullptr || g_page->animation.transitions.empty()) return;
  AnimationState& animation = g_page->animation;
  const double now = SteadyNowMs();
  bool pending_animation = false;
  bool applied = false;
  std::vector<DomNode*> finished;
  for (ActiveTransition& transition : animation.transitions) {
    if (transition.node == nullptr || transition.node->released) {
      finished.push_back(transition.node);
      continue;
    }
    if (now < transition.start_ms) {
      pending_animation = true;
      continue;
    }
    double raw = (now - transition.start_ms) / transition.duration_ms;
    if (raw < 0.0) raw = 0.0;
    if (raw > 1.0) raw = 1.0;
    const double eased = EaseTransition(transition.easing, raw);
    const AppStyle& override_style = animation.overrides[transition.node->id] =
        InterpolateTransition(transition, eased);
    applied = true;
    SKY_LOG(kDebug, kLogRuntime,
            "transition #%u t=%.3f opacity=%.3f background=%08x",
            transition.node->id, raw, override_style.opacity,
            override_style.has_background ? override_style.background : 0u);
    if (raw >= 1.0) {
      finished.push_back(transition.node);
    } else {
      pending_animation = true;
    }
  }
  if (applied) FlushAppServicePage(holder, false);
  if (!finished.empty() && !animation.transitions.empty()) {
    for (DomNode* node : finished) {
      if (node != nullptr) animation.overrides.erase(node->id);
    }
    animation.transitions.erase(
        std::remove_if(animation.transitions.begin(),
                       animation.transitions.end(),
                       [&finished](const ActiveTransition& transition) {
                         return std::find(finished.begin(), finished.end(),
                                          transition.node) != finished.end();
                       }),
        animation.transitions.end());
    for (DomNode* node : finished) {
      if (node != nullptr && !node->released) {
        SKY_LOG(kDebug, kLogRuntime, "transition #%u done", node->id);
      }
    }
    FlushAppServicePage(holder, false);
  }
  if (pending_animation) ScheduleTransitionTick(holder);
}

void SchedulePendingAnimatedStyles(RuntimeHolder* holder) {
  if (g_page == nullptr || holder == nullptr) return;
  auto runner = UiTaskRunner();
  if (!runner) return;
  AnimationState& animation = g_page->animation;
  for (size_t i = animation.scheduled; i < animation.styles.size(); i++) {
    const PendingAnimatedStyle entry = animation.styles[i];
    runner->PostDelayedTask(
        [holder, entry]() {
          if (g_page == nullptr) return;
          if (Dart_CurrentIsolate() == nullptr && g_isolate == nullptr) return;
          DartApiScope scope;
          DomNode* node = FindNode(entry.node_id);
          if (node == nullptr || node->released) return;
          AppStyle style = node->style;
          ApplyDeclarations(&style, ParseDeclarations(entry.declarations),
                            SharedMedia());
          g_page->animation.overrides[node->id] = style;
          FlushAppServicePage(holder, false);
          SKY_LOG(kDebug, kLogRuntime, "animated style #%u at %dms: %s",
                  entry.node_id, entry.at_ms, entry.declarations.c_str());
        },
        fml::TimeDelta::FromMilliseconds(std::max(0, entry.at_ms)));
    SKY_LOG(kDebug, kLogRuntime, "animated style scheduled: #%u in %dms",
            entry.node_id, entry.at_ms);
  }
  animation.scheduled = animation.styles.size();
}

}  // namespace appservice

