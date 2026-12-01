// Appservice operation stream replay: ApplyOperation dispatches each op to its
// family (DOM, input, widget, route, automation).  The input and automation
// families live in appservice_ops_input.cc / appservice_ops_automation.cc.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_ops.hh"

namespace appservice {

namespace {

// Programmatic widget updates after an attribute was set.  The native handles
// exist only after the widget has been materialized, so initial creation is
// unaffected.
void UpdateWidgetAttribute(DomNode* node, const std::string& name,
                           const rapidjson::Value& value) {
  if (node == nullptr || name.empty()) return;
  double number = 0.0;
  bool flag = false;
  if (value.IsNumber()) {
    number = value.GetDouble();
    flag = number != 0.0;
  } else if (value.IsBool()) {
    flag = value.GetBool();
    number = flag ? 1.0 : 0.0;
  } else if (value.IsString()) {
    const char* raw = value.GetString();
    number = std::atof(raw);
    flag = number != 0.0 || std::strcmp(raw, "true") == 0;
  } else {
    return;
  }
  const bool hero_attribute =
      name == "tag" || name == "key" || name == "on-frame" ||
      name == "transition-on-gesture" || name == "rect-tween-type" ||
      name == "shuttle-on-push" || name == "shuttle-on-pop";
  if (IsSwiperNode(node) && name == "current") {
    AnimateSwiperTo(node->id, static_cast<uint32_t>(std::max(0.0, number)),
                    node->attrs.Number("duration", 500.0) > 0.0 &&
                        node->attrs.Bool("scroll-with-animation", true));
  } else if (IsPickerViewColumnNode(node) &&
             (name == "value" || name == "current")) {
    SetPickerColumnCurrent(node->id,
                           static_cast<uint32_t>(std::max(0.0, number)));
  } else if (node->name == "input" && name == "focus") {
    SetInputFocus(node->id, flag);
  } else if (HandlesOf(node).scroll_view_p != nullptr &&
             name == "refresher-triggered") {
    SetRefresherTriggered(node->id, flag, false);
  } else if (HandlesOf(node).scroll_view_p != nullptr &&
             (name == "refresher-two-level-triggered" ||
              name == "two-level-triggered")) {
    SetRefresherTriggered(node->id, flag, true);
  } else if (HandlesOf(node).snapshot_p != nullptr && g_page != nullptr &&
             g_page->holder != nullptr && name == "allow-snapshotting") {
    auto* update = PageCallbacks().snapshot_update_allow_snapshotting;
    if (update != nullptr) {
      update(Dart_HandleFromPersistent(HandlesOf(node).snapshot_p),
             flag ? 1 : 0);
    }
  } else if (IsShareElementNode(node) && HandlesOf(node).hero_p != nullptr &&
             g_page != nullptr && g_page->holder != nullptr) {
    // WXML property changes (`key`, `transition-on-gesture`, `rect-tween-type`,
    // `shuttle-on-push/pop`) update the existing SkylineHero in place instead
    // of rebuilding the page.
    Dart_Handle hero = Dart_HandleFromPersistent(HandlesOf(node).hero_p);
    if (!Dart_IsError(hero) && !Dart_IsNull(hero)) {
      const RuntimeCallbacks& cb = PageCallbacks();
      // The three string properties share one signature.
      auto* update_string =
          name == "rect-tween-type"   ? cb.update_hero_rect_tween_type
          : name == "shuttle-on-push" ? cb.update_hero_shuttle_on_push
          : name == "shuttle-on-pop"  ? cb.update_hero_shuttle_on_pop
                                      : nullptr;
      if (name == "tag" || name == "key") {
        auto* update = cb.update_hero_tag;
        if (update != nullptr && value.IsString()) {
          Dart_Handle handle = Dart_NewStringFromCString(value.GetString());
          if (!Dart_IsError(handle)) update(hero, handle);
        }
      } else if (name == "transition-on-gesture") {
        auto* update = cb.update_hero_gesture;
        if (update != nullptr) update(hero, flag ? 1 : 0);
      } else if (update_string != nullptr && value.IsString()) {
        Dart_Handle handle = Dart_NewStringFromCString(value.GetString());
        if (!Dart_IsError(handle)) update_string(hero, handle);
      }
    }
  }
  if (IsShareElementNode(node) && HandlesOf(node).hero_p == nullptr &&
      hero_attribute && g_page != nullptr) {
    // The builtin component forwards its props after the element was built
    // (the glass-easel observers fire before `$$` exists).  Rebuild once so
    // the Hero is materialized with the resolved tag/gesture/shuttle values.
    g_page->force_rebuild = true;
  }
  if (IsSemanticsAttribute(name)) UpdateNodeSemantics(node);
}

// Keeps the side tables and the materialized widgets in step with the DOM
// operations.
class PageDomObserver : public DomOpObserver {
 public:
  void NodeCreated(DomNode* node) override {
    g_page->targets.node_ids[node->address] = node->id;
  }
  void AttributeSet(DomNode* node, const std::string& name,
                    const rapidjson::Value& value, bool changed) override {
    if (name == "src" && changed) CancelPendingImage(node);
    UpdateWidgetAttribute(node, name, value);
    if (IsImageName(node->name) && name == "src") g_page->force_rebuild = true;
    if (changed) RebuildForIndicatorHeight(node, name);
  }
  void AttributeRemoved(DomNode* node, const std::string& name) override {
    if (IsSemanticsAttribute(name)) UpdateNodeSemantics(node);
    RebuildForIndicatorHeight(node, name);
  }

 private:
  // The column's rows are laid out against the indicator height when the
  // column is built (setIndicatorStyle after `attached`), so a later change
  // rebuilds it rather than only resizing the wheel's slots.
  static void RebuildForIndicatorHeight(DomNode* node,
                                        const std::string& name) {
    if (name == "indicator-height" && IsPickerViewColumnNode(node) &&
        HandlesOf(node).picker_column_p != nullptr) {
      g_page->force_rebuild = true;
    }
  }
  void NodeReleasing(DomNode* node) override { CancelPendingImage(node); }
};

}  // namespace

bool IsColorDeclaration(const std::string& key) {
  return key == "background-color" || key == "color" ||
         key == "border-color" || EndsWith(key, "-color");
}

bool IsLengthDeclaration(const std::string& key) {
  return key == "width" || key == "height" || key == "left" || key == "top" ||
         key == "right" || key == "bottom" || key == "font-size" ||
         key == "border-width" || key == "border-radius";
}

// Converts a React-Native-style animated style map into CSS declarations.
std::string AnimatedStyleDeclarations(const rapidjson::Value& style) {
  std::string out;
  if (!style.IsObject()) return out;
  for (auto it = style.MemberBegin(); it != style.MemberEnd(); ++it) {
    const std::string key = CamelToKebab(it->name.GetString());
    const rapidjson::Value& value = it->value;
    out += key;
    out.push_back(':');
    if (value.IsString()) {
      out += value.GetString();
    } else if (value.IsBool()) {
      out += value.GetBool() ? "1" : "0";
    } else if (value.IsNumber()) {
      char buffer[64];
      if (IsColorDeclaration(key)) {
        std::snprintf(buffer, sizeof(buffer), "#%08X",
                      static_cast<unsigned>(value.GetUint()));
      } else if (IsLengthDeclaration(key) && value.GetDouble() != 0.0) {
        std::snprintf(buffer, sizeof(buffer), "%gpx", value.GetDouble());
      } else {
        std::snprintf(buffer, sizeof(buffer), "%g", value.GetDouble());
      }
      out += buffer;
    } else if (value.IsArray() && key == "transform") {
      bool first = true;
      for (const rapidjson::Value& entry : value.GetArray()) {
        if (!entry.IsObject()) continue;
        for (auto fn = entry.MemberBegin(); fn != entry.MemberEnd(); ++fn) {
          const std::string name = fn->name.GetString();
          const rapidjson::Value& arg = fn->value;
          if (!first) out.push_back(' ');
          first = false;
          out += name;
          out.push_back('(');
          if (arg.IsString()) {
            out += arg.GetString();
          } else if (arg.IsNumber()) {
            char buffer[64];
            const bool angle = StartsWith(name, "rotate") ||
                               StartsWith(name, "skew");
            const bool scale = StartsWith(name, "scale");
            if (angle) {
              std::snprintf(buffer, sizeof(buffer), "%gdeg", arg.GetDouble());
            } else if (scale) {
              std::snprintf(buffer, sizeof(buffer), "%g", arg.GetDouble());
            } else {
              std::snprintf(buffer, sizeof(buffer), "%gpx", arg.GetDouble());
            }
            out += buffer;
          }
          out.push_back(')');
        }
      }
    } else {
      out += "0";
    }
    out.push_back(';');
  }
  return out;
}

void CollectAnimatedStyles(const rapidjson::Value& op, DomNode* node) {
  if (g_page == nullptr || node == nullptr) return;
  const auto timeline = op.FindMember("timeline");
  if (timeline != op.MemberEnd() && timeline->value.IsArray()) {
    for (const rapidjson::Value& frame : timeline->value.GetArray()) {
      if (!frame.IsObject()) continue;
      const auto style = frame.FindMember("style");
      if (style == frame.MemberEnd()) continue;
      PendingAnimatedStyle entry;
      entry.node_id = node->id;
      entry.at_ms = static_cast<int>(MemberNumber(frame, "atMs", 0.0));
      entry.declarations = AnimatedStyleDeclarations(style->value);
      if (!entry.declarations.empty()) {
        g_page->animation.styles.push_back(entry);
      }
    }
  }
  const auto updates = op.FindMember("updates");
  const auto style = op.FindMember("style");
  const rapidjson::Value* value = nullptr;
  if (updates != op.MemberEnd()) value = &updates->value;
  else if (style != op.MemberEnd()) value = &style->value;
  if (value != nullptr) {
    PendingAnimatedStyle entry;
    entry.node_id = node->id;
    entry.at_ms = static_cast<int>(MemberNumber(op, "atMs", 0.0));
    entry.declarations = AnimatedStyleDeclarations(*value);
    if (!entry.declarations.empty()) {
      g_page->animation.styles.push_back(entry);
    }
  }
  SKY_LOG(kDebug, kLogRuntime, "addAnimatedStyle: #%u (%zu timeline frame(s))",
          node->id, g_page->animation.styles.size());
}

// `attachCustomRoute` is emitted by the SkylineJS runtime right before the
// page's `attach` op.  Arguments (see assets/app.js `attachCustomRoute`):
//   isCustomRoute, opaque, maintainState, transitionDuration,
//   reverseTransitionDuration, barrierColor, barrierDismissible, barrierLabel,
//   canTransitionTo, canTransitionFrom, animationHash, secondaryAnimationHash.
// They are handed to Dart's `CreatePageRoute`, which is what makes the route
// expose `wx.router.getRouteContext` animations and gesture pop.
void ApplyAttachCustomRoute(const rapidjson::Value& op) {
  if (g_page == nullptr) return;
  const auto args = op.FindMember("args");
  if (args == op.MemberEnd() || !args->value.IsArray()) return;
  const rapidjson::Value& values = args->value;
  auto at = [&](rapidjson::SizeType index) -> const rapidjson::Value* {
    return index < values.Size() ? &values[index] : nullptr;
  };
  auto as_bool = [&](rapidjson::SizeType index, bool fallback) {
    const rapidjson::Value* value = at(index);
    if (value == nullptr) return fallback;
    if (value->IsBool()) return value->GetBool();
    if (value->IsNumber()) return value->GetDouble() != 0.0;
    if (value->IsString()) {
      const char* text = value->GetString();
      return std::strcmp(text, "true") == 0 || std::strcmp(text, "1") == 0;
    }
    return fallback;
  };
  auto as_int = [&](rapidjson::SizeType index, int fallback) {
    const rapidjson::Value* value = at(index);
    if (value == nullptr) return fallback;
    if (value->IsNumber()) return static_cast<int>(value->GetDouble());
    if (value->IsString()) return std::atoi(value->GetString());
    return fallback;
  };
  auto as_string = [&](rapidjson::SizeType index) -> std::string {
    const rapidjson::Value* value = at(index);
    if (value != nullptr && value->IsString()) return value->GetString();
    return std::string();
  };

  auto& config = g_page->custom_route;
  config.pending = true;
  config.is_custom = as_bool(0, false);
  config.opaque = as_bool(1, true);
  config.maintain_state = as_bool(2, true);
  config.transition_ms = as_int(3, 300);
  config.reverse_transition_ms = as_int(4, 300);
  const std::string barrier_color = as_string(5);
  config.has_barrier_color = !barrier_color.empty();
  // The route builder returns a CSS color string (`rgba(0, 0, 0, 0.3)` in
  // card_transition), not a hex literal.
  uint32_t parsed_barrier = 0u;
  config.barrier_color =
      config.has_barrier_color && ParseCssColor(barrier_color, &parsed_barrier)
          ? parsed_barrier
          : 0u;
  config.barrier_dismissible = as_bool(6, false);
  config.barrier_label = as_string(7);
  config.can_transition_to = as_bool(8, true);
  config.can_transition_from = as_bool(9, true);
  config.animation_hash = as_string(10);
  config.secondary_animation_hash = as_string(11);
  SKY_LOG(kDebug, kLogRuntime,
          "attachCustomRoute custom=%d opaque=%d transition=%d/%d barrier=%08x "
          "anim=%s secondary=%s",
          config.is_custom ? 1 : 0, config.opaque ? 1 : 0, config.transition_ms,
          config.reverse_transition_ms,
          config.has_barrier_color ? config.barrier_color : 0u,
          config.animation_hash.c_str(),
          config.secondary_animation_hash.c_str());
}

namespace {

// Programmatic scroll-view / swiper / picker / refresher / intersection /
// selection updates.
bool ApplyWidgetOperation(const char* kind, const rapidjson::Value& op) {
  if (std::strcmp(kind, "setScrollTop") == 0) {
    DomNode* node = FindNode(MemberUint(op, "id", 0));
    auto* callback = PageCallbacks().scroll_view_update_scroll_top;
    if (node != nullptr && callback != nullptr &&
        HandlesOf(node).scroll_view_p != nullptr) {
      const double value = MemberNumber(op, "value", 0.0);
      char buffer[64];
      std::snprintf(buffer, sizeof(buffer), "%g", value);
      node->attrs.Set("scroll-top", buffer);
      callback(Dart_HandleFromPersistent(HandlesOf(node).scroll_view_p), value);
      SKY_LOG(kDebug, kLogRuntime, "appservice setScrollTop: id=%u value=%g",
              node->id, value);
    }
  } else if (std::strcmp(kind, "swiperTo") == 0) {
    bool animated = true;
    const auto animated_member = op.FindMember("animated");
    if (animated_member != op.MemberEnd()) {
      if (animated_member->value.IsBool()) {
        animated = animated_member->value.GetBool();
      } else if (animated_member->value.IsNumber()) {
        animated = animated_member->value.GetDouble() != 0.0;
      }
    }
    AnimateSwiperTo(MemberUint(op, "id", 0),
                    static_cast<uint32_t>(MemberNumber(op, "page", 0.0)),
                    animated);
  } else if (std::strcmp(kind, "pickerTo") == 0) {
    SetPickerColumnCurrent(
        MemberUint(op, "id", 0),
        static_cast<uint32_t>(MemberNumber(op, "value", 0.0)));
  } else if (std::strcmp(kind, "refresherTrigger") == 0) {
    const bool two_level = MemberUint(op, "twoLevel", 0) != 0;
    SetRefresherTriggered(MemberUint(op, "id", 0),
                          MemberUint(op, "open", 1) != 0, two_level);
  } else if (std::strcmp(kind, "addIntersectionObserver") == 0) {
    std::vector<double> thresholds;
    const auto list = op.FindMember("thresholds");
    if (list != op.MemberEnd() && list->value.IsArray()) {
      for (const rapidjson::Value& entry : list->value.GetArray()) {
        if (entry.IsNumber()) thresholds.push_back(entry.GetDouble());
      }
    }
    if (thresholds.empty()) thresholds.push_back(0.0);
    RegisterIntersectionObserver(
        MemberUint(op, "id", 0), MemberUint(op, "uniqueId", 0),
        MemberUint(op, "rootId", 0), MemberNumber(op, "marginTop", 0.0),
        MemberNumber(op, "marginRight", 0.0),
        MemberNumber(op, "marginBottom", 0.0),
        MemberNumber(op, "marginLeft", 0.0), thresholds);
  } else if (std::strcmp(kind, "intersect") == 0) {
    const uint32_t id = MemberUint(op, "id", 0);
    const bool has_unique = op.FindMember("uniqueId") != op.MemberEnd();
    const int32_t unique =
        has_unique ? static_cast<int32_t>(MemberUint(op, "uniqueId", 0)) : -1;
    const double ratio = MemberNumber(op, "ratio", 1.0);
    const bool intersecting = MemberUint(op, "intersecting", 1) != 0;
    TriggerIntersectionForNode(
        id, unique, 0.0, 100.0, 100.0, 0.0, 0.0, 100.0, 100.0, 0.0, 0.0,
        320.0, 240.0, 0.0, ratio, intersecting);
  } else if (std::strcmp(kind, "selectionRange") == 0) {
    SetSelectionRange(
        MemberUint(op, "selectionId", 0), MemberUint(op, "startId", 0),
        static_cast<int32_t>(MemberNumber(op, "startOffset", 0.0)),
        MemberUint(op, "endId", 0),
        static_cast<int32_t>(MemberNumber(op, "endOffset", 0.0)));
  } else {
    return false;
  }
  return true;
}

// Route lifecycle: back interception, renderer route requests, app bars and
// page attach.
bool ApplyRouteOperation(const char* kind, const rapidjson::Value& op) {
  if (std::strcmp(kind, "navigateBackIntercept") == 0) {
    SetPageNavigateBackInterception(
        static_cast<int32_t>(MemberNumber(op, "pageId", 1.0)),
        MemberUint(op, "enabled", 1) != 0);
  } else if (std::strcmp(kind, "triggerNavigateBackIntercept") == 0) {
    TriggerNavigateBackIntercept(
        static_cast<int32_t>(MemberNumber(op, "pageId", 1.0)));
  } else if (std::strcmp(kind, "notifyNavigateTo") == 0 ||
             std::strcmp(kind, "notifySwitchTab") == 0 ||
             std::strcmp(kind, "notifyNavigateBack") == 0) {
    // Route requests from the renderer.  The recorder stores the native call
    // arguments as an array (`[windowId, pageId, ...]`).
    const auto args = op.FindMember("args");
    auto arg_number = [&](size_t index, double fallback) -> double {
      if (args == op.MemberEnd() || !args->value.IsArray() ||
          index >= args->value.Size()) {
        return fallback;
      }
      const rapidjson::Value& value = args->value[static_cast<rapidjson::SizeType>(
          index)];
      if (value.IsNumber()) return value.GetDouble();
      return fallback;
    };
    const bool is_back = std::strcmp(kind, "notifyNavigateBack") == 0;
    const bool is_switch = std::strcmp(kind, "notifySwitchTab") == 0;
    g_page->pending_open_type = is_back     ? RouteOpenType::kNavigateBack
                                : is_switch ? RouteOpenType::kSwitchTab
                                            : RouteOpenType::kNavigateTo;
    g_page->pending_page_id =
        static_cast<int32_t>(arg_number(1, 0.0));
    if (is_back) {
      g_page->pending_back_delta =
          static_cast<int>(arg_number(2, 1.0));
      g_page->pending_back_animated = arg_number(3, 1.0) != 0.0;
      // Restore the covered page's root/connector so the pending rebuild
      // targets the route revealed by the pop instead of the destroyed one.
      int delta = g_page->pending_back_delta;
      if (delta < 1) delta = 1;
      while (delta-- > 0 && !g_page->page_stack.empty()) {
        DeletePersistent(&g_page->root_node);
        DeletePersistent(&g_page->root_connector);
        PageState::PageEntry entry = g_page->page_stack.back();
        g_page->page_stack.pop_back();
        g_page->root_id = entry.root_id;
        g_page->root_node = entry.root_node;
        g_page->root_connector = entry.root_connector;
        if (g_page->page_count > 0) g_page->page_count--;
      }
      if (g_page->root_id != 0 && g_page->root_connector != nullptr) {
        g_page->page_revealed = true;
      }
      SKY_LOG(
          kInfo, kLogRuntime,
          "navigateBack restore root=%u stack=%zu root_node=%p connector=%p",
          g_page->root_id, g_page->page_stack.size(),
          static_cast<void*>(g_page->root_node),
          static_cast<void*>(g_page->root_connector));
    }
  } else if (std::strcmp(kind, "attachAppBar") == 0) {
    // Skyline app-bar contexts install their tree as a window overlay instead
    // of a page route (Dart `CreateAppBar`).  Keep the root and remember the
    // context so later app-bar updates rebuild the overlay, not the page.
    if (g_page != nullptr) {
      g_page->appbar_root_id = MemberUint(op, "root", 0);
      g_page->appbar_context_id = g_page->active_context_id;
    }
  } else if (std::strcmp(kind, "attachCustomRoute") == 0) {
    ApplyAttachCustomRoute(op);
  } else if (std::strcmp(kind, "attach") == 0) {
    // Remember the previously attached page before the new root replaces it;
    // MaterializeAttachedPage pushes it onto the page stack so navigateBack can
    // restore the covered page's connector.
    g_page->attach_previous_root_id = g_page->root_id;
    g_page->root_id = MemberUint(op, "root", 0);
    g_page->attach_host_id = MemberUint(op, "host", 0);
  } else if (std::strcmp(kind, "startRender") == 0) {
    g_page->started = true;
  } else {
    return false;
  }
  return true;
}

}  // namespace

void ApplyOperation(const rapidjson::Value& op) {
  if (g_page == nullptr || !op.IsObject()) return;
  const char* kind = MemberText(op, "op");
  if (kind[0] == '\0') return;
  g_page->applied_ops++;
  PageDomObserver observer;
  if (ApplyDomOperation(*g_page, kind, op, SharedMedia(), &observer)) return;

  if (ApplyInputOperation(kind, op) || ApplyWidgetOperation(kind, op) ||
      ApplyRouteOperation(kind, op) || ApplyAutomationOperation(kind, op)) {
    return;
  }
  if (std::strcmp(kind, "setAsTab") == 0 ||
      std::strcmp(kind, "registerEventCallback") == 0 ||
      std::strcmp(kind, "registerAnimationCallback") == 0 ||
      std::strcmp(kind, "startMapper") == 0 ||
      std::strcmp(kind, "stopMapper") == 0) {
    // Native bindings with no page-tree effect in this milestone.
  } else if (std::strcmp(kind, "addAnimatedStyle") == 0) {
    CollectAnimatedStyles(op, FindNode(MemberUint(op, "id", 0)));
  } else {
    // setStyleScope / associateComponent / setListenerOption /
    // setHitTestBehavior / forceDetached / ...
  }
}

}  // namespace appservice

