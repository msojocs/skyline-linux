// Transition properties: the `transition` shorthand and its longhands.

#include "core/css_internal.hh"
#include "core/strings.hh"

namespace appservice {

// CSS time values (`250ms`, `0.3s`).  Bare numbers are treated as ms.
bool ParseTimeMs(const std::string& raw, double* out) {
  std::string value = TrimAscii(raw);
  if (value.empty()) return false;
  double number = 0.0;
  if (EndsWith(value, "ms")) {
    value.resize(value.size() - 2);
    if (!ParseNumber(value, &number)) return false;
    *out = number;
    return true;
  }
  if (EndsWith(value, "s")) {
    value.resize(value.size() - 1);
    if (!ParseNumber(value, &number)) return false;
    *out = number * 1000.0;
    return true;
  }
  if (!ParseNumber(value, &number)) return false;
  *out = number;
  return true;
}

uint32_t TransitionPropertyBit(const std::string& raw) {
  const std::string name = LowerAscii(TrimAscii(raw));
  if (name == "all" || name.empty()) {
    return kTransitionOpacity | kTransitionBackground | kTransitionColor |
           kTransitionBorderColor | kTransitionTransform;
  }
  if (name == "opacity") return kTransitionOpacity;
  if (name == "background" || name == "background-color") {
    return kTransitionBackground;
  }
  if (name == "color") return kTransitionColor;
  if (name == "border" || name == "border-color") {
    return kTransitionBorderColor;
  }
  if (name == "transform") return kTransitionTransform;
  return 0u;
}

int TransitionEasing(const std::string& raw) {
  const std::string value = LowerAscii(TrimAscii(raw));
  if (value == "ease") return 1;
  if (value == "ease-in") return 2;
  if (value == "ease-out") return 3;
  if (value == "ease-in-out") return 4;
  if (StartsWith(value, "cubic-bezier")) return 1;  // approximate with ease
  return 0;                                         // linear
}

bool IsTransitionTimingKeyword(const std::string& raw) {
  const std::string value = LowerAscii(TrimAscii(raw));
  return value == "linear" || value == "ease" || value == "ease-in" ||
         value == "ease-out" || value == "ease-in-out" ||
         StartsWith(value, "cubic-bezier") || StartsWith(value, "steps");
}

void ParseTransitionShorthand(AppStyle* style, const std::string& raw) {
  const std::vector<std::string> layers = SplitTopLevelComma(raw);
  uint32_t mask = 0;
  double duration = 0.0;
  double delay = 0.0;
  int easing = 0;
  bool have_duration = false;
  bool have_delay = false;
  for (const std::string& layer : layers) {
    // CSS allows one duration/delay/timing per comma-separated transition;
    // reset per layer so a second layer's duration is not mistaken for delay.
    double layer_duration = 0.0;
    double layer_delay = 0.0;
    bool layer_has_duration = false;
    bool layer_has_delay = false;
    int layer_easing = 0;
    uint32_t layer_mask = 0;
    for (const std::string& token : SplitWhitespace(layer)) {
      double time = 0.0;
      if (ParseTimeMs(token, &time)) {
        if (!layer_has_duration) {
          layer_duration = time;
          layer_has_duration = true;
        } else if (!layer_has_delay) {
          layer_delay = time;
          layer_has_delay = true;
        }
      } else if (IsTransitionTimingKeyword(token)) {
        layer_easing = TransitionEasing(token);
      } else {
        layer_mask |= TransitionPropertyBit(token);
      }
    }
    mask |= layer_mask != 0 ? layer_mask : TransitionPropertyBit("all");
    if (!have_duration && layer_has_duration) {
      duration = layer_duration;
      have_duration = true;
    }
    if (!have_delay && layer_has_delay) {
      delay = layer_delay;
      have_delay = true;
    }
    if (easing == 0) easing = layer_easing;
  }
  style->transition_mask = mask != 0 ? mask : TransitionPropertyBit("all");
  style->transition_duration = duration;
  style->transition_delay = delay;
  style->transition_easing = easing;
}

namespace {

void ApplyTransition(AppStyle* style, const std::string&,
                     const std::string& value, const MediaEnvironment&) {
  ParseTransitionShorthand(style, value);
}

void ApplyTransitionProperty(AppStyle* style, const std::string&,
                             const std::string& value,
                             const MediaEnvironment&) {
  uint32_t mask = 0;
  for (const std::string& part : SplitTopLevelComma(value)) {
    mask |= TransitionPropertyBit(part);
  }
  style->transition_mask = mask;
}

void ApplyTransitionDuration(AppStyle* style, const std::string&,
                             const std::string& value,
                             const MediaEnvironment&) {
  double duration = 0.0;
  const std::vector<std::string> parts = SplitTopLevelComma(value);
  if (!parts.empty() && ParseTimeMs(parts[0], &duration)) {
    style->transition_duration = duration;
  }
}

void ApplyTransitionDelay(AppStyle* style, const std::string&,
                          const std::string& value, const MediaEnvironment&) {
  double delay = 0.0;
  const std::vector<std::string> parts = SplitTopLevelComma(value);
  if (!parts.empty() && ParseTimeMs(parts[0], &delay)) {
    style->transition_delay = delay;
  }
}

void ApplyTransitionTimingFunction(AppStyle* style, const std::string&,
                                   const std::string& value,
                                   const MediaEnvironment&) {
  style->transition_easing = TransitionEasing(value);
}

const CssProperty kAnimationProperties[] = {
    {"transition", ApplyTransition},
    {"transition-property", ApplyTransitionProperty},
    {"transition-duration", ApplyTransitionDuration},
    {"transition-delay", ApplyTransitionDelay},
    {"transition-timing-function", ApplyTransitionTimingFunction},
};

}  // namespace

CssPropertyFamily AnimationProperties() {
  return MakePropertyFamily(kAnimationProperties);
}

}  // namespace appservice
