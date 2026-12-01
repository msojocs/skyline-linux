// Builtin component content: native view textures, images, list/grid
// builders, swiper, picker-view columns and selection.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_widget_builders.hh"

namespace appservice {

bool MatchesTexture(const DomNode* node, const RuntimeCallbacks& cb) {
  return node->tag == "texture";
}

// Native view slot (`wx-canvas`, map/video placeholders, ...).  Dart owns
// hit-testing and forwards pointer events back through
// `HandleNativeViewPointerEvent`.
WidgetContent BuildTextureContent(DomNode* node, const RuntimeCallbacks& cb) {
  if (g_page == nullptr || g_page->holder == nullptr) {
    return HostedContent(Dart_Null());
  }
  auto* newTexture = PageCallbacks().new_texture;
  if (newTexture == nullptr) return HostedContent(Dart_Null());
  NodeHandles& handles = HandlesOf(node);
  const int view_id = static_cast<int>(node->attrs.Number("view-id", node->id));
  const std::string type = node->attrs.Text("type", "canvas");
  handles.texture_view_id = view_id;
  handles.texture_type = type;
  Dart_Handle type_handle = Dart_NewStringFromCString(type.c_str());
  if (Dart_IsError(type_handle)) return HostedContent(Dart_Null());
  Dart_Handle texture = newTexture(view_id, type_handle, 1);
  if (Dart_IsError(texture)) {
    ReportDartError("appservice NewTexture", texture);
    return HostedContent(Dart_Null());
  }
  handles.texture_widget = texture;
  handles.texture_widget_p = Dart_NewPersistentHandle(texture);
  g_page->targets.textures[view_id] = node;
  SKY_LOG(kInfo, kLogRuntime, "native view #%u: viewId=%d type=%s", node->id,
          view_id, type.c_str());
  return HostedContent(texture);
}

bool MatchesImage(const DomNode* node, const RuntimeCallbacks& cb) {
  return IsImageName(node->name) && cb.new_direct_render_widget != nullptr;
}

// Network images are fetched asynchronously; the widget is installed
// immediately and repaints after the page is rebuilt on response.
WidgetContent BuildImageContent(DomNode* node, const RuntimeCallbacks& cb) {
  LoadImageForNode(node);
  Dart_Handle widget = cb.new_direct_render_widget(
      node->address, reinterpret_cast<void*>(&DirectRenderImagePaint),
      reinterpret_cast<void*>(&DirectRenderImageDispose),
      reinterpret_cast<void*>(&DirectRenderImageCreate),
      reinterpret_cast<void*>(&DirectRenderImageLayout));
  if (Dart_IsError(widget)) {
    ReportDartError("appservice direct render widget", widget);
    return HostedContent(Dart_Null());
  }
  NodeHandles& handles = HandlesOf(node);
  DeletePersistent(&handles.image_widget_p);
  handles.image_widget_p = Dart_NewPersistentHandle(widget);
  g_page->targets.images[node->address] = node;
  // `<image>` has no border/paint parameters of its own: the CSS box
  // (background, border and the border-radius clip) is painted by the
  // shared visual wrappers.  Without it avatars keep square corners.
  return HostedContent(widget, true);
}

bool MatchesSliverBuilder(const DomNode* node, const RuntimeCallbacks& cb) {
  return IsBuilderName(node->name) &&
         ((IsGridBuilderName(node->name) && cb.new_grid_builder != nullptr) ||
          (IsListBuilderName(node->name) && cb.new_list_builder != nullptr));
}

// `<list-builder>`/`<grid-builder>`: a virtualized sliver.  Items are not
// built here; the sliver requests them through onBuildChild.
// Slivers are consumed by the ancestor scroll view; do not wrap in a
// YGNode (a ParentDataWidget under a sliver is invalid).
WidgetContent BuildSliverBuilderContent(DomNode* node,
                                        const RuntimeCallbacks& cb) {
  const AppStyle& style = node->style;
  NodeBuilder& state = BuilderOf(node);
  state.kind = IsGridBuilderName(node->name) ? 1 : 0;
  state.child_count = static_cast<int>(node->attrs.Number("child-count", 0.0));
  state.child_height =
      static_cast<float>(node->attrs.Number("child-height", 0.0));
  state.cross_axis_count = std::max(
      1, static_cast<int>(node->attrs.Number("cross-axis-count", 2.0)));
  state.main_spacing = static_cast<float>(GridMainGap(node));
  state.cross_spacing = static_cast<float>(GridCrossGap(node));
  state.max_cross_extent =
      static_cast<float>(node->attrs.Number("max-cross-axis-extent", 0.0));
  state.background = style.has_background ? style.background : 0u;
  state.synced_child_count = state.child_count;
  state.synced_child_height = state.child_height;
  state.synced_cross_axis_count = state.cross_axis_count;
  state.synced_main_spacing = state.main_spacing;
  state.synced_cross_spacing = state.cross_spacing;
  state.synced_max_cross_extent = state.max_cross_extent;
  state.synced_background = state.background;
  Dart_Handle empty = Dart_NewList(0);
  Dart_Handle builder = Dart_Null();
  if (state.kind == 1) {
    builder = cb.new_grid_builder(
        node->address, empty,
        DartIndex(GridIsMasonry(node) ? GridBuilderType::kMasonry
                                      : GridBuilderType::kAligned),
        state.child_count, state.cross_axis_count, state.main_spacing,
        state.cross_spacing, state.max_cross_extent, style.padding[0],
        style.padding[1], style.padding[2], style.padding[3], state.background,
        reinterpret_cast<void*>(&OnBuilderBuildChild),
        reinterpret_cast<void*>(&OnBuilderDisposeChild));
  } else {
    builder = cb.new_list_builder(
        node->address, empty,
        static_cast<uint8_t>(node->attrs.Number("type", 0.0)),
        state.child_count, state.child_height, style.padding[0],
        style.padding[1], style.padding[2], style.padding[3], state.background,
        reinterpret_cast<void*>(&OnBuilderBuildChild),
        reinterpret_cast<void*>(&OnBuilderDisposeChild));
  }
  if (Dart_IsError(builder) || Dart_IsNull(builder)) {
    ReportDartError("appservice NewListBuilder/NewGridBuilder", builder);
    return StandaloneContent(Dart_Null());
  }
  state.builder_p = Dart_NewPersistentHandle(builder);
  g_page->builders.by_address[node->address] = node;
  SKY_LOG(kDebug, kLogRuntime, "builder #%u: %s count=%d item=%gx%g", node->id,
          state.kind == 1 ? "grid" : "list", state.child_count,
          static_cast<double>(node->measured_w),
          static_cast<double>(state.child_height));
  return StandaloneContent(builder);
}

bool MatchesSwiper(const DomNode* node, const RuntimeCallbacks& cb) {
  return IsSwiperNode(node);
}

WidgetContent BuildSwiperContent(DomNode* node, const RuntimeCallbacks& cb) {
  auto* newSwiper = g_page != nullptr && g_page->holder != nullptr
                        ? PageCallbacks().new_swiper
                        : nullptr;
  if (newSwiper == nullptr) return StandaloneContent(Dart_Null());
  std::vector<Dart_Handle> item_widgets;
  item_widgets.reserve(node->children.size());
  for (DomNode* child : node->children) {
    if (child == nullptr || child->released || child->style.display_none) {
      continue;
    }
    // PageView positions the pages itself; item YGNodes must be laid out at
    // the origin (the page-wide pass positioned them side by side).
    MeasureNode(child, node->measured_w, true, node->measured_h, true);
    Dart_Handle widget = BuildAtOrigin(child, child->measured_h, cb);
    if (widget != nullptr && !Dart_IsError(widget)) {
      item_widgets.push_back(widget);
    }
  }
  Dart_Handle children = NewWidgetList(item_widgets);
  const bool vertical = node->attrs.Bool("vertical", false);
  uint32_t dot_color = ParseColorString(
      node->attrs.Text("indicator-color", "").c_str(), 0x4D000000u);
  uint32_t active_color = ParseColorString(
      node->attrs.Text("indicator-active-color", "").c_str(), 0xFFFFFFFFu);
  double previous_margin = 0.0;
  double next_margin = 0.0;
  {
    const std::string raw = node->attrs.Text("previous-margin", "");
    if (!raw.empty()) ParsePxToken(raw, &previous_margin);
  }
  {
    const std::string raw = node->attrs.Text("next-margin", "");
    if (!raw.empty()) ParsePxToken(raw, &next_margin);
  }
  const std::string easing = node->attrs.Text("easing-function", "default");
  Dart_Handle easing_handle = Dart_NewStringFromCString(easing.c_str());
  // The handler id is the node id; package:skyline reports it back through
  // ShouldGestureResponse so the nested scroll view can yield at its edges.
  NativeGestureRecognizerNative recognizer =
      MakeSwiperGestureRecognizer(node->id, vertical);
  Dart_Handle swiper = newSwiper(
      node->address, 0 /* layoutType */, 0 /* transformerType */,
      0 /* indicatorType */, node->attrs.Bool("indicator-dots", false) ? 1 : 0,
      0.0f, 0.0f,
      // Unset alignment: SkylineSwiper only accepts [-1, 1]; NaN keeps its
      // default (bottom-centre for horizontal, right-centre for vertical).
      std::nan(""), std::nan(""), 3.0f, 6.0f, 3.0f, 6.0f, 6.0f, dot_color,
      active_color, vertical ? 1 : 0, vertical ? 1 : 3,
      node->attrs.Bool("circular", false) ? 1 : 0,
      node->attrs.Bool("autoplay", false) ? 1 : 0,
      static_cast<uint32_t>(node->attrs.Number("interval", 5000.0)),
      static_cast<uint32_t>(node->attrs.Number("duration", 500.0)),
      easing_handle, static_cast<uint32_t>(node->attrs.Number("current", 0.0)),
      0.0f,
      static_cast<float>(
          std::max(1.0, node->attrs.Number("display-multiple-items", 1.0))),
      node->attrs.Bool("snap-to-edge", false) ? 1 : 0,
      static_cast<float>(previous_margin), static_cast<float>(next_margin),
      const_cast<NativeGestureRecognizerNative*>(&recognizer), 1,
      reinterpret_cast<void*>(&SwiperOnChange),
      reinterpret_cast<void*>(&SwiperOnScroll), children);
  if (Dart_IsError(swiper)) {
    ReportDartError("appservice NewSwiper", swiper);
    return StandaloneContent(Dart_Null());
  }
  HandlesOf(node).swiper_p = Dart_NewPersistentHandle(swiper);
  InstallSwiperCallbacks(node);
  SKY_LOG(kDebug, kLogRuntime, "swiper #%u: vertical=%d current=%g items=%zu",
          node->id, vertical ? 1 : 0, node->attrs.Number("current", 0.0),
          item_widgets.size());
  // SkylineSwiper has no background/border parameters; without the CSS box
  // wrapper a CSS background on the swiper element
  // (`.product-list-wrapper{background: white}`) never paints, unlike the
  // official engine.
  return HostedContent(swiper, true);
}

bool MatchesPickerColumn(const DomNode* node, const RuntimeCallbacks& cb) {
  return IsPickerViewColumnNode(node);
}

WidgetContent BuildPickerColumnContent(DomNode* node,
                                       const RuntimeCallbacks& cb) {
  auto* newPickerColumn = g_page != nullptr && g_page->holder != nullptr
                              ? PageCallbacks().new_picker_view_column
                              : nullptr;
  if (newPickerColumn == nullptr) return StandaloneContent(Dart_Null());
  // The official column falls back to a 34px indicator (the picker-view's
  // default `indicator-style`) when none is set.
  const double indicator_height = node->attrs.Number("indicator-height", 34.0);
  std::vector<Dart_Handle> item_widgets;
  item_widgets.reserve(node->children.size());
  for (DomNode* child : node->children) {
    if (child == nullptr || child->released || child->style.display_none) {
      continue;
    }
    // Each row is a root YGNode: like the official engine its margins offset
    // it within its slot and narrow it, as for a scroll-view child.
    MeasurePickerRow(child);
    ResetNodeLayoutToOrigin(child);
    ApplySliverMargins(child);
    Dart_Handle widget = BuildWidget(child, cb, true);
    if (widget != nullptr && !Dart_IsError(widget)) {
      item_widgets.push_back(widget);
    }
  }
  Dart_Handle children = NewWidgetList(item_widgets);
  // The band's border and background come from the SDK's setIndicatorStyle
  // (see BridgeElement); the column's own CSS box is painted around it.
  const IndicatorDecoration band =
      ParseIndicatorStyle(node->attrs.Text("indicator-style", ""), SharedMedia());
  Dart_Handle column = newPickerColumn(
      node->address, static_cast<uint32_t>(node->attrs.Number("value", 0.0)),
      static_cast<float>(indicator_height), band.border_width[3],
      band.border_width[0], band.border_width[1], band.border_width[2],
      band.border_color[3], band.border_color[0], band.border_color[1],
      band.border_color[2], band.border_style[3], band.border_style[0],
      band.border_style[1], band.border_style[2], band.background,
      node->attrs.Bool("immediate-change", false) ? 1 : 0,
      node->attrs.Bool("magnifier", true) ? 1 : 0,
      node->attrs.Number("magnification", 1.0),
      node->attrs.Number("over-and-under-center-opacity", 0.447),
      reinterpret_cast<void*>(&PickerColumnOnChange),
      reinterpret_cast<void*>(&PickerColumnOnStart),
      reinterpret_cast<void*>(&PickerColumnOnEnd), children);
  if (Dart_IsError(column)) {
    ReportDartError("appservice NewPickerViewColumn", column);
    return StandaloneContent(Dart_Null());
  }
  HandlesOf(node).picker_column_p = Dart_NewPersistentHandle(column);
  InstallPickerColumnCallbacks(node);
  SKY_LOG(kDebug, kLogRuntime, "picker column #%u: current=%g items=%zu",
          node->id, node->attrs.Number("value", 0.0), item_widgets.size());
  return HostedContent(column, true);
}

bool MatchesSelection(const DomNode* node, const RuntimeCallbacks& cb) {
  return IsSelectionNode(node);
}

WidgetContent BuildSelectionContent(DomNode* node, const RuntimeCallbacks& cb) {
  auto* newSelection = g_page != nullptr && g_page->holder != nullptr
                           ? PageCallbacks().new_selection
                           : nullptr;
  if (newSelection == nullptr) return StandaloneContent(Dart_Null());
  Dart_Handle child = Dart_Null();
  for (DomNode* item : node->children) {
    if (item == nullptr || item->released || item->style.display_none) {
      continue;
    }
    Dart_Handle widget = BuildWidget(item, cb, true);
    if (widget != nullptr && !Dart_IsError(widget) && !Dart_IsNull(widget)) {
      child = widget;
      break;
    }
  }
  const uint32_t handle_color = ParseColorString(
      node->attrs.Text("selection-handle-color", "").c_str(), 0u);
  const uint32_t selection_color =
      ParseColorString(node->attrs.Text("selection-color", "").c_str(), 0u);
  Dart_Handle selection = newSelection(
      node->address, node->attrs.Bool("disable-context-menu", false) ? 1 : 0,
      reinterpret_cast<void*>(&SelectionOnChangeCallback), handle_color,
      selection_color, child);
  if (Dart_IsError(selection)) {
    ReportDartError("appservice NewSelection", selection);
    return StandaloneContent(Dart_Null());
  }
  HandlesOf(node).selection_p = Dart_NewPersistentHandle(selection);
  InstallSelectionCallbacks(node);
  return HostedContent(selection);
}

}  // namespace appservice
