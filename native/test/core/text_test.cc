// white-space processing and the glyph-advance text metrics (core/text.cc).

#include "core_test_support.hh"

namespace coretest {

TEST_SUITE("white-space") {
  TEST_CASE("normal and nowrap collapse runs and trim the edges") {
    const std::string raw = "\n    Hello \t  wide\n  world  ";
    CHECK(NormalizeTextWhitespace(raw) == "Hello wide world");
    CHECK(NormalizeTextWhitespace(raw, WhiteSpace::kNowrap) ==
          "Hello wide world");
    CHECK(NormalizeTextWhitespace("   ") == "");
  }

  TEST_CASE("pre and pre-wrap keep the text verbatim") {
    const std::string raw = "  a  b\n\tc ";
    CHECK(NormalizeTextWhitespace(raw, WhiteSpace::kPre) == raw);
    CHECK(NormalizeTextWhitespace(raw, WhiteSpace::kPreWrap) == raw);
  }

  TEST_CASE("pre-line collapses spaces but keeps newlines") {
    CHECK(NormalizeTextWhitespace("  a   b \n   c\n\nd  ",
                                  WhiteSpace::kPreLine) == "a b\nc\n\nd");
  }

  TEST_CASE("inline edges keep one collapsed space") {
    CHECK(NormalizeTextWhitespace("  x  ", WhiteSpace::kNormal, true, false) ==
          " x");
    CHECK(NormalizeTextWhitespace("  x  ", WhiteSpace::kNormal, false, true) ==
          "x ");
    // Only whitespace that was there is kept.
    CHECK(NormalizeTextWhitespace("x", WhiteSpace::kNormal, true, true) == "x");
  }

  TEST_CASE("variation selectors are dropped") {
    CHECK(NormalizeTextWhitespace("\xE2\x9D\xA4\xEF\xB8\x8F 1") ==
          "\xE2\x9D\xA4 1");
    const std::string text_style = std::string("a") + "\xEF\xB8\x8E" + "b";
    CHECK(StripVariationSelectors(text_style) == "ab");
  }

  TEST_CASE("the cascade carries white-space to the text runs") {
    Page page;
    DomNode* block = page.View("white-space: pre-line");
    DomNode* text = page.Text("  a   b\n   c  ", block);
    page.Resolve();
    CHECK(text->style.white_space == WhiteSpace::kPreLine);
    CHECK(NodeNormalizedText(text) == "a b\nc");
  }

  TEST_CASE("text runs between inline boxes keep their edge spaces") {
    Page page;
    DomNode* line = page.View();
    page.Add("text", "", line);
    DomNode* middle = page.Text("\n  723  \n", line);
    page.Add("text", "", line);
    DomNode* last = page.Text("  end  ", line);
    page.Resolve();
    CHECK(NodeNormalizedText(middle) == " 723 ");
    // Whitespace at the end of the inline flow is dropped.
    CHECK(NodeNormalizedText(last) == " end");
  }

  TEST_CASE("a text-only block does not keep edge spaces") {
    Page page;
    DomNode* block = page.View();
    DomNode* text = page.Text("  only  ", block);
    page.Resolve();
    CHECK(NodeNormalizedText(text) == "only");
  }
}

TEST_SUITE("text metrics") {
  TEST_CASE("glyph advances") {
    CHECK(GlyphWidth(' ', 20.0, 3) == doctest::Approx(6.0));
    CHECK(GlyphWidth('\t', 20.0, 3) == doctest::Approx(24.0));
    CHECK(GlyphWidth('a', 20.0, 3) == doctest::Approx(11.2));
    CHECK(GlyphWidth('a', 20.0, 6) == doctest::Approx(12.0));
    CHECK(GlyphWidth('.', 20.0, 3) == doctest::Approx(5.6));
    CHECK(GlyphWidth('.', 20.0, 6) == doctest::Approx(6.6));
    CHECK(GlyphWidth('-', 20.0, 3) == doctest::Approx(10.0));
    CHECK(GlyphWidth('\n', 20.0, 3) == 0.0);
    CHECK(GlyphWidth(0x4E2D, 20.0, 3) == doctest::Approx(20.0));  // 中
  }

  TEST_CASE("UTF-8 decoding") {
    const std::string text = "a\xC3\xA9\xE4\xB8\xAD\xF0\x9F\x98\x80";
    size_t index = 0;
    CHECK(NextCodepoint(text, &index) == 'a');
    CHECK(NextCodepoint(text, &index) == 0xE9u);
    CHECK(NextCodepoint(text, &index) == 0x4E2Du);
    CHECK(NextCodepoint(text, &index) == 0x1F600u);
    CHECK(index == text.size());
  }

  TEST_CASE("intrinsic width and letter spacing") {
    AppStyle style;
    style.font_size = 10.0;
    CHECK(TextIntrinsicWidth("ab c", style) == doctest::Approx(19.8));
    style.letter_spacing = 1.0;
    CHECK(TextIntrinsicWidth("ab c", style) == doctest::Approx(23.8));
  }

  TEST_CASE("line height") {
    AppStyle style;
    CHECK(TextLineHeight(style) == doctest::Approx(19.2));
    style.line_height_factor = 1.5;
    CHECK(TextLineHeight(style) == doctest::Approx(24.0));
    style.line_height = 30.0;
    CHECK(TextLineHeight(style) == doctest::Approx(30.0));
  }

  TEST_CASE("line counting follows white-space") {
    AppStyle style;
    style.font_size = 10.0;  // 'a' advances 5.6px
    CHECK(CountTextLines("aaaa", 12.0, style) == 2);
    CHECK(CountTextLines("aaaa", 30.0, style) == 1);
    CHECK(CountTextLines("aa\naa", 30.0, style) == 2);
    CHECK(CountTextLines("aaaa", kInf, style) == 1);
    style.white_space = WhiteSpace::kNowrap;
    CHECK(CountTextLines("aaaa\naa", 6.0, style) == 1);
    style.white_space = WhiteSpace::kPre;
    CHECK(CountTextLines("aaaa\naa", 6.0, style) == 2);
  }

  TEST_CASE("an installed measurer replaces the glyph table") {
    // 10px per byte, and as many lines as the width needs.
    struct FixedMeasurer : TextMeasurer {
      double IntrinsicWidth(const std::string& text,
                            const AppStyle&) const override {
        return 10.0 * static_cast<double>(text.size());
      }
      int WrappedLines(const std::string& text, double max_width,
                       const AppStyle& style) const override {
        return static_cast<int>(
            std::ceil(IntrinsicWidth(text, style) / max_width));
      }
    } fixed;
    AppStyle style;
    style.font_size = 10.0;
    SetTextMeasurer(&fixed);
    CHECK(TextIntrinsicWidth("abcd", style) == doctest::Approx(40.0));
    CHECK(CountTextLines("abcd", 25.0, style) == 2);
    // Unbounded widths and white-space keep their generic answers.
    CHECK(CountTextLines("abcd", kInf, style) == 1);
    style.white_space = WhiteSpace::kNowrap;
    CHECK(CountTextLines("abcd", 25.0, style) == 1);
    SetTextMeasurer(nullptr);
    style.white_space = WhiteSpace::kNormal;
    CHECK(TextIntrinsicWidth("abcd", style) == doctest::Approx(22.4));
  }
}

}  // namespace coretest
