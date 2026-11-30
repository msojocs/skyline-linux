// Internals shared by the layout translation units (core/layout*.cc):
// MeasureNode and LayoutNode dispatch to the flex, inline line box, grid-view
// and absolute/fixed sub-algorithms declared here.  Not part of the core API.
//
// Sticky boxes have no sub-algorithm: they stay in flow and the Flutter
// sliver pins them while scrolling.

#pragma once
#include "core/layout.hh"

namespace appservice {

// The node LayoutNode is placing children into.  `media` is the environment
// of the layout pass, `abs_*` the node's viewport origin, `cb_*` the
// containing block of its absolutely positioned descendants and `content_*`
// its content box relative to the node.
struct LayoutBox {
  DomNode* node = nullptr;
  const MediaEnvironment* media = nullptr;
  std::vector<NodeMetric>* metrics = nullptr;
  float abs_x = 0.0f;
  float abs_y = 0.0f;
  float cb_abs_x = 0.0f;
  float cb_abs_y = 0.0f;
  float cb_w = 0.0f;
  float cb_h = 0.0f;
  float content_x = 0.0f;
  float content_y = 0.0f;
  float content_w = 0.0f;
  float content_h = 0.0f;
};

// Lays out `child` at the node-relative (x, y) in a w x h box.
void PlaceChild(const LayoutBox& box, DomNode* child, float x, float y, float w,
                float h);

// SKYLINE_LAYOUT_DEBUG_ID: the node whose measurement and layout are logged.
uint32_t LayoutDebugNodeId();

// The size of a container's in-flow content.  `width` is the container's
// border-box width so far (-1 when it depends on the content) and
// `content_avail_w` the width available to its children.
SizeF MeasureInlineContent(DomNode* node, float content_avail_w);
SizeF MeasureFlexContent(DomNode* node, float width, float content_avail_w,
                         float avail_h);

// Positions the in-flow children of `box.node`.
void LayoutInlineFlow(const LayoutBox& box);
void LayoutFlex(const LayoutBox& box);
void LayoutGridView(const LayoutBox& box);
// Positions the absolute/fixed children of `box.node`.
void LayoutPositionedChildren(const LayoutBox& box);

}  // namespace appservice
