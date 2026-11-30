#pragma once
// The CSS box model: declared sizes in border-box units, percentage edges and
// insets, and the flex item helpers shared by measurement and layout.
#include "core/dom.hh"

namespace appservice {

// `percent` of `available`, or -1 (auto) when the extent is unbounded.
float ResolvePercentExtent(float available, float percent);
// Padding plus border along one axis.
float BorderBoxExtra(const AppStyle& style, bool horizontal);
bool IsContentBox(const AppStyle& style);
// BorderBoxExtra for content-box sizing, 0 for border-box.
float ContentBoxInset(const AppStyle& style, bool horizontal);
// The declared size in border-box units; -1 when auto.
float DeclaredWidth(const AppStyle& style);
float DeclaredHeight(const AppStyle& style);
float MinBoxWidth(const AppStyle& style);
float MaxBoxWidth(const AppStyle& style);
float MinBoxHeight(const AppStyle& style);
float MaxBoxHeight(const AppStyle& style);
// A border-box size clamped to the min/max box size.
float ClampBoxWidth(const AppStyle& style, float width);
float ClampBoxHeight(const AppStyle& style, float height);
// CSS aspect-ratio: derives the automatic axis from the definite one (both
// in border-box units).  No-op without a ratio or when neither or both axes
// are definite.
void ApplyAspectRatio(const AppStyle& style, bool width_definite,
                      bool height_definite, float* width, float* height);
// Resolves percentage padding/margin against the containing block width.
void ResolveBoxEdges(AppStyle* style, float containing_width);
// Available width inside a node's border box.
float ContentBoxWidth(const DomNode* node);
bool HasExplicitWidth(const AppStyle& style);
bool HasExplicitHeight(const AppStyle& style);
// Resolves inset `index` (top, right, bottom, left) against the containing
// extent.  False when the inset is `auto`.
bool ResolveInset(const AppStyle& style, int index, float content_extent,
                  float* out);

// -- flex items --------------------------------------------------------------
// The flex base size along the main axis, clamped to min/max.
float ResolveFlexBasis(const AppStyle& style, bool row, float main_extent,
                       float measured_main);
float EffectiveFlexShrink(const AppStyle& style, bool in_scroll_view,
                          bool flex_parent);
float MainGap(const AppStyle& style);
// `align-self`, or the container's `align-items`.
int EffectiveAlign(const AppStyle& parent, const AppStyle& child);
// In-flow children in CSS `order` order.
std::vector<DomNode*> OrderedFlowChildren(DomNode* node);
// A block container whose in-flow children are all inline-level boxes.
bool IsInlineFlowContainer(DomNode* node);

}  // namespace appservice
