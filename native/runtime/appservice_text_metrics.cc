// Text metrics for core layout from the paragraph engine that paints the
// text.  The glyph-advance table (core/text.cc) measured 28px "Hero" at
// 62.72px while SkParagraph needs about 67px, so the painted paragraph wrapped
// inside its own box ("Her" / "o").

#include "internal/skyline_runtime_module.hh"

#include "flutter/lib/ui/text/font_collection.h"
#include "flutter/lib/ui/ui_dart_state.h"
#include "flutter/lib/ui/window/platform_configuration.h"
#include "flutter/txt/src/txt/paragraph.h"
#include "flutter/txt/src/txt/paragraph_builder.h"
#include "flutter/txt/src/txt/paragraph_style.h"
#include "flutter/txt/src/txt/text_style.h"

namespace appservice {

namespace {

// Bounds the cache; a page that measures more distinct runs starts over.
constexpr size_t kMaxCachedParagraphs = 4096;

struct CachedParagraph {
  std::unique_ptr<txt::Paragraph> paragraph;
  // The width of the last Layout call; NaN before the first.
  double layout_width = std::nan("");
};

std::unordered_map<std::string, CachedParagraph>& Cache() {
  static auto* cache = new std::unordered_map<std::string, CachedParagraph>();
  return *cache;
}

// The txt::TextStyle the NewTextSpan run paints with (newTextSpan in
// package:skyline/core/ffi_registry.dart, SkylineTextStyle.getTextStyle and
// dart:ui ParagraphBuilder.pushStyle).  Only what affects advances and line
// breaks is set; heights stay with TextLineHeight.
txt::TextStyle RunStyle(const std::string& text, const AppStyle& style,
                        const txt::TextStyle& base) {
  txt::TextStyle run = base;
  std::vector<std::string> families =
      TextFontFamilies(text.c_str(), style.font_families);
  // dart:ui puts `fontFamily` (empty when unset) ahead of the fallbacks.
  run.font_families.clear();
  if (!families.empty() && !families.front().empty() &&
      families.front().front() == '\x01') {
    run.font_families.push_back(families.front().substr(1));
    families.erase(families.begin());
  } else {
    run.font_families.push_back("");
  }
  run.font_families.insert(run.font_families.end(), families.begin(),
                           families.end());
  run.font_size = style.font_size;
  run.font_weight = static_cast<txt::FontWeight>(style.font_weight);
  run.font_style = static_cast<txt::FontStyle>(style.font_style);
  if (!std::isnan(style.letter_spacing)) {
    run.letter_spacing = style.letter_spacing;
  }
  run.half_leading = true;
  run.ignore_cluster_letter_spacing = true;
  return run;
}

std::string CacheKey(const txt::FontCollection* fonts, const std::string& text,
                     const AppStyle& style) {
  char numbers[128];
  std::snprintf(numbers, sizeof(numbers), "%p|%.17g|%d|%d|%.17g|",
                static_cast<const void*>(fonts), style.font_size,
                style.font_weight, style.font_style, style.letter_spacing);
  std::string key = numbers;
  for (const std::string& family : style.font_families) {
    key += family;
    key.push_back('\x1f');
  }
  key += text;
  return key;
}

// The paragraph of `text` laid out at `width`, or null without a font
// collection (no UI isolate is current).
txt::Paragraph* LaidOutParagraph(const std::string& text,
                                 const AppStyle& style, double width) {
  if (Dart_CurrentIsolate() == nullptr) return nullptr;
  flutter::UIDartState* state = flutter::UIDartState::Current();
  if (state == nullptr || state->platform_configuration() == nullptr) {
    return nullptr;
  }
  std::shared_ptr<txt::FontCollection> fonts = state->platform_configuration()
                                                   ->client()
                                                   ->GetFontCollection()
                                                   .GetFontCollection();
  if (!fonts) return nullptr;
  std::unordered_map<std::string, CachedParagraph>& cache = Cache();
  const std::string key = CacheKey(fonts.get(), text, style);
  auto found = cache.find(key);
  if (found == cache.end()) {
    // The root SkylineTextSpan has no style: TextPainter's paragraph style
    // comes from a default TextStyle (14px), and the run pushes its own.
    txt::ParagraphStyle paragraph_style;
    std::unique_ptr<txt::ParagraphBuilder> builder =
        txt::ParagraphBuilder::CreateSkiaBuilder(paragraph_style, fonts,
                                                 state->IsImpellerEnabled());
    builder->PushStyle(RunStyle(text, style, builder->PeekStyle()));
    builder->AddText(reinterpret_cast<const uint8_t*>(text.data()),
                     text.size());
    builder->Pop();
    if (cache.size() >= kMaxCachedParagraphs) cache.clear();
    found = cache.emplace(key, CachedParagraph{builder->Build()}).first;
  }
  CachedParagraph& entry = found->second;
  if (!(entry.layout_width == width)) {
    entry.paragraph->Layout(width);
    entry.layout_width = width;
  }
  return entry.paragraph.get();
}

// SkParagraph breaks a line only once its width, floored to 1/100 px, exceeds
// the layout width (TextWrapper's LineBreakerWithLittleRounding), so a box of
// the max intrinsic width keeps its run on one line.  The slack (exact in
// float) absorbs the float32 layout buffers and the padding arithmetic
// between core layout and the paragraph's layout width.
constexpr double kWrapSlack = 1.0 / 256.0;

class ParagraphTextMeasurer : public TextMeasurer {
 public:
  double IntrinsicWidth(const std::string& text,
                        const AppStyle& style) const override {
    txt::Paragraph* paragraph = LaidOutParagraph(
        text, style, std::numeric_limits<double>::infinity());
    if (paragraph == nullptr) {
      return GlyphTextMeasurer().IntrinsicWidth(text, style);
    }
    return paragraph->GetMaxIntrinsicWidth() + kWrapSlack;
  }

  int WrappedLines(const std::string& text, double max_width,
                   const AppStyle& style) const override {
    txt::Paragraph* paragraph = LaidOutParagraph(text, style, max_width);
    if (paragraph == nullptr) {
      return GlyphTextMeasurer().WrappedLines(text, max_width, style);
    }
    return std::max(1, static_cast<int>(paragraph->GetNumberOfLines()));
  }
};

const ParagraphTextMeasurer kParagraphMeasurer{};

}  // namespace

void InstallTextMetrics() {
  SetTextMeasurer(TextMetricsFollowFonts() ? &kParagraphMeasurer : nullptr);
}

bool TextMetricsFollowFonts() {
  return config::String(config::kTextMetrics) != "glyph";
}

void ClearTextMetricsCache() { Cache().clear(); }

}  // namespace appservice
