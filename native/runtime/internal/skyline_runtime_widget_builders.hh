// WidgetBuilder registry entries used by BuildWidget.  Each builder turns one
// kind of element into its content widget; BuildWidget then runs the
// decorator chain and hosts the result in the element's YGNode.

#pragma once
#include "skyline_runtime_widget.hh"

namespace appservice {

struct WidgetContent {
  Dart_Handle widget = nullptr;
  // Returned as is: slivers consumed by an ancestor and failed builds.
  bool standalone = false;
  // Wrapped in the CSS box (background, border, opacity, ...).
  bool paints_box = false;
};

inline WidgetContent HostedContent(Dart_Handle widget,
                                   bool paints_box = false) {
  return WidgetContent{widget, false, paints_box};
}

inline WidgetContent StandaloneContent(Dart_Handle widget) {
  return WidgetContent{widget, true, false};
}

using WidgetMatcher = bool (*)(const DomNode*, const RuntimeCallbacks&);
using WidgetBuilderFn = WidgetContent (*)(DomNode*, const RuntimeCallbacks&);

// appservice_widget_text.cc
bool MatchesText(const DomNode* node, const RuntimeCallbacks& cb);
WidgetContent BuildTextContent(DomNode* node, const RuntimeCallbacks& cb);
bool MatchesNativeInput(const DomNode* node, const RuntimeCallbacks& cb);
WidgetContent BuildNativeInputContent(DomNode* node,
                                      const RuntimeCallbacks& cb);

// appservice_widget_component.cc
bool MatchesTexture(const DomNode* node, const RuntimeCallbacks& cb);
WidgetContent BuildTextureContent(DomNode* node, const RuntimeCallbacks& cb);
bool MatchesImage(const DomNode* node, const RuntimeCallbacks& cb);
WidgetContent BuildImageContent(DomNode* node, const RuntimeCallbacks& cb);
bool MatchesSliverBuilder(const DomNode* node, const RuntimeCallbacks& cb);
WidgetContent BuildSliverBuilderContent(DomNode* node,
                                        const RuntimeCallbacks& cb);
bool MatchesSwiper(const DomNode* node, const RuntimeCallbacks& cb);
WidgetContent BuildSwiperContent(DomNode* node, const RuntimeCallbacks& cb);
bool MatchesPickerColumn(const DomNode* node, const RuntimeCallbacks& cb);
WidgetContent BuildPickerColumnContent(DomNode* node,
                                       const RuntimeCallbacks& cb);
bool MatchesSelection(const DomNode* node, const RuntimeCallbacks& cb);
WidgetContent BuildSelectionContent(DomNode* node, const RuntimeCallbacks& cb);

// appservice_widget_scroll.cc
bool MatchesListGridView(const DomNode* node, const RuntimeCallbacks& cb);
WidgetContent BuildListGridViewContent(DomNode* node,
                                       const RuntimeCallbacks& cb);
bool MatchesScrollView(const DomNode* node, const RuntimeCallbacks& cb);
WidgetContent BuildScrollViewContent(DomNode* node, const RuntimeCallbacks& cb);
bool MatchesBox(const DomNode* node, const RuntimeCallbacks& cb);
WidgetContent BuildBoxContent(DomNode* node, const RuntimeCallbacks& cb);

// A Dart list of `widgets` for a widget constructor's children.
Dart_Handle NewWidgetList(const std::vector<Dart_Handle>& widgets);
// Lays `child` out at the origin with `height` and builds it as a root
// YGNode: slivers, pages and wheel items position their children themselves.
Dart_Handle BuildAtOrigin(DomNode* child, float height,
                          const RuntimeCallbacks& cb);

}  // namespace appservice
