#pragma once
// The computed style of a node: what the cascade (core/stylesheet.cc) resolves
// and layout, paint and the widget builders read.
#include "core/base.hh"

namespace appservice {

inline constexpr float kInf = 1e30f;

// CSS transition properties modelled by the replay runtime.  The bit mask is
// stored on AppStyle so a style change can start the matching animations.
enum TransitionProperty : uint32_t {
  kTransitionOpacity = 1u << 0,
  kTransitionBackground = 1u << 1,
  kTransitionColor = 1u << 2,
  kTransitionBorderColor = 1u << 3,
  kTransitionTransform = 1u << 4,
};

// CSS gradient function parsed from `background-image` / `background`.
enum CssGradientKind {
  kGradientNone = 0,
  kGradientLinear = 1,
  kGradientRadial = 2,
  kGradientConic = 3,
};

// CSS `position`.  Static boxes and sticky/relative ones stay in the flex
// flow; absolute and fixed boxes are taken out of it.  Every non-static value
// establishes a containing block for absolutely positioned descendants.
enum class CssPosition : uint8_t {
  kStatic = 0,
  kAbsolute = 1,
  kFixed = 2,
  kSticky = 3,
  kRelative = 4,
};

// CSS `white-space`: whether whitespace runs collapse and lines soft-wrap.
enum class WhiteSpace : uint8_t {
  kNormal = 0,
  kNowrap = 1,
  kPre = 2,
  kPreWrap = 3,
  kPreLine = 4,
};

// One axis of a CSS <position> value (`background-position`,
// `object-position`). `value` is a percentage in 0..100 or a px offset;
// `from_end` implements the `right 10px` / `bottom 10px` form.
struct CssPositionAxis {
  float value = 0.0f;
  bool percent = true;
  bool from_end = false;
};

struct AppStyle {
  bool row = false;
  // `display:flex` was declared (as opposed to the default block layout).
  bool flex_container = false;
  int justify = 0;      // 0 start, 1 center, 2 end, 3 space-between
  int align = 0;        // 0 stretch, 1 start, 2 center, 3 end
  int align_self = -1;  // -1 auto, otherwise same values as `align`
  bool wrap = false;
  int align_content = 1;  // 0 stretch, 1 start, 2 center, 3 end
  int order = 0;
  float padding[4] = {0, 0, 0, 0};  // top, right, bottom, left
  float margin[4] = {0, 0, 0, 0};
  // CSS percentage padding/margin, resolved against the containing block width
  // during measurement.  NaN = not a percentage.
  float padding_percent[4] = {std::nanf(""), std::nanf(""), std::nanf(""),
                              std::nanf("")};
  float margin_percent[4] = {std::nanf(""), std::nanf(""), std::nanf(""),
                             std::nanf("")};
  float gap = 0.0f;
  float row_gap = 0.0f;
  float column_gap = 0.0f;

  // CSS position/insets.  Absolute and fixed nodes are removed from flex
  // flow; their insets resolve against the containing block or the viewport
  // respectively.
  CssPosition position = CssPosition::kStatic;
  float inset[4] = {std::nanf(""), std::nanf(""), std::nanf(""),
                    std::nanf("")};  // top, right, bottom, left (px)
  float inset_percent[4] = {std::nanf(""), std::nanf(""), std::nanf(""),
                            std::nanf("")};
  int z_index = 0;
  // CSS transform (column-major 4x4, applied around the element centre).
  bool has_transform = false;
  float transform[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  // Percentage translations (`translateY(-50%)`) need the measured border box,
  // so they are kept aside and folded into the matrix when it is built.
  float translate_percent_x = std::nanf("");
  float translate_percent_y = std::nanf("");
  // CSS transform-origin (px or percent; NaN = unset, default 50% 50%).
  float transform_origin_x = std::nanf("");
  float transform_origin_y = std::nanf("");
  float transform_origin_x_percent = std::nanf("");
  float transform_origin_y_percent = std::nanf("");
  // Third transform-origin component (CSS length, default 0px).  Folded into
  // the matrix as T(0,0,z) * M * T(0,0,-z) because the YGNode widget only
  // carries the 2D origin.
  float transform_origin_z = 0.0f;
  // CSS transitions.  `transition_mask` selects the animated properties.
  uint32_t transition_mask = 0;
  double transition_duration = 0.0;  // ms
  double transition_delay = 0.0;     // ms
  int transition_easing = 0;         // 0 linear, 1 ease, 2 ease-in, 3 ease-out
                                     // 4 ease-in-out
  // First CSS box-shadow layer.
  bool has_shadow = false;
  uint32_t shadow_color = 0u;
  float shadow_offset_x = 0.0f;
  float shadow_offset_y = 0.0f;
  float shadow_blur = 0.0f;
  float shadow_spread = 0.0f;
  bool shadow_inset = false;

  // CSS background image (url(...)); painted behind the node's children.
  std::string background_image;
  int background_repeat = 0;  // 0 no-repeat, 1 repeat, 2 repeat-x, 3 repeat-y
  int background_fit = 0;     // 0 fill, 1 contain, 2 cover
  // CSS background-size explicit values (`cover`/`contain` stay in
  // `background_fit`).  -1 = auto; percentages are 0..1.
  bool has_background_size = false;
  float background_size_width = -1.0f;
  float background_size_height = -1.0f;
  bool background_size_width_percent = false;
  bool background_size_height_percent = false;
  // CSS background-position (default 0% 0%).
  CssPositionAxis background_position_x;
  CssPositionAxis background_position_y;
  // First CSS gradient layer.  `gradient_kind` decides which of the parameter
  // groups below is meaningful; `gradient_angle` is the linear direction or the
  // conic start angle (radians).
  bool has_gradient = false;
  int gradient_kind = kGradientNone;
  double gradient_angle = 0.0;
  double gradient_center_x = 50.0;  // 0..100 percent, or px
  double gradient_center_y = 50.0;
  bool gradient_center_x_percent = true;
  bool gradient_center_y_percent = true;
  float gradient_radius = -1.0f;  // radial explicit radius (px)
  int gradient_radial_size = 0;   // RadialGradientSize enum
  std::vector<uint32_t> gradient_colors;
  std::vector<double> gradient_stops;
  // 1 = stop value is already a fraction (percentage); 0 = px length.
  std::vector<uint8_t> gradient_stop_percent;

  float width = -1.0f;  // px, -1 = auto
  float height = -1.0f;
  float width_percent = -1.0f;  // 0..1
  float height_percent = -1.0f;
  // `width`/`height` were declared by CSS (including `auto`).  Builtin default
  // sizes (e.g. `swiper{height:150px}`) must not override an explicit `auto`.
  bool width_declared = false;
  bool height_declared = false;
  // CSS aspect-ratio (width / height); -1 = none.  The automatic axis is
  // derived from the definite one during layout.
  float aspect_ratio = -1.0f;
  // 0 = border-box (Skyline's effective default), 1 = content-box.
  int box_sizing = 0;
  // Author declared `box-sizing`; otherwise the page's defaultContentBox
  // renderer option decides (app-bar's navigation bar relies on it).
  bool box_sizing_declared = false;
  float min_width = 0.0f;
  float max_width = kInf;
  float min_height = 0.0f;
  float max_height = kInf;
  float flex = 0.0f;
  bool has_flex = false;
  // CSS flex-shrink (default 1) and flex-basis.  `has_flex_shrink` records an
  // explicit declaration so the replay's historical non-shrinking layout stays
  // stable for pages that never ask for it.
  float flex_shrink = 1.0f;
  bool has_flex_shrink = false;
  float flex_basis = std::nanf("");          // px; NaN = auto
  float flex_basis_percent = std::nanf("");  // 0..1; NaN = not a percentage

  uint32_t background = 0u;
  bool has_background = false;
  uint32_t border_color = 0u;
  float border_width = 0.0f;
  // Per-side overrides (top, right, bottom, left); -1 = use the uniform value.
  float side_border_width[4] = {-1.0f, -1.0f, -1.0f, -1.0f};
  uint32_t side_border_color[4] = {0u, 0u, 0u, 0u};
  bool side_border_color_set[4] = {false, false, false, false};
  float radius = 0.0f;
  // Per-corner radii (TL, TR, BR, BL); -1 = use the uniform `radius`.
  float corner_radius[4] = {-1.0f, -1.0f, -1.0f, -1.0f};
  bool corner_radius_percent[4] = {false, false, false, false};
  bool corner_radius_ellipse[4] = {false, false, false, false};
  double opacity = 1.0;

  double font_size = 16.0;
  uint32_t color = 0xFF000000u;
  int font_weight = 3;  // FontWeight.w400
  int font_style = 0;   // normal
  // CSS `font-family` list (first entry is the preferred family).  The public
  // NewTextSpan surface has no primary family parameter, so these are placed at
  // the front of `fontFamilyFallback`.
  std::vector<std::string> font_families;
  double line_height = -1.0;        // absolute px, -1 = use factor
  double line_height_factor = 1.2;  // multiplier
  double letter_spacing = std::nan("");
  int text_align = 0;
  uint32_t max_lines = 0;
  WhiteSpace white_space = WhiteSpace::kNormal;
  // Flutter TextOverflow index (0 clip, 1 fade, 2 ellipsis, 3 visible).
  // Skyline does not clip glyph ink to the text box: the native runtime sizes
  // the node from the real paragraph, and text that overflows the declared box
  // (e.g. a fixed height) paints outside it, like CSS.  Default to `visible`
  // so an approximate replay measurement never cuts descenders or emoji.
  int text_overflow = 3;
  bool display_none = false;
  // True when a rule or inline style declared `display`.  Skyline's native
  // text/span tags default to inline, so this distinguishes an author override
  // (`display:block`) from the built-in default.
  bool has_display = false;
  // CSS display: inline-block / inline participates in the parent's inline
  // formatting context instead of stacking as a block.
  bool inline_block = false;
  bool inline_level = false;
  // CSS pointer-events: none.  Passed to NewYGNode as PointerEvents.none; the
  // YGNode hit test then skips this node and its subtree.
  bool pointer_events_none = false;
  bool clip = false;  // overflow: hidden/clip
  // Image fit: 0 fill, 1 contain, 2 cover, 3 none, 4 scale-down.
  int object_fit = 0;
  // CSS object-position (default 50% 50%).
  CssPositionAxis object_position_x = {50.0f, true, false};
  CssPositionAxis object_position_y = {50.0f, true, false};
  bool has_object_position = false;
};

}  // namespace appservice
