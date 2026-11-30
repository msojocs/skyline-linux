// CSS value parsing shared by the property families, and declaration
// application: each declaration is dispatched through the property table that
// the core/css_<family>.cc handler families make up.

#include "core/css.hh"

#include "core/css_internal.hh"
#include "core/strings.hh"

namespace appservice {

bool ParseNumber(const std::string& value, double* out) {
  if (value.empty()) return false;
  char* end = nullptr;
  const double parsed = std::strtod(value.c_str(), &end);
  if (end == value.c_str()) return false;
  *out = parsed;
  return true;
}

// Parses "12", "12px" or "0".  Percentages are reported separately.
namespace {

bool ParseEnvValue(const std::string& name, const MediaEnvironment& media,
                   float* out) {
  const std::string key = LowerAscii(TrimAscii(name));
  int side = -1;
  if (key == "safe-area-inset-top")
    side = 0;
  else if (key == "safe-area-inset-right")
    side = 1;
  else if (key == "safe-area-inset-bottom")
    side = 2;
  else if (key == "safe-area-inset-left")
    side = 3;
  // Unknown env() names resolve to 0 instead of invalidating the declaration.
  *out = side >= 0 ? media.safe_area[side] : 0.0f;
  return true;
}

bool ParseCalc(const std::string& expr, const MediaEnvironment& media,
               float* px, float* percent);

}  // namespace

bool ParseSimpleLength(const std::string& raw, const MediaEnvironment& media,
                       float* px, float* percent) {
  const std::string value = TrimAscii(raw);
  if (value.empty()) return false;
  if (value == "auto") {
    *px = -1.0f;
    *percent = -1.0f;
    return true;
  }
  if (EndsWith(value, "%")) {
    double number = 0.0;
    if (!ParseNumber(value.substr(0, value.size() - 1), &number)) return false;
    *percent = static_cast<float>(number / 100.0);
    *px = -1.0f;
    return true;
  }
  // Viewport-relative and rpx units are resolved against the logical window
  // size reported by CreateWindow.  The runtime previously rejected them,
  // which silently dropped `height: 100vh` / `width: 100vw` from page WXSS and
  // collapsed the appservice page layout.
  if (EndsWith(value, "vw") || EndsWith(value, "vh")) {
    const bool width_unit = value.back() == 'w';
    double number = 0.0;
    if (!ParseNumber(value.substr(0, value.size() - 2), &number)) return false;
    const double base =
        width_unit ? media.viewport_width : media.viewport_height;
    if (base > 0.0) {
      *px = static_cast<float>(number * base / 100.0);
      *percent = -1.0f;
    } else {
      *px = -1.0f;
      *percent = static_cast<float>(number / 100.0);
    }
    return true;
  }
  if (EndsWith(value, "rpx")) {
    double number = 0.0;
    if (!ParseNumber(value.substr(0, value.size() - 3), &number)) return false;
    // Skyline's design width is 750; the DevTools window is already logical px.
    *px = static_cast<float>(
        number * (media.viewport_width > 0.0 ? media.viewport_width : 375.0) /
        750.0);
    *percent = -1.0f;
    return true;
  }
  double number = 0.0;
  std::string numeric = value;
  if (EndsWith(numeric, "px")) numeric = numeric.substr(0, numeric.size() - 2);
  if (!ParseNumber(numeric, &number)) return false;
  *px = static_cast<float>(number);
  *percent = -1.0f;
  return true;
}

namespace {

// `calc()` with top-level +/- terms and `env(safe-area-inset-*)`; e.g.
// `calc(84px + env(safe-area-inset-bottom))` used by the app-bar page's
// `.scroll-area` bottom margin.  A term may also be a plain CSS length.
bool ParseCalc(const std::string& expr, const MediaEnvironment& media,
               float* px, float* percent) {
  struct Term {
    int sign;
    std::string text;
  };
  std::vector<Term> terms;
  int depth = 0;
  int sign = 1;
  size_t start = 0;
  for (size_t i = 0; i < expr.size(); i++) {
    const char c = expr[i];
    if (c == '(') {
      depth++;
    } else if (c == ')') {
      depth--;
    } else if (depth == 0 && (c == '+' || c == '-')) {
      const std::string term = TrimAscii(expr.substr(start, i - start));
      if (!term.empty()) terms.push_back(Term{sign, term});
      sign = c == '-' ? -1 : 1;
      start = i + 1;
    }
  }
  const std::string last = TrimAscii(expr.substr(start));
  if (!last.empty()) terms.push_back(Term{sign, last});
  if (terms.empty()) return false;
  float total_px = 0.0f;
  float total_pct = -1.0f;
  for (const Term& term : terms) {
    const std::string text = TrimAscii(term.text);
    float term_px = 0.0f;
    float term_pct = -1.0f;
    if (StartsWith(text, "env(") && !text.empty() && text.back() == ')') {
      ParseEnvValue(text.substr(4, text.size() - 5), media, &term_px);
    } else if (StartsWith(text, "calc(") && !text.empty() &&
               text.back() == ')') {
      if (!ParseCalc(text.substr(5, text.size() - 6), media, &term_px,
                     &term_pct)) {
        return false;
      }
    } else if (!ParseSimpleLength(text, media, &term_px, &term_pct)) {
      return false;
    }
    if (term_pct >= 0.0f) {
      if (total_pct < 0.0f) total_pct = 0.0f;
      total_pct += static_cast<float>(term.sign) * term_pct;
    } else {
      total_px += static_cast<float>(term.sign) * term_px;
    }
  }
  if (total_pct >= 0.0f) {
    *px = total_px;
    *percent = total_pct;
  } else {
    *px = total_px;
    *percent = -1.0f;
  }
  return true;
}

}  // namespace

bool ParseLength(const std::string& raw, const MediaEnvironment& media,
                 float* px, float* percent) {
  const std::string value = TrimAscii(raw);
  if (value.empty()) return false;
  if (StartsWith(value, "env(") && value.back() == ')') {
    ParseEnvValue(value.substr(4, value.size() - 5), media, px);
    *percent = -1.0f;
    return true;
  }
  if (StartsWith(value, "calc(") && value.back() == ')') {
    return ParseCalc(value.substr(5, value.size() - 6), media, px, percent);
  }
  return ParseSimpleLength(value, media, px, percent);
}

// `#RRGGBB` / `#AARRGGBB` (the `#` is optional) as used by builtin component
// attributes such as `indicator-color`; six digits or fewer get an opaque
// alpha.  Not a CSS color parser: names and rgb() fall back.
uint32_t ParseColorString(const char* value, uint32_t fallback) {
  if (value == nullptr || *value == '\0') {
    return fallback;
  }
  const char* p = value;
  if (*p == '#') {
    p++;
  }
  char* end = nullptr;
  const unsigned long parsed = std::strtoul(p, &end, 16);
  if (end == p) {
    return fallback;
  }
  if (std::strlen(p) <= 6) {
    return 0xFF000000u | static_cast<uint32_t>(parsed & 0xFFFFFFu);
  }
  return static_cast<uint32_t>(parsed);
}

uint32_t NamedColor(const std::string& name) {
  if (name == "transparent") return 0x00000000u;
  if (name == "black") return 0xFF000000u;
  if (name == "white") return 0xFFFFFFFFu;
  if (name == "red") return 0xFFFF0000u;
  if (name == "green") return 0xFF008000u;
  if (name == "blue") return 0xFF0000FFu;
  if (name == "yellow") return 0xFFFFFF00u;
  if (name == "orange") return 0xFFFFA500u;
  if (name == "gray" || name == "grey") return 0xFF808080u;
  if (name == "pink") return 0xFFFFC0CBu;
  if (name == "purple") return 0xFF800080u;
  if (name == "cyan") return 0xFF00FFFFu;
  if (name == "magenta") return 0xFFFF00FFu;
  return 0u;
}

bool ParseCssColor(const std::string& raw, uint32_t* out) {
  const std::string value = TrimAscii(raw);
  if (value.empty()) return false;
  if (value[0] == '#') {
    std::string hex = value.substr(1);
    if (hex.size() == 3) {
      hex = {hex[0], hex[0], hex[1], hex[1], hex[2], hex[2]};
    }
    if (hex.size() == 6 || hex.size() == 8) {
      char* end = nullptr;
      const unsigned long parsed = std::strtoul(hex.c_str(), &end, 16);
      if (end == hex.c_str()) return false;
      *out = hex.size() == 6 ? (0xFF000000u | static_cast<uint32_t>(parsed))
                             : static_cast<uint32_t>(parsed);
      return true;
    }
    return false;
  }
  if (StartsWith(value, "rgb(") || StartsWith(value, "rgba(")) {
    const size_t open = value.find('(');
    const size_t close = value.find(')');
    if (open == std::string::npos || close == std::string::npos) return false;
    const std::vector<std::string> parts =
        SplitChar(value.substr(open + 1, close - open - 1), ',');
    if (parts.size() < 3) return false;
    double r = 0, g = 0, b = 0, a = 255;
    if (!ParseNumber(parts[0], &r) || !ParseNumber(parts[1], &g) ||
        !ParseNumber(parts[2], &b)) {
      return false;
    }
    if (parts.size() > 3) ParseNumber(parts[3], &a);
    if (a <= 1.0) a *= 255.0;
    auto clamp = [](double v) {
      if (v < 0) return 0.0;
      if (v > 255) return 255.0;
      return v;
    };
    *out = (static_cast<uint32_t>(clamp(a)) << 24) |
           (static_cast<uint32_t>(clamp(r)) << 16) |
           (static_cast<uint32_t>(clamp(g)) << 8) |
           static_cast<uint32_t>(clamp(b));
    return true;
  }
  const uint32_t named = NamedColor(LowerAscii(value));
  if (named != 0u || LowerAscii(value) == "transparent") {
    *out = named;
    return true;
  }
  return false;
}

// Splits CSS function arguments at top-level commas (rgba(0, 0, 0, .5) is one
// layer, not four).
std::vector<std::string> SplitTopLevelComma(const std::string& value) {
  std::vector<std::string> out;
  std::string current;
  int depth = 0;
  for (char c : value) {
    if (c == '(') depth++;
    if (c == ')' && depth > 0) depth--;
    if (c == ',' && depth == 0) {
      out.push_back(TrimAscii(current));
      current.clear();
    } else {
      current.push_back(c);
    }
  }
  if (!TrimAscii(current).empty()) out.push_back(TrimAscii(current));
  return out;
}

// Whitespace tokenizer that keeps `rgba(0, 0, 0, 0.5)` together.
std::vector<std::string> TokenizeCssValue(const std::string& value) {
  std::vector<std::string> out;
  std::string current;
  int depth = 0;
  for (char c : value) {
    if (c == '(') depth++;
    if (c == ')' && depth > 0) depth--;
    if (std::isspace(static_cast<unsigned char>(c)) && depth == 0) {
      if (!current.empty()) {
        out.push_back(current);
        current.clear();
      }
    } else {
      current.push_back(c);
    }
  }
  if (!current.empty()) out.push_back(current);
  return out;
}

namespace {

using PropertyTable = std::unordered_map<std::string, CssPropertyHandler>;

const PropertyTable& Properties() {
  static const PropertyTable table = [] {
    PropertyTable properties;
    for (const CssPropertyFamily& family : CssPropertyFamilies()) {
      for (size_t i = 0; i < family.count; i++) {
        properties.emplace(family.properties[i].name,
                           family.properties[i].apply);
      }
    }
    return properties;
  }();
  return table;
}

// Unknown properties are ignored.
void ApplyDeclaration(AppStyle* style, const std::string& raw_key,
                      const std::string& raw_value,
                      const MediaEnvironment& media) {
  const std::string key = LowerAscii(TrimAscii(raw_key));
  const std::string value = TrimAscii(raw_value);
  if (key.empty() || value.empty()) return;
  const PropertyTable& properties = Properties();
  const auto property = properties.find(key);
  if (property != properties.end()) {
    property->second(style, key, value, media);
  }
}

}  // namespace

const std::vector<CssPropertyFamily>& CssPropertyFamilies() {
  static const std::vector<CssPropertyFamily> families = {
      BoxProperties(),    FlexProperties(),      TextProperties(),
      VisualProperties(), TransformProperties(), AnimationProperties(),
  };
  return families;
}

void ApplyDeclarations(
    AppStyle* style,
    const std::vector<std::pair<std::string, std::string>>& decls,
    const MediaEnvironment& media) {
  for (const auto& decl : decls)
    ApplyDeclaration(style, decl.first, decl.second, media);
}

std::vector<std::pair<std::string, std::string>> ParseDeclarations(
    const std::string& body) {
  std::vector<std::pair<std::string, std::string>> out;
  std::string current;
  int paren_depth = 0;
  char quote = '\0';
  auto emit = [&out](const std::string& raw) {
    const size_t colon = raw.find(':');
    if (colon == std::string::npos) return;
    out.emplace_back(TrimAscii(raw.substr(0, colon)),
                     TrimAscii(raw.substr(colon + 1)));
  };
  // Split on top-level semicolons only: data URIs contain `;` inside url(...)
  // (e.g. `url("data:image/svg+xml;charset=utf8,...")`).
  for (char c : body) {
    if (quote != '\0') {
      current.push_back(c);
      if (c == quote) quote = '\0';
    } else if (c == '"' || c == '\'') {
      quote = c;
      current.push_back(c);
    } else if (c == '(') {
      paren_depth++;
      current.push_back(c);
    } else if (c == ')') {
      if (paren_depth > 0) paren_depth--;
      current.push_back(c);
    } else if (c == ';' && paren_depth == 0) {
      emit(current);
      current.clear();
    } else {
      current.push_back(c);
    }
  }
  emit(current);
  return out;
}

}  // namespace appservice
