// Fixtures for the runtime/core unit tests: a document whose nodes are built
// directly (no op stream) and laid out like the runtime's page attach.

#pragma once
#include <string>
#include <vector>

#include "core/dom.hh"
#include "core/environment.hh"
#include "core/layout.hh"
#include "core/stylesheet.hh"
#include "core/text.hh"
#include "doctest/doctest.h"

namespace coretest {

using namespace appservice;

// A page rooted at a `body` node.  Owns its nodes (the runtime never frees
// them; the tests do).
class Page {
 public:
  Page() { root_ = CreateNode(doc, next_id_++, "empty", "body"); }
  ~Page() {
    for (auto& entry : doc.nodes) delete entry.second;
  }
  Page(const Page&) = delete;
  Page& operator=(const Page&) = delete;

  DomNode* root() const { return root_; }

  // A new `name` element (tag `empty`, like the appservice ops) appended to
  // `parent` (default: the root), with an inline `style`.
  DomNode* Add(const std::string& name, const std::string& style = "",
               DomNode* parent = nullptr) {
    DomNode* node = CreateNode(doc, next_id_++, "empty", name);
    if (!style.empty()) SetAttribute(node, "style", style);
    AppendChild(parent != nullptr ? parent : root_, node);
    return node;
  }
  DomNode* View(const std::string& style = "", DomNode* parent = nullptr) {
    return Add("view", style, parent);
  }
  // A raw text run (tag `text`, no name) under `parent`.
  DomNode* Text(const std::string& text, DomNode* parent) {
    DomNode* node = CreateNode(doc, next_id_++, "text", "");
    node->text = text;
    AppendChild(parent, node);
    return node;
  }
  // Adds `klass` in `scope` (glass-easel `addClass`).
  static void AddClass(DomNode* node, const std::string& klass, int scope = 0) {
    node->classes.push_back(klass);
    node->class_scopes.push_back(scope);
  }

  void Sheet(const std::string& css, int scope = 0) {
    ParseStyleSheet(doc, css, scope, doc.active_context_id);
  }
  void Resolve() {
    ResolveStyles(doc, root_, nullptr);
    ComputeInlineWhitespace(root_);
  }
  // Styles, measures and lays out the page in a `width` x `height` viewport.
  void Layout(float width = 320.0f, float height = 240.0f) {
    Resolve();
    MeasureNode(root_, width, true, height, true);
    root_->measured_w = width;
    root_->measured_h = height;
    std::vector<NodeMetric> metrics;
    LayoutNode(root_, 0.0f, 0.0f, width, height, &metrics);
  }

  DomDocument doc;

 private:
  DomNode* root_ = nullptr;
  uint32_t next_id_ = 1;
};

// The media environment for one test; restored afterwards.
class Environment {
 public:
  Environment(double width, double height) { SetViewportSize(width, height); }
  ~Environment() {
    SetViewportSize(0.0, 0.0);
    SetSafeAreaInsets(0.0, 0.0, 0.0, 0.0);
    SetPrefersDark(false);
  }
  Environment(const Environment&) = delete;
  Environment& operator=(const Environment&) = delete;
};

// A node's laid-out border box in viewport coordinates.
struct Box {
  float x;
  float y;
  float w;
  float h;
};

inline Box BoxOf(const DomNode* node) {
  return Box{node->abs_x, node->abs_y, node->measured_w, node->measured_h};
}

#define CHECK_BOX(node, ex, ey, ew, eh)                   \
  do {                                                    \
    const ::coretest::Box box_ = ::coretest::BoxOf(node); \
    CHECK(box_.x == doctest::Approx(ex));                 \
    CHECK(box_.y == doctest::Approx(ey));                 \
    CHECK(box_.w == doctest::Approx(ew));                 \
    CHECK(box_.h == doctest::Approx(eh));                 \
  } while (0)

}  // namespace coretest
