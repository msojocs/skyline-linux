// Absolute and fixed positioning: absolute boxes resolve against the nearest
// positioned ancestor's padding box (`cb_*`), fixed boxes against the
// viewport.  Both are excluded from the in-flow layout.

#include "core/box.hh"
#include "core/layout_internal.hh"

namespace appservice {

namespace {

void LayoutPositionedChild(const LayoutBox& box, DomNode* child) {
  const bool fixed = child->style.position == CssPosition::kFixed;
  const MediaEnvironment& media = *box.media;
  const float inset_w = fixed && media.viewport_width > 0.0
                            ? static_cast<float>(media.viewport_width)
                            : box.cb_w;
  const float inset_h = fixed && media.viewport_height > 0.0
                            ? static_cast<float>(media.viewport_height)
                            : box.cb_h;
  float left = 0.0f;
  float right = 0.0f;
  float top = 0.0f;
  float bottom = 0.0f;
  const bool has_left = ResolveInset(child->style, 3, inset_w, &left);
  const bool has_right = ResolveInset(child->style, 1, inset_w, &right);
  const bool has_top = ResolveInset(child->style, 0, inset_h, &top);
  const bool has_bottom = ResolveInset(child->style, 2, inset_h, &bottom);

  // Yoga (the official engine) applies margins to absolute boxes differently
  // from CSS 2.1: the leading margin (left/top in LTR) is always added to the
  // resolved position, the trailing margin only shrinks a stretched box.
  // Verified against the Windows engine (`appservice-absolute-margin`):
  // `left:0;margin:0 21px` lands at x=21, `right:0;width:30;margin:0 10px`
  // lands at x=width-30+10, and a bottom-anchored box ignores margin-bottom.
  const float margin_left = child->style.margin[3];
  const float margin_right = child->style.margin[1];
  const float margin_top = child->style.margin[0];
  const float margin_bottom = child->style.margin[2];

  float box_w = -1.0f;
  float box_h = -1.0f;
  if (has_left && has_right && !HasExplicitWidth(child->style)) {
    box_w = std::max(0.0f, inset_w - left - right - margin_left - margin_right);
  }
  if (has_top && has_bottom && !HasExplicitHeight(child->style)) {
    box_h = std::max(0.0f, inset_h - top - bottom - margin_top - margin_bottom);
  }
  SizeF measured =
      MeasureNode(child, box_w >= 0.0f ? box_w : inset_w, box_w >= 0.0f,
                  box_h >= 0.0f ? box_h : inset_h, box_h >= 0.0f, inset_w);
  float child_w = box_w >= 0.0f ? box_w : measured.w;
  float child_h = box_h >= 0.0f ? box_h : measured.h;
  child_w = std::max(child_w, MinBoxWidth(child->style));
  child_h = std::max(child_h, MinBoxHeight(child->style));
  child->measured_w = child_w;
  child->measured_h = child_h;

  const float abs_x = box.abs_x;
  const float abs_y = box.abs_y;
  float child_x = box.content_x;
  float child_y = box.content_y;
  if (fixed) {
    // Viewport coordinates, then converted back to the parent's coordinate
    // space because the layout buffer is parent-relative.
    float viewport_x = 0.0f;
    float viewport_y = 0.0f;
    if (has_left) {
      viewport_x = left + margin_left;
    } else if (has_right) {
      viewport_x = inset_w - right - child_w + margin_left;
    } else {
      // No horizontal inset: keep the static position (parent content
      // origin).
      viewport_x = abs_x + box.content_x + margin_left;
    }
    if (has_top) {
      viewport_y = top + margin_top;
    } else if (has_bottom) {
      viewport_y = inset_h - bottom - child_h + margin_top;
    } else {
      viewport_y = abs_y + box.content_y + margin_top;
    }
    child_x = viewport_x - abs_x;
    child_y = viewport_y - abs_y;
  } else {
    // `cb_abs_*` is the containing block's padding-box origin, so the child's
    // insets are viewport-relative; convert back to parent-relative.
    if (has_left) {
      child_x = box.cb_abs_x + left + margin_left - abs_x;
    } else if (has_right) {
      child_x = box.cb_abs_x + box.cb_w - right - child_w + margin_left - abs_x;
    } else {
      child_x = box.content_x + margin_left;
    }
    if (has_top) {
      child_y = box.cb_abs_y + top + margin_top - abs_y;
    } else if (has_bottom) {
      child_y = box.cb_abs_y + box.cb_h - bottom - child_h + margin_top - abs_y;
    } else {
      child_y = box.content_y + margin_top;
    }
  }
  PlaceChild(box, child, child_x, child_y, child_w, child_h);
}

}  // namespace

void LayoutPositionedChildren(const LayoutBox& box) {
  for (DomNode* child : box.node->children) {
    if (child->released || child->style.display_none ||
        (child->style.position != CssPosition::kAbsolute &&
         child->style.position != CssPosition::kFixed)) {
      continue;
    }
    LayoutPositionedChild(box, child);
  }
}

}  // namespace appservice
