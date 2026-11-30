// Internals shared by the CSS translation units (core/css*.cc): the value
// helpers every property family uses and the per-family handler tables behind
// ApplyDeclarations.  Not part of the core API.

#pragma once
#include "core/css.hh"

namespace appservice {

constexpr double kPi = 3.14159265358979323846;

// px (or unitless), %, vw / vh / rpx, env() and calc(); the viewport units
// and env() resolve against `media`.  `auto` reports px = percent = -1, a
// percentage reports px = -1.
bool ParseLength(const std::string& raw, const MediaEnvironment& media,
                 float* px, float* percent);
// `deg`, `rad` and `turn`; a unitless number is taken as degrees.
bool ParseAngleToken(const std::string& raw, double* radians);
std::vector<std::string> SplitTopLevelComma(const std::string& value);
std::vector<std::string> TokenizeCssValue(const std::string& value);

// Applies one declaration.  `key` is the lower-case property name and `value`
// the trimmed value; neither is empty.  Lengths resolve against `media`.
using CssPropertyHandler = void (*)(AppStyle* style, const std::string& key,
                                    const std::string& value,
                                    const MediaEnvironment& media);

struct CssProperty {
  const char* name;
  CssPropertyHandler apply;
};

struct CssPropertyFamily {
  const CssProperty* properties;
  size_t count;
};

template <size_t N>
CssPropertyFamily MakePropertyFamily(const CssProperty (&properties)[N]) {
  return {properties, N};
}

// One family per core/css_<family>.cc.  Every property name belongs to
// exactly one family.
CssPropertyFamily AnimationProperties();
CssPropertyFamily BoxProperties();
CssPropertyFamily FlexProperties();
CssPropertyFamily TextProperties();
CssPropertyFamily TransformProperties();
CssPropertyFamily VisualProperties();
const std::vector<CssPropertyFamily>& CssPropertyFamilies();

}  // namespace appservice
