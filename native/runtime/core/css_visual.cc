// Visual properties: backgrounds (colour, image, gradients, repeat, size and
// position), box shadows, opacity, object-fit and object-position.

#include "core/css_internal.hh"
#include "core/strings.hh"

namespace appservice {

// Extracts `url(...)` from a CSS background value.
std::string ParseCssUrl(const std::string& raw) {
  const size_t start = raw.find("url(");
  if (start == std::string::npos) return std::string();
  size_t value_start = start + 4;
  while (value_start < raw.size() &&
         std::isspace(static_cast<unsigned char>(raw[value_start]))) {
    value_start++;
  }
  // Quoted URLs may contain `)` and `;` (data URIs); end at the quote.
  if (value_start < raw.size() &&
      (raw[value_start] == '"' || raw[value_start] == '\'')) {
    const char quote = raw[value_start];
    const size_t quote_end = raw.find(quote, value_start + 1);
    if (quote_end == std::string::npos) return std::string();
    return raw.substr(value_start + 1, quote_end - value_start - 1);
  }
  const size_t end = raw.find(')', value_start);
  if (end == std::string::npos) return std::string();
  std::string value = TrimAscii(raw.substr(value_start, end - value_start));
  if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') &&
      value.back() == value.front()) {
    value = value.substr(1, value.size() - 2);
  }
  return value;
}

int ParseBackgroundRepeat(const std::string& raw) {
  const std::string value = LowerAscii(TrimAscii(raw));
  if (value == "repeat" || value == "repeat repeat") return 1;
  if (value == "repeat-x") return 2;
  if (value == "repeat-y") return 3;
  return 0;
}

// Parses CSS `background-size`: `cover`/`contain`, or one/two explicit values
// (`auto`, length or percentage).
void ParseBackgroundSize(AppStyle* style, const std::string& raw,
                         const MediaEnvironment& media) {
  const std::vector<std::string> layers = SplitTopLevelComma(raw);
  const std::string value =
      LowerAscii(TrimAscii(layers.empty() ? raw : layers[0]));
  if (value.empty()) return;
  auto reset_explicit = [style]() {
    style->has_background_size = false;
    style->background_size_width = -1.0f;
    style->background_size_height = -1.0f;
    style->background_size_width_percent = false;
    style->background_size_height_percent = false;
  };
  if (value == "cover") {
    style->background_fit = 2;
    reset_explicit();
    return;
  }
  if (value == "contain") {
    style->background_fit = 1;
    reset_explicit();
    return;
  }
  const std::vector<std::string> parts = SplitWhitespace(value);
  if (parts.empty() || parts.size() > 2) return;
  auto parse = [&media](const std::string& token, float* out, bool* percent) {
    if (LowerAscii(token) == "auto") {
      *out = -1.0f;
      *percent = false;
      return true;
    }
    float px = -1.0f;
    float pct = -1.0f;
    if (!ParseLength(token, media, &px, &pct)) return false;
    if (pct >= 0.0f) {
      *out = pct;
      *percent = true;
    } else {
      *out = px;
      *percent = false;
    }
    return true;
  };
  float width = -1.0f;
  float height = -1.0f;
  bool width_percent = false;
  bool height_percent = false;
  if (!parse(parts[0], &width, &width_percent)) return;
  if (parts.size() > 1 && !parse(parts[1], &height, &height_percent)) return;
  style->background_fit = 0;
  style->has_background_size = true;
  style->background_size_width = width;
  style->background_size_height = height;
  style->background_size_width_percent = width_percent;
  style->background_size_height_percent = height_percent;
}

// Locates the first gradient function (`linear`/`radial`/`conic`) in a CSS
// background value and returns its comma-separated argument text.
bool FindCssGradient(const std::string& raw, CssGradientKind* kind,
                     std::string* args) {
  struct GradientFunction {
    const char* name;
    CssGradientKind kind;
  };
  static const GradientFunction kFunctions[] = {
      {"linear-gradient(", kGradientLinear},
      {"radial-gradient(", kGradientRadial},
      {"conic-gradient(", kGradientConic},
  };
  size_t best = std::string::npos;
  const GradientFunction* match = nullptr;
  for (const GradientFunction& fn : kFunctions) {
    const size_t pos = raw.find(fn.name);
    if (pos != std::string::npos && pos < best) {
      best = pos;
      match = &fn;
    }
  }
  if (match == nullptr) return false;
  size_t cursor = best + strlen(match->name);
  int depth = 1;
  const size_t args_start = cursor;
  while (cursor < raw.size() && depth > 0) {
    if (raw[cursor] == '(') depth++;
    if (raw[cursor] == ')') depth--;
    cursor++;
  }
  if (depth != 0) return false;
  *args = raw.substr(args_start, cursor - args_start - 1);
  *kind = match->kind;
  return true;
}

// Gradient arguments are color stops unless the leading token is a shape/size
// or `from`/`at` descriptor.
bool LooksLikeGradientColor(const std::string& raw) {
  const std::string value = LowerAscii(TrimAscii(raw));
  if (value.empty()) return false;
  if (value[0] == '#') return true;
  if (StartsWith(value, "rgb(") || StartsWith(value, "rgba(") ||
      StartsWith(value, "hsl(") || StartsWith(value, "hsla(")) {
    return true;
  }
  uint32_t color = 0u;
  return ParseCssColor(value, &color);
}

void ParseGradientPosition(const std::vector<std::string>& tokens, size_t at,
                           AppStyle* style, const MediaEnvironment& media) {
  std::string position;
  for (size_t i = at + 1; i < tokens.size(); i++) {
    if (!position.empty()) position += ' ';
    position += tokens[i];
  }
  CssPositionAxis x;
  CssPositionAxis y;
  if (!ParsePositionPair(position, media, &x, &y)) return;
  style->gradient_center_x = x.value;
  style->gradient_center_y = y.value;
  style->gradient_center_x_percent = x.percent;
  style->gradient_center_y_percent = y.percent;
}

// Parses one color-stop position (percentage, px, or conic angle).
bool ParseGradientStopToken(const std::string& raw, bool conic,
                            const MediaEnvironment& media, double* value,
                            uint8_t* is_percent) {
  const std::string token = TrimAscii(raw);
  if (conic) {
    const std::string lower = LowerAscii(token);
    // Angles must be detected before lengths: ParseNumber keeps the leading
    // numeric prefix, so "180deg" would otherwise parse as 180px.
    if (EndsWith(lower, "deg") || EndsWith(lower, "rad") ||
        EndsWith(lower, "turn")) {
      double radians = 0.0;
      if (!ParseAngleToken(token, &radians)) return false;
      *value = radians / (2.0 * kPi);
      *is_percent = 1;
      return true;
    }
    if (token == "0") {
      *value = 0.0;
      *is_percent = 1;
      return true;
    }
  }
  float px = 0.0f;
  float percent = -1.0f;
  if (ParseLength(token, media, &px, &percent)) {
    if (percent >= 0.0f) {
      *value = percent;
      *is_percent = 1;
    } else {
      *value = px;
      *is_percent = 0;
    }
    return true;
  }
  return false;
}

// Parses one gradient's color stops.  `conic` also accepts angle positions,
// which are normalized to 0..1 turns.  A colour may carry two positions
// (`red 0deg 90deg`), producing two hard-stop entries.
void ParseGradientColorStops(const std::vector<std::string>& layers,
                             size_t first, bool conic,
                             const MediaEnvironment& media,
                             std::vector<uint32_t>* colors,
                             std::vector<double>* stops,
                             std::vector<uint8_t>* stop_percent) {
  for (size_t i = first; i < layers.size(); i++) {
    const std::string part = TrimAscii(layers[i]);
    if (part.empty()) continue;
    std::string color_text;
    std::string stop_text;
    const std::string lower = LowerAscii(part);
    if (StartsWith(lower, "rgb(") || StartsWith(lower, "rgba(")) {
      const size_t close = part.find(')');
      if (close == std::string::npos) continue;
      color_text = part.substr(0, close + 1);
      stop_text = TrimAscii(part.substr(close + 1));
    } else {
      const std::vector<std::string> tokens = SplitWhitespace(part);
      if (tokens.empty()) continue;
      color_text = tokens[0];
      // At most two position tokens (`red 0deg 90deg`).
      for (size_t s = 1; s < tokens.size() && s <= 2; s++) {
        if (!stop_text.empty()) stop_text += ' ';
        stop_text += tokens[s];
      }
    }
    uint32_t color = 0u;
    if (!ParseCssColor(color_text, &color)) continue;

    std::vector<double> positions;
    std::vector<uint8_t> percents;
    for (const std::string& token : SplitWhitespace(stop_text)) {
      if (positions.size() >= 2) break;
      double value = 0.0;
      uint8_t is_percent = 1;
      if (ParseGradientStopToken(token, conic, media, &value, &is_percent)) {
        positions.push_back(value);
        percents.push_back(is_percent);
      }
    }
    if (positions.empty()) {
      positions.push_back(colors->empty() ? 0.0 : -1.0);
      percents.push_back(1);
    }
    for (size_t p = 0; p < positions.size(); p++) {
      colors->push_back(color);
      stops->push_back(positions[p]);
      stop_percent->push_back(percents[p]);
    }
  }
  // Distribute unspecified stops evenly.
  double previous = 0.0;
  for (size_t i = 0; i < stops->size(); i++) {
    if ((*stops)[i] < 0.0) {
      (*stops)[i] =
          static_cast<double>(i) / static_cast<double>(stops->size() - 1);
      if ((*stops)[i] < previous) (*stops)[i] = previous;
      (*stop_percent)[i] = 1;
    }
    previous = (*stops)[i];
  }
}

// Parses the first CSS `linear-gradient(...)`, `radial-gradient(...)` or
// `conic-gradient(...)` layer into AppStyle.
void ParseCssGradient(AppStyle* style, const std::string& raw,
                      const MediaEnvironment& media) {
  CssGradientKind kind = kGradientNone;
  std::string args;
  if (!FindCssGradient(raw, &kind, &args)) return;
  const std::vector<std::string> layers = SplitTopLevelComma(args);
  if (layers.empty()) return;

  size_t first_color = 0;
  std::vector<uint32_t> colors;
  std::vector<double> stops;
  std::vector<uint8_t> stop_percent;

  if (kind == kGradientLinear) {
    double angle = 0.0;  // CSS 0deg = to top; NewLinearGradient uses radians.
    const std::string head = LowerAscii(TrimAscii(layers[0]));
    if (StartsWith(head, "to ")) {
      const std::string direction = TrimAscii(head.substr(3));
      if (direction == "right")
        angle = kPi / 2.0;
      else if (direction == "bottom")
        angle = kPi;
      else if (direction == "left")
        angle = -kPi / 2.0;
      else
        angle = 0.0;  // to top
      first_color = 1;
    } else {
      double parsed = 0.0;
      if (ParseAngleToken(head, &parsed)) {
        angle = parsed;
        first_color = 1;
      }
    }
    ParseGradientColorStops(layers, first_color, false, media, &colors, &stops,
                            &stop_percent);
    if (colors.size() < 2) return;
    style->gradient_angle = angle;
  } else if (kind == kGradientRadial) {
    // RadialGradientSize: 0 farthest-corner (default), 1 closest-side,
    // 2 closest-corner, 3 farthest-side, 4 explicit length.
    int size = 0;
    float radius = -1.0f;
    if (!LooksLikeGradientColor(layers[0])) {
      first_color = 1;
      const std::vector<std::string> tokens = SplitWhitespace(layers[0]);
      for (size_t i = 0; i < tokens.size(); i++) {
        const std::string token = LowerAscii(tokens[i]);
        if (token == "closest-side") {
          size = 1;
          continue;
        }
        if (token == "closest-corner") {
          size = 2;
          continue;
        }
        if (token == "farthest-side") {
          size = 3;
          continue;
        }
        if (token == "farthest-corner") {
          size = 0;
          continue;
        }
        if (token == "at") {
          ParseGradientPosition(tokens, i, style, media);
          break;
        }
        float px = 0.0f;
        float percent = -1.0f;
        if (ParseLength(tokens[i], media, &px, &percent) && percent < 0.0f &&
            px >= 0.0f) {
          radius = px;
          size = 4;
        }
      }
    }
    ParseGradientColorStops(layers, first_color, false, media, &colors, &stops,
                            &stop_percent);
    if (colors.size() < 2) return;
    style->gradient_radius = radius;
    style->gradient_radial_size = size;
  } else if (kind == kGradientConic) {
    double start_angle = 0.0;
    if (!LooksLikeGradientColor(layers[0])) {
      first_color = 1;
      const std::vector<std::string> tokens = SplitWhitespace(layers[0]);
      for (size_t i = 0; i < tokens.size(); i++) {
        const std::string token = LowerAscii(tokens[i]);
        if (token == "from" && i + 1 < tokens.size()) {
          double parsed = 0.0;
          if (ParseAngleToken(tokens[i + 1], &parsed)) start_angle = parsed;
          i++;
          continue;
        }
        if (token == "at") {
          ParseGradientPosition(tokens, i, style, media);
          break;
        }
      }
    }
    ParseGradientColorStops(layers, first_color, true, media, &colors, &stops,
                            &stop_percent);
    if (colors.size() < 2) return;
    style->gradient_angle = start_angle;
  } else {
    return;
  }

  style->has_gradient = true;
  style->gradient_kind = kind;
  style->gradient_colors = std::move(colors);
  style->gradient_stops = std::move(stops);
  style->gradient_stop_percent = std::move(stop_percent);
}

// `box-shadow: x y [blur] [spread] color [inset]` (first layer only).
void ParseBoxShadow(const std::string& raw, AppStyle* style) {
  const std::string value = TrimAscii(raw);
  if (value == "none" || value.empty()) {
    style->has_shadow = false;
    return;
  }
  const std::vector<std::string> layers = SplitTopLevelComma(value);
  if (layers.empty()) return;
  const std::vector<std::string> tokens = TokenizeCssValue(layers[0]);
  float numbers[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  int number_count = 0;
  bool inset = false;
  bool have_color = false;
  uint32_t color = style->color;
  for (const std::string& token : tokens) {
    const std::string lowered = LowerAscii(token);
    if (lowered == "inset") {
      inset = true;
      continue;
    }
    uint32_t parsed_color = 0u;
    if (ParseCssColor(token, &parsed_color)) {
      color = parsed_color;
      have_color = true;
      continue;
    }
    double number = 0.0;
    if (number_count < 4 && ParsePxToken(token, &number)) {
      numbers[number_count++] = static_cast<float>(number);
    }
  }
  if (number_count < 2) return;
  style->has_shadow = true;
  style->shadow_offset_x = numbers[0];
  style->shadow_offset_y = numbers[1];
  style->shadow_blur = numbers[2];
  style->shadow_spread = numbers[3];
  style->shadow_color = have_color ? color : style->color;
  style->shadow_inset = inset;
}

bool IsHorizontalPositionKeyword(const std::string& token) {
  return token == "left" || token == "right";
}

bool IsVerticalPositionKeyword(const std::string& token) {
  return token == "top" || token == "bottom";
}

bool ParsePositionOffset(const std::string& raw, const MediaEnvironment& media,
                         CssPositionAxis* out) {
  float px = -1.0f;
  float percent = -1.0f;
  if (!ParseLength(raw, media, &px, &percent)) return false;
  if (percent >= 0.0f) {
    out->value = percent * 100.0f;
    out->percent = true;
  } else if (px >= 0.0f) {
    out->value = px;
    out->percent = false;
  } else {
    return false;
  }
  out->from_end = false;
  return true;
}

bool ParsePositionAxis(const std::string& raw, bool horizontal,
                       const MediaEnvironment& media, CssPositionAxis* out) {
  const std::string token = LowerAscii(TrimAscii(raw));
  if (token == "center") {
    out->value = 50.0f;
    out->percent = true;
    out->from_end = false;
    return true;
  }
  if (horizontal) {
    if (token == "left") {
      out->value = 0.0f;
      out->percent = true;
      out->from_end = false;
      return true;
    }
    if (token == "right") {
      out->value = 100.0f;
      out->percent = true;
      out->from_end = false;
      return true;
    }
  } else {
    if (token == "top") {
      out->value = 0.0f;
      out->percent = true;
      out->from_end = false;
      return true;
    }
    if (token == "bottom") {
      out->value = 100.0f;
      out->percent = true;
      out->from_end = false;
      return true;
    }
  }
  return ParsePositionOffset(token, media, out);
}

// Parses the 1/2/4-value CSS <position> syntax.  Supports keyword, percentage
// and px forms plus the `right 10px` / `bottom 20%` edge offsets.
bool ParsePositionPair(const std::string& raw, const MediaEnvironment& media,
                       CssPositionAxis* x, CssPositionAxis* y) {
  const std::vector<std::string> parts = SplitWhitespace(raw);
  if (parts.empty()) return false;
  if (parts.size() == 1) {
    const std::string token = LowerAscii(parts[0]);
    if (IsVerticalPositionKeyword(token)) {
      if (!ParsePositionAxis(token, false, media, y)) return false;
      *x = CssPositionAxis{50.0f, true, false};
      return true;
    }
    if (!ParsePositionAxis(token, true, media, x)) return false;
    *y = CssPositionAxis{50.0f, true, false};
    return true;
  }
  if (parts.size() == 2) {
    const std::string first = LowerAscii(parts[0]);
    if (IsVerticalPositionKeyword(first)) {
      if (!ParsePositionAxis(first, false, media, y)) return false;
      if (!ParsePositionAxis(parts[1], true, media, x)) return false;
      return true;
    }
    if (!ParsePositionAxis(parts[0], true, media, x)) return false;
    if (!ParsePositionAxis(parts[1], false, media, y)) return false;
    return true;
  }
  if (parts.size() >= 4) {
    // [left|right <offset>] [top|bottom <offset>] in either order.
    CssPositionAxis xa;
    CssPositionAxis ya;
    bool have_x = false;
    bool have_y = false;
    const std::string first = LowerAscii(parts[0]);
    const std::string third = LowerAscii(parts[2]);
    if (IsHorizontalPositionKeyword(first) &&
        ParsePositionOffset(parts[1], media, &xa)) {
      xa.from_end = first == "right";
      have_x = true;
      if (IsVerticalPositionKeyword(third) &&
          ParsePositionOffset(parts[3], media, &ya)) {
        ya.from_end = third == "bottom";
        have_y = true;
      }
    } else if (IsVerticalPositionKeyword(first) &&
               ParsePositionOffset(parts[1], media, &ya)) {
      ya.from_end = first == "bottom";
      have_y = true;
      if (IsHorizontalPositionKeyword(third) &&
          ParsePositionOffset(parts[3], media, &xa)) {
        xa.from_end = third == "right";
        have_x = true;
      }
    }
    if (have_x && have_y) {
      *x = xa;
      *y = ya;
      return true;
    }
  }
  return false;
}

// Extracts `<position>` from the `background` shorthand.  Tokens after `/`
// are background-size, and colour/image/repeat/fit keywords are ignored.
void ParseBackgroundShorthandPosition(AppStyle* style, const std::string& raw,
                                      const MediaEnvironment& media) {
  std::vector<std::string> position;
  bool after_slash = false;
  for (const std::string& raw_token : TokenizeCssValue(raw)) {
    const std::string token = LowerAscii(raw_token);
    if (token.empty() || token == ",") {
      if (token == ",") break;  // first layer only
      continue;
    }
    if (token == "/") {
      after_slash = true;
      continue;
    }
    const size_t slash = token.find('/');
    if (slash != std::string::npos) {
      const std::string before = TrimAscii(token.substr(0, slash));
      if (!after_slash && !before.empty()) position.push_back(before);
      after_slash = true;
      continue;
    }
    if (after_slash) continue;
    if (token.find('(') != std::string::npos) continue;
    if (token == "repeat" || token == "repeat-x" || token == "repeat-y" ||
        token == "no-repeat" || token == "space" || token == "round" ||
        token == "cover" || token == "contain" || token == "auto" ||
        token == "none" || token == "scroll" || token == "fixed" ||
        token == "local" || token == "border-box" || token == "padding-box" ||
        token == "content-box") {
      continue;
    }
    uint32_t color = 0u;
    if (ParseCssColor(token, &color)) continue;
    position.push_back(token);
  }
  if (position.empty() || position.size() > 4) return;
  std::string joined;
  for (const std::string& token : position) {
    if (!joined.empty()) joined.push_back(' ');
    joined += token;
  }
  ParsePositionPair(joined, media, &style->background_position_x,
                    &style->background_position_y);
}

// Extracts `<size>` after the top-level `/` of the `background` shorthand,
// e.g. `background: url(x) center / 50px 50% no-repeat`.
void ParseBackgroundShorthandSize(AppStyle* style, const std::string& raw,
                                  const MediaEnvironment& media) {
  std::vector<std::string> size;
  bool after_slash = false;
  for (const std::string& raw_token : TokenizeCssValue(raw)) {
    std::string token = raw_token;
    const size_t slash = token.find('/');
    if (slash != std::string::npos) {
      after_slash = true;
      token = TrimAscii(token.substr(slash + 1));
      if (token.empty()) continue;
    } else if (!after_slash) {
      continue;
    }
    if (token == ",") break;
    const std::string lower = LowerAscii(token);
    float px = 0.0f;
    float percent = -1.0f;
    const bool is_length = ParseLength(token, media, &px, &percent);
    if (lower != "auto" && lower != "cover" && lower != "contain" &&
        !is_length) {
      break;  // repeat/fit/box keywords end the size list
    }
    size.push_back(token);
    if (lower == "cover" || lower == "contain" || size.size() >= 2) break;
  }
  if (size.empty()) return;
  std::string joined;
  for (const std::string& token : size) {
    if (!joined.empty()) joined.push_back(' ');
    joined += token;
  }
  ParseBackgroundSize(style, joined, media);
}

namespace {

void ApplyBoxShadow(AppStyle* style, const std::string&,
                    const std::string& value, const MediaEnvironment&) {
  ParseBoxShadow(value, style);
}

// `background-image`, and the `background` shorthand, which may also carry a
// colour, a position and a size.
void ApplyBackgroundImage(AppStyle* style, const std::string& key,
                          const std::string& value,
                          const MediaEnvironment& media) {
  if (value.find("linear-gradient") != std::string::npos ||
      value.find("radial-gradient") != std::string::npos ||
      value.find("conic-gradient") != std::string::npos) {
    ParseCssGradient(style, value, media);
  }
  const std::string url = ParseCssUrl(value);
  if (!url.empty()) style->background_image = url;
  if (value.find("repeat-x") != std::string::npos) {
    style->background_repeat = 2;
  } else if (value.find("repeat-y") != std::string::npos) {
    style->background_repeat = 3;
  } else if (value.find("no-repeat") != std::string::npos) {
    style->background_repeat = 0;
  } else if (value.find("repeat") != std::string::npos) {
    style->background_repeat = 1;
  }
  if (value.find("cover") != std::string::npos)
    style->background_fit = 2;
  else if (value.find("contain") != std::string::npos)
    style->background_fit = 1;
  if (key != "background") return;
  for (const std::string& token : TokenizeCssValue(value)) {
    uint32_t color = 0u;
    if (ParseCssColor(token, &color)) {
      style->background = color;
      style->has_background = true;
      break;
    }
  }
  ParseBackgroundShorthandPosition(style, value, media);
  ParseBackgroundShorthandSize(style, value, media);
}

void ApplyBackgroundColor(AppStyle* style, const std::string&,
                          const std::string& value, const MediaEnvironment&) {
  uint32_t color = 0u;
  if (ParseCssColor(value, &color)) {
    style->background = color;
    style->has_background = true;
  }
}

void ApplyBackgroundRepeat(AppStyle* style, const std::string&,
                           const std::string& value, const MediaEnvironment&) {
  style->background_repeat = ParseBackgroundRepeat(value);
}

void ApplyBackgroundSize(AppStyle* style, const std::string&,
                         const std::string& value,
                         const MediaEnvironment& media) {
  ParseBackgroundSize(style, value, media);
}

void ApplyBackgroundPosition(AppStyle* style, const std::string&,
                             const std::string& value,
                             const MediaEnvironment& media) {
  ParsePositionPair(value, media, &style->background_position_x,
                    &style->background_position_y);
}

void ApplyBackgroundPositionX(AppStyle* style, const std::string&,
                              const std::string& value,
                              const MediaEnvironment& media) {
  ParsePositionAxis(value, true, media, &style->background_position_x);
}

void ApplyBackgroundPositionY(AppStyle* style, const std::string&,
                              const std::string& value,
                              const MediaEnvironment& media) {
  ParsePositionAxis(value, false, media, &style->background_position_y);
}

void ApplyOpacity(AppStyle* style, const std::string&, const std::string& value,
                  const MediaEnvironment&) {
  double number = 1.0;
  if (ParseNumber(value, &number)) style->opacity = number;
}

void ApplyObjectFit(AppStyle* style, const std::string&,
                    const std::string& value, const MediaEnvironment&) {
  if (value == "contain")
    style->object_fit = 1;
  else if (value == "cover")
    style->object_fit = 2;
  else if (value == "none")
    style->object_fit = 3;
  else if (value == "scale-down")
    style->object_fit = 4;
  else
    style->object_fit = 0;
}

void ApplyObjectPosition(AppStyle* style, const std::string&,
                         const std::string& value,
                         const MediaEnvironment& media) {
  if (ParsePositionPair(value, media, &style->object_position_x,
                        &style->object_position_y)) {
    style->has_object_position = true;
  }
}

void ApplyObjectPositionX(AppStyle* style, const std::string&,
                          const std::string& value,
                          const MediaEnvironment& media) {
  if (ParsePositionAxis(value, true, media, &style->object_position_x)) {
    style->has_object_position = true;
  }
}

void ApplyObjectPositionY(AppStyle* style, const std::string&,
                          const std::string& value,
                          const MediaEnvironment& media) {
  if (ParsePositionAxis(value, false, media, &style->object_position_y)) {
    style->has_object_position = true;
  }
}

const CssProperty kVisualProperties[] = {
    {"box-shadow", ApplyBoxShadow},
    {"background", ApplyBackgroundImage},
    {"background-image", ApplyBackgroundImage},
    {"background-color", ApplyBackgroundColor},
    {"background-repeat", ApplyBackgroundRepeat},
    {"background-size", ApplyBackgroundSize},
    {"background-position", ApplyBackgroundPosition},
    {"background-position-x", ApplyBackgroundPositionX},
    {"background-position-y", ApplyBackgroundPositionY},
    {"opacity", ApplyOpacity},
    {"object-fit", ApplyObjectFit},
    {"object-position", ApplyObjectPosition},
    {"object-position-x", ApplyObjectPositionX},
    {"object-position-y", ApplyObjectPositionY},
};

}  // namespace

CssPropertyFamily VisualProperties() {
  return MakePropertyFamily(kVisualProperties);
}

}  // namespace appservice
