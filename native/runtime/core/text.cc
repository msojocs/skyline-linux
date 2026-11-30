// Text content, whitespace normalization and the text metrics layout measures
// with (glyph-advance table by default).

#include "core/text.hh"

#include "core/box.hh"

namespace appservice {

const char* NodeText(const DomNode* node, std::string* storage) {
  if (!node->text.empty()) return node->text.c_str();
  storage->clear();
  for (const DomNode* child : node->children) {
    if (child->released || child->style.display_none) continue;
    std::string nested;
    storage->append(NodeText(child, &nested));
  }
  return storage->c_str();
}

// Variation selectors (U+FE0E / U+FE0F) only request a presentation form and
// have no advance width.  When the selected text font lacks the emoji ligature
// it paints/meters them as a second full-width glyph, doubling the advance of
// `❤️`/`⭐️` (26px emoji measured 52px).  The replayed text carries no useful
// variation-selector information, so drop them before measuring/rendering.
std::string StripVariationSelectors(const std::string& raw) {
  std::string out;
  out.reserve(raw.size());
  for (size_t i = 0; i < raw.size();) {
    if (i + 2 < raw.size() && static_cast<unsigned char>(raw[i]) == 0xEF &&
        static_cast<unsigned char>(raw[i + 1]) == 0xB8 &&
        (static_cast<unsigned char>(raw[i + 2]) == 0x8E ||
         static_cast<unsigned char>(raw[i + 2]) == 0x8F)) {
      i += 3;
      continue;
    }
    out.push_back(raw[i++]);
  }
  return out;
}

// WXML text follows CSS `white-space: normal`: whitespace runs collapse to a
// single space and leading/trailing whitespace is dropped.  The SDK hands us
// the raw template text (indentation and newlines included), which otherwise
// measures as a huge multiline block (e.g. the A-Z popup letter).
//
// `preserve_leading`/`preserve_trailing` implement CSS whitespace collapsing
// across inline boxes: a raw text run that follows/precedes another inline box
// keeps one collapsed space, while the same whitespace at the edge of a line
// is dropped (ComputeInlineWhitespace sets the flags).
std::string NormalizeTextWhitespace(const std::string& raw_input,
                                    WhiteSpace white_space,
                                    bool preserve_leading,
                                    bool preserve_trailing) {
  const std::string raw = StripVariationSelectors(raw_input);
  const auto is_space = [](unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
  };
  const bool leading_ws =
      !raw.empty() && is_space(static_cast<unsigned char>(raw.front()));
  const bool trailing_ws =
      !raw.empty() && is_space(static_cast<unsigned char>(raw.back()));
  // `pre`/`pre-wrap` preserve spaces and newlines verbatim.
  if (white_space == WhiteSpace::kPre || white_space == WhiteSpace::kPreWrap) {
    return raw;
  }
  std::string out;
  out.reserve(raw.size());
  if (white_space == WhiteSpace::kPreLine) {
    // `pre-line` collapses runs of spaces/tabs but preserves newlines.
    bool pending_space = false;
    for (const unsigned char c : raw) {
      if (c == '\n') {
        out.push_back('\n');
        pending_space = false;
      } else if (is_space(c)) {
        pending_space = !out.empty() && out.back() != '\n';
      } else {
        if (pending_space) out.push_back(' ');
        pending_space = false;
        out.push_back(static_cast<char>(c));
      }
    }
  } else {
    // normal/nowrap: whitespace runs collapse to a single space and
    // leading/trailing whitespace is dropped.
    bool pending_space = false;
    for (const unsigned char c : raw) {
      if (is_space(c)) {
        pending_space = !out.empty();
        continue;
      }
      if (pending_space) {
        out.push_back(' ');
        pending_space = false;
      }
      out.push_back(static_cast<char>(c));
    }
  }
  if (preserve_leading && leading_ws) out.insert(out.begin(), ' ');
  if (preserve_trailing && trailing_ws) out.push_back(' ');
  return out;
}

// Node-aware text normalization: keeps the inline-flow edge spaces computed by
// ComputeInlineWhitespace.
std::string NodeNormalizedText(const DomNode* node) {
  std::string storage;
  const std::string raw = NodeText(node, &storage);
  return NormalizeTextWhitespace(raw, node->style.white_space,
                                 node->inline_preserve_leading,
                                 node->inline_preserve_trailing);
}

double GlyphWidth(uint32_t codepoint, double font_size, int font_weight) {
  // Flutter FontWeight indices: 3 = w400 (normal), 6 = w700 (bold).  The bold
  // face's advances are wider (Noto Sans digits go from 0.555em to 0.59em);
  // ignoring the weight measured bold intrinsic runs (the ¥ price digits)
  // narrower than they paint, so the paragraph wrapped inside its own box.
  const bool bold = font_weight >= 6;
  if (codepoint == ' ') return 0.30 * font_size;
  if (codepoint == '\t') return 1.20 * font_size;
  if (codepoint < 0x20) return 0.0;
  if (codepoint < 0x80) {
    if ((codepoint >= '0' && codepoint <= '9') ||
        (codepoint >= 'A' && codepoint <= 'Z') ||
        (codepoint >= 'a' && codepoint <= 'z')) {
      return (bold ? 0.60 : 0.56) * font_size;
    }
    if (codepoint == '.' || codepoint == ',' || codepoint == ':' ||
        codepoint == '\'' || codepoint == ';') {
      return (bold ? 0.33 : 0.28) * font_size;
    }
    return (bold ? 0.53 : 0.50) * font_size;
  }
  return font_size;  // CJK / full width
}

// Decodes UTF-8 lazily; invalid bytes are treated as single-byte glyphs.
uint32_t NextCodepoint(const std::string& text, size_t* index) {
  const unsigned char c = static_cast<unsigned char>(text[*index]);
  if (c < 0x80) {
    (*index)++;
    return c;
  }
  int extra = 0;
  uint32_t value = 0;
  if ((c & 0xE0) == 0xC0) {
    extra = 1;
    value = c & 0x1F;
  } else if ((c & 0xF0) == 0xE0) {
    extra = 2;
    value = c & 0x0F;
  } else if ((c & 0xF8) == 0xF0) {
    extra = 3;
    value = c & 0x07;
  } else {
    (*index)++;
    return c;
  }
  (*index)++;
  for (int i = 0; i < extra && *index < text.size(); i++) {
    const unsigned char next = static_cast<unsigned char>(text[(*index)++]);
    if ((next & 0xC0) != 0x80) return '?';
    value = (value << 6) | (next & 0x3F);
  }
  return value;
}

namespace {

// Sums GlyphWidth advances and wraps at any character (Skyline's breakAll).
class GlyphAdvanceMeasurer : public TextMeasurer {
 public:
  double IntrinsicWidth(const std::string& text,
                        const AppStyle& style) const override {
    size_t index = 0;
    double width = 0.0;
    while (index < text.size()) {
      const uint32_t codepoint = NextCodepoint(text, &index);
      if (codepoint == '\n') continue;
      width += GlyphWidth(codepoint, style.font_size, style.font_weight);
      if (!std::isnan(style.letter_spacing)) width += style.letter_spacing;
    }
    return width;
  }

  int WrappedLines(const std::string& text, double max_width,
                   const AppStyle& style) const override {
    int lines = 1;
    double line_width = 0.0;
    size_t index = 0;
    while (index < text.size()) {
      const uint32_t codepoint = NextCodepoint(text, &index);
      if (codepoint == '\n') {
        lines++;
        line_width = 0.0;
        continue;
      }
      const double glyph =
          GlyphWidth(codepoint, style.font_size, style.font_weight);
      if (line_width > 0.0 && line_width + glyph > max_width + 0.01) {
        lines++;
        line_width = 0.0;
      }
      line_width += glyph;
      if (!std::isnan(style.letter_spacing)) {
        line_width += style.letter_spacing;
      }
    }
    return lines;
  }
};

const GlyphAdvanceMeasurer kGlyphMeasurer{};
const TextMeasurer* g_text_measurer = &kGlyphMeasurer;

int HardLines(const std::string& text) {
  int lines = 1;
  for (char c : text) {
    if (c == '\n') lines++;
  }
  return lines;
}

}  // namespace

const TextMeasurer& GlyphTextMeasurer() { return kGlyphMeasurer; }

void SetTextMeasurer(const TextMeasurer* measurer) {
  g_text_measurer = measurer != nullptr ? measurer : &kGlyphMeasurer;
}

double TextLineHeight(const AppStyle& style) {
  if (style.line_height > 0) return style.line_height;
  return style.font_size * style.line_height_factor;
}

double TextIntrinsicWidth(const std::string& text, const AppStyle& style) {
  return g_text_measurer->IntrinsicWidth(text, style);
}

int CountTextLines(const std::string& text, double max_width,
                   const AppStyle& style) {
  // white-space:nowrap collapses newlines to spaces and never wraps.
  if (style.white_space == WhiteSpace::kNowrap) return 1;
  // white-space:pre keeps hard newlines but never soft-wraps.
  if (style.white_space == WhiteSpace::kPre) return HardLines(text);
  if (max_width <= 0.0 || max_width >= kInf) return HardLines(text);
  return g_text_measurer->WrappedLines(text, max_width, style);
}

// CSS whitespace collapsing across inline boxes.  A raw text run between two
// inline boxes keeps one collapsed space on the side that has adjacent content
// (`<text>⭐️</text>\n  723` renders as "⭐️ 723"); whitespace at the start/end
// of the inline flow is dropped.  Runs in the page-wide measure/build passes
// after ResolveStyles so the flags are available to text measurement and
// widget creation.
void ComputeInlineWhitespace(DomNode* node) {
  if (node == nullptr) return;
  node->inline_preserve_leading = false;
  node->inline_preserve_trailing = false;
  // Recurse first: a child resets its own flags on entry, so the containing
  // inline flow must assign them afterwards.
  for (DomNode* child : node->children) ComputeInlineWhitespace(child);
  if (IsInlineFlowContainer(node)) {
    const std::vector<DomNode*> flow = OrderedFlowChildren(node);
    const auto is_space = [](unsigned char c) {
      return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
    };
    for (size_t i = 0; i < flow.size(); ++i) {
      DomNode* child = flow[i];
      if (child->tag != "text") continue;
      std::string storage;
      const std::string raw = NodeText(child, &storage);
      if (raw.empty()) continue;
      if (i > 0 && is_space(static_cast<unsigned char>(raw.front()))) {
        child->inline_preserve_leading = true;
      }
      if (i + 1 < flow.size() &&
          is_space(static_cast<unsigned char>(raw.back()))) {
        child->inline_preserve_trailing = true;
      }
    }
  }
}

}  // namespace appservice
