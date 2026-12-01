// Selectors, scoping and the cascade (core/stylesheet.cc).

#include "core_test_support.hh"

namespace coretest {
namespace {

constexpr uint32_t kRed = 0xFFFF0000u;
constexpr uint32_t kBlue = 0xFF0000FFu;
constexpr uint32_t kBlack = 0xFF000000u;

}  // namespace

TEST_SUITE("selector specificity") {
  TEST_CASE("ids, classes and elements") {
    Page page;
    page.Sheet(
        "view {} .a {} #x {} view.a.b {} .a .b {} view > .a {} * {} "
        "#x.a view {}");
    const int expected[] = {1, 10, 100, 21, 20, 11, 0, 111};
    REQUIRE(page.doc.rules.size() == 8);
    for (size_t i = 0; i < 8; i++) {
      CAPTURE(page.doc.rules[i].selector);
      CHECK(page.doc.rules[i].specificity == expected[i]);
    }
  }

  TEST_CASE("pseudo-classes and attribute selectors add nothing") {
    Page page;
    page.Sheet(".a:active {} .a[data-x=\"1 > 2\"] {} .a:not(.b) {}");
    REQUIRE(page.doc.rules.size() == 3);
    for (const CssRule& rule : page.doc.rules) {
      CAPTURE(rule.selector);
      CHECK(rule.specificity == 10);
    }
  }

  TEST_CASE("selector lists become rules in source order") {
    Page page;
    page.Sheet(".a, .b .c { color: red } .d { color: blue }");
    REQUIRE(page.doc.rules.size() == 3);
    CHECK(page.doc.rules[0].specificity == 10);
    CHECK(page.doc.rules[1].specificity == 20);
    CHECK(page.doc.rules[0].order < page.doc.rules[1].order);
    CHECK(page.doc.rules[1].order < page.doc.rules[2].order);
    CHECK(page.doc.rules[0].declarations == page.doc.rules[1].declarations);
  }
}

TEST_SUITE("selector matching") {
  TEST_CASE("descendant and child combinators") {
    Page page;
    page.Sheet(".list .item { color: red } .row > .cell { color: blue }");
    DomNode* list = page.View();
    Page::AddClass(list, "list");
    DomNode* wrapper = page.View("", list);
    DomNode* nested = page.View("", wrapper);
    Page::AddClass(nested, "item");
    DomNode* outside = page.View();
    Page::AddClass(outside, "item");

    DomNode* row = page.View();
    Page::AddClass(row, "row");
    DomNode* cell = page.View("", row);
    Page::AddClass(cell, "cell");
    DomNode* deep = page.View("", page.View("", row));
    Page::AddClass(deep, "cell");
    page.Resolve();

    CHECK(nested->style.color == kRed);
    CHECK(outside->style.color == kBlack);
    CHECK(cell->style.color == kBlue);
    CHECK(deep->style.color == kBlack);
  }

  TEST_CASE("sibling combinators") {
    Page page;
    page.Sheet(".a + .b { color: red } .a ~ .c { color: blue }");
    DomNode* a = page.View();
    Page::AddClass(a, "a");
    DomNode* b = page.View();
    Page::AddClass(b, "b");
    DomNode* late_b = page.View();
    Page::AddClass(late_b, "b");
    DomNode* c = page.View();
    Page::AddClass(c, "c");
    page.Resolve();

    CHECK(b->style.color == kRed);
    CHECK(late_b->style.color == kBlack);
    CHECK(c->style.color == kBlue);
  }

  TEST_CASE("element names ignore hyphens and match the tag or the name") {
    Page page;
    page.Sheet("sticky-header { color: red } empty { width: 5px }");
    DomNode* header = page.Add("stickyheader");
    DomNode* view = page.View();
    page.Resolve();

    CHECK(header->style.color == kRed);
    CHECK(view->style.color == kBlack);
    CHECK(view->style.width == 5.0f);
  }

  TEST_CASE("id selectors") {
    Page page;
    page.Sheet("#hero { color: red }");
    DomNode* hero = page.View();
    SetAttribute(hero, "id", "hero");
    DomNode* other = page.View();
    SetAttribute(other, "id", "hero2");
    page.Resolve();

    CHECK(hero->style.color == kRed);
    CHECK(other->style.color == kBlack);
  }

  TEST_CASE("attribute selectors are ignored, not misparsed") {
    Page page;
    page.Sheet(".a[data-x=\"1 > 2\"] { color: red }");
    DomNode* a = page.View();
    Page::AddClass(a, "a");
    page.Resolve();
    CHECK(a->style.color == kRed);
  }
}

TEST_SUITE("style scope") {
  TEST_CASE("scoped classes only match their own sheet") {
    Page page;
    page.Sheet(".title { color: red }", 2);
    DomNode* own = page.View();
    Page::AddClass(own, "title", 2);
    DomNode* foreign = page.View();
    Page::AddClass(foreign, "title", 3);
    DomNode* unscoped = page.View();
    Page::AddClass(unscoped, "title");
    page.Resolve();

    CHECK(own->style.color == kRed);
    CHECK(foreign->style.color == kBlack);
    CHECK(unscoped->style.color == kRed);
  }

  TEST_CASE("unscoped sheets match every scope") {
    Page page;
    page.Sheet(".title { color: red }");
    DomNode* scoped = page.View();
    Page::AddClass(scoped, "title", 5);
    page.Resolve();
    CHECK(scoped->style.color == kRed);
  }

  TEST_CASE("element and id selectors follow the element's style scope") {
    Page page;
    page.Sheet("view { color: red } #x { width: 5px }", 2);
    DomNode* own = page.View();
    own->style_scope = 2;
    SetAttribute(own, "id", "x");
    DomNode* foreign = page.View();
    foreign->style_scope = 3;
    SetAttribute(foreign, "id", "x");
    DomNode* unscoped = page.View();
    page.Resolve();

    CHECK(own->style.color == kRed);
    CHECK(own->style.width == 5.0f);
    CHECK(foreign->style.color == kBlack);
    CHECK(foreign->style.width < 0.0f);
    CHECK(unscoped->style.color == kRed);
  }

  TEST_CASE("a class injected onto a foreign host keeps its own scope") {
    // A parent component adds its class to a child component's host element.
    Page page;
    page.Sheet(".injected { color: red }", 2);
    DomNode* host = page.View();
    host->style_scope = 3;
    Page::AddClass(host, "injected", 2);
    page.Resolve();
    CHECK(host->style.color == kRed);
  }

  TEST_CASE("rules nested in @media and @supports keep the sheet's scope") {
    Page page;
    page.doc.active_context_id = 7;
    page.Sheet(
        "@media screen { .a { color: red } } "
        "@supports (display: flex) { .b { color: blue } }",
        2);
    REQUIRE(page.doc.rules.size() == 2);
    DomNode* own = page.View();
    Page::AddClass(own, "a", 2);
    DomNode* foreign = page.View();
    Page::AddClass(foreign, "a", 3);
    DomNode* own_b = page.View();
    Page::AddClass(own_b, "b", 2);
    DomNode* foreign_b = page.View();
    Page::AddClass(foreign_b, "b", 3);
    page.doc.active_context_id = 8;
    DomNode* other_context = page.View();
    Page::AddClass(other_context, "a", 2);
    page.Resolve();

    CHECK(own->style.color == kRed);
    CHECK(foreign->style.color == kBlack);
    CHECK(own_b->style.color == kBlue);
    CHECK(foreign_b->style.color == kBlack);
    CHECK(other_context->style.color == kBlack);
  }

  TEST_CASE("renderer contexts keep re-used scopes apart") {
    Page page;
    page.doc.active_context_id = 7;
    page.Sheet(".a { color: red }", 1);
    DomNode* same = page.View();
    Page::AddClass(same, "a", 1);
    page.doc.active_context_id = 8;
    DomNode* other = page.View();
    Page::AddClass(other, "a", 1);
    page.doc.active_context_id = 0;
    DomNode* legacy = page.View();
    Page::AddClass(legacy, "a", 1);
    page.Resolve();

    CHECK(same->style.color == kRed);
    CHECK(other->style.color == kBlack);
    CHECK(legacy->style.color == kRed);
  }
}

TEST_SUITE("cascade") {
  TEST_CASE("the later rule wins at equal specificity") {
    Page page;
    page.Sheet(".b { color: blue } .a { color: red }");
    DomNode* node = page.View();
    Page::AddClass(node, "b");
    Page::AddClass(node, "a");
    page.Resolve();
    CHECK(node->style.color == kRed);
  }

  TEST_CASE("higher specificity wins regardless of order") {
    Page page;
    page.Sheet("view.a { color: red } .a { color: blue } view { width: 5px }");
    DomNode* node = page.View();
    Page::AddClass(node, "a");
    page.Resolve();
    CHECK(node->style.color == kRed);
    CHECK(node->style.width == 5.0f);
  }

  TEST_CASE("later sheets continue the source order") {
    Page page;
    page.Sheet(".a { color: red }");
    page.Sheet(".a { color: blue }");
    DomNode* node = page.View();
    Page::AddClass(node, "a");
    page.Resolve();
    CHECK(node->style.color == kBlue);
  }

  TEST_CASE("declarations from several rules merge") {
    Page page;
    page.Sheet(".a { width: 10px; color: red } .b { color: blue }");
    DomNode* node = page.View();
    Page::AddClass(node, "a");
    Page::AddClass(node, "b");
    page.Resolve();
    CHECK(node->style.width == 10.0f);
    CHECK(node->style.color == kBlue);
  }

  TEST_CASE("inline style wins over every rule") {
    Page page;
    page.Sheet("#x.a { color: red; height: 3px }");
    DomNode* node = page.View("color: blue");
    SetAttribute(node, "id", "x");
    Page::AddClass(node, "a");
    page.Resolve();
    CHECK(node->style.color == kBlue);
    CHECK(node->style.height == 3.0f);
  }

  TEST_CASE("text properties inherit, box properties do not") {
    Page page;
    DomNode* parent =
        page.View("color: red; font-size: 20px; white-space: pre; width: 9px");
    DomNode* child = page.View("", parent);
    page.Resolve();
    CHECK(child->style.color == kRed);
    CHECK(child->style.font_size == 20.0);
    CHECK(child->style.white_space == WhiteSpace::kPre);
    CHECK(child->style.width < 0.0f);
  }

  TEST_CASE("text and span elements are inline unless display is declared") {
    Page page;
    DomNode* text = page.Add("text");
    DomNode* span = page.Add("span");
    DomNode* block = page.Add("text", "display: block");
    DomNode* view = page.View();
    page.Resolve();
    CHECK(text->style.inline_level);
    CHECK(span->style.inline_level);
    CHECK_FALSE(block->style.inline_level);
    CHECK_FALSE(view->style.inline_level);
  }

  TEST_CASE("defaultContentBox applies unless box-sizing is declared") {
    Page page;
    page.doc.default_content_box = true;
    DomNode* plain = page.View();
    DomNode* declared = page.View("box-sizing: border-box");
    page.Resolve();
    CHECK(plain->style.box_sizing == 1);
    CHECK(declared->style.box_sizing == 0);
  }

  TEST_CASE("builtin base rules lose to every page rule") {
    Page page;
    page.Sheet(".col { height: 50px } view { flex-direction: column }");
    DomNode* picker = page.Add("picker-view");
    DomNode* wrapper = page.View("", picker);
    Page::AddClass(wrapper, "wrapper", 7);
    DomNode* styled = page.Add("picker-view-column", "", wrapper);
    Page::AddClass(styled, "col");
    DomNode* plain = page.Add("picker-view-column", "", wrapper);
    DomNode* row = page.View("", plain);
    Page::AddClass(row, "wrapper");
    page.Resolve();
    CHECK(picker->style.text_align == 2);
    CHECK(row->style.text_align == 2);
    // `view` is less specific than the base `picker-view>.wrapper`.
    CHECK_FALSE(wrapper->style.row);
    CHECK(wrapper->style.wrap);
    CHECK(wrapper->style.height_percent == 1.0f);
    CHECK(styled->style.height == 50.0f);
    CHECK(styled->style.height_percent < 0.0f);
    CHECK(plain->style.height_percent == 1.0f);
    CHECK(plain->style.flex == 1.0f);
    // Only the template's own wrapper is a flex row.
    CHECK_FALSE(row->style.wrap);
  }
}

TEST_SUITE("stylesheet at-rules") {
  TEST_CASE("prefers-color-scheme follows the environment") {
    const char* css =
        "@media (prefers-color-scheme: dark) { .a { color: red } } "
        "@media (prefers-color-scheme: light) { .a { width: 4px } }";
    {
      Page page;
      page.Sheet(css);
      REQUIRE(page.doc.rules.size() == 1);
      CHECK(page.doc.rules[0].selector == ".a");
      CHECK(page.doc.rules[0].declarations[0].first == "width");
    }
    Page page;
    page.media = Viewport(320.0, 240.0);
    page.media.prefers_dark = true;
    page.Sheet(css);
    REQUIRE(page.doc.rules.size() == 1);
    CHECK(page.doc.rules[0].declarations[0].first == "color");
  }

  TEST_CASE("@supports and other @media blocks apply") {
    Page page;
    page.Sheet(
        "@supports (display: grid) { .a { color: red } } "
        "@media screen and (min-width: 100px) { .b { color: blue } .c {} }");
    CHECK(page.doc.rules.size() == 3);
  }

  TEST_CASE("@keyframes are skipped and @font-face is collected") {
    Page page;
    page.Sheet(
        "@keyframes spin { from { color: red } to { color: blue } } "
        "@font-face { font-family: \"Brand\"; src: url('brand.ttf') "
        "format('truetype') } .a { color: red }");
    REQUIRE(page.doc.rules.size() == 1);
    CHECK(page.doc.rules[0].selector == ".a");
    REQUIRE(page.doc.fonts.size() == 1);
    CHECK(page.doc.fonts[0].family == "Brand");
    CHECK(page.doc.fonts[0].url == "brand.ttf");
  }

  TEST_CASE("comments are stripped") {
    Page page;
    page.Sheet("/* .a { color: red } */ .b { color: /* x */ blue }");
    REQUIRE(page.doc.rules.size() == 1);
    CHECK(page.doc.rules[0].selector == ".b");
    CHECK(page.doc.rules[0].declarations[0].second == "blue");
  }
}

}  // namespace coretest
