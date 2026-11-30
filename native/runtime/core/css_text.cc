// Text properties: colour, font, line height, letter spacing, alignment,
// white-space handling, text overflow and line clamping.

#include "core/css_internal.hh"
#include "core/strings.hh"

namespace appservice {

// Parses a CSS `font-family` list.  Quoted names are unquoted; the order is
// preserved because it becomes the front of the text fallback chain.
std::vector<std::string> ParseFontFamilies(const std::string& raw) {
  std::vector<std::string> out;
  for (const std::string& layer : SplitTopLevelComma(raw)) {
    std::string family = TrimAscii(layer);
    if (family.size() >= 2 &&
        (family.front() == '"' || family.front() == '\'') &&
        family.back() == family.front()) {
      family = family.substr(1, family.size() - 2);
    }
    if (!family.empty()) out.push_back(family);
  }
  return out;
}

namespace {

void ApplyColor(AppStyle* style, const std::string&, const std::string& value,
                const MediaEnvironment&) {
  uint32_t color = 0u;
  if (ParseCssColor(value, &color)) style->color = color;
}

void ApplyFontSize(AppStyle* style, const std::string&,
                   const std::string& value, const MediaEnvironment& media) {
  float px = 0.0f;
  float percent = -1.0f;
  if (ParseLength(value, media, &px, &percent) && px > 0) style->font_size = px;
}

// Keywords and numeric weights map to FontWeight indices (100 → 0, 900 → 8).
void ApplyFontWeight(AppStyle* style, const std::string&,
                     const std::string& value, const MediaEnvironment&) {
  if (value == "bold") {
    style->font_weight = 6;
  } else if (value == "normal") {
    style->font_weight = 3;
  } else {
    double number = 0.0;
    if (ParseNumber(value, &number)) {
      int index = static_cast<int>(number / 100.0) - 1;
      if (index < 0) index = 0;
      if (index > 8) index = 8;
      style->font_weight = index;
    }
  }
}

void ApplyFontStyle(AppStyle* style, const std::string&,
                    const std::string& value, const MediaEnvironment&) {
  style->font_style = value == "italic" ? 1 : 0;
}

void ApplyFontFamily(AppStyle* style, const std::string&,
                     const std::string& value, const MediaEnvironment&) {
  style->font_families = ParseFontFamilies(value);
}

// `normal`, a px height, or a unitless factor of the font size.
void ApplyLineHeight(AppStyle* style, const std::string&,
                     const std::string& value, const MediaEnvironment& media) {
  if (value == "normal") {
    style->line_height = -1.0;
    style->line_height_factor = 1.2;
  } else if (EndsWith(value, "px")) {
    float px = 0.0f;
    float percent = -1.0f;
    if (ParseLength(value, media, &px, &percent) && px > 0)
      style->line_height = px;
  } else {
    double number = 0.0;
    if (ParseNumber(value, &number) && number > 0) {
      style->line_height_factor = number;
      style->line_height = -1.0;
    }
  }
}

void ApplyLetterSpacing(AppStyle* style, const std::string&,
                        const std::string& value,
                        const MediaEnvironment& media) {
  float px = 0.0f;
  float percent = -1.0f;
  if (ParseLength(value, media, &px, &percent)) style->letter_spacing = px;
}

void ApplyTextAlign(AppStyle* style, const std::string&,
                    const std::string& value, const MediaEnvironment&) {
  if (value == "center")
    style->text_align = 2;
  else if (value == "right" || value == "end")
    style->text_align = 1;
  else if (value == "justify")
    style->text_align = 3;
  else
    style->text_align = 0;
}

void ApplyWhiteSpace(AppStyle* style, const std::string&,
                     const std::string& value, const MediaEnvironment&) {
  const std::string white_space = LowerAscii(value);
  style->white_space = white_space == "nowrap"     ? WhiteSpace::kNowrap
                       : white_space == "pre"      ? WhiteSpace::kPre
                       : white_space == "pre-wrap" ? WhiteSpace::kPreWrap
                       : white_space == "pre-line" ? WhiteSpace::kPreLine
                                                   : WhiteSpace::kNormal;
}

void ApplyTextOverflow(AppStyle* style, const std::string&,
                       const std::string& value, const MediaEnvironment&) {
  const std::string text_overflow = LowerAscii(value);
  style->text_overflow = text_overflow == "ellipsis"  ? 2
                         : text_overflow == "fade"    ? 1
                         : text_overflow == "clip"    ? 0
                         : text_overflow == "visible" ? 3
                                                      : 3;
}

void ApplyLineClamp(AppStyle* style, const std::string&,
                    const std::string& value, const MediaEnvironment&) {
  double number = 0.0;
  if (ParseNumber(value, &number) && number > 0) {
    style->max_lines = static_cast<uint32_t>(number);
  }
}

const CssProperty kTextProperties[] = {
    {"color", ApplyColor},
    {"font-size", ApplyFontSize},
    {"font-weight", ApplyFontWeight},
    {"font-style", ApplyFontStyle},
    {"font-family", ApplyFontFamily},
    {"line-height", ApplyLineHeight},
    {"letter-spacing", ApplyLetterSpacing},
    {"text-align", ApplyTextAlign},
    {"white-space", ApplyWhiteSpace},
    {"text-overflow", ApplyTextOverflow},
    {"-webkit-line-clamp", ApplyLineClamp},
};

}  // namespace

CssPropertyFamily TextProperties() {
  return MakePropertyFamily(kTextProperties);
}

}  // namespace appservice
