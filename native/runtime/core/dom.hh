#pragma once
// The element tree: nodes, the document that owns the node table and the
// stylesheet, tree operations and the node predicates of the builtin
// components.
#include "core/attrs.hh"
#include "core/id_ranges.hh"
#include "core/style.hh"

namespace appservice {

struct DomNode {
  uint32_t id = 0;
  std::string tag;
  std::string name;
  std::string text;
  std::vector<std::string> classes;
  // Component style-isolation scope for each `classes` entry (parallel array;
  // `addClass(name, scope)` from glass-easel).  0 = unscoped/legacy op stream.
  std::vector<int> class_scopes;
  // Primary style scope assigned by `setStyleScope` (the element's component).
  int style_scope = 0;
  // Renderer context that created the node (page/app-bar/tab-bar).  Pages
  // re-use style scope ids, so context ids keep one page's WXSS from styling
  // the pages kept alive under it.
  uint64_t context_id = 0;
  std::string inline_style;
  AttributeMap attrs;
  std::vector<DomNode*> children;
  DomNode* parent = nullptr;
  bool released = false;
  // CSS inline-flow whitespace collapsing: a raw text run between two inline
  // boxes keeps one collapsed space on the side that has adjacent content.
  // Set by ComputeInlineWhitespace after ResolveStyles.
  bool inline_preserve_leading = false;
  bool inline_preserve_trailing = false;
  // True when this node is a sliver-hosted root (sticky-section child, scroll
  // view child, or list/grid item).  Its layout buffer is origin-relative and
  // must be restored after any page-wide LayoutNode pass.
  bool sliver_layout = false;

  AppStyle style;
  float measured_w = 0.0f;
  float measured_h = 0.0f;
  // Absolute border-box origin relative to the viewport (set by LayoutNode).
  float abs_x = 0.0f;
  float abs_y = 0.0f;
  // Stable FFI identity: the `ptr` handed to the node's YGNode and widgets.
  intptr_t address = 0;
};

// Parsed once per rule when the stylesheet is loaded; `ResolveStyles` runs for
// every node, so re-parsing here was the dominant cost of a full restyle.
struct Selector;

struct CssRule {
  std::string selector;
  std::shared_ptr<Selector> parsed_selector;
  int specificity = 0;
  std::vector<std::pair<std::string, std::string>> declarations;
  int order = 0;
  // Component stylesheet scope (`appendStyleSheet.index`).  Rules only match
  // elements/classes tagged with the same scope (glass-easel style isolation).
  int style_scope = 0;
  // Renderer context that appended the sheet (see DomNode::context_id).
  uint64_t context_id = 0;
};

struct FontFaceRequest {
  std::string family;
  std::string url;
};

// Layout output for one node: its border box relative to the parent.
struct NodeMetric {
  DomNode* node = nullptr;
  float x = 0.0f;
  float y = 0.0f;
  float w = 0.0f;
  float h = 0.0f;
};

// Measured box size returned by the measurement pass.
struct SizeF {
  float w = 0.0f;
  float h = 0.0f;
};

// A page's element tree and the stylesheet that styles it.  Nodes are never
// freed: the replay hands their addresses to Dart widgets, and released nodes
// stay in the table (`released`).
struct DomDocument {
  std::unordered_map<uint32_t, DomNode*> nodes;
  // Next DomNode::address.
  intptr_t next_address = kNodeAddressBase;
  std::vector<CssRule> rules;
  // Cascade order of the next parsed rule.
  int next_rule_order = 0;
  std::vector<FontFaceRequest> fonts;
  // Context that produced the current batch (page / tab bar / app bar).
  // Every appservice flush starts with a `createContext` op carrying its id.
  // App-bar ids exceed uint32 (2^32 + pageId), so keep the full value.
  uint64_t active_context_id = 0;
  // `rendererOptions.skyline.defaultContentBox` delivered with the SDK's
  // createContext feature flags.
  bool default_content_box = false;
};

DomNode* FindNode(const DomDocument& doc, uint32_t id);
// A new node in `doc`, created by the active context, with a fresh address.
DomNode* CreateNode(DomDocument& doc, uint32_t id, const std::string& tag,
                    const std::string& name);
// Stores one attribute; `name` is canonical (CanonicalAttrName).  `class`
// replaces the class list and `style` appends to the inline style.  True when
// a plain attribute's value changed.
bool SetAttribute(DomNode* node, const std::string& name,
                  const std::string& value);

// -- tree operations ---------------------------------------------------------
void AppendChild(DomNode* parent, DomNode* child);
void DetachFromParent(DomNode* node);
void InsertBefore(DomNode* parent, DomNode* child, DomNode* before);
void RemoveChild(DomNode* parent, DomNode* child);
void SetClasses(DomNode* node, const std::vector<std::string>& classes);
std::vector<std::string> SplitClasses(const std::string& names);
// Replaces `count` children at `position` with `items` (fragments spliced
// in as their children).
void Splice(DomNode* parent, int position, int count,
            const std::vector<DomNode*>& items);
// Replaces live fragments under `node` by their children.  True when the
// tree changed.
bool FlattenFragments(DomNode* node);
// Moves detached root-portal content of `doc` under `root`.  True when the
// tree changed.
bool AttachDetachedPortalContent(DomDocument& doc, DomNode* root);
void CollectListItems(DomNode* parent, std::vector<DomNode*>* out);
void CollectSubtreeNodes(DomNode* node, std::unordered_set<DomNode*>* out);

// -- builtin components ------------------------------------------------------
bool InsideSelectionContext(const DomNode* node);
bool InsideSliverContext(const DomNode* node);
bool IsBuilderName(const std::string& name);
// True when `node` is a list/grid builder or lives inside one.
bool IsBuilderSubtree(const DomNode* node);
bool IsGridBuilderName(const std::string& name);
bool IsGridViewName(const std::string& name);
bool IsImageName(const std::string& name);
bool IsListBuilderName(const std::string& name);
bool IsListViewName(const std::string& name);
bool IsPickerViewColumnNode(const DomNode* node);
bool IsRefresherHeaderNode(const DomNode* node);
bool IsScrollViewComponentWrapper(const DomNode* node);
bool IsScrollViewName(const std::string& name);
bool IsSelectionNode(const DomNode* node);
bool IsShareElementNode(const DomNode* node);
bool IsSwiperNode(const DomNode* node);
// `<grid-view>` attributes.
bool GridIsMasonry(const DomNode* node);
double GridCrossGap(const DomNode* node);
double GridMainGap(const DomNode* node);

}  // namespace appservice
