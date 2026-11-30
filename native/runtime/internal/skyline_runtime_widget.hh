// Flutter widget materialization (BuildWidget and wrappers).

#pragma once
#include "skyline_runtime_appservice.hh"

namespace appservice {
Dart_Handle BuildBoxShadowList(const AppStyle& style);
Dart_Handle BuildGradientHandle(const AppStyle& style);
// Materializes `node` with the widget constructors in `cb` (the page holder's
// callbacks).
Dart_Handle BuildWidget(DomNode* node, const RuntimeCallbacks& cb,
                        bool is_root);
bool IsSemanticsAttribute(const std::string& name);
// The font families a run of `text` paints with: the CSS families, then
// common CJK/system families.  A first entry prefixed with U+0001 is the
// primary family (emoji-only runs); the rest are the fallback chain.
std::vector<std::string> TextFontFamilies(
    const char* text, const std::vector<std::string>& css_families);
// NewTextSpan + NewText for one run of text.  `out_span` receives the span so
// targeted updates can restyle it in place.
Dart_Handle CreateTextWidget(NewTextFn newText, NewTextSpanFn newTextSpan,
                             intptr_t address, const char* value,
                             double fontSize, uint32_t color, int fontWeight,
                             int fontStyle, double letterSpacing,
                             double lineHeight, int textAlign, int maxLines,
                             int overflow, bool softWrap, bool userSelect,
                             const std::vector<std::string>& fontFamilies,
                             Dart_Handle* out_span = nullptr);
extern "C" void TextNoopMarkDirty(intptr_t ptr);
extern "C" void TextNoopCreateParagraph(intptr_t ptr, Dart_Handle paragraph,
                                        float max_width, uint8_t dry_layout);
void UpdateNodeSemantics(DomNode* node);
}  // namespace appservice
