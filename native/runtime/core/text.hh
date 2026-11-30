#pragma once
// Text content, whitespace normalization and the text metrics layout measures
// text with.
#include "core/dom.hh"

namespace appservice {

// The text of `node`: its own text, or the concatenated text of its live
// children (built in `storage`).
const char* NodeText(const DomNode* node, std::string* storage);
// Drops U+FE0E / U+FE0F (they have no advance width).
std::string StripVariationSelectors(const std::string& raw);
// CSS `white-space` processing of a raw text run.  `preserve_leading` /
// `preserve_trailing` keep one collapsed space at an inline-box edge (see
// ComputeInlineWhitespace).
std::string NormalizeTextWhitespace(
    const std::string& raw, WhiteSpace white_space = WhiteSpace::kNormal,
    bool preserve_leading = false, bool preserve_trailing = false);
// NodeText normalized with the node's white-space and inline-edge flags.
std::string NodeNormalizedText(const DomNode* node);
// Sets the inline-edge flags of the raw text runs under `node`.  Runs after
// ResolveStyles.
void ComputeInlineWhitespace(DomNode* node);

// Advance of one codepoint (font weight is the Flutter FontWeight index).
double GlyphWidth(uint32_t codepoint, double font_size, int font_weight);
// The codepoint at `*index` (UTF-8); advances `*index`.
uint32_t NextCodepoint(const std::string& text, size_t* index);

// The text metrics layout measures with.  The default approximates advances
// with GlyphWidth (the layout CLI and the core tests use it); the embedded
// runtime installs one backed by the paragraph engine that paints the text.
class TextMeasurer {
 public:
  virtual ~TextMeasurer() = default;
  // Width of `text` without soft wraps.
  virtual double IntrinsicWidth(const std::string& text,
                                const AppStyle& style) const = 0;
  // Lines `text` wraps into at `max_width` (finite and positive).
  virtual int WrappedLines(const std::string& text, double max_width,
                           const AppStyle& style) const = 0;
};
// The GlyphWidth default.
const TextMeasurer& GlyphTextMeasurer();
// Installs `measurer` (not owned); null restores the GlyphWidth default.
void SetTextMeasurer(const TextMeasurer* measurer);

double TextLineHeight(const AppStyle& style);
double TextIntrinsicWidth(const std::string& text, const AppStyle& style);
int CountTextLines(const std::string& text, double max_width,
                   const AppStyle& style);

}  // namespace appservice
