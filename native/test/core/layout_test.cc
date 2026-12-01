// Measurement and layout (core/layout.cc, core/box.cc).  Pages are laid out
// in the default 320x240 viewport; every box is checked in viewport
// coordinates.

#include "core_test_support.hh"

namespace coretest {

TEST_SUITE("block flow") {
  TEST_CASE("children stack and stretch to the content box") {
    Page page;
    DomNode* a = page.View("height: 50px");
    DomNode* b = page.View("height: 30px; margin: 10px 20px");
    page.Layout();
    CHECK_BOX(a, 0, 0, 320, 50);
    CHECK_BOX(b, 20, 60, 280, 30);
  }

  TEST_CASE("an auto height wraps the children") {
    Page page;
    DomNode* box = page.View("padding: 5px; gap: 10px");
    DomNode* first = page.View("height: 20px", box);
    DomNode* second = page.View("height: 20px", box);
    DomNode* third = page.View("height: 20px", box);
    page.Layout();
    CHECK_BOX(box, 0, 0, 320, 90);
    CHECK_BOX(first, 5, 5, 310, 20);
    CHECK_BOX(second, 5, 35, 310, 20);
    CHECK_BOX(third, 5, 65, 310, 20);
  }

  TEST_CASE("display:none takes no space") {
    Page page;
    DomNode* hidden = page.View("height: 50px; display: none");
    DomNode* shown = page.View("height: 20px");
    page.Layout();
    CHECK(hidden->measured_h == 0.0f);
    CHECK_BOX(shown, 0, 0, 320, 20);
  }
}

TEST_SUITE("flex") {
  TEST_CASE("flex-grow shares the free space") {
    Page page;
    DomNode* row =
        page.View("flex-direction: row; width: 300px; height: 100px");
    DomNode* fixed = page.View("width: 50px", row);
    DomNode* one = page.View("flex: 1", row);
    DomNode* two = page.View("flex: 2", row);
    page.Layout();
    CHECK_BOX(fixed, 0, 0, 50, 100);
    CHECK_BOX(one, 50, 0, 250.0f / 3.0f, 100);
    CHECK_BOX(two, 50 + 250.0f / 3.0f, 0, 500.0f / 3.0f, 100);
  }

  TEST_CASE("flex-basis") {
    Page page;
    DomNode* row = page.View(
        "display: flex; flex-direction: row; width: 300px; height: 100px");
    DomNode* px = page.View("flex-basis: 100px", row);
    DomNode* percent = page.View("flex-basis: 50%", row);
    DomNode* over_width = page.View("width: 20px; flex-basis: 40px", row);
    page.Layout();
    CHECK_BOX(px, 0, 0, 100, 100);
    CHECK_BOX(percent, 100, 0, 150, 100);
    CHECK_BOX(over_width, 250, 0, 40, 100);
  }

  TEST_CASE("growth starts from the basis") {
    Page page;
    DomNode* row = page.View(
        "display: flex; flex-direction: row; width: 300px; height: 100px");
    DomNode* wide = page.View("flex: 1 1 100px", row);
    DomNode* narrow = page.View("flex: 1 1 0px", row);
    page.Layout();
    CHECK_BOX(wide, 0, 0, 200, 100);
    CHECK_BOX(narrow, 200, 0, 100, 100);
  }

  TEST_CASE("flex-shrink is weighted by the basis") {
    Page page;
    DomNode* row = page.View(
        "display: flex; flex-direction: row; width: 300px; height: 100px");
    DomNode* one = page.View("width: 200px", row);
    DomNode* three = page.View("width: 200px; flex-shrink: 3", row);
    page.Layout();
    CHECK_BOX(one, 0, 0, 175, 100);
    CHECK_BOX(three, 175, 0, 125, 100);
  }

  TEST_CASE("children of a block row do not shrink by default") {
    // Only `display:flex` containers shrink undeclared items; block content
    // overflows (and is clipped by the container's own overflow).
    Page page;
    DomNode* row =
        page.View("flex-direction: row; width: 300px; height: 100px");
    DomNode* first = page.View("width: 200px", row);
    DomNode* second = page.View("width: 200px", row);
    DomNode* shrinking = page.View("width: 100px; flex-shrink: 1", row);
    page.Layout();
    CHECK_BOX(first, 0, 0, 200, 100);
    CHECK_BOX(second, 200, 0, 200, 100);
    CHECK(shrinking->abs_x == doctest::Approx(400.0f));
  }

  TEST_CASE("flex-wrap breaks lines and applies both gaps") {
    Page page;
    DomNode* row = page.View(
        "display: flex; flex-direction: row; flex-wrap: wrap; width: 300px; "
        "height: 200px; gap: 10px 20px");
    DomNode* a = page.View("width: 120px; height: 40px", row);
    DomNode* b = page.View("width: 120px; height: 40px", row);
    DomNode* c = page.View("width: 120px; height: 40px", row);
    page.Layout();
    CHECK_BOX(a, 0, 0, 120, 40);
    CHECK_BOX(b, 140, 0, 120, 40);
    CHECK_BOX(c, 0, 50, 120, 40);
  }

  TEST_CASE("wrapped lines grow independently") {
    Page page;
    DomNode* row = page.View(
        "display: flex; flex-direction: row; flex-wrap: wrap; width: 300px; "
        "height: 200px; column-gap: 20px");
    DomNode* a = page.View("width: 120px; height: 40px; flex-grow: 1", row);
    DomNode* b = page.View("width: 120px; height: 40px; flex-grow: 1", row);
    DomNode* c = page.View("width: 120px; height: 40px; flex-grow: 1", row);
    page.Layout();
    CHECK_BOX(a, 0, 0, 140, 40);
    CHECK_BOX(b, 160, 0, 140, 40);
    CHECK_BOX(c, 0, 40, 300, 40);
  }

  TEST_CASE("align-items and align-self") {
    Page page;
    DomNode* row = page.View(
        "flex-direction: row; width: 300px; height: 100px; align-items: "
        "center");
    DomNode* center = page.View("width: 50px; height: 20px", row);
    DomNode* end =
        page.View("width: 50px; height: 20px; align-self: flex-end", row);
    DomNode* start =
        page.View("width: 50px; height: 20px; align-self: flex-start", row);
    DomNode* stretch = page.View("width: 50px; align-self: stretch", row);
    page.Layout();
    CHECK_BOX(center, 0, 40, 50, 20);
    CHECK_BOX(end, 50, 80, 50, 20);
    CHECK_BOX(start, 100, 0, 50, 20);
    CHECK_BOX(stretch, 150, 0, 50, 100);
  }

  TEST_CASE("stretch takes the cross margins out of the line") {
    Page page;
    DomNode* row =
        page.View("flex-direction: row; width: 300px; height: 100px");
    DomNode* item = page.View("width: 50px; margin: 10px 0 5px", row);
    page.Layout();
    CHECK_BOX(item, 0, 10, 50, 85);
  }

  TEST_CASE("justify-content") {
    struct Case {
      const char* justify;
      float x0;
      float x1;
    };
    const Case cases[] = {
        {"flex-start", 0, 50},
        {"center", 100, 150},
        {"flex-end", 200, 250},
        {"space-between", 0, 250},
    };
    for (const Case& c : cases) {
      CAPTURE(c.justify);
      Page page;
      DomNode* row = page.View(
          std::string("flex-direction: row; width: 300px; height: 10px; "
                      "justify-content: ") +
          c.justify);
      DomNode* first = page.View("width: 50px", row);
      DomNode* second = page.View("width: 50px", row);
      page.Layout();
      CHECK(first->abs_x == doctest::Approx(c.x0));
      CHECK(second->abs_x == doctest::Approx(c.x1));
    }
  }

  TEST_CASE("gap in a row uses column-gap") {
    Page page;
    DomNode* row = page.View(
        "flex-direction: row; width: 300px; height: 10px; row-gap: 99px; "
        "column-gap: 7px");
    page.View("width: 50px", row);
    DomNode* second = page.View("width: 50px", row);
    page.Layout();
    CHECK(second->abs_x == doctest::Approx(57.0f));
  }

  TEST_CASE("order reorders the flow") {
    Page page;
    DomNode* row = page.View("flex-direction: row; width: 300px; height: 10px");
    DomNode* first = page.View("width: 10px", row);
    DomNode* moved = page.View("width: 20px; order: -1", row);
    page.Layout();
    CHECK(moved->abs_x == 0.0f);
    CHECK(first->abs_x == doctest::Approx(20.0f));
  }

  TEST_CASE("a flex column clamps wide items to the line") {
    Page page;
    DomNode* column = page.View("display: flex; width: 200px; height: 50px");
    DomNode* wide = page.View("width: 300px; height: 10px", column);
    page.Layout();
    CHECK_BOX(wide, 0, 0, 200, 10);
  }

  TEST_CASE("picker-view columns share the row (builtin base rules)") {
    Page page;
    DomNode* picker = page.Add("picker-view", "height: 200px");
    DomNode* wrapper = page.View("", picker);
    Page::AddClass(wrapper, "wrapper", 3);
    DomNode* years = page.Add("picker-view-column", "", wrapper);
    DomNode* months = page.Add("picker-view-column", "", wrapper);
    for (int i = 0; i < 5; i++) page.View("height: 50px", years);
    for (int i = 0; i < 3; i++) page.View("height: 50px", months);
    page.Layout();
    CHECK_BOX(picker, 0, 0, 320, 200);
    CHECK_BOX(wrapper, 0, 0, 320, 200);
    CHECK_BOX(years, 0, 0, 160, 200);
    CHECK_BOX(months, 160, 0, 160, 200);
  }
}

TEST_SUITE("positioning") {
  TEST_CASE("absolute boxes resolve against the positioned parent") {
    Page page;
    DomNode* parent = page.View(
        "position: relative; width: 200px; height: 100px; padding: 10px");
    DomNode* flow = page.View("height: 20px", parent);
    DomNode* top_left = page.View(
        "position: absolute; top: 10px; left: 20px; width: 30px; height: 30px",
        parent);
    DomNode* bottom_right = page.View(
        "position: absolute; right: 10px; bottom: 10px; width: 30px; "
        "height: 20px",
        parent);
    DomNode* stretched = page.View(
        "position: absolute; left: 10px; right: 10px; top: 0; height: 10px",
        parent);
    DomNode* percent = page.View(
        "position: absolute; left: 50%; top: 50%; width: 10px; height: 10px",
        parent);
    DomNode* static_position =
        page.View("position: absolute; width: 10px; height: 10px", parent);
    page.Layout();
    // Absolute boxes leave the flow: the in-flow child starts at the
    // content box.
    CHECK_BOX(flow, 10, 10, 180, 20);
    CHECK_BOX(top_left, 20, 10, 30, 30);
    CHECK_BOX(bottom_right, 160, 70, 30, 20);
    CHECK_BOX(stretched, 10, 0, 180, 10);
    CHECK_BOX(percent, 100, 50, 10, 10);
    CHECK_BOX(static_position, 10, 10, 10, 10);
  }

  TEST_CASE("the containing block is the nearest positioned ancestor") {
    Page page;
    DomNode* positioned =
        page.View("position: relative; width: 300px; height: 200px");
    DomNode* shifted = page.View(
        "margin-left: 40px; margin-top: 30px; width: 100px; height: 50px",
        positioned);
    DomNode* inner = page.View(
        "position: absolute; left: 0; top: 0; width: 10px; height: 10px",
        shifted);
    page.Layout();
    CHECK_BOX(shifted, 40, 30, 100, 50);
    CHECK_BOX(inner, 0, 0, 10, 10);
  }

  TEST_CASE("without a positioned ancestor the page is the containing block") {
    Page page;
    DomNode* shifted =
        page.View("margin-left: 40px; width: 100px; height: 50px");
    DomNode* corner = page.View(
        "position: absolute; right: 0; bottom: 0; width: 10px; height: 10px",
        shifted);
    page.Layout();
    CHECK_BOX(corner, 310, 230, 10, 10);
  }

  TEST_CASE("absolute margins follow Yoga") {
    // The leading margin moves the box; the trailing one only shrinks a
    // stretched box (verified against the Windows engine).
    Page page;
    DomNode* parent =
        page.View("position: relative; width: 200px; height: 100px");
    DomNode* left = page.View(
        "position: absolute; left: 0; top: 0; width: 30px; height: 10px; "
        "margin: 0 21px",
        parent);
    DomNode* right = page.View(
        "position: absolute; right: 0; top: 0; width: 30px; height: 10px; "
        "margin: 0 10px",
        parent);
    DomNode* both = page.View(
        "position: absolute; left: 0; right: 0; top: 0; height: 10px; "
        "margin: 0 10px",
        parent);
    page.Layout();
    CHECK_BOX(left, 21, 0, 30, 10);
    CHECK_BOX(right, 180, 0, 30, 10);
    CHECK_BOX(both, 10, 0, 180, 10);
  }

  TEST_CASE("fixed boxes resolve against the viewport") {
    Page page;
    page.media = Viewport(320.0, 240.0);
    DomNode* parent = page.View(
        "position: relative; margin-top: 50px; margin-left: 30px; width: "
        "100px; "
        "height: 100px");
    DomNode* corner = page.View(
        "position: fixed; right: 0; bottom: 0; width: 40px; height: 40px",
        parent);
    DomNode* top_left = page.View(
        "position: fixed; left: 10px; top: 5px; width: 40px; height: 40px",
        parent);
    DomNode* static_position =
        page.View("position: fixed; width: 40px; height: 40px", parent);
    DomNode* bar = page.View(
        "position: fixed; left: 0; right: 0; bottom: 0; height: 50px", parent);
    page.Layout();
    CHECK_BOX(corner, 280, 200, 40, 40);
    CHECK_BOX(top_left, 10, 5, 40, 40);
    CHECK_BOX(static_position, 30, 50, 40, 40);
    CHECK_BOX(bar, 0, 190, 320, 50);
  }

  TEST_CASE("sticky boxes stay in the flow and contain absolute children") {
    // The sticky offset is applied by the sticky widget while scrolling.
    Page page;
    page.View("height: 50px");
    DomNode* sticky = page.View("position: sticky; top: 0; height: 20px");
    DomNode* badge = page.View(
        "position: absolute; top: 5px; left: 5px; width: 4px; height: 4px",
        sticky);
    DomNode* after = page.View("height: 10px");
    page.Layout();
    CHECK_BOX(sticky, 0, 50, 320, 20);
    CHECK_BOX(badge, 5, 55, 4, 4);
    CHECK_BOX(after, 0, 70, 320, 10);
  }
}

TEST_SUITE("box model") {
  TEST_CASE("border-box is the default") {
    Page page;
    DomNode* box = page.View("width: 100px; height: 50px; padding: 10px 5px");
    DomNode* child = page.View("height: 10px", box);
    page.Layout();
    CHECK_BOX(box, 0, 0, 100, 50);
    CHECK_BOX(child, 5, 10, 90, 10);
  }

  TEST_CASE("content-box adds padding and border to the declared size") {
    Page page;
    DomNode* box = page.View(
        "box-sizing: content-box; width: 100px; height: 50px; "
        "padding: 10px 5px; border-width: 2px");
    DomNode* child = page.View("height: 10px", box);
    page.Layout();
    CHECK_BOX(box, 0, 0, 114, 74);
    CHECK_BOX(child, 7, 12, 100, 10);
  }

  TEST_CASE("content-box percentages and limits") {
    Page page;
    DomNode* percent = page.View(
        "box-sizing: content-box; width: 50%; height: 10px; padding: 0 10px");
    DomNode* min = page.View(
        "box-sizing: content-box; min-width: 100px; height: 10px; "
        "padding: 0 10px; align-self: flex-start");
    DomNode* row = page.View("flex-direction: row; height: 10px");
    DomNode* max = page.View(
        "box-sizing: content-box; width: 200px; max-width: 100px; "
        "padding: 0 10px",
        row);
    page.Layout();
    CHECK(percent->measured_w == doctest::Approx(180.0f));
    CHECK(min->measured_w == doctest::Approx(120.0f));
    CHECK(max->measured_w == doctest::Approx(120.0f));
  }

  TEST_CASE("a box is never smaller than its padding and borders") {
    Page page;
    DomNode* triangle = page.View(
        "width: 0; height: 0; border-width: 20px; align-self: flex-start");
    page.Layout();
    CHECK(triangle->measured_w == doctest::Approx(40.0f));
    CHECK(triangle->measured_h == doctest::Approx(40.0f));
  }

  TEST_CASE("percentage padding resolves against the containing width") {
    Page page;
    DomNode* parent = page.View("width: 200px; height: 100px");
    DomNode* box = page.View("padding-top: 10%; height: 50px", parent);
    DomNode* inner = page.View("height: 5px", box);
    page.Layout();
    CHECK(box->style.padding[0] == doctest::Approx(20.0f));
    CHECK(inner->abs_y == doctest::Approx(20.0f));
  }
}

TEST_SUITE("aspect-ratio") {
  TEST_CASE("the height follows a stretched width") {
    Page page;
    DomNode* box = page.View("aspect-ratio: 2");
    page.Layout();
    CHECK_BOX(box, 0, 0, 320, 160);
  }

  TEST_CASE("the width follows a definite height") {
    Page page;
    DomNode* row =
        page.View("flex-direction: row; width: 300px; height: 100px");
    DomNode* box = page.View("height: 50px; aspect-ratio: 16 / 8", row);
    page.Layout();
    CHECK_BOX(box, 0, 0, 100, 50);
  }

  TEST_CASE("content-box ratios apply to the content box") {
    Page page;
    DomNode* border_box = page.View("aspect-ratio: 2; padding: 10px");
    DomNode* content_box =
        page.View("aspect-ratio: 2; padding: 10px; box-sizing: content-box");
    page.Layout();
    CHECK_BOX(border_box, 0, 0, 320, 160);
    CHECK_BOX(content_box, 0, 160, 320, 170);
  }

  TEST_CASE("a definite size on both axes wins") {
    Page page;
    DomNode* box = page.View("width: 100px; height: 30px; aspect-ratio: 1");
    page.Layout();
    CHECK_BOX(box, 0, 0, 100, 30);
  }
}

TEST_SUITE("inline formatting") {
  DomNode* InlineBlock(Page & page, DomNode * parent, int width, int height,
                       const std::string& extra = "") {
    return page.View("display: inline-block; width: " + std::to_string(width) +
                         "px; height: " + std::to_string(height) + "px;" +
                         extra,
                     parent);
  }

  TEST_CASE("inline-blocks fill line boxes and wrap") {
    Page page;
    DomNode* line = page.View();
    DomNode* a = InlineBlock(page, line, 100, 20);
    DomNode* b = InlineBlock(page, line, 100, 20);
    DomNode* c = InlineBlock(page, line, 100, 20);
    DomNode* d = InlineBlock(page, line, 100, 20);
    DomNode* after = page.View("height: 5px");
    page.Layout();
    CHECK_BOX(line, 0, 0, 320, 40);
    CHECK_BOX(a, 0, 0, 100, 20);
    CHECK_BOX(b, 100, 0, 100, 20);
    CHECK_BOX(c, 200, 0, 100, 20);
    CHECK_BOX(d, 0, 20, 100, 20);
    CHECK_BOX(after, 0, 40, 320, 5);
  }

  TEST_CASE("inline-blocks sit on the line bottom") {
    Page page;
    DomNode* line = page.View();
    DomNode* low = InlineBlock(page, line, 50, 20);
    DomNode* tall = InlineBlock(page, line, 50, 40);
    DomNode* margin = InlineBlock(page, line, 50, 20, "margin-bottom: 5px");
    page.Layout();
    CHECK_BOX(line, 0, 0, 320, 40);
    CHECK_BOX(low, 0, 20, 50, 20);
    CHECK_BOX(tall, 50, 0, 50, 40);
    CHECK_BOX(margin, 100, 15, 50, 20);
  }

  TEST_CASE("text-align positions each line") {
    struct Case {
      const char* align;
      float x0;
    };
    // The line is 205px: two boxes and the second one's margin.
    const Case cases[] = {{"left", 0}, {"center", 57.5f}, {"right", 115}};
    for (const Case& c : cases) {
      CAPTURE(c.align);
      Page page;
      DomNode* line = page.View(std::string("text-align: ") + c.align);
      DomNode* first = InlineBlock(page, line, 100, 20);
      DomNode* second = InlineBlock(page, line, 100, 20, "margin-left: 5px");
      page.Layout();
      CHECK(first->abs_x == doctest::Approx(c.x0));
      CHECK(second->abs_x == doctest::Approx(c.x0 + 105.0f));
    }
  }

  TEST_CASE("text runs share the line with inline-blocks") {
    Page page;
    DomNode* line = page.View();
    DomNode* icon = InlineBlock(page, line, 50, 10);
    DomNode* text = page.Text("abc", line);
    page.Layout();
    // Three 0.56em glyphs at 16px on a 1.2 line height.
    CHECK_BOX(text, 50, 0, 3 * 0.56f * 16.0f, 19.2f);
    CHECK_BOX(icon, 0, 9.2f, 50, 10);
  }

  TEST_CASE("text blocks stretch and wrap at the container width") {
    Page page;
    DomNode* block = page.View("width: 40px");
    DomNode* text = page.Text("aaaaaaaa", block);  // 8 x 8.96px
    page.Layout();
    CHECK_BOX(text, 0, 0, 40, 2 * 19.2f);
  }
}

TEST_SUITE("grid-view") {
  DomNode* Grid(Page & page, const char* type) {
    DomNode* grid = page.Add("grid-view", "height: 200px");
    SetAttribute(grid, "type", type);
    SetAttribute(grid, "cross-axis-count", "2");
    SetAttribute(grid, "main-axis-gap", "10");
    SetAttribute(grid, "cross-axis-gap", "20");
    return grid;
  }

  TEST_CASE("masonry puts each item in the shortest column") {
    Page page;
    DomNode* grid = Grid(page, "masonry");
    DomNode* a = page.View("height: 50px", grid);
    DomNode* b = page.View("height: 30px", grid);
    page.View("height: 99px; display: none", grid);
    DomNode* c = page.View("height: 40px", grid);
    DomNode* d = page.View("height: 20px", grid);
    page.Layout();
    CHECK_BOX(a, 0, 0, 150, 50);
    CHECK_BOX(b, 170, 0, 150, 30);
    CHECK_BOX(c, 170, 40, 150, 40);
    CHECK_BOX(d, 0, 60, 150, 20);
  }

  TEST_CASE("masonry ties go to the first column") {
    Page page;
    DomNode* grid = Grid(page, "0");
    DomNode* a = page.View("height: 30px", grid);
    DomNode* b = page.View("height: 30px", grid);
    DomNode* c = page.View("height: 30px", grid);
    page.Layout();
    CHECK_BOX(a, 0, 0, 150, 30);
    CHECK_BOX(b, 170, 0, 150, 30);
    CHECK_BOX(c, 0, 40, 150, 30);
  }

  TEST_CASE("aligned grids lay out rows of the tallest item") {
    Page page;
    DomNode* grid = Grid(page, "aligned");
    DomNode* a = page.View("height: 50px", grid);
    DomNode* b = page.View("height: 30px", grid);
    DomNode* c = page.View("height: 40px", grid);
    page.Layout();
    CHECK_BOX(a, 0, 0, 150, 50);
    CHECK_BOX(b, 170, 0, 150, 30);
    CHECK_BOX(c, 0, 60, 150, 40);
  }

  TEST_CASE("column count") {
    Page page;
    DomNode* grid = page.Add("grid-view");
    CHECK(GridColumnCount(grid, 320.0f) == 2);
    SetAttribute(grid, "cross-axis-count", "3");
    CHECK(GridColumnCount(grid, 320.0f) == 3);
    // max-cross-axis-extent: ceil(extent / (max + gap)).
    SetAttribute(grid, "max-cross-axis-extent", "100");
    SetAttribute(grid, "cross-axis-gap", "20");
    CHECK(GridColumnCount(grid, 320.0f) == 3);
    CHECK(GridColumnCount(grid, 360.0f) == 3);
    CHECK(GridColumnCount(grid, 361.0f) == 4);
  }
}

}  // namespace coretest
