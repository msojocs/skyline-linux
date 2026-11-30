// Transform properties: `transform` (2D and 3D functions composed into one
// 4x4 matrix) and `transform-origin`, and their resolution against the
// measured border box.

#include "core/css_internal.hh"
#include "core/strings.hh"

namespace appservice {

void MatrixIdentity(float* m) {
  for (int i = 0; i < 16; i++) m[i] = 0.0f;
  m[0] = m[5] = m[10] = m[15] = 1.0f;
}

// out = a * b, both column-major 4x4.
void MatrixMultiply(const float* a, const float* b, float* out) {
  float result[16];
  for (int col = 0; col < 4; col++) {
    for (int row = 0; row < 4; row++) {
      float sum = 0.0f;
      for (int k = 0; k < 4; k++) {
        sum += a[k * 4 + row] * b[col * 4 + k];
      }
      result[col * 4 + row] = sum;
    }
  }
  std::memcpy(out, result, sizeof(result));
}

bool ParsePxToken(const std::string& raw, double* out) {
  std::string value = TrimAscii(raw);
  if (EndsWith(value, "px")) value.resize(value.size() - 2);
  return ParseNumber(value, out);
}

// `translate`/`translateX`/`translateY` accept percentages, which resolve
// against the element's own border box once it has been measured.
bool ParseTranslateToken(const std::string& raw, double* out, double* percent) {
  std::string value = TrimAscii(raw);
  if (EndsWith(value, "%")) {
    value.resize(value.size() - 1);
    double number = 0.0;
    if (!ParseNumber(value, &number)) return false;
    *percent = number / 100.0;
    return true;
  }
  return ParsePxToken(value, out);
}

bool ParseAngleToken(const std::string& raw, double* radians) {
  std::string value = TrimAscii(raw);
  double number = 0.0;
  if (EndsWith(value, "deg")) {
    value.resize(value.size() - 3);
    if (!ParseNumber(value, &number)) return false;
    *radians = number * kPi / 180.0;
    return true;
  }
  if (EndsWith(value, "rad")) {
    value.resize(value.size() - 3);
    if (!ParseNumber(value, &number)) return false;
    *radians = number;
    return true;
  }
  if (EndsWith(value, "turn")) {
    value.resize(value.size() - 4);
    if (!ParseNumber(value, &number)) return false;
    *radians = number * 2.0 * kPi;
    return true;
  }
  if (!ParseNumber(value, &number)) return false;
  *radians = number * kPi / 180.0;  // unitless follows CSS angles
  return true;
}

std::vector<std::string> TransformArguments(const std::string& args) {
  std::vector<std::string> out;
  std::string current;
  for (char c : args) {
    if (c == ',' || c == ' ' || c == '\t') {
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

// Parses `transform: translate(...) rotate(...) scale(...) ...` into a
// column-major matrix.  Percentage translations are kept in
// `translate_percent_*` and resolved against the measured border box.
void ParseTransform(const std::string& raw, AppStyle* style) {
  float matrix[16];
  MatrixIdentity(matrix);
  style->translate_percent_x = std::nanf("");
  style->translate_percent_y = std::nanf("");
  size_t index = 0;
  bool any = false;
  while (index < raw.size()) {
    while (index < raw.size() &&
           (std::isspace(static_cast<unsigned char>(raw[index])) ||
            raw[index] == ',')) {
      index++;
    }
    const size_t name_start = index;
    while (index < raw.size() && raw[index] != '(') index++;
    if (index >= raw.size()) break;
    std::string name =
        LowerAscii(TrimAscii(raw.substr(name_start, index - name_start)));
    const size_t close = raw.find(')', index + 1);
    if (close == std::string::npos) break;
    const std::string args = raw.substr(index + 1, close - index - 1);
    index = close + 1;
    const std::vector<std::string> values = TransformArguments(args);
    float local[16];
    MatrixIdentity(local);
    if (name == "translate" || name == "translate3d") {
      double tx = 0.0;
      double ty = 0.0;
      double pct_x = std::nan("");
      double pct_y = std::nan("");
      if (values.empty() || !ParseTranslateToken(values[0], &tx, &pct_x)) {
        continue;
      }
      if (values.size() > 1) ParseTranslateToken(values[1], &ty, &pct_y);
      double tz = 0.0;
      if (values.size() > 2) ParsePxToken(values[2], &tz);
      if (!std::isnan(pct_x)) style->translate_percent_x = pct_x;
      if (!std::isnan(pct_y)) style->translate_percent_y = pct_y;
      local[12] = static_cast<float>(tx);
      local[13] = static_cast<float>(ty);
      local[14] = static_cast<float>(tz);
    } else if (name == "translatex") {
      double tx = 0.0;
      double pct_x = std::nan("");
      if (values.empty() || !ParseTranslateToken(values[0], &tx, &pct_x)) {
        continue;
      }
      if (!std::isnan(pct_x)) style->translate_percent_x = pct_x;
      local[12] = static_cast<float>(tx);
    } else if (name == "translatey") {
      double ty = 0.0;
      double pct_y = std::nan("");
      if (values.empty() || !ParseTranslateToken(values[0], &ty, &pct_y)) {
        continue;
      }
      if (!std::isnan(pct_y)) style->translate_percent_y = pct_y;
      local[13] = static_cast<float>(ty);
    } else if (name == "translatez") {
      double tz = 0.0;
      if (values.empty() || !ParsePxToken(values[0], &tz)) continue;
      local[14] = static_cast<float>(tz);
    } else if (name == "scale" || name == "scale3d") {
      double sx = 1.0;
      double sy = 1.0;
      double sz = 1.0;
      if (values.empty() || !ParseNumber(values[0], &sx)) continue;
      sy = sx;
      if (values.size() > 1) ParseNumber(values[1], &sy);
      if (values.size() > 2) ParseNumber(values[2], &sz);
      local[0] = static_cast<float>(sx);
      local[5] = static_cast<float>(sy);
      local[10] = static_cast<float>(sz);
    } else if (name == "scalex") {
      double sx = 1.0;
      if (values.empty() || !ParseNumber(values[0], &sx)) continue;
      local[0] = static_cast<float>(sx);
    } else if (name == "scaley") {
      double sy = 1.0;
      if (values.empty() || !ParseNumber(values[0], &sy)) continue;
      local[5] = static_cast<float>(sy);
    } else if (name == "scalez") {
      double sz = 1.0;
      if (values.empty() || !ParseNumber(values[0], &sz)) continue;
      local[10] = static_cast<float>(sz);
    } else if (name == "rotate" || name == "rotatez") {
      double radians = 0.0;
      if (values.empty() || !ParseAngleToken(values[0], &radians)) continue;
      const float c = static_cast<float>(std::cos(radians));
      const float s = static_cast<float>(std::sin(radians));
      local[0] = c;
      local[1] = s;
      local[4] = -s;
      local[5] = c;
    } else if (name == "rotatex") {
      double radians = 0.0;
      if (values.empty() || !ParseAngleToken(values[0], &radians)) continue;
      const float c = static_cast<float>(std::cos(radians));
      const float s = static_cast<float>(std::sin(radians));
      // Column-major rotation about X.
      local[5] = c;
      local[6] = s;
      local[9] = -s;
      local[10] = c;
    } else if (name == "rotatey") {
      double radians = 0.0;
      if (values.empty() || !ParseAngleToken(values[0], &radians)) continue;
      const float c = static_cast<float>(std::cos(radians));
      const float s = static_cast<float>(std::sin(radians));
      // Column-major rotation about Y.
      local[0] = c;
      local[2] = -s;
      local[8] = s;
      local[10] = c;
    } else if (name == "skew" || name == "skewx" || name == "skewy") {
      double ax = 0.0;
      double ay = 0.0;
      if (name == "skew") {
        if (values.empty() || !ParseAngleToken(values[0], &ax)) continue;
        if (values.size() > 1) ParseAngleToken(values[1], &ay);
      } else if (name == "skewx") {
        if (values.empty() || !ParseAngleToken(values[0], &ax)) continue;
      } else {
        if (values.empty() || !ParseAngleToken(values[0], &ay)) continue;
      }
      local[1] = static_cast<float>(std::tan(ay));
      local[4] = static_cast<float>(std::tan(ax));
      SKY_LOG(kDebug, kLogRuntime, "transform %s: ax=%g ay=%g m1=%g m4=%g",
              name.c_str(), ax, ay, local[1], local[4]);
    } else if (name == "perspective") {
      double depth = 0.0;
      if (values.empty() || !ParsePxToken(values[0], &depth) ||
          std::fabs(depth) < 1e-6) {
        continue;
      }
      local[11] = static_cast<float>(-1.0 / depth);
    } else if (name == "matrix") {
      if (values.size() < 6) continue;
      double v[6] = {0, 0, 0, 0, 0, 0};
      bool ok = true;
      for (int i = 0; i < 6; i++) {
        if (!ParseNumber(values[static_cast<size_t>(i)], &v[i])) {
          ok = false;
          break;
        }
      }
      if (!ok) continue;
      local[0] = static_cast<float>(v[0]);   // a
      local[1] = static_cast<float>(v[1]);   // b
      local[4] = static_cast<float>(v[2]);   // c
      local[5] = static_cast<float>(v[3]);   // d
      local[12] = static_cast<float>(v[4]);  // e
      local[13] = static_cast<float>(v[5]);  // f
    } else if (name == "matrix3d") {
      if (values.size() < 16) continue;
      bool ok = true;
      for (size_t i = 0; i < 16; i++) {
        double value = 0.0;
        if (!ParseNumber(values[i], &value)) {
          ok = false;
          break;
        }
        local[i] = static_cast<float>(value);
      }
      if (!ok) continue;
    } else {
      continue;  // unsupported transform function
    }
    any = true;
    MatrixMultiply(matrix, local, matrix);
  }
  if (!any) return;
  std::memcpy(style->transform, matrix, sizeof(matrix));
  style->has_transform = true;
}

// Parses CSS `transform-origin` (one to three components; the optional third
// component is the z offset).
void ParseTransformOrigin(AppStyle* style, const std::string& raw,
                          const MediaEnvironment& media) {
  const std::vector<std::string> parts = SplitWhitespace(raw);
  if (parts.empty()) return;
  style->transform_origin_z = 0.0f;
  bool x_set = false;
  bool y_set = false;
  float x_px = std::nanf("");
  float y_px = std::nanf("");
  float x_percent = std::nanf("");
  float y_percent = std::nanf("");
  auto set_x_percent = [&](float value) {
    x_percent = value;
    x_px = std::nanf("");
    x_set = true;
  };
  auto set_y_percent = [&](float value) {
    y_percent = value;
    y_px = std::nanf("");
    y_set = true;
  };
  for (const std::string& part : parts) {
    const std::string value = LowerAscii(TrimAscii(part));
    if (value == "left") {
      set_x_percent(0.0f);
      continue;
    }
    if (value == "right") {
      set_x_percent(1.0f);
      continue;
    }
    if (value == "top") {
      set_y_percent(0.0f);
      continue;
    }
    if (value == "bottom") {
      set_y_percent(1.0f);
      continue;
    }
    if (value == "center") {
      if (!x_set) {
        set_x_percent(0.5f);
      } else if (!y_set) {
        set_y_percent(0.5f);
      }
      continue;
    }
    float px = 0.0f;
    float percent = -1.0f;
    if (!ParseLength(part, media, &px, &percent)) continue;
    if (!x_set) {
      if (percent >= 0.0f) {
        set_x_percent(percent);
      } else {
        x_px = px;
        x_percent = std::nanf("");
        x_set = true;
      }
    } else if (!y_set) {
      if (percent >= 0.0f) {
        set_y_percent(percent);
      } else {
        y_px = px;
        y_percent = std::nanf("");
        y_set = true;
      }
    } else {
      // Third component is the z offset; only lengths are valid.
      if (percent < 0.0f && value != "auto") {
        style->transform_origin_z = px;
      }
      break;
    }
  }
  if (x_set && !y_set) set_y_percent(0.5f);
  if (y_set && !x_set) set_x_percent(0.5f);
  style->transform_origin_x = x_px;
  style->transform_origin_y = y_px;
  style->transform_origin_x_percent = x_percent;
  style->transform_origin_y_percent = y_percent;
}

// Resolves transform-origin against the measured border box.
void ResolveTransformOrigin(const AppStyle& style, float width, float height,
                            double* out_x, double* out_y) {
  if (!std::isnan(style.transform_origin_x_percent) &&
      style.transform_origin_x_percent >= 0.0f) {
    *out_x = style.transform_origin_x_percent * width;
  } else if (!std::isnan(style.transform_origin_x)) {
    *out_x = style.transform_origin_x;
  } else {
    *out_x = width * 0.5;
  }
  if (!std::isnan(style.transform_origin_y_percent) &&
      style.transform_origin_y_percent >= 0.0f) {
    *out_y = style.transform_origin_y_percent * height;
  } else if (!std::isnan(style.transform_origin_y)) {
    *out_y = style.transform_origin_y;
  } else {
    *out_y = height * 0.5;
  }
}

// Applies the CSS transform-origin z offset to the parsed matrix:
// T(0,0,z) * M * T(0,0,-z).  The YGNode widget applies the 2D origin
// translation itself, so the two compose into the full 3D pivot.
// Percentage translations resolve against the measured border box.
void BuildTransformMatrix(const AppStyle& style, double width, double height,
                          double* out) {
  float matrix[16];
  std::memcpy(matrix, style.transform, sizeof(matrix));
  if (!std::isnan(style.translate_percent_x)) {
    matrix[12] += static_cast<float>(style.translate_percent_x * width);
  }
  if (!std::isnan(style.translate_percent_y)) {
    matrix[13] += static_cast<float>(style.translate_percent_y * height);
  }
  if (std::fabs(style.transform_origin_z) > 0.0001f) {
    float pre[16];
    float post[16];
    float temporary[16];
    MatrixIdentity(pre);
    MatrixIdentity(post);
    pre[14] = style.transform_origin_z;
    post[14] = -style.transform_origin_z;
    MatrixMultiply(pre, matrix, temporary);
    MatrixMultiply(temporary, post, matrix);
  }
  for (int i = 0; i < 16; i++) out[i] = static_cast<double>(matrix[i]);
}

namespace {

void ApplyTransform(AppStyle* style, const std::string&,
                    const std::string& value, const MediaEnvironment&) {
  if (value != "none") ParseTransform(value, style);
}

void ApplyTransformOrigin(AppStyle* style, const std::string&,
                          const std::string& value,
                          const MediaEnvironment& media) {
  ParseTransformOrigin(style, value, media);
}

const CssProperty kTransformProperties[] = {
    {"transform", ApplyTransform},
    {"transform-origin", ApplyTransformOrigin},
};

}  // namespace

CssPropertyFamily TransformProperties() {
  return MakePropertyFamily(kTransformProperties);
}

}  // namespace appservice
