#pragma once
// The media environment CSS and layout resolve against: viewport size,
// safe-area insets and the preferred color scheme.  Written by the host
// bridge (any thread), read during style resolution and layout.

namespace appservice {

// The window size reported by CreateWindow, in logical px.
void SetViewportSize(double width, double height);
// The reported size; 0 until a window exists.  `vw`/`vh` and fixed boxes
// resolve against it.
double ViewportWidth();
double ViewportHeight();
// The size the page root is laid out in: the reported size, or 320x240 for a
// page that is replayed before any window exists.
float LayoutViewportWidth();
float LayoutViewportHeight();

// Safe-area insets (top, right, bottom, left) pushed by the DevTools'
// `SkylineShell.setSafeAreaEdgeInsets`; `env(safe-area-inset-*)` resolves to
// these values.  Side order: 0 top, 1 right, 2 bottom, 3 left.
void SetSafeAreaInsets(double top, double right, double bottom, double left);
float SafeAreaInset(int side);

// `@media (prefers-color-scheme: dark)`; light unless set.
void SetPrefersDark(bool dark);
bool PrefersDark();

}  // namespace appservice
