#pragma once
// Synthetic addresses and request ids the runtime hands to package:skyline.
// Dart treats them as opaque keys, but they share namespaces, so the ranges
// must not overlap.
#include <cstdint>

// Page nodes: `AppNode::address` (the YGNode/widget `ptr`).  Each node gets a
// fresh stride so the address never collides with a recycled id.
inline constexpr intptr_t kNodeAddressBase = 0x5000;
inline constexpr intptr_t kNodeAddressStride = 0x100;

// The synthetic demo pages (SKYLINE_STUB_PAGE) number their widgets below the
// page node range.
inline constexpr intptr_t kDemoRootAddress = 0x1000;
inline constexpr intptr_t kDemoChildAddressBase = 0x1100;
inline constexpr intptr_t kDemoTextAddress = 0x2000;

// Request ids.  Image fetches and ForwardHttpGet share the DevTools shell's
// HTTP completion callback, which routes by range; SvgToRgba ids are a
// separate Dart namespace.  Each counter is pre-incremented.
inline constexpr int32_t kSvgRequestIdBase = 0x30000000;
inline constexpr uint32_t kImageRequestIdBase = 0x40000000u;
inline constexpr uint32_t kHttpGetRequestIdBase = 0x80000000u;
