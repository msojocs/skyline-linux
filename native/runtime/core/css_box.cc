// Box properties: display, positioning, sizing, padding and margin, borders
// and corner radii.

#include "core/css_internal.hh"
#include "core/strings.hh"

namespace appservice {

// Parses CSS `border-radius` (1-4 corner values; elliptical `/` is reduced to
// the horizontal radius).
void ParseBorderRadius(AppStyle* style, const std::string& raw,
                       const MediaEnvironment& media) {
  std::string value = raw;
  const size_t slash = value.find('/');
  if (slash != std::string::npos) value.resize(slash);
  const std::vector<std::string> parts = SplitWhitespace(value);
  if (parts.empty()) return;
  float radii[4] = {0, 0, 0, 0};
  bool percent[4] = {false, false, false, false};
  for (size_t i = 0; i < parts.size() && i < 4; i++) {
    float px = 0.0f;
    float pct = -1.0f;
    if (!ParseLength(parts[i], media, &px, &pct)) return;
    if (pct >= 0.0f) {
      radii[i] = pct;
      percent[i] = true;
    } else {
      radii[i] = px;
    }
  }
  float tl = radii[0];
  float tr = parts.size() > 1 ? radii[1] : tl;
  float br = parts.size() > 2 ? radii[2] : tl;
  float bl = parts.size() > 3 ? radii[3] : tr;
  if (parts.size() == 1) {
    tr = bl = br = tl;
  }
  const float values[4] = {tl, tr, br, bl};
  const bool flags[4] = {percent[0], parts.size() > 1 ? percent[1] : percent[0],
                         parts.size() > 2 ? percent[2] : percent[0],
                         parts.size() > 3
                             ? percent[3]
                             : (parts.size() > 1 ? percent[1] : percent[0])};
  for (int i = 0; i < 4; i++) {
    style->corner_radius[i] = values[i];
    style->corner_radius_percent[i] = flags[i];
  }
}

void ParseCornerRadius(AppStyle* style, int corner, const std::string& raw,
                       const MediaEnvironment& media) {
  std::string value = raw;
  const size_t slash = value.find('/');
  if (slash != std::string::npos) value.resize(slash);
  float px = 0.0f;
  float pct = -1.0f;
  if (!ParseLength(TrimAscii(value), media, &px, &pct)) return;
  if (pct >= 0.0f) {
    style->corner_radius[corner] = pct;
    style->corner_radius_percent[corner] = true;
  } else {
    style->corner_radius[corner] = px;
    style->corner_radius_percent[corner] = false;
  }
}

float EffectiveCornerRadius(const AppStyle& style, int corner) {
  return style.corner_radius[corner] >= 0.0f ? style.corner_radius[corner]
                                             : style.radius;
}

bool CornerRadiusPercent(const AppStyle& style, int corner) {
  return style.corner_radius[corner] >= 0.0f &&
         style.corner_radius_percent[corner];
}

bool HasAnyRadius(const AppStyle& style) {
  if (style.radius > 0.0f) return true;
  for (int i = 0; i < 4; i++) {
    if (EffectiveCornerRadius(style, i) > 0.0f) return true;
  }
  return false;
}

// Border side order is top, right, bottom, left.
float EffectiveBorderWidth(const AppStyle& style, int side) {
  return style.side_border_width[side] >= 0.0f ? style.side_border_width[side]
                                               : style.border_width;
}

uint32_t EffectiveBorderColor(const AppStyle& style, int side) {
  return style.side_border_color_set[side] ? style.side_border_color[side]
                                           : style.border_color;
}

bool HasBorder(const AppStyle& style) {
  for (int i = 0; i < 4; i++) {
    if (EffectiveBorderWidth(style, i) > 0.0f) return true;
  }
  return false;
}

bool BorderSidesChanged(const AppStyle& before, const AppStyle& after) {
  for (int i = 0; i < 4; i++) {
    if (std::fabs(EffectiveBorderWidth(before, i) -
                  EffectiveBorderWidth(after, i)) > 0.01f) {
      return true;
    }
    if (EffectiveBorderColor(before, i) != EffectiveBorderColor(after, i)) {
      return true;
    }
  }
  return false;
}

bool RadiiChanged(const AppStyle& a, const AppStyle& b) {
  auto same = [](float x, float y) {
    if (std::isnan(x) || std::isnan(y)) return std::isnan(x) && std::isnan(y);
    return std::fabs(x - y) < 0.01f;
  };
  if (!same(a.radius, b.radius)) return true;
  for (int i = 0; i < 4; i++) {
    if (!same(a.corner_radius[i], b.corner_radius[i])) return true;
    if (a.corner_radius_percent[i] != b.corner_radius_percent[i]) return true;
  }
  return false;
}

namespace {

void ApplyDisplay(AppStyle* style, const std::string&, const std::string& value,
                  const MediaEnvironment&) {
  const std::string display = LowerAscii(value);
  style->display_none = display == "none";
  style->inline_block = display == "inline-block" || display == "inline-flex" ||
                        display == "inline-grid";
  style->inline_level = display == "inline";
  style->flex_container = display == "flex" || display == "inline-flex";
  style->has_display = true;
}

void ApplyPointerEvents(AppStyle* style, const std::string&,
                        const std::string& value, const MediaEnvironment&) {
  style->pointer_events_none = LowerAscii(value) == "none";
}

// `overflow`, `overflow-x` and `overflow-y` all clip both axes.
void ApplyOverflow(AppStyle* style, const std::string&,
                   const std::string& value, const MediaEnvironment&) {
  style->clip = value == "hidden" || value == "clip" || value == "scroll" ||
                value == "auto";
}

void ApplyPosition(AppStyle* style, const std::string&,
                   const std::string& value, const MediaEnvironment&) {
  style->position = value == "fixed"      ? CssPosition::kFixed
                    : value == "absolute" ? CssPosition::kAbsolute
                    : value == "sticky"   ? CssPosition::kSticky
                    : value == "relative" ? CssPosition::kRelative
                                          : CssPosition::kStatic;
}

// `top`, `right`, `bottom` and `left`.
void ApplyInset(AppStyle* style, const std::string& key,
                const std::string& value, const MediaEnvironment& media) {
  const int index = key == "top"      ? 0
                    : key == "right"  ? 1
                    : key == "bottom" ? 2
                                      : 3;
  float px = -1.0f;
  float percent = -1.0f;
  if (!ParseLength(value, media, &px, &percent)) return;
  if (percent >= 0.0f) {
    style->inset[index] = std::nan("");
    style->inset_percent[index] = percent;
  } else if (value == "auto") {
    style->inset[index] = std::nan("");
    style->inset_percent[index] = std::nan("");
  } else {
    style->inset[index] = px;
    style->inset_percent[index] = std::nan("");
  }
}

void ApplyZIndex(AppStyle* style, const std::string&, const std::string& value,
                 const MediaEnvironment&) {
  double number = 0.0;
  if (ParseNumber(value, &number)) {
    style->z_index = static_cast<int>(number);
  }
}

// CSS syntax: `auto`, `<ratio>`, or `auto <ratio>`, where a ratio is `number`
// or `number / number`.
void ApplyAspectRatio(AppStyle* style, const std::string&,
                      const std::string& value, const MediaEnvironment&) {
  std::string ratio = LowerAscii(value);
  if (StartsWith(ratio, "auto")) ratio = TrimAscii(ratio.substr(4));
  double numerator = 0.0;
  double denominator = 1.0;
  const size_t slash = ratio.find('/');
  if (slash == std::string::npos) {
    if (ParseNumber(ratio, &numerator) && numerator > 0.0) {
      style->aspect_ratio = static_cast<float>(numerator);
    }
  } else {
    const std::string left = TrimAscii(ratio.substr(0, slash));
    const std::string right = TrimAscii(ratio.substr(slash + 1));
    if (ParseNumber(left, &numerator) && ParseNumber(right, &denominator) &&
        numerator > 0.0 && denominator > 0.0) {
      style->aspect_ratio = static_cast<float>(numerator / denominator);
    }
  }
}

void ApplyBoxSizing(AppStyle* style, const std::string&,
                    const std::string& value, const MediaEnvironment&) {
  style->box_sizing = LowerAscii(value) == "content-box" ? 1 : 0;
  style->box_sizing_declared = true;
}

// `width`, `height` and their `min-` / `max-` bounds.
void ApplySize(AppStyle* style, const std::string& key,
               const std::string& value, const MediaEnvironment& media) {
  float px = -1.0f;
  float percent = -1.0f;
  if (!ParseLength(value, media, &px, &percent)) return;
  if (key == "width") {
    style->width = px;
    style->width_percent = percent;
    style->width_declared = true;
  } else if (key == "height") {
    style->height = px;
    style->height_percent = percent;
    style->height_declared = true;
  } else if (key == "min-width") {
    style->min_width = px > 0 ? px : 0.0f;
  } else if (key == "max-width") {
    style->max_width = px > 0 ? px : kInf;
  } else if (key == "min-height") {
    style->min_height = px > 0 ? px : 0.0f;
  } else if (key == "max-height") {
    style->max_height = px > 0 ? px : kInf;
  }
}

// The `padding` and `margin` shorthands (one to four values).
void ApplyEdges(AppStyle* style, const std::string& key,
                const std::string& value, const MediaEnvironment& media) {
  const std::vector<std::string> parts = SplitWhitespace(value);
  if (parts.empty()) return;
  float px_values[4] = {0, 0, 0, 0};
  float pct_values[4] = {std::nanf(""), std::nanf(""), std::nanf(""),
                         std::nanf("")};
  for (size_t i = 0; i < parts.size() && i < 4; i++) {
    float px = 0.0f;
    float percent = -1.0f;
    if (!ParseLength(parts[i], media, &px, &percent)) return;
    if (percent >= 0.0f) {
      pct_values[i] = percent;
      px_values[i] = 0.0f;
    } else {
      px_values[i] = px > 0.0f ? px : 0.0f;
    }
  }
  const size_t n = parts.size();
  const int top = 0;
  const int right = n > 1 ? 1 : 0;
  const int bottom = n > 2 ? 2 : 0;
  const int left = n > 3 ? 3 : (n > 1 ? 1 : 0);
  float* target_px = key == "margin" ? style->margin : style->padding;
  float* target_pct =
      key == "margin" ? style->margin_percent : style->padding_percent;
  const int order[4] = {top, right, bottom, left};
  for (int i = 0; i < 4; i++) {
    target_px[i] = px_values[order[i]];
    target_pct[i] = pct_values[order[i]];
  }
}

// `padding-<side>` and `margin-<side>`.
void ApplyEdge(AppStyle* style, const std::string& key,
               const std::string& value, const MediaEnvironment& media) {
  const int side = EndsWith(key, "-top")      ? 0
                   : EndsWith(key, "-right")  ? 1
                   : EndsWith(key, "-bottom") ? 2
                                              : 3;
  float px = 0.0f;
  float percent = -1.0f;
  if (!ParseLength(value, media, &px, &percent)) return;
  float* target_px = StartsWith(key, "margin") ? style->margin : style->padding;
  float* target_pct = StartsWith(key, "margin") ? style->margin_percent
                                                : style->padding_percent;
  if (percent >= 0.0f) {
    target_pct[side] = percent;
    target_px[side] = 0.0f;
  } else {
    target_px[side] = px > 0.0f ? px : 0.0f;
    target_pct[side] = std::nanf("");
  }
}

// `border` (all sides) and `border-<side>`, `border-<side>-width` and
// `border-<side>-color`.
void ApplyBorder(AppStyle* style, const std::string& key,
                 const std::string& value, const MediaEnvironment& media) {
  const bool uniform = key == "border";
  int side = -1;
  if (!uniform) {
    if (key.find("top") != std::string::npos)
      side = 0;
    else if (key.find("right") != std::string::npos)
      side = 1;
    else if (key.find("bottom") != std::string::npos)
      side = 2;
    else
      side = 3;
  }
  auto set_color = [&](uint32_t color) {
    if (uniform) {
      style->border_color = color;
    } else {
      style->side_border_color[side] = color;
      style->side_border_color_set[side] = true;
    }
  };
  auto set_width = [&](float px) {
    if (uniform) {
      style->border_width = px;
    } else {
      style->side_border_width[side] = px;
    }
  };
  if (EndsWith(key, "-color")) {
    uint32_t color = 0u;
    if (ParseCssColor(value, &color)) set_color(color);
  } else if (EndsWith(key, "-width")) {
    float px = 0.0f;
    float percent = -1.0f;
    if (ParseLength(value, media, &px, &percent) && px >= 0.0f) set_width(px);
  } else {
    for (const std::string& part : SplitWhitespace(value)) {
      uint32_t color = 0u;
      if (ParseCssColor(part, &color)) {
        set_color(color);
        continue;
      }
      float px = 0.0f;
      float percent = -1.0f;
      if (ParseLength(part, media, &px, &percent) && px >= 0.0f) set_width(px);
    }
  }
}

// `border-width` (one to four values).
void ApplyBorderWidths(AppStyle* style, const std::string&,
                       const std::string& value,
                       const MediaEnvironment& media) {
  const std::vector<std::string> parts = SplitWhitespace(value);
  if (parts.empty()) return;
  float values[4] = {0, 0, 0, 0};
  for (size_t i = 0; i < parts.size() && i < 4; i++) {
    float px = 0.0f;
    float percent = -1.0f;
    if (ParseLength(parts[i], media, &px, &percent) && px >= 0.0f) {
      values[i] = px;
    }
  }
  const size_t n = parts.size();
  float top = values[0];
  float right = n > 1 ? values[1] : top;
  float bottom = n > 2 ? values[2] : top;
  float left = n > 3 ? values[3] : right;
  style->border_width = top;
  style->side_border_width[0] = top;
  style->side_border_width[1] = right;
  style->side_border_width[2] = bottom;
  style->side_border_width[3] = left;
}

// `border-color` (one to four values).
void ApplyBorderColors(AppStyle* style, const std::string&,
                       const std::string& value, const MediaEnvironment&) {
  const std::vector<std::string> parts = SplitWhitespace(value);
  if (parts.empty()) return;
  uint32_t values[4] = {0, 0, 0, 0};
  for (size_t i = 0; i < parts.size() && i < 4; i++) {
    uint32_t color = 0u;
    if (ParseCssColor(parts[i], &color)) values[i] = color;
  }
  const size_t n = parts.size();
  uint32_t top = values[0];
  uint32_t right = n > 1 ? values[1] : top;
  uint32_t bottom = n > 2 ? values[2] : top;
  uint32_t left = n > 3 ? values[3] : right;
  style->border_color = top;
  for (int i = 0; i < 4; i++) {
    style->side_border_color[i] = i == 0   ? top
                                  : i == 1 ? right
                                  : i == 2 ? bottom
                                           : left;
    style->side_border_color_set[i] = true;
  }
}

void ApplyBorderRadius(AppStyle* style, const std::string&,
                       const std::string& value,
                       const MediaEnvironment& media) {
  ParseBorderRadius(style, value, media);
}

// `border-<corner>-radius`; corners run clockwise from the top left.
void ApplyCornerRadius(AppStyle* style, const std::string& key,
                       const std::string& value,
                       const MediaEnvironment& media) {
  const int corner = key == "border-top-left-radius"       ? 0
                     : key == "border-top-right-radius"    ? 1
                     : key == "border-bottom-right-radius" ? 2
                                                           : 3;
  ParseCornerRadius(style, corner, value, media);
}

const CssProperty kBoxProperties[] = {
    {"display", ApplyDisplay},
    {"pointer-events", ApplyPointerEvents},
    {"overflow", ApplyOverflow},
    {"overflow-x", ApplyOverflow},
    {"overflow-y", ApplyOverflow},
    {"position", ApplyPosition},
    {"top", ApplyInset},
    {"right", ApplyInset},
    {"bottom", ApplyInset},
    {"left", ApplyInset},
    {"z-index", ApplyZIndex},
    {"aspect-ratio", ApplyAspectRatio},
    {"box-sizing", ApplyBoxSizing},
    {"width", ApplySize},
    {"min-width", ApplySize},
    {"max-width", ApplySize},
    {"height", ApplySize},
    {"min-height", ApplySize},
    {"max-height", ApplySize},
    {"padding", ApplyEdges},
    {"margin", ApplyEdges},
    {"padding-top", ApplyEdge},
    {"padding-right", ApplyEdge},
    {"padding-bottom", ApplyEdge},
    {"padding-left", ApplyEdge},
    {"margin-top", ApplyEdge},
    {"margin-right", ApplyEdge},
    {"margin-bottom", ApplyEdge},
    {"margin-left", ApplyEdge},
    {"border", ApplyBorder},
    {"border-top", ApplyBorder},
    {"border-right", ApplyBorder},
    {"border-bottom", ApplyBorder},
    {"border-left", ApplyBorder},
    {"border-top-width", ApplyBorder},
    {"border-right-width", ApplyBorder},
    {"border-bottom-width", ApplyBorder},
    {"border-left-width", ApplyBorder},
    {"border-top-color", ApplyBorder},
    {"border-right-color", ApplyBorder},
    {"border-bottom-color", ApplyBorder},
    {"border-left-color", ApplyBorder},
    {"border-width", ApplyBorderWidths},
    {"border-color", ApplyBorderColors},
    {"border-radius", ApplyBorderRadius},
    {"border-top-left-radius", ApplyCornerRadius},
    {"border-top-right-radius", ApplyCornerRadius},
    {"border-bottom-right-radius", ApplyCornerRadius},
    {"border-bottom-left-radius", ApplyCornerRadius},
};

}  // namespace

CssPropertyFamily BoxProperties() { return MakePropertyFamily(kBoxProperties); }

}  // namespace appservice
