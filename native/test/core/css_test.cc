// CSS value parsing: colours, lengths, calc() and env(), and the declarations
// that feed layout.

#include "core/css.hh"

#include <cmath>
#include <map>
#include <set>

#include "core/css_internal.hh"
#include "core_test_support.hh"

namespace coretest {
namespace {

AppStyle StyleOf(const std::string& declarations,
                 const MediaEnvironment& media = {}) {
  AppStyle style;
  ApplyDeclarations(&style, ParseDeclarations(declarations), media);
  return style;
}

uint32_t Color(const std::string& value) {
  uint32_t color = 0x12345678u;
  REQUIRE(ParseCssColor(value, &color));
  return color;
}

}  // namespace

TEST_SUITE("css colour") {
  TEST_CASE("hex colours are opaque ARGB") {
    CHECK(Color("#f80") == 0xFFFF8800u);
    CHECK(Color("#1a2B3c") == 0xFF1A2B3Cu);
    CHECK(Color("  #000000 ") == 0xFF000000u);
  }

  TEST_CASE("eight hex digits are taken as AARRGGBB") {
    // CSS reads #RRGGBBAA; see known_divergences_test.cc.
    CHECK(Color("#80112233") == 0x80112233u);
  }

  TEST_CASE("rgb() and rgba()") {
    CHECK(Color("rgb(255, 0, 128)") == 0xFFFF0080u);
    CHECK(Color("rgba(0, 0, 0, 0.5)") == 0x7F000000u);
    CHECK(Color("rgba(10, 20, 30, 1)") == 0xFF0A141Eu);
    // Channels clamp to 0..255; an alpha above 1 is already 0..255.
    CHECK(Color("rgb(300, -5, 0)") == 0xFFFF0000u);
    CHECK(Color("rgba(0, 0, 255, 128)") == 0x800000FFu);
  }

  TEST_CASE("named colours") {
    CHECK(Color("red") == 0xFFFF0000u);
    CHECK(Color("Green") == 0xFF008000u);
    CHECK(Color("grey") == Color("gray"));
    CHECK(Color("transparent") == 0x00000000u);
  }

  TEST_CASE("invalid colours are rejected") {
    uint32_t color = 7u;
    CHECK_FALSE(ParseCssColor("", &color));
    CHECK_FALSE(ParseCssColor("#12345", &color));
    CHECK_FALSE(ParseCssColor("#zzzzzz", &color));
    CHECK_FALSE(ParseCssColor("rgb(1, 2)", &color));
    CHECK_FALSE(ParseCssColor("chartreuse", &color));
    CHECK(color == 7u);
  }

  TEST_CASE("component attribute colours") {
    CHECK(ParseColorString("#00ff00", 0u) == 0xFF00FF00u);
    CHECK(ParseColorString("00ff00", 0u) == 0xFF00FF00u);
    CHECK(ParseColorString("#8000ff00", 0u) == 0x8000FF00u);
    CHECK(ParseColorString("red", 7u) == 7u);
    CHECK(ParseColorString(nullptr, 7u) == 7u);
  }

  TEST_CASE("colour declarations") {
    const AppStyle style =
        StyleOf("color: blue; background-color: #fff; border-color: red");
    CHECK(style.color == 0xFF0000FFu);
    CHECK(style.has_background);
    CHECK(style.background == 0xFFFFFFFFu);
    CHECK(style.border_color == 0xFFFF0000u);
    // `background` picks the colour token out of the shorthand.
    const AppStyle shorthand = StyleOf("background: no-repeat #123456");
    CHECK(shorthand.has_background);
    CHECK(shorthand.background == 0xFF123456u);
    CHECK(StyleOf("color: nope").color == AppStyle().color);
  }
}

TEST_SUITE("css length") {
  TEST_CASE("px, unitless and percentages") {
    AppStyle style = StyleOf("width: 12px; height: 7");
    CHECK(style.width == doctest::Approx(12.0f));
    CHECK(style.width_percent < 0.0f);
    CHECK(style.width_declared);
    CHECK(style.height == doctest::Approx(7.0f));

    style = StyleOf("width: 50%; height: 12.5%");
    CHECK(style.width < 0.0f);
    CHECK(style.width_percent == doctest::Approx(0.5f));
    CHECK(style.height_percent == doctest::Approx(0.125f));
  }

  TEST_CASE("auto is declared but not definite") {
    const AppStyle style = StyleOf("width: auto");
    CHECK(style.width < 0.0f);
    CHECK(style.width_percent < 0.0f);
    CHECK(style.width_declared);
  }

  TEST_CASE("invalid lengths leave the property alone") {
    const AppStyle style = StyleOf("width: wide; height: %; min-width: x");
    CHECK(style.width < 0.0f);
    CHECK_FALSE(style.width_declared);
    CHECK(style.height < 0.0f);
    CHECK_FALSE(style.height_declared);
    CHECK(style.min_width == 0.0f);
  }

  TEST_CASE("rpx scales the 750 design width to the viewport") {
    // Without a viewport the 375px DevTools default applies.
    CHECK(StyleOf("width: 750rpx").width == doctest::Approx(375.0f));
    const MediaEnvironment media = Viewport(320.0, 640.0);
    CHECK(StyleOf("width: 750rpx", media).width == doctest::Approx(320.0f));
    CHECK(StyleOf("height: 100rpx", media).height ==
          doctest::Approx(320.0f / 7.5f));
  }

  TEST_CASE("vw and vh") {
    {
      const AppStyle style =
          StyleOf("width: 50vw; height: 25vh", Viewport(400.0, 800.0));
      CHECK(style.width == doctest::Approx(200.0f));
      CHECK(style.height == doctest::Approx(200.0f));
    }
    // Without a viewport they fall back to a percentage of the parent.
    const AppStyle style = StyleOf("width: 50vw");
    CHECK(style.width < 0.0f);
    CHECK(style.width_percent == doctest::Approx(0.5f));
  }

  TEST_CASE("min and max sizes") {
    AppStyle style =
        StyleOf("min-width: 10px; max-width: 100px; max-height: 0");
    CHECK(style.min_width == doctest::Approx(10.0f));
    CHECK(style.max_width == doctest::Approx(100.0f));
    // `0` and `none` mean no limit.
    CHECK(style.max_height == kInf);
    style = StyleOf("max-width: none");
    CHECK(style.max_width == kInf);
  }

  TEST_CASE("padding and margin shorthands") {
    AppStyle style = StyleOf("padding: 1px 2px 3px 4px");
    CHECK(style.padding[0] == 1.0f);
    CHECK(style.padding[1] == 2.0f);
    CHECK(style.padding[2] == 3.0f);
    CHECK(style.padding[3] == 4.0f);

    style = StyleOf("padding: 1px 2px; margin: 5px 6px 7px");
    CHECK(style.padding[0] == 1.0f);
    CHECK(style.padding[1] == 2.0f);
    CHECK(style.padding[2] == 1.0f);
    CHECK(style.padding[3] == 2.0f);
    CHECK(style.margin[0] == 5.0f);
    CHECK(style.margin[1] == 6.0f);
    CHECK(style.margin[2] == 7.0f);
    CHECK(style.margin[3] == 6.0f);

    style = StyleOf("margin: 10%; margin-left: 3px; padding-top: 25%");
    CHECK(style.margin_percent[0] == doctest::Approx(0.1f));
    CHECK(style.margin[0] == 0.0f);
    CHECK(std::isnan(style.margin_percent[3]));
    CHECK(style.margin[3] == 3.0f);
    CHECK(style.padding_percent[0] == doctest::Approx(0.25f));
  }

  TEST_CASE("gap") {
    AppStyle style = StyleOf("gap: 8px 4px");
    CHECK(style.row_gap == 8.0f);
    CHECK(style.column_gap == 4.0f);
    style = StyleOf("gap: 6px");
    CHECK(style.row_gap == 6.0f);
    CHECK(style.column_gap == 6.0f);
    style = StyleOf("column-gap: 3px");
    CHECK(style.column_gap == 3.0f);
    CHECK(style.row_gap == 0.0f);
  }
}

TEST_SUITE("css calc and env") {
  TEST_CASE("calc() sums px terms") {
    CHECK(StyleOf("height: calc(10px + 5px)").height == doctest::Approx(15.0f));
    CHECK(StyleOf("height: calc(10px - 15px + 25px)").height ==
          doctest::Approx(20.0f));
    CHECK(StyleOf("height: calc(10px + calc(5px - 2px))").height ==
          doctest::Approx(13.0f));
  }

  TEST_CASE("calc() keeps the percentage and the px offset apart") {
    const AppStyle style = StyleOf("width: calc(100% - 20px)");
    CHECK(style.width_percent == doctest::Approx(1.0f));
    CHECK(style.width == doctest::Approx(-20.0f));
  }

  TEST_CASE("calc() with an invalid term is dropped") {
    CHECK(StyleOf("height: calc(10px + foo)").height < 0.0f);
  }

  TEST_CASE("env(safe-area-inset-*)") {
    MediaEnvironment media = Viewport(375.0, 812.0);
    media.safe_area[0] = 44.0f;
    media.safe_area[1] = 1.0f;
    media.safe_area[2] = 34.0f;
    media.safe_area[3] = 2.0f;
    const AppStyle style = StyleOf(
        "padding-top: env(safe-area-inset-top); "
        "padding-right: env(safe-area-inset-right); "
        "padding-bottom: env(safe-area-inset-bottom); "
        "padding-left: env(safe-area-inset-left)",
        media);
    CHECK(style.padding[0] == doctest::Approx(44.0f));
    CHECK(style.padding[1] == doctest::Approx(1.0f));
    CHECK(style.padding[2] == doctest::Approx(34.0f));
    CHECK(style.padding[3] == doctest::Approx(2.0f));
    // The app-bar page's `.scroll-area` margin.
    CHECK(StyleOf("margin-bottom: calc(84px + env(safe-area-inset-bottom))",
                  media)
              .margin[2] == doctest::Approx(118.0f));
  }

  TEST_CASE("unknown env() names resolve to 0") {
    MediaEnvironment media = Viewport(375.0, 812.0);
    media.safe_area[0] = 44.0f;
    media.safe_area[2] = 34.0f;
    CHECK(StyleOf("padding-top: 5px; padding-top: env(keyboard-inset)", media)
              .padding[0] == 0.0f);
  }
}

TEST_SUITE("css declarations") {
  TEST_CASE("display") {
    CHECK(StyleOf("display: none").display_none);
    CHECK(StyleOf("display: inline-block").inline_block);
    CHECK(StyleOf("display: inline-flex").inline_block);
    CHECK(StyleOf("display: inline-flex").flex_container);
    CHECK(StyleOf("display: inline").inline_level);
    const AppStyle block = StyleOf("display: block");
    CHECK(block.has_display);
    CHECK_FALSE(block.flex_container);
    CHECK_FALSE(block.inline_level);
  }

  TEST_CASE("position and insets") {
    const AppStyle style =
        StyleOf("position: absolute; top: 10px; left: 50%; right: auto");
    CHECK(style.position == CssPosition::kAbsolute);
    CHECK(style.inset[0] == 10.0f);
    CHECK(std::isnan(style.inset_percent[0]));
    CHECK(std::isnan(style.inset[3]));
    CHECK(style.inset_percent[3] == doctest::Approx(0.5f));
    CHECK(std::isnan(style.inset[1]));
    CHECK(std::isnan(style.inset_percent[1]));
    CHECK(std::isnan(style.inset[2]));
    CHECK(StyleOf("position: sticky").position == CssPosition::kSticky);
    CHECK(StyleOf("position: fixed").position == CssPosition::kFixed);
    CHECK(StyleOf("position: relative").position == CssPosition::kRelative);
    CHECK(StyleOf("position: absolute; position: bogus").position ==
          CssPosition::kStatic);
  }

  TEST_CASE("aspect-ratio") {
    CHECK(StyleOf("aspect-ratio: 16 / 9").aspect_ratio ==
          doctest::Approx(16.0f / 9.0f));
    CHECK(StyleOf("aspect-ratio: 2").aspect_ratio == doctest::Approx(2.0f));
    CHECK(StyleOf("aspect-ratio: auto 4/3").aspect_ratio ==
          doctest::Approx(4.0f / 3.0f));
    CHECK(StyleOf("aspect-ratio: auto").aspect_ratio < 0.0f);
    CHECK(StyleOf("aspect-ratio: 0").aspect_ratio < 0.0f);
    CHECK(StyleOf("aspect-ratio: 1 / 0").aspect_ratio < 0.0f);
  }

  TEST_CASE("box-sizing") {
    const AppStyle content = StyleOf("box-sizing: content-box");
    CHECK(content.box_sizing == 1);
    CHECK(content.box_sizing_declared);
    const AppStyle border = StyleOf("box-sizing: border-box");
    CHECK(border.box_sizing == 0);
    CHECK(border.box_sizing_declared);
    CHECK_FALSE(AppStyle().box_sizing_declared);
  }

  TEST_CASE("flex shorthand") {
    AppStyle style = StyleOf("flex: 1");
    CHECK(style.flex == 1.0f);
    CHECK(style.flex_shrink == 1.0f);
    CHECK(style.flex_basis == 0.0f);

    style = StyleOf("flex: 2 3 40px");
    CHECK(style.flex == 2.0f);
    CHECK(style.flex_shrink == 3.0f);
    CHECK(style.flex_basis == 40.0f);

    style = StyleOf("flex: 1 1 25%");
    CHECK(style.flex_basis_percent == doctest::Approx(0.25f));
    CHECK(std::isnan(style.flex_basis));

    style = StyleOf("flex: none");
    CHECK(style.flex == 0.0f);
    CHECK(style.flex_shrink == 0.0f);
    CHECK(std::isnan(style.flex_basis));

    style = StyleOf("flex: auto");
    CHECK(style.flex == 1.0f);
    CHECK(style.flex_shrink == 1.0f);
    CHECK(std::isnan(style.flex_basis));
  }

  TEST_CASE("flex longhands") {
    const AppStyle style = StyleOf(
        "flex-grow: 2; flex-shrink: 0; flex-basis: 30px; "
        "flex-direction: row-reverse; flex-wrap: wrap");
    CHECK(style.flex == 2.0f);
    CHECK(style.has_flex);
    CHECK(style.flex_shrink == 0.0f);
    CHECK(style.has_flex_shrink);
    CHECK(style.flex_basis == 30.0f);
    CHECK(style.row);
    CHECK(style.wrap);
    CHECK(std::isnan(StyleOf("flex-basis: 30px; flex-basis: auto").flex_basis));
  }

  TEST_CASE("alignment keywords") {
    CHECK(StyleOf("justify-content: center").justify == 1);
    CHECK(StyleOf("justify-content: flex-end").justify == 2);
    CHECK(StyleOf("justify-content: space-between").justify == 3);
    CHECK(StyleOf("align-items: flex-start").align == 1);
    CHECK(StyleOf("align-items: center").align == 2);
    CHECK(StyleOf("align-items: end").align == 3);
    CHECK(StyleOf("align-items: stretch").align == 0);
    CHECK(StyleOf("align-self: center").align_self == 2);
    CHECK(StyleOf("align-self: center; align-self: auto").align_self == -1);
  }

  TEST_CASE("white-space keywords") {
    CHECK(StyleOf("white-space: nowrap").white_space == WhiteSpace::kNowrap);
    CHECK(StyleOf("white-space: PRE").white_space == WhiteSpace::kPre);
    CHECK(StyleOf("white-space: pre-wrap").white_space == WhiteSpace::kPreWrap);
    CHECK(StyleOf("white-space: pre-line").white_space == WhiteSpace::kPreLine);
    CHECK(StyleOf("white-space: pre; white-space: break-spaces").white_space ==
          WhiteSpace::kNormal);
  }

  TEST_CASE("declaration lists") {
    const auto declarations = ParseDeclarations(
        " color : red ; background-image: "
        "url(\"data:image/svg+xml;utf8,<svg/>\");"
        "broken; width:1px");
    REQUIRE(declarations.size() == 3);
    CHECK(declarations[0].first == "color");
    CHECK(declarations[0].second == "red");
    CHECK(declarations[1].second == "url(\"data:image/svg+xml;utf8,<svg/>\")");
    CHECK(declarations[2].first == "width");
    // Later declarations win, keys are case-insensitive.
    CHECK(StyleOf("WIDTH: 5px; width: 6px").width == 6.0f);
  }

  TEST_CASE("border shorthands keep rgba() in one word") {
    const AppStyle all = StyleOf("border: 1px solid rgba(0, 0, 0, 0.5)");
    CHECK(all.border_width == 1.0f);
    CHECK(all.border_color == 0x7F000000u);
    const AppStyle top = StyleOf("border-top: 2px solid rgba(255, 0, 0, 1)");
    CHECK(top.side_border_width[0] == 2.0f);
    CHECK(top.side_border_color[0] == 0xFFFF0000u);
    const AppStyle colors = StyleOf("border-color: rgba(0, 0, 0, 0.5) red");
    CHECK(colors.side_border_color[0] == 0x7F000000u);
    CHECK(colors.side_border_color[1] == 0xFFFF0000u);
  }
}

TEST_SUITE("css property table") {
  TEST_CASE("every supported property belongs to exactly one family") {
    const std::set<std::string> supported = {
        "-webkit-line-clamp",
        "align-content",
        "align-items",
        "align-self",
        "aspect-ratio",
        "background",
        "background-color",
        "background-image",
        "background-position",
        "background-position-x",
        "background-position-y",
        "background-repeat",
        "background-size",
        "border",
        "border-bottom",
        "border-bottom-color",
        "border-bottom-left-radius",
        "border-bottom-right-radius",
        "border-bottom-width",
        "border-color",
        "border-left",
        "border-left-color",
        "border-left-width",
        "border-radius",
        "border-right",
        "border-right-color",
        "border-right-width",
        "border-top",
        "border-top-color",
        "border-top-left-radius",
        "border-top-right-radius",
        "border-top-width",
        "border-width",
        "bottom",
        "box-shadow",
        "box-sizing",
        "color",
        "column-gap",
        "display",
        "flex",
        "flex-basis",
        "flex-direction",
        "flex-grow",
        "flex-shrink",
        "flex-wrap",
        "font-family",
        "font-size",
        "font-style",
        "font-weight",
        "gap",
        "height",
        "justify-content",
        "left",
        "letter-spacing",
        "line-height",
        "margin",
        "margin-bottom",
        "margin-left",
        "margin-right",
        "margin-top",
        "max-height",
        "max-width",
        "min-height",
        "min-width",
        "object-fit",
        "object-position",
        "object-position-x",
        "object-position-y",
        "opacity",
        "order",
        "overflow",
        "overflow-x",
        "overflow-y",
        "padding",
        "padding-bottom",
        "padding-left",
        "padding-right",
        "padding-top",
        "pointer-events",
        "position",
        "right",
        "row-gap",
        "text-align",
        "text-overflow",
        "top",
        "transform",
        "transform-origin",
        "transition",
        "transition-delay",
        "transition-duration",
        "transition-property",
        "transition-timing-function",
        "white-space",
        "width",
        "z-index",
    };
    std::map<std::string, int> families;
    for (const CssPropertyFamily& family : CssPropertyFamilies()) {
      for (size_t i = 0; i < family.count; i++) {
        families[family.properties[i].name]++;
      }
    }
    std::set<std::string> registered;
    for (const auto& entry : families) {
      INFO(entry.first);
      CHECK(entry.second == 1);
      registered.insert(entry.first);
    }
    CHECK(registered == supported);
  }

  TEST_CASE("background is the shorthand, background-color only a colour") {
    const AppStyle shorthand =
        StyleOf("background: #ff0000 url(a.png) left 10px / 50px no-repeat");
    CHECK(shorthand.has_background);
    CHECK(shorthand.background == 0xFFFF0000u);
    CHECK(shorthand.background_image == "a.png");
    CHECK(shorthand.background_repeat == 0);
    CHECK(shorthand.background_position_x.value == 0.0f);
    CHECK(shorthand.background_position_y.value == 10.0f);
    CHECK(shorthand.background_size_width == 50.0f);

    const AppStyle image = StyleOf("background-image: url(a.png) #ff0000");
    CHECK(image.background_image == "a.png");
    CHECK_FALSE(image.has_background);

    const AppStyle color = StyleOf("background-color: url(a.png)");
    CHECK_FALSE(color.has_background);
    CHECK(color.background_image.empty());
    CHECK(StyleOf("background-color: #00ff00").background == 0xFF00FF00u);
  }

  TEST_CASE("unknown properties and empty values are ignored") {
    const AppStyle before;
    const AppStyle after =
        StyleOf("grid-template: 1fr / 1fr; width: ; color:; : red");
    CHECK(after.width == before.width);
    CHECK(after.color == before.color);
    CHECK_FALSE(after.width_declared);
  }
}

TEST_SUITE("picker indicator style") {
  TEST_CASE("the band defaults to 0.1px solid black top and bottom lines") {
    const IndicatorDecoration plain = ParseIndicatorStyle("height: 40px", {});
    const IndicatorDecoration none = ParseIndicatorStyle("", {});
    for (const IndicatorDecoration& decoration : {plain, none}) {
      CHECK(decoration.border_width[0] == doctest::Approx(0.1));
      CHECK(decoration.border_width[2] == doctest::Approx(0.1));
      CHECK(decoration.border_width[1] == 0.0f);
      CHECK(decoration.border_width[3] == 0.0f);
      CHECK(decoration.border_color[0] == 0xFF000000u);
      CHECK(decoration.border_style[0] == 1);
      CHECK(decoration.border_style[1] == 0);
      CHECK(decoration.background == 0u);
    }
  }

  TEST_CASE("longhands keep the parts they do not name") {
    const IndicatorDecoration color =
        ParseIndicatorStyle("border-top-color: #ff0000", {});
    CHECK(color.border_color[0] == 0xFFFF0000u);
    CHECK(color.border_width[0] == doctest::Approx(0.1));
    CHECK(color.border_style[0] == 1);
    CHECK(color.border_color[2] == 0xFF000000u);

    const IndicatorDecoration width =
        ParseIndicatorStyle("border-top-width: 4px", {});
    CHECK(width.border_width[0] == 4.0f);
    CHECK(width.border_color[0] == 0xFF000000u);

    const IndicatorDecoration style =
        ParseIndicatorStyle("border-top-style: none", {});
    CHECK(style.border_style[0] == 0);
    CHECK(style.border_style[2] == 1);
  }

  TEST_CASE("shorthands default to solid and `none` drops the lines") {
    const IndicatorDecoration top =
        ParseIndicatorStyle("height: 50px; border-top: 2px #ff0000", {});
    CHECK(top.border_width[0] == 2.0f);
    CHECK(top.border_color[0] == 0xFFFF0000u);
    CHECK(top.border_style[0] == 1);
    CHECK(top.border_width[2] == doctest::Approx(0.1));

    const IndicatorDecoration left =
        ParseIndicatorStyle("border-left: 4px dashed rgba(0, 0, 0, 0.5)", {});
    CHECK(left.border_width[3] == 4.0f);
    CHECK(left.border_color[3] == 0x7F000000u);
    CHECK(left.border_style[3] == 2);

    const IndicatorDecoration none = ParseIndicatorStyle("border: none", {});
    for (int side = 0; side < 4; side++) CHECK(none.border_style[side] == 0);
  }

  TEST_CASE("one to four value lists and the background") {
    const IndicatorDecoration lists = ParseIndicatorStyle(
        "border-width: 1px 2px; border-color: red blue green; "
        "border-style: dotted solid; background: rgba(0, 255, 0, 0.5)",
        {});
    CHECK(lists.border_width[0] == 1.0f);
    CHECK(lists.border_width[1] == 2.0f);
    CHECK(lists.border_width[2] == 1.0f);
    CHECK(lists.border_width[3] == 2.0f);
    CHECK(lists.border_color[1] == 0xFF0000FFu);
    CHECK(lists.border_color[2] == 0xFF008000u);
    CHECK(lists.border_color[3] == 0xFF0000FFu);
    CHECK(lists.border_style[0] == 3);
    CHECK(lists.border_style[3] == 1);
    CHECK(lists.background == 0x7F00FF00u);
    CHECK(ParseIndicatorStyle("background-color: #00ff00 !important", {})
              .background == 0xFF00FF00u);
  }
}

}  // namespace coretest
