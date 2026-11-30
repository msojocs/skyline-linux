// Flex properties: direction, wrapping, alignment, gaps, order and the `flex`
// shorthand with its longhands.

#include "core/css_internal.hh"
#include "core/strings.hh"

namespace appservice {

int ParseJustify(const std::string& value) {
  if (value == "center") return 1;
  if (value == "flex-end" || value == "end") return 2;
  if (value == "space-between") return 3;
  return 0;
}

int ParseAlign(const std::string& value) {
  if (value == "flex-start" || value == "start") return 1;
  if (value == "center") return 2;
  if (value == "flex-end" || value == "end") return 3;
  return 0;  // stretch
}

void ApplyFlexBasis(AppStyle* style, const std::string& raw,
                    const MediaEnvironment& media) {
  const std::string value = LowerAscii(TrimAscii(raw));
  if (value.empty() || value == "auto" || value == "content") {
    style->flex_basis = std::nanf("");
    style->flex_basis_percent = std::nanf("");
    return;
  }
  float px = -1.0f;
  float percent = -1.0f;
  if (!ParseLength(value, media, &px, &percent)) return;
  if (percent >= 0.0f) {
    style->flex_basis_percent = percent;
    style->flex_basis = std::nanf("");
  } else if (px >= 0.0f) {
    style->flex_basis = px;
    style->flex_basis_percent = std::nanf("");
  }
}

// CSS `flex` shorthand: `<grow> [<shrink>] [<basis>]`, `none`, `auto` or
// `initial`.  A single number implies `1` shrink and `0%` basis.
void ApplyFlexShorthand(AppStyle* style, const std::string& raw,
                        const MediaEnvironment& media) {
  const std::vector<std::string> parts = SplitWhitespace(raw);
  if (parts.empty()) return;
  const std::string first = LowerAscii(parts[0]);
  if (parts.size() == 1 &&
      (first == "none" || first == "auto" || first == "initial")) {
    if (first == "none") {
      style->flex = 0.0f;
      style->flex_shrink = 0.0f;
    } else if (first == "auto") {
      style->flex = 1.0f;
      style->flex_shrink = 1.0f;
    } else {
      style->flex = 0.0f;
      style->flex_shrink = 1.0f;
    }
    style->has_flex = true;
    style->has_flex_shrink = true;
    ApplyFlexBasis(style, "auto", media);
    return;
  }
  double grow = 0.0;
  if (ParseNumber(first, &grow)) {
    style->flex = static_cast<float>(grow);
    style->has_flex = true;
    style->flex_shrink = 1.0f;
    style->has_flex_shrink = true;
    ApplyFlexBasis(style, "0px", media);
    if (parts.size() >= 2) {
      double shrink = 0.0;
      if (ParseNumber(parts[1], &shrink)) {
        style->flex_shrink = static_cast<float>(shrink);
        if (parts.size() >= 3) ApplyFlexBasis(style, parts[2], media);
      } else {
        ApplyFlexBasis(style, parts[1], media);
      }
    }
    return;
  }
  // A lone width token: `1 1 <basis>`.
  ApplyFlexBasis(style, parts[0], media);
  style->flex = 1.0f;
  style->has_flex = true;
  style->flex_shrink = 1.0f;
  style->has_flex_shrink = true;
}

namespace {

void ApplyFlexDirection(AppStyle* style, const std::string&,
                        const std::string& value, const MediaEnvironment&) {
  style->row = StartsWith(value, "row");
}

void ApplyFlexWrap(AppStyle* style, const std::string&,
                   const std::string& value, const MediaEnvironment&) {
  style->wrap = value == "wrap" || value == "wrap-reverse";
}

void ApplyAlignContent(AppStyle* style, const std::string&,
                       const std::string& value, const MediaEnvironment&) {
  if (value == "flex-start" || value == "start") {
    style->align_content = 1;
  } else if (value == "center") {
    style->align_content = 2;
  } else if (value == "flex-end" || value == "end") {
    style->align_content = 3;
  } else if (value == "space-between" || value == "space-around" ||
             value == "stretch") {
    style->align_content = 0;
  }
}

void ApplyOrder(AppStyle* style, const std::string&, const std::string& value,
                const MediaEnvironment&) {
  double number = 0.0;
  if (ParseNumber(value, &number)) {
    style->order = static_cast<int>(number);
  }
}

void ApplyJustifyContent(AppStyle* style, const std::string&,
                         const std::string& value, const MediaEnvironment&) {
  style->justify = ParseJustify(value);
}

void ApplyAlignItems(AppStyle* style, const std::string&,
                     const std::string& value, const MediaEnvironment&) {
  style->align = ParseAlign(value);
}

void ApplyAlignSelf(AppStyle* style, const std::string&,
                    const std::string& value, const MediaEnvironment&) {
  style->align_self = value == "auto" ? -1 : ParseAlign(value);
}

// `gap: <row> [<column>]`.
void ApplyGap(AppStyle* style, const std::string&, const std::string& value,
              const MediaEnvironment& media) {
  const std::vector<std::string> parts = SplitWhitespace(value);
  float row = 0.0f;
  float column = 0.0f;
  float percent = -1.0f;
  if (parts.empty() || !ParseLength(parts[0], media, &row, &percent)) return;
  column = row;
  if (parts.size() > 1) {
    float second_percent = -1.0f;
    ParseLength(parts[1], media, &column, &second_percent);
  }
  style->gap = row;
  style->row_gap = row;
  style->column_gap = column;
}

// `row-gap` / `column-gap`; either one also sets `gap`.
void ApplyAxisGap(AppStyle* style, const std::string& key,
                  const std::string& value, const MediaEnvironment& media) {
  float px = 0.0f;
  float percent = -1.0f;
  if (ParseLength(value, media, &px, &percent) && px >= 0) {
    if (key == "row-gap") {
      style->row_gap = px;
    } else {
      style->column_gap = px;
    }
    style->gap = px;
  }
}

void ApplyFlex(AppStyle* style, const std::string&, const std::string& value,
               const MediaEnvironment& media) {
  ApplyFlexShorthand(style, value, media);
}

void ApplyFlexGrow(AppStyle* style, const std::string&,
                   const std::string& value, const MediaEnvironment&) {
  double number = 0.0;
  if (ParseNumber(value, &number) && number >= 0.0) {
    style->flex = static_cast<float>(number);
    style->has_flex = true;
  }
}

void ApplyFlexShrink(AppStyle* style, const std::string&,
                     const std::string& value, const MediaEnvironment&) {
  double number = 0.0;
  if (ParseNumber(value, &number) && number >= 0.0) {
    style->flex_shrink = static_cast<float>(number);
    style->has_flex_shrink = true;
  }
}

void ApplyFlexBasisProperty(AppStyle* style, const std::string&,
                            const std::string& value,
                            const MediaEnvironment& media) {
  ApplyFlexBasis(style, value, media);
}

const CssProperty kFlexProperties[] = {
    {"flex-direction", ApplyFlexDirection},
    {"flex-wrap", ApplyFlexWrap},
    {"align-content", ApplyAlignContent},
    {"order", ApplyOrder},
    {"justify-content", ApplyJustifyContent},
    {"align-items", ApplyAlignItems},
    {"align-self", ApplyAlignSelf},
    {"gap", ApplyGap},
    {"row-gap", ApplyAxisGap},
    {"column-gap", ApplyAxisGap},
    {"flex", ApplyFlex},
    {"flex-grow", ApplyFlexGrow},
    {"flex-shrink", ApplyFlexShrink},
    {"flex-basis", ApplyFlexBasisProperty},
};

}  // namespace

CssPropertyFamily FlexProperties() {
  return MakePropertyFamily(kFlexProperties);
}

}  // namespace appservice
