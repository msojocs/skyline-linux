#pragma once
// package:skyline enums whose indices the runtime passes through FFI.  The
// values follow the Dart declaration order; keep them in sync when the pinned
// Skyline version changes.
#include <cstdint>
#include <type_traits>

// `WidgetType` (widgets/yoga.dart): NewYGNode's `concreteWidgetType`, which
// drives YGNodeRenderObject.hitTestChildren.
enum class WidgetType : uint32_t {
  kUnknown = 0,
  kYogaNode = 1,
  kSemantics = 2,
  kYGConnector = 3,
  kText = 4,
  kTextSpan = 5,
  kWidgetSpan = 6,
  kInput = 7,
  kDecoratedBox = 8,
  kOpacity = 9,
  kFilter = 10,
  kBackdropFilter = 11,
  kClipRRect = 12,
  kScrollView = 13,
  kSwiper = 14,
  kTexture = 15,
};

// `ScrollViewType` (widgets/skyline_scroll_view.dart): how SkylineScrollView
// consumes its children.
enum class ScrollViewType : uint8_t {
  kNone = 0,
  kFlex = 1,
  kList = 2,
  kCustom = 3,
  kNested = 4,
};

// `GridViewType` (widgets/skyline_grid_view.dart) for NewGridView.
enum class GridViewType : uint8_t {
  kMasonry = 0,
  kAligned = 1,
};

// `GridBuilderType` (widgets/skyline_grid_builder.dart) for NewGridBuilder.
// The order is the opposite of GridViewType.
enum class GridBuilderType : uint8_t {
  kAligned = 0,
  kMasonry = 1,
};

// `OpenType` (widgets/page_stack.dart): CreatePageRoute's `openType`.
enum class RouteOpenType : uint8_t {
  kAppLaunch = 0,
  kSwitchTab = 1,
  kReLaunch = 2,
  kAutoReLaunch = 3,
  kNavigateTo = 4,
  kRedirectTo = 5,
  kNavigateBack = 6,
};

// The FFI byte for a Dart enum value.
template <typename Enum>
constexpr auto DartIndex(Enum value) {
  return static_cast<std::underlying_type_t<Enum>>(value);
}
