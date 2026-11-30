#pragma once
// Flexbox/grid measurement and layout of a styled element tree.
//
// MeasureNode computes border-box sizes bottom-up (`measured_w/h`); LayoutNode
// then positions the boxes and collects their rects.  Both read only the DOM;
// LayoutNode also takes the media environment fixed boxes resolve against.
#include "core/dom.hh"
#include "core/environment.hh"

namespace appservice {

// The decoded size of an `<image>` node; false while it is unknown.  Layout
// uses it for `mode="widthFix"` (the runtime decodes the bitmap; without a
// provider the image keeps its CSS box).
using ImageSizeFn = bool (*)(DomNode* node, int* width, int* height);
void SetImageSizeProvider(ImageSizeFn fn);

// True for `mode="widthFix"` / `object-fit: widthFix` images.
bool ImageUsesWidthFix(const DomNode* node);
SizeF MeasureNode(DomNode* node, float avail_w, bool stretch_w, float avail_h,
                  bool stretch_h, float containing_w = -1.0f);
// Positions `node` (already measured) at (x, y) in a w x h box and appends the
// rects of its subtree to `metrics`.  Fixed boxes resolve against the
// viewport of `media`.  `abs_*` is the node's viewport origin, `cb_*` the
// containing block of absolutely positioned descendants (negative width: the
// node itself).
void LayoutNode(DomNode* node, float x, float y, float w, float h,
                const MediaEnvironment& media, std::vector<NodeMetric>* metrics,
                float abs_x = 0.0f, float abs_y = 0.0f, float cb_abs_x = -1.0f,
                float cb_abs_y = -1.0f, float cb_w = -1.0f, float cb_h = -1.0f);
// `<grid-view>` column count and the width of one column.
int GridColumnCount(const DomNode* node, float cross_extent);
float GridSlotWidth(const DomNode* node, int columns);

}  // namespace appservice
