// The media environment of style resolution and layout.

#include "core/environment.hh"

#include <atomic>

namespace appservice {

namespace {

std::atomic<double> g_viewport_width{0.0};
std::atomic<double> g_viewport_height{0.0};
std::atomic<float> g_safe_area[4] = {};
std::atomic<bool> g_prefers_dark{false};

}  // namespace

void SetViewportSize(double width, double height) {
  g_viewport_width.store(width);
  g_viewport_height.store(height);
}

double ViewportWidth() { return g_viewport_width.load(); }

double ViewportHeight() { return g_viewport_height.load(); }

float LayoutViewportWidth() {
  const double width = ViewportWidth();
  return width > 0.0 ? static_cast<float>(width) : 320.0f;
}

float LayoutViewportHeight() {
  const double height = ViewportHeight();
  return height > 0.0 ? static_cast<float>(height) : 240.0f;
}

void SetSafeAreaInsets(double top, double right, double bottom, double left) {
  g_safe_area[0].store(static_cast<float>(top));
  g_safe_area[1].store(static_cast<float>(right));
  g_safe_area[2].store(static_cast<float>(bottom));
  g_safe_area[3].store(static_cast<float>(left));
}

float SafeAreaInset(int side) {
  if (side < 0 || side > 3) return 0.0f;
  return g_safe_area[side].load();
}

void SetPrefersDark(bool dark) { g_prefers_dark.store(dark); }

bool PrefersDark() { return g_prefers_dark.load(); }

}  // namespace appservice
