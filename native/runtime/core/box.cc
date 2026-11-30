// The CSS box model: sizes, edges, insets and the flex item helpers.

#include "core/box.hh"

#include "core/css.hh"

namespace appservice {

// CSS percentages resolve against a definite containing size.  The generated
// appservice page relies on WXSS for most of its layout; when that stylesheet
// is unavailable (compiled stylesheets are not replayed yet), a `height: 100%`
// inside an auto-sized ancestor used to multiply the kInf sentinel and make the
// whole subtree measure as infinite, so nothing was painted.  Treat a
// percentage against an unbounded extent as `auto` instead.
float ResolvePercentExtent(float available, float percent) {
  if (percent < 0.0f || available <= 0.0f || available >= kInf) return -1.0f;
  return available * percent;
}

float BorderBoxExtra(const AppStyle& style, bool horizontal) {
  const float pad = horizontal ? style.padding[1] + style.padding[3]
                               : style.padding[0] + style.padding[2];
  const float border =
      horizontal
          ? EffectiveBorderWidth(style, 1) + EffectiveBorderWidth(style, 3)
          : EffectiveBorderWidth(style, 0) + EffectiveBorderWidth(style, 2);
  return pad + border;
}

// `width`/`height`/min/max are CSS content-box values when box-sizing is
// content-box; the layout works in border-box units.
bool IsContentBox(const AppStyle& style) { return style.box_sizing == 1; }

float ContentBoxInset(const AppStyle& style, bool horizontal) {
  return IsContentBox(style) ? BorderBoxExtra(style, horizontal) : 0.0f;
}

float DeclaredWidth(const AppStyle& style) {
  return style.width >= 0.0f ? style.width + ContentBoxInset(style, true)
                             : -1.0f;
}

float DeclaredHeight(const AppStyle& style) {
  return style.height >= 0.0f ? style.height + ContentBoxInset(style, false)
                              : -1.0f;
}

float MinBoxWidth(const AppStyle& style) {
  return style.min_width + ContentBoxInset(style, true);
}

float MaxBoxWidth(const AppStyle& style) {
  return style.max_width + ContentBoxInset(style, true);
}

float MinBoxHeight(const AppStyle& style) {
  return style.min_height + ContentBoxInset(style, false);
}

float MaxBoxHeight(const AppStyle& style) {
  return style.max_height + ContentBoxInset(style, false);
}

float ClampBoxWidth(const AppStyle& style, float width) {
  if (width < MinBoxWidth(style)) width = MinBoxWidth(style);
  if (width > MaxBoxWidth(style)) width = MaxBoxWidth(style);
  return width;
}

float ClampBoxHeight(const AppStyle& style, float height) {
  if (height < MinBoxHeight(style)) height = MinBoxHeight(style);
  if (height > MaxBoxHeight(style)) height = MaxBoxHeight(style);
  return height;
}

// Alignment stretch counts as definite, so a stretched flex/block box uses the
// used width and derives its height.
void ApplyAspectRatio(const AppStyle& style, bool width_definite,
                      bool height_definite, float* width, float* height) {
  if (!(style.aspect_ratio > 0.0f)) return;  // also skips NaN
  if (!height_definite && width_definite && *width >= 0.0f) {
    const float content_w =
        IsContentBox(style)
            ? std::max(0.0f, *width - BorderBoxExtra(style, true))
            : *width;
    float content_h = content_w / style.aspect_ratio;
    *height = ClampBoxHeight(
        style, IsContentBox(style) ? content_h + BorderBoxExtra(style, false)
                                   : content_h);
  } else if (!width_definite && height_definite && *height >= 0.0f) {
    const float content_h =
        IsContentBox(style)
            ? std::max(0.0f, *height - BorderBoxExtra(style, false))
            : *height;
    float content_w = content_h * style.aspect_ratio;
    *width = ClampBoxWidth(style, IsContentBox(style)
                                      ? content_w + BorderBoxExtra(style, true)
                                      : content_w);
  }
}

// CSS percentage padding/margin (both axes) resolve against the containing
// block's width.  Overwrites the px fields so all layout/paint call sites keep
// using the same arrays.
void ResolveBoxEdges(AppStyle* style, float containing_width) {
  for (int i = 0; i < 4; i++) {
    if (!std::isnan(style->padding_percent[i])) {
      style->padding[i] =
          std::max(0.0f, containing_width * style->padding_percent[i]);
    }
    if (!std::isnan(style->margin_percent[i])) {
      style->margin[i] = containing_width * style->margin_percent[i];
    }
  }
}

float ResolveFlexBasis(const AppStyle& style, bool row, float main_extent,
                       float measured_main) {
  float basis = measured_main;
  if (!std::isnan(style.flex_basis_percent)) {
    // Percentages resolve against a definite main size; otherwise CSS treats
    // the basis as auto/content.
    if (std::isfinite(main_extent)) {
      basis = main_extent * style.flex_basis_percent;
    }
  } else if (!std::isnan(style.flex_basis)) {
    basis = style.flex_basis;
  }
  basis = row ? ClampBoxWidth(style, basis) : ClampBoxHeight(style, basis);
  return std::max(0.0f, basis);
}

// CSS flex items shrink by default (`flex-shrink: 1`) inside a `display:flex`
// container; block children never shrink (the collapsed app bar's block
// content overflows and is clipped by its own overflow:hidden).  Scroll
// content is exempt: its viewport is smaller than the content by design.
float EffectiveFlexShrink(const AppStyle& style, bool in_scroll_view,
                          bool flex_parent) {
  if (in_scroll_view) return 0.0f;
  if (style.has_flex_shrink) return style.flex_shrink;
  return flex_parent ? 1.0f : 0.0f;
}

// Available width inside a node's border box (padding included in the box).
float ContentBoxWidth(const DomNode* node) {
  return std::max(0.0f, node->measured_w - BorderBoxExtra(node->style, true));
}

bool HasExplicitWidth(const AppStyle& style) {
  return style.width >= 0.0f || style.width_percent >= 0.0f;
}

bool HasExplicitHeight(const AppStyle& style) {
  return style.height >= 0.0f || style.height_percent >= 0.0f;
}

// Main-axis gap: row flex uses column-gap, column flex uses row-gap.
float MainGap(const AppStyle& style) {
  if (style.row) {
    return style.column_gap > 0.0f ? style.column_gap : style.gap;
  }
  return style.row_gap > 0.0f ? style.row_gap : style.gap;
}

int EffectiveAlign(const AppStyle& parent, const AppStyle& child) {
  return child.align_self >= 0 ? child.align_self : parent.align;
}

// Flow children in CSS `order` order (stable for equal order values).
std::vector<DomNode*> OrderedFlowChildren(DomNode* node) {
  std::vector<DomNode*> flow;
  const bool scroll_view_wrapper = IsScrollViewComponentWrapper(node);
  for (DomNode* child : node->children) {
    if (child == nullptr || child->released || child->style.display_none ||
        child->style.position == CssPosition::kAbsolute ||
        child->style.position == CssPosition::kFixed) {
      continue;
    }
    // The custom refresher header is hosted by the scroll view itself; it must
    // not participate in the wrapper's flex layout.
    if (scroll_view_wrapper && IsRefresherHeaderNode(child)) continue;
    flow.push_back(child);
  }
  std::stable_sort(flow.begin(), flow.end(),
                   [](const DomNode* a, const DomNode* b) {
                     return a->style.order < b->style.order;
                   });
  return flow;
}

// A block container whose in-flow children are all inline-level (text or
// display:inline-block/inline).  CSS wraps them into line boxes; the official
// engine bottom-aligns inline-block children on the line.  Pure text-only
// containers keep the existing stretched-text path so text-align still applies
// across the full container width.
bool IsInlineFlowContainer(DomNode* node) {
  if (node == nullptr || node->style.row || node->style.wrap) return false;
  const std::vector<DomNode*> flow = OrderedFlowChildren(node);
  // A block whose only flow content is one inline text element behaves like a
  // text block (`.good-title > text`): keep the stretched-text path so the
  // text wraps at the container width.  Measuring it as an inline box would
  // shrink-wrap it to its intrinsic width, which then overflows or clips the
  // card (and wraps around an underestimate of the real glyph widths).
  if (flow.size() == 1) {
    const DomNode* only = flow.front();
    const bool is_text_element =
        only->name == "text" || only->name == "span" ||
        (!only->name.empty() && (only->tag == "text" || only->tag == "span"));
    if (is_text_element) return false;
  }
  bool has_inline_element = false;
  for (DomNode* child : flow) {
    // Raw text nodes (tag "text", no element name) are inline runs, but a
    // text-only container keeps the stretched-text path so text-align applies
    // across the full container width.  `<text>` element wrappers carry a
    // name and are inline boxes themselves (Skyline's default display).
    if (child->tag == "text" && child->name.empty()) continue;
    if (child->style.inline_block || child->style.inline_level) {
      has_inline_element = true;
      continue;
    }
    return false;
  }
  return has_inline_element;
}

// Resolves a CSS inset (top/right/bottom/left) against the parent content box.
// Returns false when the inset is `auto`.
bool ResolveInset(const AppStyle& style, int index, float content_extent,
                  float* out) {
  const float percent = style.inset_percent[index];
  if (!std::isnan(percent) && percent >= 0.0f) {
    *out = content_extent * percent;
    return true;
  }
  const float px = style.inset[index];
  if (!std::isnan(px)) {
    *out = px;
    return true;
  }
  return false;
}

}  // namespace appservice
