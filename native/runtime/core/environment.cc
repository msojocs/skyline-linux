// The media environment of style resolution and layout.

#include "core/environment.hh"

namespace appservice {

float MediaEnvironment::LayoutWidth() const {
  return viewport_width > 0.0 ? static_cast<float>(viewport_width) : 320.0f;
}

float MediaEnvironment::LayoutHeight() const {
  return viewport_height > 0.0 ? static_cast<float>(viewport_height) : 240.0f;
}

}  // namespace appservice
