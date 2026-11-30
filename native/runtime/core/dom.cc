// The element tree: tree operations, attributes and the node predicates of
// the builtin components.

#include "core/dom.hh"

#include "core/strings.hh"

namespace appservice {

DomNode* FindNode(const DomDocument& doc, uint32_t id) {
  const auto found = doc.nodes.find(id);
  return found == doc.nodes.end() ? nullptr : found->second;
}

DomNode* CreateNode(DomDocument& doc, uint32_t id, const std::string& tag,
                    const std::string& name) {
  DomNode* node = new DomNode();
  node->id = id;
  node->tag = tag;
  node->name = name;
  node->context_id = doc.active_context_id;
  node->address = doc.next_address;
  doc.next_address += kNodeAddressStride;
  doc.nodes[id] = node;
  return node;
}

void DetachFromParent(DomNode* node) {
  if (node == nullptr || node->parent == nullptr) return;
  auto& siblings = node->parent->children;
  siblings.erase(std::remove(siblings.begin(), siblings.end(), node),
                 siblings.end());
  node->parent = nullptr;
}

void AppendChild(DomNode* parent, DomNode* child) {
  if (parent == nullptr || child == nullptr) return;
  DetachFromParent(child);
  parent->children.push_back(child);
  child->parent = parent;
}

void InsertBefore(DomNode* parent, DomNode* child, DomNode* before) {
  if (parent == nullptr || child == nullptr) return;
  DetachFromParent(child);
  auto& siblings = parent->children;
  const auto found = std::find(siblings.begin(), siblings.end(), before);
  const auto position = found == siblings.end() ? siblings.end() : found;
  siblings.insert(position, child);
  child->parent = parent;
}

void RemoveChild(DomNode* parent, DomNode* child) {
  if (parent == nullptr || child == nullptr) return;
  if (child->parent != parent) return;
  DetachFromParent(child);
}

void SetClasses(DomNode* node, const std::vector<std::string>& classes) {
  node->classes = classes;
  // `setClass` carries no per-class style scope; the unscoped entries keep
  // matching their historical rules.
  node->class_scopes.assign(classes.size(), 0);
}

std::vector<std::string> SplitClasses(const std::string& names) {
  std::vector<std::string> classes;
  for (const std::string& name : SplitWhitespace(names)) {
    if (!name.empty()) classes.push_back(name);
  }
  return classes;
}

void Splice(DomNode* parent, int position, int count,
            const std::vector<DomNode*>& items) {
  if (parent == nullptr) return;
  auto& children = parent->children;
  if (position < 0 || position > static_cast<int>(children.size())) {
    position = static_cast<int>(children.size());
  }
  if (count < 0) count = 0;
  if (position + count > static_cast<int>(children.size())) {
    count = static_cast<int>(children.size()) - position;
  }
  for (int i = 0; i < count; i++) {
    DomNode* removed = children[position + i];
    removed->parent = nullptr;
  }
  children.erase(children.begin() + position,
                 children.begin() + position + count);
  int insert_at = position;
  for (DomNode* item : items) {
    if (item == nullptr) continue;
    DetachFromParent(item);
    if (item->tag == "fragment") {
      std::vector<DomNode*> nested = item->children;
      item->children.clear();
      for (DomNode* child : nested) {
        child->parent = parent;
        children.insert(children.begin() + insert_at++, child);
      }
      continue;
    }
    item->parent = parent;
    children.insert(children.begin() + insert_at++, item);
  }
}

bool SetAttribute(DomNode* node, const std::string& name,
                  const std::string& value) {
  if (name == "class") {
    SetClasses(node, SplitClasses(value));
    return false;
  }
  if (name == "style") {
    if (!node->inline_style.empty() && node->inline_style.back() != ';') {
      node->inline_style.push_back(';');
    }
    node->inline_style += value;
    return false;
  }
  const std::string* previous = node->attrs.Find(name);
  const bool changed = previous == nullptr || *previous != value;
  node->attrs.Set(name, value);
  return changed;
}

// glass-easel splices a fragment into its parent before appending its children
// (e.g. the sticky-section/list-view structure), so the insert-time flattening
// in Splice/AppendChild only sees an empty fragment.  Flatten any remaining
// live fragments in place before layout/widget building.
bool FlattenFragments(DomNode* node) {
  if (node == nullptr) return false;
  bool changed = false;
  std::vector<DomNode*> flat;
  flat.reserve(node->children.size());
  for (DomNode* child : node->children) {
    if (child == nullptr) continue;
    if (child->released) continue;
    if (child->tag == "fragment") {
      changed = true;
      FlattenFragments(child);
      for (DomNode* grand : child->children) {
        if (grand == nullptr) continue;
        grand->parent = node;
        flat.push_back(grand);
      }
      child->children.clear();
      child->parent = nullptr;
    } else {
      // Keep the explicit `stickysection` wrapper: it becomes a proper
      // MultiSliver section with pinned headers.  Flattening it into the
      // scroll view used to work around missing pixels, but it breaks the
      // pinned-header paint math at large scroll offsets (headers stack up).
      if (FlattenFragments(child)) changed = true;
      flat.push_back(child);
    }
  }
  if (changed) node->children.swap(flat);
  return changed;
}

bool IsRootPortalContentName(const std::string& name) {
  return name == "root-portal-content" || name == "rootportalcontent" ||
         name == "root-portal" || name == "rootportal";
}

// The appservice root-portal adapter creates a detached `root-portal-content`
// node and (in the webview renderer) appends it to the document root.  In the
// Skyline op stream the node and its subtree are created but never attached,
// so the A-Z side index in the address-book sample disappears.  Hoist those
// detached portals to the page root; their style is fixed/full-viewport (see
// ResolveStyles), so they behave like the CSS `fixed` overlay they replace.
bool AttachDetachedPortalContent(DomDocument& doc, DomNode* root) {
  if (root == nullptr) return false;
  bool changed = false;
  for (auto& entry : doc.nodes) {
    DomNode* node = entry.second;
    if (node == nullptr || node == root || node->released ||
        !IsRootPortalContentName(node->name)) {
      continue;
    }
    if (node->parent != nullptr) {
      // The root-portal adapter attaches its content to the PageContext's
      // `empty/root` node (getRootNode) rather than the page element on later
      // data updates; render it at the page root instead.
      if (node->parent->name == "root") {
        DetachFromParent(node);
      } else {
        SKY_LOG(kDebug, kLogRuntime, "portal #%u kept under #%u/%s%s", node->id,
                node->parent->id, node->parent->name.c_str(),
                node->parent->released ? " (released)" : "");
        continue;
      }
    }
    AppendChild(root, node);
    changed = true;
    SKY_LOG(kDebug, kLogRuntime, "attached detached portal #%u (%s)", node->id,
            node->name.c_str());
  }
  return changed;
}

// `<grid-view>` properties arrive as camelCase attributes: `type` is the
// string "masonry"/"aligned" (the SDK sends `type: "masonry"` in a bulk
// setAttributes op), and the gaps are `mainAxisGap`/`crossAxisGap`.  The older
// numeric `0 = masonry, 1 = aligned` form is still accepted for recorded
// fixtures.
bool GridIsMasonry(const DomNode* node) {
  const std::string type = node->attrs.Text("type", "");
  if (type == "masonry") return true;
  if (type == "aligned") return false;
  return node->attrs.Number("type", 1.0) == 0.0;
}

double GridMainGap(const DomNode* node) {
  return node->attrs.Number("main-axis-gap",
                            node->attrs.Number("main-axis-spacing", 0.0));
}

double GridCrossGap(const DomNode* node) {
  return node->attrs.Number("cross-axis-gap",
                            node->attrs.Number("cross-axis-spacing", 0.0));
}

// Mark every node reachable from `node` (used to protect covered routes from
// the current page's handle reset).
void CollectSubtreeNodes(DomNode* node, std::unordered_set<DomNode*>* out) {
  if (node == nullptr || out->count(node) != 0) return;
  out->insert(node);
  for (DomNode* child : node->children) CollectSubtreeNodes(child, out);
}

// Appends the virtualized item nodes of a list/grid subtree.  Builder elements
// (`listbuilder`/`gridbuilder`) are transparent containers; their items are the
// actual children.  Item wrappers (`*builderitem`) are real items.
void CollectListItems(DomNode* parent, std::vector<DomNode*>* out) {
  for (DomNode* child : parent->children) {
    if (child->released || child->style.display_none) continue;
    if (child->name == "listbuilder" || child->name == "gridbuilder") {
      CollectListItems(child, out);
    } else {
      out->push_back(child);
    }
  }
}

bool IsListViewName(const std::string& name) {
  return name == "listview" || name == "list-view";
}

bool IsGridViewName(const std::string& name) {
  return name == "gridview" || name == "grid-view";
}

bool IsListBuilderName(const std::string& name) {
  return name == "listbuilder" || name == "list-builder";
}

bool IsGridBuilderName(const std::string& name) {
  return name == "gridbuilder" || name == "grid-builder";
}

bool IsBuilderSubtree(const DomNode* node) {
  for (const DomNode* current = node; current != nullptr;
       current = current->parent) {
    if (IsBuilderName(current->name)) return true;
  }
  return false;
}

bool IsBuilderName(const std::string& name) {
  return IsListBuilderName(name) || IsGridBuilderName(name);
}

bool IsScrollViewName(const std::string& name) {
  return name == "scrollview" || name == "scroll-view";
}

// The builtin `share-element` template wraps its slotted child in an anonymous
// `<view><slot/></view>` that the base stylesheet (WASkylineStyleV2, not served
// by the DevTools) sizes to `width/height:100%`.  Without it the wrapper stays
// 0-high and both painting and the mirrored hit test lose the content.
bool IsShareElementNode(const DomNode* node) {
  return node != nullptr &&
         (node->tag == "share-element" || node->tag == "shareelement" ||
          node->name == "share-element" || node->name == "shareelement");
}

// `swiper` is a builtin native component: its `swiper-item` children are
// full-viewport pages laid out horizontally and clipped, with `current`
// selecting the visible page.
bool IsSwiperNode(const DomNode* node) {
  return node != nullptr && (node->tag == "swiper" || node->name == "swiper");
}

// `picker-view-column` is the native Cupertino wheel; `<picker-view>` itself
// is a plain box that lays the columns out horizontally.
bool IsPickerViewColumnNode(const DomNode* node) {
  return node != nullptr && (node->tag == "picker-view-column" ||
                             node->tag == "pickerviewcolumn" ||
                             node->name == "picker-view-column" ||
                             node->name == "pickerviewcolumn");
}

// Skyline's `<selection>` wrapper provides long-press text selection over its
// subtree (and a programmatic range API).
bool IsSelectionNode(const DomNode* node) {
  return node != nullptr &&
         (node->tag == "selection" || node->name == "selection");
}

bool InsideSelectionContext(const DomNode* node) {
  for (const DomNode* parent = node != nullptr ? node->parent : nullptr;
       parent != nullptr; parent = parent->parent) {
    if (IsSelectionNode(parent)) return true;
  }
  return false;
}

// glass-easel wraps the real adapter node (`scrollview`, which carries the
// scroll-y / scroll-x / show-scrollbar attributes) in a `wx-x scroll-view`
// component host.  Building the scroll view on the wrapper loses those
// attributes (both axes read as false, so the recognizer disables scrolling);
// the wrapper must stay a plain box and the inner node becomes the scroll view.
const DomNode* AdapterScrollViewChild(const DomNode* node) {
  if (node == nullptr || node->name != "scroll-view") return nullptr;
  for (const DomNode* child : node->children) {
    if (child != nullptr && !child->released && child->name == "scrollview") {
      return child;
    }
  }
  return nullptr;
}

bool IsScrollViewComponentWrapper(const DomNode* node) {
  return AdapterScrollViewChild(node) != nullptr;
}

// The base library projects the WXML `<view slot="refresher">` content as a
// direct child of the `scroll-view` component host and marks it with
// `id="refresher"`.  It is the custom refresher header consumed by
// NewScrollView, not ordinary page content.
bool IsRefresherHeaderNode(const DomNode* node) {
  if (node == nullptr) return false;
  const std::string* slot = node->attrs.Find("slot");
  if (slot != nullptr && *slot == "refresher") return true;
  const std::string* id = node->attrs.Find("id");
  return id != nullptr && *id == "refresher";
}

// Sliver containers (sticky sections) sit between a scroll view and the
// list/grid slivers they host.  A list/grid under one of those is already a
// sliver and must not be wrapped in its own scroll view.
bool IsTransparentSliverContainer(const DomNode* node) {
  if (node == nullptr) return false;
  return node->tag == "fragment" || node->name == "empty" ||
         node->name == "stickysection" || node->name == "stickyheader" ||
         node->name == "listbuilder" || node->name == "gridbuilder";
}

bool InsideSliverContext(const DomNode* node) {
  for (const DomNode* ancestor = node != nullptr ? node->parent : nullptr;
       ancestor != nullptr; ancestor = ancestor->parent) {
    if (IsScrollViewName(ancestor->name)) return true;
    if (!IsTransparentSliverContainer(ancestor)) return false;
  }
  return false;
}

bool IsImageName(const std::string& name) {
  return name == "image" || name == "wx-image" || name == "img" ||
         name == "cover-image" || name == "wx-cover-image";
}

}  // namespace appservice
