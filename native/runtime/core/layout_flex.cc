// Flexbox: the intrinsic size of a flex container's content and the placement
// of its items, single-line or wrapped.  Every view is a flex container
// (column unless `flex-direction: row`); `display: flex` only changes the
// shrink and cross-size clamping defaults.

#include "core/box.hh"
#include "core/layout_internal.hh"

namespace appservice {

namespace {

// One in-flow item, in main/cross axis terms.
struct FlexItem {
  DomNode* node = nullptr;
  float w = 0.0f;
  float h = 0.0f;
  float margin_main_start = 0.0f;
  float margin_cross_start = 0.0f;
  float margin_main_end = 0.0f;
  float margin_cross_end = 0.0f;
  float main = 0.0f;
  float cross = 0.0f;
  float base_main = 0.0f;
  float shrink = 0.0f;
};

// One line of a wrapped container.
struct FlexLine {
  std::vector<size_t> indices;
  float main = 0.0f;
  float cross = 0.0f;
  float flex_sum = 0.0f;
  float shrink_weight = 0.0f;
};

bool Grows(const AppStyle& style) {
  return style.has_flex && style.flex > 0.0f;
}

// Sizes one item inside the final content box: re-measures it so percentages
// resolve, maps its margins onto the flex axes and resolves the flex base
// size.
FlexItem MeasureFlexItem(const LayoutBox& box, DomNode* child,
                         float main_extent, bool in_scroll_view,
                         bool fill_share_wrapper) {
  const AppStyle& style = box.node->style;
  const float content_w = box.content_w;
  const float content_h = box.content_h;
  FlexItem layout;
  layout.node = child;
  const bool stretch_cross = !style.wrap &&
                             EffectiveAlign(style, child->style) == 0 &&
                             (style.row ? !HasExplicitHeight(child->style)
                                        : !HasExplicitWidth(child->style));
  SizeF measured = MeasureNode(child, content_w, !style.row && stretch_cross,
                               content_h, style.row && stretch_cross);
  if (fill_share_wrapper) measured = SizeF{content_w, content_h};
  layout.w = measured.w;
  layout.h = measured.h;
  if (style.row) {
    layout.w = std::max(layout.w, MinBoxWidth(child->style));
    // Align-items:stretch sizes the item's *margin box* to the line, so the
    // cross-axis margins come out of the stretched height (a `.tab-list`
    // with `margin: 0 24px` must be 342px wide inside a 390px column).
    if (stretch_cross) {
      layout.h = std::max(
          0.0f, content_h - child->style.margin[0] - child->style.margin[2]);
    }
    layout.margin_main_start = child->style.margin[3];
    layout.margin_main_end = child->style.margin[1];
    layout.margin_cross_start = child->style.margin[0];
    layout.margin_cross_end = child->style.margin[2];
    layout.cross = layout.h;
  } else {
    if (stretch_cross) {
      layout.w = std::max(
          0.0f, content_w - child->style.margin[3] - child->style.margin[1]);
    }
    // The official engine clamps a flex item's cross size to the line even
    // when the item declares a larger width (app-bar's navigation bar:
    // `width:100vw; padding-right` inside `display:flex`).  Block
    // containers let their children overflow, so this only applies to
    // display:flex.
    if (style.flex_container && !in_scroll_view &&
        EffectiveAlign(style, child->style) == 0 && layout.w > content_w) {
      layout.w = content_w;
    }
    layout.margin_main_start = child->style.margin[0];
    layout.margin_main_end = child->style.margin[2];
    layout.margin_cross_start = child->style.margin[3];
    layout.margin_cross_end = child->style.margin[1];
    layout.cross = layout.w;
  }
  const float measured_main = style.row ? layout.w : layout.h;
  layout.base_main =
      ResolveFlexBasis(child->style, style.row, main_extent, measured_main);
  layout.main = layout.base_main;
  if (style.row) {
    layout.w = layout.base_main;
  } else {
    layout.h = layout.base_main;
  }
  layout.shrink =
      EffectiveFlexShrink(child->style, in_scroll_view, style.flex_container);
  const uint32_t debug_node_id = LayoutDebugNodeId();
  if (debug_node_id != 0 && child->id == debug_node_id) {
    SKY_LOG(
        kDebug, kLogOps,
        "child-layout #%u measured=%gx%g layout=%gx%g base_main=%g "
        "main_extent=%g content=%gx%g in_scroll=%d stretch_cross=%d row=%d "
        "flex=%d/%g basis=%g pct=%g",
        child->id, static_cast<double>(measured.w),
        static_cast<double>(measured.h), static_cast<double>(layout.w),
        static_cast<double>(layout.h), static_cast<double>(layout.base_main),
        static_cast<double>(main_extent), static_cast<double>(content_w),
        static_cast<double>(content_h), in_scroll_view ? 1 : 0,
        stretch_cross ? 1 : 0, style.row ? 1 : 0, child->style.has_flex ? 1 : 0,
        static_cast<double>(child->style.flex),
        static_cast<double>(child->style.flex_basis),
        static_cast<double>(child->style.flex_basis_percent));
  }
  return layout;
}

// Grows or shrinks an item by its share of the line's free space.  Shrinking
// is weighted by the base size and stops at the item's min size.
void ResolveFlexibleLength(FlexItem* item, bool row, float free, float grow_sum,
                           float shrink_weight_sum) {
  if (free > 0.0f && grow_sum > 0.0f) {
    if (!Grows(item->node->style)) return;
    item->main += free * item->node->style.flex / grow_sum;
  } else if (free < 0.0f && shrink_weight_sum > 0.0f) {
    if (item->shrink <= 0.0f) return;
    const float overflow = -free;
    const float amount =
        overflow * (item->shrink * item->base_main) / shrink_weight_sum;
    const float min_main =
        row ? MinBoxWidth(item->node->style) : MinBoxHeight(item->node->style);
    item->main = std::max(min_main, item->main - amount);
  } else {
    return;
  }
  if (row) {
    item->w = item->main;
  } else {
    item->h = item->main;
  }
}

// Breaks the items into lines along the main axis.
std::vector<FlexLine> BreakFlexLines(const std::vector<FlexItem>& items,
                                     float main_gap, float main_extent) {
  std::vector<FlexLine> lines;
  for (size_t i = 0; i < items.size(); i++) {
    const FlexItem& child = items[i];
    const float outer_main =
        child.main + child.margin_main_start + child.margin_main_end;
    if (lines.empty()) lines.push_back(FlexLine());
    FlexLine* line = &lines.back();
    const float needed =
        line->indices.empty() ? outer_main : line->main + main_gap + outer_main;
    if (!line->indices.empty() && needed > main_extent + 0.01f) {
      lines.push_back(FlexLine());
      line = &lines.back();
    }
    if (!line->indices.empty()) line->main += main_gap;
    line->indices.push_back(i);
    line->main += outer_main;
    line->cross = std::max(line->cross, child.cross + child.margin_cross_start +
                                            child.margin_cross_end);
    if (Grows(child.node->style)) line->flex_sum += child.node->style.flex;
    line->shrink_weight += child.shrink * child.base_main;
  }
  return lines;
}

// Offset of an item's border box from the start of a line `line_cross` thick
// (align-items / align-self).
float CrossOffset(const FlexItem& item, int align, float line_cross) {
  const float cross_space =
      line_cross - item.cross - item.margin_cross_start - item.margin_cross_end;
  if (align == 2) return item.margin_cross_start + cross_space / 2.0f;
  if (align == 3) return item.margin_cross_start + cross_space;
  return item.margin_cross_start;
}

// Places one line's items: justify-content along the main axis, then the
// cross-axis alignment inside the line.  `gaps` is the total main-axis gap
// between the items.  Wrapped lines stretch their items to the line here;
// a single line was stretched when its items were measured.
void PlaceFlexLine(const LayoutBox& box, std::vector<FlexItem>* items,
                   const std::vector<size_t>& indices, float main_extent,
                   float gaps, float line_cross_pos, float line_cross,
                   bool stretch_to_line) {
  const AppStyle& style = box.node->style;
  float used_main = gaps;
  for (size_t index : indices) {
    const FlexItem& child = (*items)[index];
    used_main += child.main + child.margin_main_start + child.margin_main_end;
  }
  float leftover = main_extent - used_main;
  if (leftover < 0.0f) leftover = 0.0f;
  float justify_offset = 0.0f;
  float extra_gap = 0.0f;
  if (style.justify == 1) {
    justify_offset = leftover / 2.0f;
  } else if (style.justify == 2) {
    justify_offset = leftover;
  } else if (style.justify == 3 && indices.size() > 1) {
    extra_gap = leftover / static_cast<float>(indices.size() - 1);
  }
  const float main_gap = MainGap(style);
  float cursor = (style.row ? box.content_x : box.content_y) + justify_offset;
  for (size_t index : indices) {
    FlexItem& child = (*items)[index];
    const int align = EffectiveAlign(style, child.node->style);
    if (stretch_to_line && align == 0) {
      if (style.row && !HasExplicitHeight(child.node->style)) {
        child.cross = std::max(0.0f, line_cross - child.margin_cross_start -
                                         child.margin_cross_end);
        child.h = child.cross;
      } else if (!style.row && !HasExplicitWidth(child.node->style)) {
        child.cross = std::max(0.0f, line_cross - child.margin_cross_start -
                                         child.margin_cross_end);
        child.w = child.cross;
      }
    }
    cursor += child.margin_main_start;
    const float cross = line_cross_pos + CrossOffset(child, align, line_cross);
    const float child_x = style.row ? cursor : cross;
    const float child_y = style.row ? cross : cursor;
    PlaceChild(box, child.node, child_x, child_y, child.w, child.h);
    cursor += child.main + child.margin_main_end + main_gap + extra_gap;
  }
}

// Wrapped flex: distributes the flex growth per line, then aligns the lines
// with align-content.
void LayoutWrappedFlex(const LayoutBox& box, std::vector<FlexItem>* items,
                       float main_extent) {
  const AppStyle& style = box.node->style;
  const float main_gap = MainGap(style);
  const float cross_gap = style.row ? style.row_gap : style.column_gap;
  const float cross_extent = style.row ? box.content_h : box.content_w;
  std::vector<FlexLine> lines = BreakFlexLines(*items, main_gap, main_extent);
  for (const FlexLine& line : lines) {
    const float remaining = main_extent - line.main;
    for (size_t index : line.indices) {
      ResolveFlexibleLength(&(*items)[index], style.row, remaining,
                            line.flex_sum, line.shrink_weight);
    }
  }
  float total_cross =
      cross_gap *
      (lines.size() > 1 ? static_cast<float>(lines.size() - 1) : 0.0f);
  for (const FlexLine& line : lines) total_cross += line.cross;
  float cross_offset = 0.0f;
  if (style.align_content == 2) {
    cross_offset = (cross_extent - total_cross) / 2.0f;
  } else if (style.align_content == 3) {
    cross_offset = cross_extent - total_cross;
  } else if (style.align_content == 0 && !lines.empty() &&
             total_cross < cross_extent) {
    const float extra = (cross_extent - total_cross) / lines.size();
    for (FlexLine& line : lines) line.cross += extra;
  }
  float line_cross_pos =
      (style.row ? box.content_y : box.content_x) + cross_offset;
  for (const FlexLine& line : lines) {
    const float gaps =
        main_gap * (line.indices.size() > 1
                        ? static_cast<float>(line.indices.size() - 1)
                        : 0.0f);
    PlaceFlexLine(box, items, line.indices, main_extent, gaps, line_cross_pos,
                  line.cross, true);
    line_cross_pos += line.cross + cross_gap;
  }
}

}  // namespace

SizeF MeasureFlexContent(DomNode* node, float width, float content_avail_w,
                         float avail_h) {
  const AppStyle& style = node->style;
  float main_extent = 0.0f;
  float cross_extent = 0.0f;
  int flow_children = 0;
  const float main_gap = MainGap(style);
  const float cross_gap = style.row ? style.row_gap : style.column_gap;
  float explicit_height = -1.0f;
  if (style.height >= 0.0f) {
    explicit_height = DeclaredHeight(style);
  } else if (style.height_percent >= 0.0f) {
    const float resolved = ResolvePercentExtent(avail_h, style.height_percent);
    if (resolved >= 0.0f) {
      explicit_height = resolved + ContentBoxInset(style, false);
    }
  }
  const float wrap_limit =
      style.wrap
          ? (style.row ? content_avail_w
                       : (explicit_height >= 0.0f
                              ? explicit_height - BorderBoxExtra(style, false)
                              : kInf))
          : kInf;
  float line_main = 0.0f;
  float line_cross = 0.0f;
  float max_line_main = 0.0f;
  float total_cross = 0.0f;
  int lines = 0;
  auto finish_line = [&]() {
    if (line_main <= 0.0f && line_cross <= 0.0f) return;
    max_line_main = std::max(max_line_main, line_main);
    total_cross += line_cross;
    lines++;
    line_main = 0.0f;
    line_cross = 0.0f;
  };
  for (DomNode* child : node->children) {
    if (child != nullptr && (child->released || child->style.display_none)) {
      child->measured_w = 0.0f;
      child->measured_h = 0.0f;
    }
  }
  for (DomNode* child : OrderedFlowChildren(node)) {
    ++flow_children;
    const int child_align = EffectiveAlign(style, child->style);
    // Block-flow text stretches to the parent's content box only when that
    // width is definite.  While measuring an auto-width box for intrinsic
    // sizing (e.g. a flex-row item's `flex-basis: auto`), stretching the
    // child to the available width reports the whole row as the item's
    // max-content size — the detail navigation bar's "关注" pill then ate
    // the row and the `flex: 1` title collapsed to zero.
    const bool child_stretch_w = width >= 0.0f && !style.wrap && !style.row &&
                                 child_align == 0 &&
                                 !HasExplicitWidth(child->style);
    const bool child_stretch_h = !style.wrap && style.row && child_align == 0 &&
                                 !HasExplicitHeight(child->style);
    const SizeF measured = MeasureNode(child, content_avail_w, child_stretch_w,
                                       kInf, child_stretch_h);
    // Intrinsic sizing uses the content size; flex-basis applies once the
    // container has a definite main size (LayoutFlex).
    const float child_main = style.row ? measured.w : measured.h;
    const float child_cross = style.row ? measured.h : measured.w;
    const float margin_main =
        style.row ? child->style.margin[1] + child->style.margin[3]
                  : child->style.margin[0] + child->style.margin[2];
    const float margin_cross =
        style.row ? child->style.margin[0] + child->style.margin[2]
                  : child->style.margin[1] + child->style.margin[3];
    const float outer_main = child_main + margin_main;
    const float outer_cross = child_cross + margin_cross;
    if (style.wrap && wrap_limit < kInf) {
      if (line_main > 0.0f &&
          line_main + main_gap + outer_main > wrap_limit + 0.01f) {
        finish_line();
      }
      if (line_main > 0.0f) line_main += main_gap;
      line_main += outer_main;
      line_cross = std::max(line_cross, outer_cross);
    } else {
      main_extent += outer_main;
      cross_extent = std::max(cross_extent, outer_cross);
    }
  }
  if (style.wrap && wrap_limit < kInf) {
    finish_line();
    if (lines > 1) {
      total_cross += cross_gap * static_cast<float>(lines - 1);
    }
    return style.row ? SizeF{max_line_main, total_cross}
                     : SizeF{total_cross, max_line_main};
  }
  const float gaps = flow_children > 1
                         ? main_gap * static_cast<float>(flow_children - 1)
                         : 0.0f;
  main_extent += gaps;
  return style.row ? SizeF{main_extent, cross_extent}
                   : SizeF{cross_extent, main_extent};
}

void LayoutFlex(const LayoutBox& box) {
  DomNode* node = box.node;
  const AppStyle& style = node->style;
  std::vector<FlexItem> items;
  items.reserve(node->children.size());
  const float main_extent = style.row ? box.content_w : box.content_h;
  const bool in_scroll_view = IsScrollViewName(node->name);
  const bool fill_share_wrapper =
      IsShareElementNode(node) && node->children.size() == 1;
  float total_outer_base = 0.0f;
  float grow_sum = 0.0f;
  float shrink_weight_sum = 0.0f;
  for (DomNode* child : OrderedFlowChildren(node)) {
    const FlexItem item = MeasureFlexItem(box, child, main_extent,
                                          in_scroll_view, fill_share_wrapper);
    total_outer_base +=
        item.main + item.margin_main_start + item.margin_main_end;
    if (Grows(child->style)) grow_sum += child->style.flex;
    shrink_weight_sum += item.shrink * item.base_main;
    items.push_back(item);
  }
  if (style.wrap) {
    LayoutWrappedFlex(box, &items, main_extent);
    return;
  }
  const float gaps = items.size() > 1
                         ? MainGap(style) * static_cast<float>(items.size() - 1)
                         : 0.0f;
  const float free = main_extent - total_outer_base - gaps;
  for (FlexItem& item : items) {
    ResolveFlexibleLength(&item, style.row, free, grow_sum, shrink_weight_sum);
  }
  std::vector<size_t> indices(items.size());
  for (size_t i = 0; i < indices.size(); i++) indices[i] = i;
  PlaceFlexLine(box, &items, indices, main_extent, gaps,
                style.row ? box.content_y : box.content_x,
                style.row ? box.content_h : box.content_w, false);
}

}  // namespace appservice
