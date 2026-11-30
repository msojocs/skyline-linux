#pragma once
// The media environment CSS and layout resolve against: viewport size,
// safe-area insets and the preferred color scheme.  The core keeps no copy:
// the runtime owns the current value (RuntimeState) and passes it to style
// resolution and layout.

namespace appservice {

struct MediaEnvironment {
  // The window size reported by CreateWindow, in logical px; 0 until a window
  // exists.  `vw`/`vh`, `rpx` and fixed boxes resolve against it.
  double viewport_width = 0.0;
  double viewport_height = 0.0;
  // Safe-area insets pushed by the DevTools'
  // `SkylineShell.setSafeAreaEdgeInsets`; `env(safe-area-inset-*)` resolves
  // to them.  Side order: 0 top, 1 right, 2 bottom, 3 left.
  float safe_area[4] = {};
  // `@media (prefers-color-scheme: dark)`; light unless set.
  bool prefers_dark = false;

  // The size the page root is laid out in: the viewport, or 320x240 for a
  // page that is replayed before any window exists.
  float LayoutWidth() const;
  float LayoutHeight() const;
};

}  // namespace appservice
