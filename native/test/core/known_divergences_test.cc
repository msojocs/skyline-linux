// Known differences from CSS.  Each case asserts what CSS specifies and is
// expected to fail (doctest::should_fail) until the runtime is fixed; the
// refactor keeps the current behaviour because the goldens depend on it.
// Once a case passes, doctest reports it as a failure: move it into the
// regular suites.

#include "core/css.hh"
#include "core_test_support.hh"

namespace coretest {

TEST_SUITE("known divergences") {
  TEST_CASE("#RRGGBBAA puts the alpha last" * doctest::should_fail()) {
    uint32_t color = 0u;
    REQUIRE(ParseCssColor("#11223380", &color));
    CHECK(color == 0x80112233u);
  }

  TEST_CASE("env() falls back to its second argument" *
            doctest::should_fail()) {
    MediaEnvironment media = Viewport(375.0, 812.0);
    media.safe_area[2] = 34.0f;
    AppStyle style;
    ApplyDeclarations(&style,
                      ParseDeclarations("padding-bottom: env(safe-area-inset-"
                                        "bottom, 20px); padding-top: "
                                        "env(unknown-inset, 20px)"),
                      media);
    CHECK(style.padding[2] == doctest::Approx(34.0f));
    CHECK(style.padding[0] == doctest::Approx(20.0f));
  }

  TEST_CASE("calc() mixing a percentage and px lays out both" *
            doctest::should_fail()) {
    Page page;
    DomNode* box = page.View("width: calc(100% - 20px); height: 10px");
    page.Layout();
    CHECK(box->measured_w == doctest::Approx(300.0f));
  }

  TEST_CASE("the flex shorthand accepts a percentage basis second" *
            doctest::should_fail()) {
    AppStyle style;
    ApplyDeclarations(&style, ParseDeclarations("flex: 1 30%"), {});
    CHECK(style.flex == 1.0f);
    CHECK(style.flex_shrink == 1.0f);
    CHECK(style.flex_basis_percent == doctest::Approx(0.3f));
  }

  TEST_CASE("negative margins pull the box" * doctest::should_fail()) {
    Page page;
    page.View("height: 20px");
    DomNode* pulled = page.View("height: 10px; margin-top: -5px");
    page.Layout();
    CHECK(pulled->abs_y == doctest::Approx(15.0f));
  }

  TEST_CASE("max-width limits a stretched block" * doctest::should_fail()) {
    Page page;
    DomNode* limited = page.View("max-width: 100px; height: 10px");
    page.Layout();
    CHECK(limited->measured_w == doctest::Approx(100.0f));
  }

  TEST_CASE("position: relative offsets the box" * doctest::should_fail()) {
    Page page;
    DomNode* shifted =
        page.View("position: relative; top: 10px; left: 5px; height: 10px");
    page.Layout();
    CHECK(shifted->abs_x == doctest::Approx(5.0f));
    CHECK(shifted->abs_y == doctest::Approx(10.0f));
  }

  TEST_CASE("pseudo-elements do not style the element" *
            doctest::should_fail()) {
    Page page;
    page.Sheet(".a::after { position: absolute; width: 4px }");
    DomNode* node = page.View();
    Page::AddClass(node, "a");
    page.Resolve();
    CHECK(node->style.position == CssPosition::kStatic);
    CHECK(node->style.width < 0.0f);
  }

  TEST_CASE("dynamic pseudo-classes do not match at rest" *
            doctest::should_fail()) {
    Page page;
    page.Sheet(".a:active { color: red }");
    DomNode* node = page.View();
    Page::AddClass(node, "a");
    page.Resolve();
    CHECK(node->style.color == 0xFF000000u);
  }

  TEST_CASE(":not() excludes" * doctest::should_fail()) {
    Page page;
    page.Sheet(".a:not(.b) { color: red }");
    DomNode* node = page.View();
    Page::AddClass(node, "a");
    Page::AddClass(node, "b");
    page.Resolve();
    CHECK(node->style.color == 0xFF000000u);
  }
}

}  // namespace coretest
