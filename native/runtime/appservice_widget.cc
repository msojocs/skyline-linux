// Flutter widget materialization: BuildWidget picks the element's
// WidgetBuilder, decorates its content (CSS box, Hero, snapshot, semantics)
// and hosts the result in the element's YGNode.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_widget_builders.hh"

namespace appservice {

// Flutter's ImageRepeat order is repeat/repeatX/repeatY/noRepeat, whereas the
// CSS parser stores no-repeat/repeat/repeat-x/repeat-y.
uint8_t FlutterImageRepeatIndex(int css_repeat) {
  switch (css_repeat) {
    case 1:
      return 0;  // ImageRepeat.repeat
    case 2:
      return 1;  // ImageRepeat.repeatX
    case 3:
      return 2;  // ImageRepeat.repeatY
    default:
      return 3;  // ImageRepeat.noRepeat
  }
}

// Converts one `background-position` axis into the alignment/offset/edge form
// consumed by NewLinearGradient (`Edge` values: left=1, top=2, right=3,
// bottom=4).
void GradientAxisFromPosition(const CssPositionAxis& pos,
                              uint8_t begin_edge,
                              uint8_t end_edge,
                              double* alignment,
                              double* offset,
                              uint8_t* side) {
  *side = pos.from_end ? end_edge : begin_edge;
  if (pos.percent) {
    *alignment = pos.value / 100.0 * 2.0 - 1.0;
    *offset = 0.0;
  } else {
    *alignment = -1.0;
    *offset = pos.value;
  }
}

// Builds the gradient argument for NewDecoratedBox: linear, radial or conic
// depending on the parsed CSS.
Dart_Handle BuildGradientHandle(const AppStyle& style) {
  if (!style.has_gradient || style.gradient_colors.size() < 2 ||
      g_page == nullptr || g_page->holder == nullptr) {
    return Dart_Null();
  }
  Dart_Handle colors =
      Dart_NewList(static_cast<intptr_t>(style.gradient_colors.size()));
  if (Dart_IsError(colors)) return Dart_Null();
  std::vector<GradientStopNative> stops;
  stops.reserve(style.gradient_colors.size());
  for (size_t i = 0; i < style.gradient_colors.size(); i++) {
    Dart_ListSetAt(colors, static_cast<intptr_t>(i),
                   Dart_NewInteger(
                       static_cast<int64_t>(style.gradient_colors[i])));
    double stop = i < style.gradient_stops.size()
                      ? style.gradient_stops[i]
                      : (style.gradient_colors.size() > 1
                             ? static_cast<double>(i) /
                                   static_cast<double>(style.gradient_colors.size() - 1)
                             : 0.0);
    uint8_t is_percent = i < style.gradient_stop_percent.size()
                             ? style.gradient_stop_percent[i]
                             : 1;
    stops.push_back(GradientStopNative{stop, is_percent});
  }

  // Radial/conic centers are fractions for percentages and px otherwise.
  const double center_x = style.gradient_center_x_percent
                              ? style.gradient_center_x / 100.0
                              : style.gradient_center_x;
  const double center_y = style.gradient_center_y_percent
                              ? style.gradient_center_y / 100.0
                              : style.gradient_center_y;
  const uint8_t center_x_percent = style.gradient_center_x_percent ? 1 : 0;
  const uint8_t center_y_percent = style.gradient_center_y_percent ? 1 : 0;

  if (style.gradient_kind == kGradientRadial) {
    auto* new_radial = PageCallbacks().new_radial_gradient;
    if (new_radial == nullptr) return Dart_Null();
    return new_radial(center_x, center_y, center_x_percent, center_y_percent,
                      static_cast<double>(style.gradient_radius),
                      static_cast<uint8_t>(style.gradient_radial_size), colors,
                      stops.data());
  }
  if (style.gradient_kind == kGradientConic) {
    auto* new_conic = PageCallbacks().new_conic_gradient;
    if (new_conic == nullptr) return Dart_Null();
    // NewConicGradient takes its stops as a Dart list of turns.
    Dart_Handle stop_list =
        Dart_NewList(static_cast<intptr_t>(stops.size()));
    if (Dart_IsError(stop_list)) return Dart_Null();
    for (size_t i = 0; i < stops.size(); i++) {
      Dart_ListSetAt(stop_list, static_cast<intptr_t>(i),
                     Dart_NewDouble(stops[i].value));
    }
    return new_conic(style.gradient_angle, center_x, center_y,
                     center_x_percent, center_y_percent, colors, stop_list);
  }

  auto* new_linear = PageCallbacks().new_linear_gradient;
  if (new_linear == nullptr) return Dart_Null();
  // `background-size` only affects the linear layer: radial/conic gradients
  // have no fitting-size parameters in their FFI surface.
  double fit_width = -1.0;
  double fit_height = -1.0;
  uint8_t fit_width_percent = 0;
  uint8_t fit_height_percent = 0;
  if (style.has_background_size && style.background_fit == 0) {
    fit_width = style.background_size_width;
    fit_height = style.background_size_height;
    fit_width_percent = style.background_size_width_percent ? 1 : 0;
    fit_height_percent = style.background_size_height_percent ? 1 : 0;
  }
  double alignment_x = -1.0;
  double alignment_y = -1.0;
  double offset_x = 0.0;
  double offset_y = 0.0;
  uint8_t side_x = 1;  // Edge.left
  uint8_t side_y = 2;  // Edge.top
  GradientAxisFromPosition(style.background_position_x, 1, 3, &alignment_x,
                           &offset_x, &side_x);
  GradientAxisFromPosition(style.background_position_y, 2, 4, &alignment_y,
                           &offset_y, &side_y);
  return new_linear(style.gradient_angle, colors, stops.data(), fit_width,
                    fit_height, fit_width_percent, fit_height_percent, side_x,
                    side_y, alignment_x, alignment_y, offset_x, offset_y,
                    FlutterImageRepeatIndex(style.background_repeat));
}

Dart_Handle BuildBoxShadowList(const AppStyle& style) {  if (!style.has_shadow || g_page == nullptr || g_page->holder == nullptr) {
    return Dart_Null();
  }
  auto* new_box_shadow = PageCallbacks().new_box_shadow;
  if (new_box_shadow == nullptr) return Dart_Null();
  Dart_Handle shadow = new_box_shadow(
      style.shadow_color, static_cast<double>(style.shadow_offset_x),
      static_cast<double>(style.shadow_offset_y),
      static_cast<double>(style.shadow_blur),
      static_cast<double>(style.shadow_spread), style.shadow_inset ? 1 : 0);
  if (Dart_IsError(shadow) || Dart_IsNull(shadow)) return Dart_Null();
  Dart_Handle list = Dart_NewList(1);
  if (Dart_IsError(list)) return Dart_Null();
  Dart_ListSetAt(list, 0, shadow);
  return list;
}

// ---------------------------------------------------------------------------
// D10: accessibility semantics
//
// The appservice WXML layer carries the W3C accessibility attributes on the
// DOM mirror (`aria-label`, `aria-role`, `aria-hidden`, `aria-disabled`).  The
// official native runtime wraps the element's Flutter widget in
// `SkylineSemantics` (NewSemantics) and keeps it in sync with Semantics*.
// ---------------------------------------------------------------------------

bool IsSnapshotNode(const DomNode* node) {
  return node != nullptr &&
         (node->tag == "snapshot" || node->name == "snapshot");
}

// The ARIA attributes after normalization (`ariaLabel`, `semanticsLabel` and
// `semantics-label` all arrive as `aria-label`; `role` is `aria-role`).
const char* const kSemanticsAttributes[] = {"aria-label", "aria-role",
                                            "aria-hidden", "aria-disabled"};

bool IsSemanticsAttribute(const std::string& name) {
  for (const char* attribute : kSemanticsAttributes) {
    if (name == attribute) return true;
  }
  return false;
}

struct SemanticsInfo {
  std::string label;
  std::string role;
  bool hidden = false;
  bool disabled = false;
  bool present = false;
};

bool ReadSemanticsInfo(const DomNode* node, SemanticsInfo* info) {
  if (node == nullptr || info == nullptr) return false;
  const AttributeMap& attrs = node->attrs;
  if (const std::string* label = attrs.Find("aria-label")) info->label = *label;
  if (const std::string* role = attrs.Find("aria-role")) info->role = *role;
  info->hidden = attrs.Bool("aria-hidden", false);
  info->disabled = attrs.Bool("aria-disabled", false);
  info->present = attrs.Has("aria-label") || attrs.Has("aria-role") ||
                  attrs.Has("aria-hidden") || attrs.Has("aria-disabled");
  return info->present;
}

Dart_Handle WrapSemantics(DomNode* node, Dart_Handle inner,
                          const RuntimeCallbacks& cb) {
  if (node == nullptr || Dart_IsNull(inner) || g_page == nullptr ||
      g_page->holder == nullptr) {
    return inner;
  }
  SemanticsInfo info;
  if (!ReadSemanticsInfo(node, &info)) return inner;
  auto* new_semantics = cb.new_semantics;
  if (new_semantics == nullptr) return inner;
  Dart_Handle label = Dart_NewStringFromCString(info.label.c_str());
  Dart_Handle role = Dart_NewStringFromCString(info.role.c_str());
  if (Dart_IsError(label)) label = Dart_NewStringFromCString("");
  if (Dart_IsError(role)) role = Dart_NewStringFromCString("");
  Dart_Handle semantics =
      new_semantics(inner, label, role, info.hidden ? 1 : 0,
                    info.disabled ? 1 : 0);
  if (Dart_IsError(semantics)) {
    ReportDartError("appservice NewSemantics", semantics);
    return inner;
  }
  HandlesOf(node).semantics_widget = semantics;
  HandlesOf(node).semantics_p = Dart_NewPersistentHandle(semantics);
  SKY_LOG(kDebug, kLogRuntime,
          "semantics #%u label=\"%s\" role=\"%s\" hidden=%d disabled=%d",
          node->id, info.label.c_str(), info.role.c_str(), info.hidden ? 1 : 0,
          info.disabled ? 1 : 0);
  return semantics;
}

// Attribute changes reuse the materialized SkylineSemantics widget.  Adding or
// removing the wrapper itself needs a rebuild.
void UpdateNodeSemantics(DomNode* node) {
  if (node == nullptr || g_page == nullptr || g_page->holder == nullptr) return;
  SemanticsInfo info;
  const bool present = ReadSemanticsInfo(node, &info);
  if (HandlesOf(node).semantics_p == nullptr) {
    if (present) g_page->force_rebuild = true;
    return;
  }
  if (!present) {
    g_page->force_rebuild = true;
    return;
  }
  Dart_Handle semantics =
      Dart_HandleFromPersistent(HandlesOf(node).semantics_p);
  auto* label = PageCallbacks().semantics_label;
  auto* role = PageCallbacks().semantics_role;
  auto* hidden = PageCallbacks().semantics_hidden;
  auto* disable = PageCallbacks().semantics_disable;
  if (label != nullptr) {
    Dart_Handle text = Dart_NewStringFromCString(info.label.c_str());
    if (!Dart_IsError(text)) label(semantics, text);
  }
  if (role != nullptr) {
    Dart_Handle text = Dart_NewStringFromCString(info.role.c_str());
    if (!Dart_IsError(text)) role(semantics, text);
  }
  if (hidden != nullptr) hidden(semantics, info.hidden ? 1 : 0);
  if (disable != nullptr) disable(semantics, info.disabled ? 1 : 0);
  SKY_LOG(kDebug, kLogRuntime,
          "semantics update #%u label=\"%s\" role=\"%s\" hidden=%d disabled=%d",
          node->id, info.label.c_str(), info.role.c_str(), info.hidden ? 1 : 0,
          info.disabled ? 1 : 0);
}

// `<snapshot>` wraps its child in the Dart SkylineSnapshot widget so DevTools
// automation can request per-node snapshots (YGNodeTakeSnapshot also works
// against any YGNode).
Dart_Handle WrapSnapshot(DomNode* node, Dart_Handle inner,
                         const RuntimeCallbacks& cb) {
  if (node == nullptr || Dart_IsNull(inner) || g_page == nullptr ||
      g_page->holder == nullptr) {
    return inner;
  }
  auto* new_snapshot = cb.new_snapshot;
  if (new_snapshot == nullptr) return inner;
  Dart_Handle snapshot = new_snapshot(
      inner, node->attrs.Bool("allow-snapshotting", false) ? 1 : 0);
  if (Dart_IsError(snapshot)) {
    ReportDartError("appservice NewSnapshot", snapshot);
    return inner;
  }
  HandlesOf(node).snapshot_widget = snapshot;
  HandlesOf(node).snapshot_p = Dart_NewPersistentHandle(snapshot);
  return snapshot;
}

// -- share-element Hero flights --------------------------------------------
// The builtin `<share-element>` component forwards its resolved props as
// camelCase attributes (`tag`, `onFrame`, `transitionOnGesture`,
// `rectTweenType`, `shuttleOnPush`, `shuttleOnPop`) through `setAttributes`.
// Native builds a `SkylineHero` around the element so Flutter's Hero machinery
// can fly the shared content between the two routes; the `onFrame-<viewTag>`
// worklet registered by the component is driven by HandleHeroOnFrame.
extern "C" void HeroMarkDirty(intptr_t /*ptr*/) {}

Dart_Handle HeroStringHandle(const std::string& value) {
  return Dart_NewStringFromCString(value.c_str());
}

Dart_Handle WrapHero(DomNode* node, Dart_Handle inner,
                     const RuntimeCallbacks& cb) {
  if (node == nullptr || Dart_IsNull(inner) || g_page == nullptr ||
      g_page->holder == nullptr) {
    return inner;
  }
  auto* new_hero = cb.new_hero;
  if (new_hero == nullptr) return inner;
  std::string tag = node->attrs.Text("tag", "");
  if (tag.empty()) tag = node->attrs.Text("key", "");
  if (tag.empty()) return inner;
  const std::string on_frame_attr = node->attrs.Text("on-frame", "");
  // The component registers its worklet as `onFrame-<viewTag>`; native passes
  // that hash to Dart so the frame callback lands on the right handler.
  const std::string on_frame =
      on_frame_attr.empty() ? "" : "onFrame-" + std::to_string(node->id);
  const bool gesture = node->attrs.Bool("transition-on-gesture", false);
  const std::string rect_tween_type = node->attrs.Text("rect-tween-type", "");
  const std::string shuttle_on_push = node->attrs.Text("shuttle-on-push", "to");
  const std::string shuttle_on_pop = node->attrs.Text("shuttle-on-pop", "to");
  Dart_Handle tag_handle = HeroStringHandle(tag);
  Dart_Handle on_frame_handle = HeroStringHandle(on_frame);
  Dart_Handle rect_tween_handle = HeroStringHandle(rect_tween_type);
  Dart_Handle shuttle_push_handle = HeroStringHandle(shuttle_on_push);
  Dart_Handle shuttle_pop_handle = HeroStringHandle(shuttle_on_pop);
  if (Dart_IsError(tag_handle) || Dart_IsError(on_frame_handle) ||
      Dart_IsError(rect_tween_handle) || Dart_IsError(shuttle_push_handle) ||
      Dart_IsError(shuttle_pop_handle)) {
    return inner;
  }
  Dart_Handle hero = new_hero(
      node->address, reinterpret_cast<void*>(&HeroMarkDirty), tag_handle,
      gesture ? 1 : 0, on_frame_handle, rect_tween_handle, shuttle_push_handle,
      shuttle_pop_handle, inner);
  if (Dart_IsError(hero) || Dart_IsNull(hero)) {
    if (Dart_IsError(hero)) ReportDartError("appservice NewHero", hero);
    return inner;
  }
  DeletePersistent(&HandlesOf(node).hero_p);
  HandlesOf(node).hero_widget = hero;
  HandlesOf(node).hero_p = Dart_NewPersistentHandle(hero);
  SKY_LOG(kDebug, kLogRuntime,
          "hero #%u tag=%s gesture=%d onFrame=%s tween=%s push=%s pop=%s",
          node->id, tag.c_str(), gesture ? 1 : 0, on_frame.c_str(),
          rect_tween_type.c_str(), shuttle_on_push.c_str(),
          shuttle_on_pop.c_str());
  return hero;
}

// Wraps a widget with the element's CSS box painting: background (colour,
// image, gradient), borders, corner radii, shadow, opacity and clip.  Generic
// views run this after building their connector; builtin containers that
// construct their own widget (swiper) call it too, so a CSS background on the
// element is not dropped (`.swiper { background-color: white }`).
Dart_Handle WrapVisualStyle(DomNode* node, Dart_Handle inner,
                            const RuntimeCallbacks& cb) {
  NodeHandles& handles = HandlesOf(node);
  const AppStyle& style = node->style;
  const bool wants_background_image = !style.background_image.empty();
  const bool wants_paint_transition =
      (style.transition_mask &
       (kTransitionBackground | kTransitionBorderColor)) != 0;
  const bool has_visual = style.has_background || HasBorder(style) ||
                          HasAnyRadius(style) || style.has_shadow ||
                          wants_background_image || style.has_gradient ||
                          wants_paint_transition;
  if (style.clip && g_page != nullptr && g_page->holder != nullptr) {
    auto* new_clip = PageCallbacks().new_clip_rrect;
    if (new_clip != nullptr) {
      const double tl = EffectiveCornerRadius(style, 0);
      const double tr = EffectiveCornerRadius(style, 1);
      const double br = EffectiveCornerRadius(style, 2);
      const double bl = EffectiveCornerRadius(style, 3);
      const uint8_t tl_pct = CornerRadiusPercent(style, 0) ? 1 : 0;
      const uint8_t tr_pct = CornerRadiusPercent(style, 1) ? 1 : 0;
      const uint8_t br_pct = CornerRadiusPercent(style, 2) ? 1 : 0;
      const uint8_t bl_pct = CornerRadiusPercent(style, 3) ? 1 : 0;
      Dart_Handle clip = new_clip(
          0, tl, tl, tr, tr, bl, bl, br, br, tl_pct, tl_pct, tr_pct, tr_pct,
          bl_pct, bl_pct, br_pct, br_pct, EffectiveBorderWidth(style, 3),
          EffectiveBorderWidth(style, 0), EffectiveBorderWidth(style, 1),
          EffectiveBorderWidth(style, 2), inner);
      if (Dart_IsError(clip)) {
        ReportDartError("appservice NewClipRRect", clip);
      } else {
        inner = clip;
        handles.clip_widget = clip;
        handles.clip_widget_p = Dart_NewPersistentHandle(clip);
      }
    }
  }
  if (has_visual) {
    if (wants_background_image) LoadBackgroundImageForNode(node);
    double widths[4] = {0, 0, 0, 0};
    uint32_t colors[4] = {0u, 0u, 0u, 0u};
    uint8_t styles[4] = {0, 0, 0, 0};
    for (int side = 0; side < 4; side++) {
      widths[side] = EffectiveBorderWidth(style, side);
      if (widths[side] > 0.0) {
        colors[side] = EffectiveBorderColor(style, side);
        styles[side] = 1;
      }
    }
    Dart_Handle shadows = BuildBoxShadowList(style);
    Dart_Handle gradient = BuildGradientHandle(style);
    const double radius_tl = EffectiveCornerRadius(style, 0);
    const double radius_tr = EffectiveCornerRadius(style, 1);
    const double radius_br = EffectiveCornerRadius(style, 2);
    const double radius_bl = EffectiveCornerRadius(style, 3);
    const uint8_t radius_tl_pct = CornerRadiusPercent(style, 0) ? 1 : 0;
    const uint8_t radius_tr_pct = CornerRadiusPercent(style, 1) ? 1 : 0;
    const uint8_t radius_br_pct = CornerRadiusPercent(style, 2) ? 1 : 0;
    const uint8_t radius_bl_pct = CornerRadiusPercent(style, 3) ? 1 : 0;
    Dart_Handle decorated = cb.new_decorated_box(
        node->address, style.background, widths[3], widths[0], widths[1],
        widths[2], colors[3], colors[0], colors[1], colors[2], styles[3],
        styles[0], styles[1], styles[2], radius_tl, radius_tl, radius_tr,
        radius_tr, radius_bl, radius_bl, radius_br, radius_br, radius_tl_pct,
        radius_tl_pct, radius_tr_pct, radius_tr_pct, radius_bl_pct,
        radius_bl_pct, radius_br_pct, radius_br_pct, Dart_Null(), 0, 0, 0.0,
        0.0, 0.0, 0.0,
        static_cast<uint8_t>(wants_background_image ? style.background_repeat
                                                    : 0),
        static_cast<uint8_t>(wants_background_image ? style.background_fit : 0),
        0.0, 0.0, 0, 0, gradient, 0, shadows, 0,
        reinterpret_cast<void*>(&BackgroundImagePaint),
        reinterpret_cast<void*>(&BackgroundImageCreate),
        reinterpret_cast<void*>(&BackgroundImageDisposed), nullptr, inner);
    if (Dart_IsError(decorated)) {
      ReportDartError("appservice NewDecoratedBox", decorated);
    } else {
      inner = decorated;
      handles.decorated_box = decorated;
      handles.decorated_box_p = Dart_NewPersistentHandle(decorated);
      if (wants_background_image) {
        g_page->targets.background_images[node->address] = node;
      }
    }
  }
  if (style.opacity < 0.999 ||
      (style.transition_mask & kTransitionOpacity) != 0) {
    Dart_Handle opacity = cb.new_opacity(style.opacity, inner);
    if (Dart_IsError(opacity)) {
      ReportDartError("appservice NewOpacity", opacity);
    } else {
      inner = opacity;
      handles.opacity_widget = opacity;
      handles.opacity_widget_p = Dart_NewPersistentHandle(opacity);
    }
  }
  return inner;
}

// The Skyline widget constructors (`YGConnector`, `Swiper`, ...) mutate their
// `children` list (custom routes call `connector.children.clear()` and
// `add(...)` in `buildTransitions`).  `Dart_NewList` creates a fixed-length
// list, so `SkylineMultiChildRenderObjectWidget` (Dart side) copies it into a
// growable list.
Dart_Handle NewWidgetList(const std::vector<Dart_Handle>& widgets) {
  Dart_Handle list = Dart_NewList(static_cast<intptr_t>(widgets.size()));
  for (size_t i = 0; i < widgets.size(); i++) {
    Dart_ListSetAt(list, static_cast<intptr_t>(i), widgets[i]);
  }
  return list;
}

Dart_Handle BuildAtOrigin(DomNode* child, float height,
                          const RuntimeCallbacks& cb) {
  std::vector<NodeMetric> item_metrics;
  LayoutNode(child, 0.0f, 0.0f, child->measured_w, height, SharedMedia(),
             &item_metrics, child->abs_x, child->abs_y);
  child->sliver_layout = true;
  WriteLayoutMetrics(item_metrics);
  return BuildWidget(child, cb, true);
}

namespace {

struct WidgetBuilder {
  WidgetMatcher matches;
  WidgetBuilderFn build;
};

// Checked in order; the first match builds the element.  The default box
// accepts every element, so it must stay last.
constexpr WidgetBuilder kWidgetBuilders[] = {
    {MatchesText, BuildTextContent},
    {MatchesNativeInput, BuildNativeInputContent},
    {MatchesTexture, BuildTextureContent},
    {MatchesImage, BuildImageContent},
    {MatchesSliverBuilder, BuildSliverBuilderContent},
    {MatchesSwiper, BuildSwiperContent},
    {MatchesPickerColumn, BuildPickerColumnContent},
    {MatchesSelection, BuildSelectionContent},
    {MatchesListGridView, BuildListGridViewContent},
    {MatchesScrollView, BuildScrollViewContent},
    {MatchesBox, BuildBoxContent},
};

// The decorators wrap the content in order, innermost first: the CSS box, the
// share-element Hero, the snapshot boundary and the semantics node, which
// stays outermost so it covers the whole element.
struct WidgetDecorator {
  bool (*applies)(const DomNode* node, const WidgetContent& content);
  Dart_Handle (*wrap)(DomNode* node, Dart_Handle inner,
                      const RuntimeCallbacks& cb);
};

bool PaintsBox(const DomNode*, const WidgetContent& content) {
  return content.paints_box;
}

bool IsShareElementContent(const DomNode* node, const WidgetContent&) {
  return IsShareElementNode(node);
}

bool IsSnapshotContent(const DomNode* node, const WidgetContent&) {
  return IsSnapshotNode(node);
}

// WrapSemantics checks the ARIA attributes itself.
bool AnyContent(const DomNode*, const WidgetContent&) { return true; }

constexpr WidgetDecorator kWidgetDecorators[] = {
    {PaintsBox, WrapVisualStyle},
    {IsShareElementContent, WrapHero},
    {IsSnapshotContent, WrapSnapshot},
    {AnyContent, WrapSemantics},
};

Dart_Handle DecorateContent(DomNode* node, const WidgetContent& content,
                            const RuntimeCallbacks& cb) {
  Dart_Handle inner = content.widget;
  for (const WidgetDecorator& decorator : kWidgetDecorators) {
    if (decorator.applies(node, content)) {
      inner = decorator.wrap(node, inner, cb);
    }
  }
  return inner;
}

// CSS transform: hands the column-major matrix to the YGNode and
// rotates/scales around the element centre (CSS transform-origin default).
void InstallTransform(DomNode* node, Dart_Handle yoga_node,
                      NodeHandles& handles) {
  const AppStyle& style = node->style;
  if (style.has_transform && g_page != nullptr && g_page->holder != nullptr) {
    auto* setup = PageCallbacks().yg_node_setup_transform;
    auto* origin =
        PageCallbacks().yg_node_update_transform_origin_and_alignment;
    Dart_Handle matrix = Dart_NewTypedData(Dart_TypedData_kFloat64, 16);
    if (setup != nullptr && !Dart_IsError(matrix)) {
      Dart_TypedData_Type data_type = Dart_TypedData_kInvalid;
      void* data = nullptr;
      intptr_t length = 0;
      if (!Dart_IsError(Dart_TypedDataAcquireData(matrix, &data_type, &data,
                                                 &length)) &&
          data_type == Dart_TypedData_kFloat64 && length == 16 &&
          data != nullptr) {
        auto* values = static_cast<double*>(data);
        BuildTransformMatrix(style, node->measured_w, node->measured_h,
                             values);
      }
      Dart_TypedDataReleaseData(matrix);
      setup(yoga_node, matrix);
      if (origin != nullptr) {
        double origin_x = 0.0;
        double origin_y = 0.0;
        ResolveTransformOrigin(style, node->measured_w, node->measured_h,
                               &origin_x, &origin_y);
        origin(yoga_node, origin_x, origin_y, -1.0, -1.0);
      }
      SKY_LOG(kDebug, kLogRuntime,
              "transform #%u matrix=[%g,%g,%g,%g %g,%g,%g,%g %g,%g,%g,%g "
              "%g,%g,%g,%g]",
              node->id, style.transform[0], style.transform[1],
              style.transform[2], style.transform[3], style.transform[4],
              style.transform[5], style.transform[6], style.transform[7],
              style.transform[8], style.transform[9], style.transform[10],
              style.transform[11], style.transform[12], style.transform[13],
              style.transform[14], style.transform[15]);
      handles.transform_p = Dart_NewPersistentHandle(matrix);
    }
  }
}

// Hosts the decorated content in the element's YGNode, which reads the
// element's rect from its layout buffer.
Dart_Handle HostInYogaNode(DomNode* node, NodeHandles& handles,
                           const RuntimeCallbacks& cb, Dart_Handle inner,
                           bool is_root) {
  const AppStyle& style = node->style;
  // `concreteWidgetType` drives YGNodeRenderObject.hitTestChildren: containers
  // whose child is a YGConnector must report kYGConnector and pass that
  // connector so shadow hit-testing walks into the child YGNodes.  A plain
  // kYogaNode would stop at the connector's `hitTest` (which only reports
  // `size.contains`), leaving the whole subtree unreachable for gestures.
  WidgetType concrete_type = WidgetType::kYogaNode;
  Dart_Handle yoga_connector = Dart_Null();
  if (node->tag != "text") {
    if (node->tag == "texture") {
      concrete_type = WidgetType::kTexture;
    } else if (node->name == "scrollview" && cb.new_scroll_view != nullptr) {
      concrete_type = WidgetType::kScrollView;
    } else if (handles.connector != nullptr) {
      concrete_type = WidgetType::kYGConnector;
      yoga_connector = handles.connector;
    }
  }
  Dart_Handle buffer = handles.layout_buffer_p != nullptr
                           ? Dart_HandleFromPersistent(handles.layout_buffer_p)
                           : handles.layout_buffer;
  if (buffer == nullptr) {
    buffer = Dart_NewTypedData(Dart_TypedData_kFloat32, 9);
    if (Dart_IsError(buffer)) {
      ReportDartError("appservice typed data", buffer);
      return Dart_Null();
    }
  }
  Dart_Handle yoga_node = cb.new_yg_node(
      node->address, buffer, is_root ? 1 : 0, 0, 0, 0, DartIndex(concrete_type),
      Dart_Null(), 0.0, 0.0, 0.0, 0.0, 1, 0, style.pointer_events_none ? 1 : 0,
      Dart_Null(), yoga_connector, inner);
  if (style.pointer_events_none) {
    SKY_LOG(kDebug, kLogRuntime, "pointer-events:none id=%u addr=0x%lx",
            node->id, static_cast<long>(node->address));
  }
  if (Dart_IsError(yoga_node)) {
    ReportDartError("appservice NewYGNode", yoga_node);
    return Dart_Null();
  }
  InstallTransform(node, yoga_node, handles);
  handles.widget = yoga_node;
  handles.yoga_node_p = Dart_NewPersistentHandle(yoga_node);
  return yoga_node;
}

}  // namespace

Dart_Handle BuildWidget(DomNode* node, const RuntimeCallbacks& cb,
                        bool is_root) {
  SKY_DCHECK_UI_THREAD();
  if (node->released || node->style.display_none) {
    return Dart_Null();
  }
  // Created up front: builders and decorators keep their handles here.
  NodeHandles& handles = HandlesOf(node);
  for (const WidgetBuilder& builder : kWidgetBuilders) {
    if (!builder.matches(node, cb)) continue;
    const WidgetContent content = builder.build(node, cb);
    if (content.standalone) return content.widget;
    return HostInYogaNode(node, handles, cb, DecorateContent(node, content, cb),
                          is_root);
  }
  return Dart_Null();
}

}  // namespace appservice
