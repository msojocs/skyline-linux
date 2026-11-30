// Post-attach updates.
//
// Structural batches (create/append/remove/...) rebuild the root's children and
// swap them through `YGConnectorUpdateChildren`.  Style/text-only batches use
// the fine-grained runtime callbacks (`DecoratedBoxUpdateColor`,
// `DecoratedBoxUpdateBorder`, `OpacityUpdateOpacity`, `TextSpanUpdate*`,
// `TextApplyUpdate`) and re-run the layout pass against the existing buffers.
//
// ApplyTargetedUpdates diffs every node's style against its baseline, turns
// the diff into a change set (rebuild / relayout / republished rects) and runs
// the per-widget updaters below.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_update.hh"

namespace appservice {

namespace {

// -- style diff
// ----------------------------------------------------------------

bool Nearly(float a, float b) { return std::fabs(a - b) < 0.01f; }

bool SameFloatOrNan(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) {
    return std::isnan(a) && std::isnan(b);
  }
  return std::fabs(a - b) < 0.01f;
}

bool SameCssPositionAxis(const CssPositionAxis& a, const CssPositionAxis& b) {
  return std::fabs(a.value - b.value) <= 0.001f && a.percent == b.percent &&
         a.from_end == b.from_end;
}

// Background box properties shared by background images and linear gradients.
bool SameBackgroundBox(const AppStyle& a, const AppStyle& b) {
  return a.background_fit == b.background_fit &&
         a.has_background_size == b.has_background_size &&
         Nearly(a.background_size_width, b.background_size_width) &&
         Nearly(a.background_size_height, b.background_size_height) &&
         a.background_size_width_percent == b.background_size_width_percent &&
         a.background_size_height_percent == b.background_size_height_percent &&
         a.background_repeat == b.background_repeat &&
         SameCssPositionAxis(a.background_position_x,
                             b.background_position_x) &&
         SameCssPositionAxis(a.background_position_y, b.background_position_y);
}

bool SameGradient(const AppStyle& a, const AppStyle& b) {
  if (a.has_gradient != b.has_gradient) return false;
  if (!a.has_gradient) return true;
  if (!SameBackgroundBox(a, b)) return false;
  if (a.gradient_kind != b.gradient_kind) return false;
  if (std::fabs(a.gradient_angle - b.gradient_angle) > 0.001) return false;
  if (a.gradient_colors != b.gradient_colors) return false;
  if (a.gradient_stops.size() != b.gradient_stops.size()) return false;
  if (a.gradient_stop_percent != b.gradient_stop_percent) return false;
  for (size_t i = 0; i < a.gradient_stops.size(); i++) {
    if (std::fabs(a.gradient_stops[i] - b.gradient_stops[i]) > 0.001) {
      return false;
    }
  }
  if (std::fabs(a.gradient_center_x - b.gradient_center_x) > 0.001 ||
      std::fabs(a.gradient_center_y - b.gradient_center_y) > 0.001) {
    return false;
  }
  if (a.gradient_center_x_percent != b.gradient_center_x_percent ||
      a.gradient_center_y_percent != b.gradient_center_y_percent) {
    return false;
  }
  if (std::fabs(a.gradient_radius - b.gradient_radius) > 0.001) return false;
  if (a.gradient_radial_size != b.gradient_radial_size) return false;
  return true;
}

bool ShadowChanged(const AppStyle& before, const AppStyle& after) {
  return before.has_shadow != after.has_shadow ||
         before.shadow_color != after.shadow_color ||
         !Nearly(before.shadow_offset_x, after.shadow_offset_x) ||
         !Nearly(before.shadow_offset_y, after.shadow_offset_y) ||
         !Nearly(before.shadow_blur, after.shadow_blur) ||
         !Nearly(before.shadow_spread, after.shadow_spread) ||
         before.shadow_inset != after.shadow_inset;
}

bool TransformChanged(const AppStyle& before, const AppStyle& after) {
  return before.has_transform != after.has_transform ||
         std::memcmp(before.transform, after.transform,
                     sizeof(before.transform)) != 0 ||
         !SameFloatOrNan(before.translate_percent_x,
                         after.translate_percent_x) ||
         !SameFloatOrNan(before.translate_percent_y,
                         after.translate_percent_y) ||
         !SameFloatOrNan(before.transform_origin_x, after.transform_origin_x) ||
         !SameFloatOrNan(before.transform_origin_y, after.transform_origin_y) ||
         !SameFloatOrNan(before.transform_origin_x_percent,
                         after.transform_origin_x_percent) ||
         !SameFloatOrNan(before.transform_origin_y_percent,
                         after.transform_origin_y_percent) ||
         !SameFloatOrNan(before.transform_origin_z, after.transform_origin_z);
}

bool StyleNeedsRebuild(const NodeHandles& handles, const AppStyle& before,
                       const AppStyle& after) {
  if (before.display_none != after.display_none) return true;
  if (before.clip != after.clip) return true;
  // softWrap/overflow are baked into the Flutter text widget at creation.
  if (before.white_space != after.white_space ||
      before.text_overflow != after.text_overflow) {
    return true;
  }
  // A different background image URL (or gaining/losing one) needs a fresh
  // decorated-box registration/load; size/position changes repaint in place.
  if (before.background_image != after.background_image) return true;
  // The text widget's fallback chain is fixed at creation time, so a font
  // family change needs a rebuild (font loads themselves use targeted
  // relayout).
  if (before.font_families != after.font_families) return true;
  // Presence changes can be handled in place once the corresponding widget
  // handles already exist (notably during an opacity/background transition).
  if (handles.decorated_box_p == nullptr &&
      before.has_background != after.has_background) {
    return true;
  }
  if (handles.decorated_box_p == nullptr &&
      HasBorder(before) != HasBorder(after)) {
    return true;
  }
  if (handles.opacity_widget_p == nullptr &&
      (before.opacity < 0.999) != (after.opacity < 0.999)) {
    return true;
  }
  if (handles.decorated_box_p == nullptr &&
      before.has_shadow != after.has_shadow) {
    return true;
  }
  if (handles.decorated_box_p == nullptr &&
      before.has_gradient != after.has_gradient) {
    return true;
  }
  if (handles.decorated_box_p == nullptr && RadiiChanged(before, after)) {
    return true;
  }
  return false;
}

// True when a style diff can change box metrics.  Paint-only changes (colour,
// background, opacity, border colour, shadow, gradient, radius, transform) do
// not require a full layout pass; skipping it keeps class-driven highlight
// updates in the millisecond range on large pages.
bool LayoutAffectingStyleChanged(const AppStyle& a, const AppStyle& b) {
  const auto ne = [](double x, double y) {
    return x != y && !(std::isnan(x) && std::isnan(y));
  };
  if (a.row != b.row || a.justify != b.justify || a.align != b.align ||
      a.align_self != b.align_self || a.wrap != b.wrap ||
      a.align_content != b.align_content || a.order != b.order ||
      a.inline_block != b.inline_block || a.inline_level != b.inline_level ||
      ne(a.gap, b.gap) || ne(a.row_gap, b.row_gap) ||
      ne(a.column_gap, b.column_gap) || a.position != b.position) {
    return true;
  }
  for (int i = 0; i < 4; i++) {
    if (ne(a.padding[i], b.padding[i]) || ne(a.margin[i], b.margin[i]) ||
        ne(a.padding_percent[i], b.padding_percent[i]) ||
        ne(a.margin_percent[i], b.margin_percent[i]) ||
        ne(a.inset[i], b.inset[i]) ||
        ne(a.inset_percent[i], b.inset_percent[i]) ||
        ne(a.side_border_width[i], b.side_border_width[i])) {
      return true;
    }
  }
  if (ne(a.width, b.width) || ne(a.height, b.height) ||
      ne(a.width_percent, b.width_percent) ||
      ne(a.height_percent, b.height_percent) ||
      ne(a.aspect_ratio, b.aspect_ratio) || a.box_sizing != b.box_sizing ||
      ne(a.min_width, b.min_width) || ne(a.max_width, b.max_width) ||
      ne(a.min_height, b.min_height) || ne(a.max_height, b.max_height) ||
      ne(a.flex, b.flex) || a.has_flex != b.has_flex ||
      ne(a.flex_shrink, b.flex_shrink) ||
      a.has_flex_shrink != b.has_flex_shrink ||
      ne(a.flex_basis, b.flex_basis) ||
      ne(a.flex_basis_percent, b.flex_basis_percent) ||
      ne(a.border_width, b.border_width)) {
    return true;
  }
  // Text metrics: content, font size, line height and letter spacing decide
  // the measured text box.
  if (ne(a.font_size, b.font_size) || ne(a.line_height, b.line_height) ||
      ne(a.line_height_factor, b.line_height_factor) ||
      ne(a.letter_spacing, b.letter_spacing) ||
      a.font_families != b.font_families || a.max_lines != b.max_lines ||
      a.white_space != b.white_space) {
    return true;
  }
  return false;
}

// -- change set
// ----------------------------------------------------------------

// What one targeted-update pass has to do after the in-place updaters ran.
struct TargetedUpdate {
  // YGNodes of the updated nodes, invalidated once the pass is done.
  std::vector<Dart_Handle> yoga_nodes;
  // Some node needs widgets the updaters cannot patch; the page is rebuilt.
  bool rebuild = false;
  bool layout_needed = false;
  // Paint-only style updates can still move the published box: animated
  // transforms (half-screen's sheet slides with `translateY`) change the
  // appservice hit-test geometry.  Republish the rect snapshot even when no
  // layout pass is required, otherwise the sheet's hit area stays at its
  // closed position and taps/scroll inside it miss.
  bool rects_dirty = false;
};

// The paragraph properties of a text node that differ from its baseline.
struct TextChanges {
  std::string value;
  // Flutter line-height multiplier of the current style.
  double after_height = 0.0;
  bool text_changed = false;
  bool color_changed = false;
  bool size_changed = false;
  bool weight_changed = false;
  bool style_changed = false;
  bool height_changed = false;
  bool spacing_changed = false;
  bool align_changed = false;
  bool max_lines_changed = false;

  bool Any() const {
    return text_changed || color_changed || size_changed || weight_changed ||
           style_changed || height_changed || spacing_changed ||
           align_changed || max_lines_changed;
  }
  bool AffectsLayout() const {
    return text_changed || size_changed || weight_changed || style_changed ||
           height_changed || spacing_changed;
  }
};

TextChanges DiffText(const DomNode* node, const StyleBaseline& baseline) {
  const AppStyle& before = baseline.style;
  const AppStyle& after = node->style;
  TextChanges changes;
  changes.value = NodeNormalizedText(node);
  changes.text_changed = changes.value != baseline.text;
  changes.color_changed = before.color != after.color;
  changes.size_changed = std::fabs(before.font_size - after.font_size) > 0.01;
  changes.weight_changed = before.font_weight != after.font_weight;
  changes.style_changed = before.font_style != after.font_style;
  const double before_height = before.line_height > 0
                                   ? before.line_height / before.font_size
                                   : before.line_height_factor;
  changes.after_height = after.line_height > 0
                             ? after.line_height / after.font_size
                             : after.line_height_factor;
  changes.height_changed =
      std::fabs(before_height - changes.after_height) > 0.01;
  changes.spacing_changed =
      (std::isnan(before.letter_spacing) != std::isnan(after.letter_spacing)) ||
      (!std::isnan(before.letter_spacing) &&
       !std::isnan(after.letter_spacing) &&
       std::fabs(before.letter_spacing - after.letter_spacing) > 0.01);
  changes.align_changed = before.text_align != after.text_align;
  changes.max_lines_changed = before.max_lines != after.max_lines;
  return changes;
}

// -- updaters
// ------------------------------------------------------------------

// Patches the text span and paragraph in place; false when the node has no
// text widget (or the page lacks the span updaters) and must be rebuilt.
bool UpdateText(const NodeHandles& handles, const TextChanges& changes,
                const AppStyle& after, const RuntimeCallbacks& cb) {
  if (handles.text_span_p == nullptr || handles.text_widget_p == nullptr ||
      cb.text_span_update_text == nullptr || cb.text_apply_update == nullptr) {
    return false;
  }
  Dart_Handle span = Dart_HandleFromPersistent(handles.text_span_p);
  Dart_Handle widget = Dart_HandleFromPersistent(handles.text_widget_p);
  if (changes.text_changed) {
    Dart_Handle value = Dart_NewStringFromCString(changes.value.c_str());
    if (!Dart_IsError(value)) cb.text_span_update_text(span, value);
  }
  if (changes.color_changed && cb.text_span_update_text_color != nullptr) {
    cb.text_span_update_text_color(span, after.color);
  }
  if (changes.size_changed && cb.text_span_update_font_size != nullptr) {
    cb.text_span_update_font_size(span, after.font_size);
  }
  if (changes.weight_changed && cb.text_span_update_font_weight != nullptr) {
    cb.text_span_update_font_weight(span,
                                    static_cast<uint8_t>(after.font_weight));
  }
  if (changes.style_changed && cb.text_span_update_font_style != nullptr) {
    cb.text_span_update_font_style(span,
                                   static_cast<uint8_t>(after.font_style));
  }
  if (changes.height_changed && cb.text_span_update_line_height != nullptr) {
    cb.text_span_update_line_height(span, changes.after_height);
  }
  if (changes.spacing_changed &&
      cb.text_span_update_letter_spacing != nullptr) {
    cb.text_span_update_letter_spacing(span, std::isnan(after.letter_spacing)
                                                 ? std::nan("")
                                                 : after.letter_spacing);
  }
  if (changes.align_changed && cb.text_update_text_align != nullptr) {
    cb.text_update_text_align(widget, static_cast<uint8_t>(after.text_align));
  }
  if (changes.max_lines_changed && cb.text_update_max_lines != nullptr) {
    cb.text_update_max_lines(widget, after.max_lines);
  }
  cb.text_apply_update(widget, 1);
  return true;
}

void UpdateBorderSides(Dart_Handle decorated, const AppStyle& after,
                       DecoratedBoxUpdateBorderFn update_border) {
  double widths[4] = {0, 0, 0, 0};
  uint32_t colors[4] = {0u, 0u, 0u, 0u};
  uint8_t styles[4] = {0, 0, 0, 0};
  for (int side = 0; side < 4; side++) {
    widths[side] = EffectiveBorderWidth(after, side);
    if (widths[side] > 0.0) {
      colors[side] = EffectiveBorderColor(after, side);
      styles[side] = 1;
    }
  }
  update_border(decorated, widths[3], widths[0], widths[1], widths[2],
                colors[3], colors[0], colors[1], colors[2], styles[3],
                styles[0], styles[1], styles[2]);
}

// Repaints the decorated box in place; false when the page lacks the radius
// or gradient updater the change needs.
bool UpdateDecoratedBox(Dart_Handle decorated, const AppStyle& before,
                        const AppStyle& after, const RuntimeCallbacks& cb) {
  auto* update_color = cb.decorated_box_update_color;
  auto* update_border = cb.decorated_box_update_border;
  auto* update_shadow = cb.decorated_box_update_shadow;
  auto* update_radius = cb.decorated_box_update_border_side_radius;
  auto* update_gradient = cb.decorated_box_update_gradient;
  auto* clear_gradient = cb.decorated_box_clear_gradient;
  // A removed background (e.g. the old A-Z letter losing `.selected`)
  // must clear the existing decorated box; color 0 is transparent.
  if (before.has_background != after.has_background &&
      update_color != nullptr) {
    update_color(decorated, after.has_background ? after.background : 0u);
  } else if (after.has_background && before.background != after.background &&
             update_color != nullptr) {
    update_color(decorated, after.background);
  }
  if (BorderSidesChanged(before, after) && update_border != nullptr) {
    UpdateBorderSides(decorated, after, update_border);
  }
  if (ShadowChanged(before, after) && update_shadow != nullptr) {
    update_shadow(decorated, BuildBoxShadowList(after));
  }
  if (RadiiChanged(before, after)) {
    if (update_radius == nullptr) return false;
    static const uint8_t kEdges[4] = {5, 6, 8, 7};  // TL,TR,BR,BL
    for (int corner = 0; corner < 4; corner++) {
      const float radius = EffectiveCornerRadius(after, corner);
      const uint8_t is_percent = CornerRadiusPercent(after, corner) ? 1 : 0;
      update_radius(decorated, kEdges[corner], radius, radius, is_percent,
                    is_percent);
    }
  }
  if (!SameGradient(before, after)) {
    if (after.has_gradient) {
      if (update_gradient == nullptr) return false;
      update_gradient(decorated, BuildGradientHandle(after));
    } else {
      if (clear_gradient == nullptr) return false;
      clear_gradient(decorated);
    }
  }
  // background-size / position / repeat apply to the natively painted
  // background image; mark it dirty so the onPaint callback re-runs.
  if (!after.background_image.empty() && !SameBackgroundBox(before, after)) {
    auto* mark_paint = cb.background_image_mark_need_paint;
    if (mark_paint != nullptr) mark_paint(decorated);
  }
  return true;
}

// False when the page lacks the ClipRRect radius updater.
bool UpdateClipRadius(Dart_PersistentHandle clip_p, const AppStyle& after,
                      const RuntimeCallbacks& cb) {
  auto* update_clip_radius = cb.clip_rrect_update_radius;
  if (update_clip_radius == nullptr) return false;
  const double tl = EffectiveCornerRadius(after, 0);
  const double tr = EffectiveCornerRadius(after, 1);
  const double br = EffectiveCornerRadius(after, 2);
  const double bl = EffectiveCornerRadius(after, 3);
  const uint8_t tl_pct = CornerRadiusPercent(after, 0) ? 1 : 0;
  const uint8_t tr_pct = CornerRadiusPercent(after, 1) ? 1 : 0;
  const uint8_t br_pct = CornerRadiusPercent(after, 2) ? 1 : 0;
  const uint8_t bl_pct = CornerRadiusPercent(after, 3) ? 1 : 0;
  update_clip_radius(Dart_HandleFromPersistent(clip_p), tl, tl, tr, tr, bl, bl,
                     br, br, tl_pct, tl_pct, tr_pct, tr_pct, bl_pct, bl_pct,
                     br_pct, br_pct);
  return true;
}

// Patches the box widgets (decorated box, clip, opacity) and pointer events in
// place; false when the node must be rebuilt instead.
bool UpdateBox(const NodeHandles& handles, const AppStyle& before,
               const AppStyle& after, const RuntimeCallbacks& cb,
               TargetedUpdate* batch) {
  if (handles.decorated_box_p != nullptr &&
      !UpdateDecoratedBox(Dart_HandleFromPersistent(handles.decorated_box_p),
                          before, after, cb)) {
    return false;
  }
  if (handles.clip_widget_p != nullptr && RadiiChanged(before, after) &&
      !UpdateClipRadius(handles.clip_widget_p, after, cb)) {
    return false;
  }
  auto* update_opacity = cb.opacity_update_opacity;
  if (handles.opacity_widget_p != nullptr && update_opacity != nullptr &&
      std::fabs(before.opacity - after.opacity) > 0.001) {
    Dart_Handle opacity = Dart_HandleFromPersistent(handles.opacity_widget_p);
    update_opacity(opacity, after.opacity);
  }
  if (before.pointer_events_none != after.pointer_events_none) {
    batch->rects_dirty = true;
    if (handles.yoga_node_p != nullptr && g_page != nullptr &&
        g_page->holder != nullptr) {
      auto* update = PageCallbacks().yg_node_update_pointer_events;
      if (update != nullptr) {
        update(Dart_HandleFromPersistent(handles.yoga_node_p),
               after.pointer_events_none ? 1 : 0);
      }
    }
  }
  if (before.z_index != after.z_index) batch->rects_dirty = true;
  return true;
}

// CSS transform updates reuse the existing YGNode.  This also lets a
// `transform` transition animate without rebuilding the page.
void UpdateTransform(const DomNode* node, NodeHandles& handles,
                     const AppStyle& after) {
  if (handles.yoga_node_p == nullptr || g_page == nullptr ||
      g_page->holder == nullptr) {
    return;
  }
  auto* setup = PageCallbacks().yg_node_setup_transform;
  auto* origin = PageCallbacks().yg_node_update_transform_origin_and_alignment;
  if (setup == nullptr) return;
  Dart_Handle matrix = Dart_NewTypedData(Dart_TypedData_kFloat64, 16);
  if (Dart_IsError(matrix)) return;
  Dart_TypedData_Type data_type = Dart_TypedData_kInvalid;
  void* data = nullptr;
  intptr_t length = 0;
  if (!Dart_IsError(
          Dart_TypedDataAcquireData(matrix, &data_type, &data, &length)) &&
      data_type == Dart_TypedData_kFloat64 && length == 16 && data != nullptr) {
    auto* values = static_cast<double*>(data);
    BuildTransformMatrix(after, node->measured_w, node->measured_h, values);
  }
  Dart_TypedDataReleaseData(matrix);
  Dart_Handle yoga = Dart_HandleFromPersistent(handles.yoga_node_p);
  setup(yoga, matrix);
  if (origin != nullptr) {
    double origin_x = 0.0;
    double origin_y = 0.0;
    ResolveTransformOrigin(after, node->measured_w, node->measured_h, &origin_x,
                           &origin_y);
    origin(yoga, origin_x, origin_y, -1.0, -1.0);
  }
  if (node->tag == "text" && handles.text_widget_p != nullptr) {
    auto* paragraph_mark =
        PageCallbacks().render_paragraph_native_mark_needs_layout;
    if (paragraph_mark != nullptr) {
      paragraph_mark(Dart_HandleFromPersistent(handles.text_widget_p));
    }
  }
  DeletePersistent(&handles.transform_p);
  handles.transform_p = Dart_NewPersistentHandle(matrix);
}

// Diffs `node` against its baseline and patches its widgets in place, or
// flags the page for a rebuild.  The baseline only advances once every
// updater succeeded.
void UpdateNode(const DomNode* node, NodeHandles& handles,
                const RuntimeCallbacks& cb, TargetedUpdate* batch) {
  const auto found_baseline = g_page->baselines.find(node->id);
  if (found_baseline == g_page->baselines.end()) {
    // The node has no baseline to diff against; leave it for the rebuild
    // but keep applying paint updates to the rest of the tree.
    batch->rebuild = true;
    return;
  }
  StyleBaseline& baseline = found_baseline->second;
  if (StyleNeedsRebuild(handles, baseline.style, node->style)) {
    batch->rebuild = true;
    return;
  }
  const AppStyle& before = baseline.style;
  const AppStyle& after = node->style;
  if (LayoutAffectingStyleChanged(before, after)) batch->layout_needed = true;

  if (node->tag == "text") {
    const TextChanges changes = DiffText(node, baseline);
    if (changes.AffectsLayout()) batch->layout_needed = true;
    if (changes.Any() && !UpdateText(handles, changes, after, cb)) {
      // Update the style baseline even though this node has no text widget
      // (raw text runs are painted by their owning <text>).  Without this
      // every transition tick requests another rebuild and the
      // interpolated transform frames are never presented.
      baseline.style = after;
      baseline.text = NodeNormalizedText(node);
      batch->rebuild = true;
      return;
    }
  } else if (!UpdateBox(handles, before, after, cb, batch)) {
    batch->rebuild = true;
    return;
  }
  if (TransformChanged(before, after)) {
    batch->rects_dirty = true;
    UpdateTransform(node, handles, after);
  }
  if (handles.yoga_node_p != nullptr) {
    batch->yoga_nodes.push_back(Dart_HandleFromPersistent(handles.yoga_node_p));
  }
  baseline.style = after;
  if (node->tag == "text") baseline.text = NodeNormalizedText(node);
}

// The page-wide measure + layout pass against the existing layout buffers.
void LayoutPageInPlace(DomNode* root) {
  const MediaEnvironment media = SharedMedia();
  const float viewport_w = media.LayoutWidth();
  const float viewport_h = media.LayoutHeight();
  MeasureNode(root, viewport_w, true, viewport_h, true);
  root->measured_w = viewport_w;
  root->measured_h = viewport_h;
  std::vector<NodeMetric> metrics;
  LayoutNode(root, 0.0f, 0.0f, viewport_w, viewport_h, media, &metrics);
  WriteLayoutMetrics(metrics);
  // Sliver-hosted subtrees are positioned by Flutter; restore their
  // origin-relative buffers clobbered by the page-wide pass above.
  RestoreSliverLayoutMetrics();
  PublishNodeRects();
}

// Invalidates the updated YGNodes and the page root so the patched widgets
// are laid out and painted again.
void MarkUpdatedNodes(const TargetedUpdate& batch,
                      MarkYGNodeNeedsLayoutFn mark_needs_layout) {
  for (Dart_Handle widget : batch.yoga_nodes) mark_needs_layout(widget);
  if (g_page != nullptr && g_page->root_node != nullptr) {
    mark_needs_layout(Dart_HandleFromPersistent(g_page->root_node));
  }
}

}  // namespace

bool ApplyTargetedUpdates(RuntimeHolder* holder) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || g_page->root_node == nullptr) return false;
  DomNode* root = FindNode(g_page->root_id);
  if (root == nullptr) return false;

  const RuntimeCallbacks& cb = CallbacksOf(holder);
  auto* mark_needs_layout = cb.mark_yg_node_needs_layout;
  if (mark_needs_layout == nullptr) {
    return false;
  }

  ResolveStyles(root, nullptr);
  ComputeInlineWhitespace(root);

  TargetedUpdate batch;
  std::vector<DomNode*> pending;
  pending.push_back(root);
  while (!pending.empty()) {
    DomNode* node = pending.back();
    pending.pop_back();
    NodeHandles& handles = HandlesOf(node);
    for (DomNode* child : node->children) {
      if (!child->released) pending.push_back(child);
    }
    UpdateNode(node, handles, cb, &batch);
  }
  if (batch.rebuild) {
    // A pending rebuild must not postpone a running transform transition:
    // the interpolated matrices are already applied above, so publish them
    // and repaint now.  The deferred full rebuild still settles text metrics.
    if (batch.rects_dirty) PublishNodeRects();
    MarkUpdatedNodes(batch, mark_needs_layout);
    return false;
  }
  // Paint-only batch (colour / highlight / opacity): the layout snapshot is
  // still valid, so skip the page-wide measure + layout pass.  An animated
  // transform/pointer-events/z-index change still alters the published rects
  // the appservice hit test reads, so refresh the snapshot in that case.
  if (!batch.layout_needed) {
    if (batch.rects_dirty) {
      PublishNodeRects();
      // Transform changes are paint-only for layout, but the render objects
      // still need to be invalidated or a CSS transform transition only
      // shows its final value after the next full rebuild.
      MarkUpdatedNodes(batch, mark_needs_layout);
    }
    return true;
  }

  LayoutPageInPlace(root);
  MarkUpdatedNodes(batch, mark_needs_layout);
  SKY_LOG(kDebug, kLogRuntime, "appservice targeted update: %zu nodes",
          batch.yoga_nodes.size());
  return true;
}

void RelayoutAppServicePage(RuntimeHolder* holder) {
  SKY_DCHECK_UI_THREAD();
  if (g_page == nullptr || g_page->root_node == nullptr) return;
  DomNode* root = FindNode(g_page->root_id);
  auto* mark_needs_layout = CallbacksOf(holder).mark_yg_node_needs_layout;
  if (root == nullptr || mark_needs_layout == nullptr) return;
  LayoutPageInPlace(root);
  // Any box may have moved, so every YGNode re-reads its buffer.
  std::vector<DomNode*> pending{root};
  while (!pending.empty()) {
    DomNode* node = pending.back();
    pending.pop_back();
    if (HandlesOf(node).yoga_node_p != nullptr) {
      mark_needs_layout(Dart_HandleFromPersistent(HandlesOf(node).yoga_node_p));
    }
    for (DomNode* child : node->children) {
      if (!child->released) pending.push_back(child);
    }
  }
  mark_needs_layout(Dart_HandleFromPersistent(g_page->root_node));
}

}  // namespace appservice
