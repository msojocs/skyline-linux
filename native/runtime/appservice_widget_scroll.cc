// Scroll-view family content: list/grid view slivers, scroll views (sticky
// sections, refresher header) and the default box, a YGConnector over the
// element's children.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_widget_builders.hh"

namespace appservice {

bool IsStickyHeaderNode(const DomNode* node) {
  return node != nullptr &&
         (node->tag == "stickyheader" || node->name == "stickyheader");
}

bool HasStickyFlowChildren(const DomNode* node) {
  if (node == nullptr) return false;
  for (const DomNode* child : node->children) {
    if (child == nullptr || child->released || child->style.display_none) {
      continue;
    }
    // The glass-easel adapter emits dedicated `stickyheader` nodes; older
    // recordings marked them with `position: sticky` instead.
    if (child->style.position == CssPosition::kSticky ||
        IsStickyHeaderNode(child))
      return true;
  }
  return false;
}

void OnStickyHeaderStickOnTop(intptr_t native_widget_ptr, uint8_t value) {
  SKY_LOG(kDebug, kLogRuntime, "sticky header 0x%lx onTop=%u",
          static_cast<long>(native_widget_ptr), static_cast<unsigned>(value));
}

namespace {

// List/grid views and builders are slivers: the ancestor scroll view
// consumes them directly and they position their own items.
bool IsSliverElement(const DomNode* node) {
  return IsListViewName(node->name) || IsGridViewName(node->name) ||
         IsBuilderName(node->name);
}

bool IsStickyElement(const DomNode* node) {
  return node->style.position == CssPosition::kSticky ||
         IsStickyHeaderNode(node);
}

// The sticky constructors; only a scroll view's children use them.
struct StickyCallbacks {
  NewStickyHeaderFn header = nullptr;
  NewStickySectionFn section = nullptr;
};

// An element's built children.  `nodes` runs parallel to the in-flow
// widgets (null for a synthesized sticky section); the fixed nodes promoted
// to the page root are appended to `widgets` only.
struct ChildWidgets {
  std::vector<Dart_Handle> widgets;
  std::vector<DomNode*> nodes;
  bool has_sliver = false;
  bool has_sticky = false;
  bool has_sticky_section = false;
};

Dart_Handle NewStickyHeader(DomNode* node, Dart_Handle item,
                            NewStickyHeaderFn new_header) {
  float offset_top = 0.0f;
  if (!std::isnan(node->style.inset[0])) {
    offset_top = node->style.inset[0];
  }
  return new_header(node->address, item, 0.0, 0.0, 0.0, 0.0, offset_top, 0,
                    reinterpret_cast<void*>(&OnStickyHeaderStickOnTop));
}

// A section container with sticky children becomes a StickySection
// sliver: sticky children are pinned headers, the rest are adapters.
// Scroll views are built normally and handle their own children.
// Returns nullptr when NewStickySection fails.
Dart_Handle BuildStickySection(DomNode* container, const RuntimeCallbacks& cb,
                               const StickyCallbacks& sticky) {
  std::vector<Dart_Handle> grandchildren;
  std::vector<DomNode*> flow = OrderedFlowChildren(container);
  if (SKY_LOG_ENABLED(kDebug)) {
    std::string names;
    for (DomNode* grand : flow) {
      names += "#" + std::to_string(grand->id) + "/" + grand->tag + "/" +
               grand->name + " ";
    }
    SKY_LOG(kDebug, kLogOps, "sticky section #%u flow=%zu children=%s",
            container->id, flow.size(), names.c_str());
  }
  for (DomNode* grand : flow) {
    // Box children become SliverToBoxAdapters; Flutter stacks them at
    // their own offsets, so re-layout them at the sliver origin.
    if (!IsSliverElement(grand)) {
      ResetNodeLayoutToOrigin(grand);
    }
    Dart_Handle item = BuildWidget(grand, cb, true);
    if (item == nullptr || Dart_IsError(item) || Dart_IsNull(item)) {
      SKY_LOG(kDebug, kLogOps, "sticky grand #%u/%s build failed", grand->id,
              grand->name.c_str());
      continue;
    }
    if (IsStickyElement(grand)) {
      Dart_Handle header = NewStickyHeader(grand, item, sticky.header);
      if (!Dart_IsError(header)) item = header;
    }
    grandchildren.push_back(item);
  }
  Dart_Handle section_children = NewWidgetList(grandchildren);
  Dart_Handle section =
      sticky.section(section_children, 1, container->style.padding[0],
                     container->style.padding[1], container->style.padding[2],
                     container->style.padding[3]);
  if (Dart_IsError(section)) {
    ReportDartError("appservice NewStickySection", section);
    return nullptr;
  }
  SKY_LOG(kDebug, kLogOps, "sticky section #%u ok n=%zu", container->id,
          grandchildren.size());
  return section;
}

// Fixed nodes were skipped by their parents.  At the page root they become
// direct children of the root connector and use viewport-relative layout.
void AppendPromotedFixedWidgets(DomNode* node, const RuntimeCallbacks& cb,
                                std::vector<Dart_Handle>* widgets) {
  if (node != g_fixed_root_node || !g_collect_fixed_nodes) return;
  for (size_t i = 0; i < g_deferred_fixed_nodes.size(); i++) {
    DomNode* fixed = g_deferred_fixed_nodes[i];
    if (fixed == nullptr || fixed->released || fixed->style.display_none) {
      continue;
    }
    std::vector<NodeMetric> fixed_metrics;
    fixed_metrics.push_back(NodeMetric{fixed, fixed->abs_x, fixed->abs_y,
                                       fixed->measured_w, fixed->measured_h});
    WriteLayoutMetrics(fixed_metrics);
    Dart_Handle widget = BuildWidget(fixed, cb, false);
    if (widget != nullptr && !Dart_IsError(widget)) {
      widgets->push_back(widget);
    }
  }
}

// Builds the in-flow children of a box or scroll view.  `is_scroll_view`
// children are sliver content rather than YGConnector children.
void BuildChildWidgets(DomNode* node, const RuntimeCallbacks& cb,
                       bool is_scroll_view, const StickyCallbacks& sticky,
                       ChildWidgets* out) {
  out->widgets.reserve(node->children.size());
  out->nodes.reserve(node->children.size());
  for (DomNode* child : node->children) {
    if (child->released || child->style.display_none) continue;
    // The custom refresher header is passed to the inner `scrollview` as
    // NewScrollView's refresherHeader, not rendered as a wrapper sibling.
    if (IsScrollViewComponentWrapper(node) && IsRefresherHeaderNode(child)) {
      continue;
    }
    // position:fixed is promoted to the page root connector so scrolling
    // ancestors do not move it.
    if (DeferFixedChild(child)) continue;
    if (IsSliverElement(child)) out->has_sliver = true;
    if (sticky.header != nullptr && sticky.section != nullptr &&
        !IsScrollViewName(child->name) && !IsSliverElement(child) &&
        HasStickyFlowChildren(child)) {
      Dart_Handle section = BuildStickySection(child, cb, sticky);
      if (section != nullptr) {
        out->widgets.push_back(section);
        out->nodes.push_back(nullptr);
        out->has_sticky = true;
        out->has_sticky_section = true;
        out->has_sliver = true;
        continue;
      }
    }
    // A scroll view's children live under Flutter's ListView, not under a
    // YGConnector, so they must be top-level YGNodes (no ParentDataWidget).
    // Slivers position those boxes themselves, so their layout buffers
    // must be origin-relative rather than page-relative.
    if (is_scroll_view && !IsSliverElement(child)) {
      ResetNodeLayoutToOrigin(child);
      ApplySliverMargins(child);
    }
    // A share-element's children are root YGNodes too: in a Hero flight the
    // shuttle is laid out at the tweened rect and they ask for their layout at
    // that size (YogaCalculateLayout -> LayoutHeroShuttle).
    Dart_Handle widget =
        BuildWidget(child, cb, is_scroll_view || IsShareElementNode(node));
    if (widget == nullptr) continue;
    out->widgets.push_back(widget);
    out->nodes.push_back(child);
    if (IsStickyElement(child)) out->has_sticky = true;
  }
  AppendPromotedFixedWidgets(node, cb, &out->widgets);
}

// Standalone list/grid: host the sliver in a customScrollView so it can
// scroll like a regular scroll-view.
Dart_Handle HostSliverInScrollView(DomNode* node, const RuntimeCallbacks& cb,
                                   Dart_Handle sliver) {
  if (cb.new_scroll_view == nullptr || Dart_IsError(sliver)) return sliver;
  const AppStyle& style = node->style;
  Dart_Handle children = Dart_NewList(1);
  Dart_ListSetAt(children, 0, sliver);
  NativeGestureRecognizerNative recognizer =
      MakeScrollGestureRecognizer(node->id, false);
  Dart_Handle scroll = cb.new_scroll_view(
      node->address, node->id, DartIndex(ScrollViewType::kCustom), 0, 1, 0.0,
      0.0, 0, 50.0, 50.0, 0, 0.0, 0u, 0, 0, 0, 0, 0, 0, 0, 150.0, 80.0, 1, 1, 0,
      0, 0, 0.0, const_cast<NativeGestureRecognizerNative*>(&recognizer), 1,
      Dart_Null(), 0, 0.0, style.padding[0], style.padding[1], style.padding[2],
      style.padding[3], 0, 0, 1, 0,
      reinterpret_cast<void*>(&ScrollNoopContentSize),
      reinterpret_cast<void*>(&ScrollStartEvent),
      reinterpret_cast<void*>(&ScrollEvent),
      reinterpret_cast<void*>(&ScrollEndEvent),
      reinterpret_cast<void*>(&ScrollNoopPtr),
      reinterpret_cast<void*>(&ScrollNoopPtr),
      reinterpret_cast<void*>(&RefresherPulling),
      reinterpret_cast<void*>(&RefresherWillRefresh),
      reinterpret_cast<void*>(&RefresherRefresh),
      reinterpret_cast<void*>(&RefresherRestore),
      reinterpret_cast<void*>(&RefresherAbort),
      reinterpret_cast<void*>(&RefresherStatusChange),
      reinterpret_cast<void*>(&ScrollNoopPtr), children);
  if (Dart_IsError(scroll)) {
    ReportDartError("appservice standalone list scroll view", scroll);
    return sliver;
  }
  HandlesOf(node).scroll_view_p = Dart_NewPersistentHandle(scroll);
  InstallScrollCallbacks(node);
  return scroll;
}

// The WXML `type` attribute selects how SkylineScrollView consumes
// its children.  Type `none`/`flex` intentionally renders only the
// first child for legacy compatibility, so a multi-child
// `<scroll-view type="list">` must be forwarded as list (2) and a
// `custom` scroll view as CustomScrollView (3).
ScrollViewType ScrollViewTypeFor(const DomNode* node, bool has_sliver_child) {
  // List/grid slivers and sticky sections require a CustomScrollView.
  if (has_sliver_child) return ScrollViewType::kCustom;
  const std::string scroll_type_attr = node->attrs.Text("type", "");
  if (scroll_type_attr == "list") return ScrollViewType::kList;
  if (scroll_type_attr == "flex") return ScrollViewType::kFlex;
  if (scroll_type_attr == "custom") return ScrollViewType::kCustom;
  if (scroll_type_attr == "nested") return ScrollViewType::kNested;
  return ScrollViewType::kNone;
}

// Sticky children become pinned-header slivers inside a StickySection,
// which requires a CustomScrollView (type 3).
// Returns the one-section sliver list, or Dart_Null() to keep the children
// as they are.
Dart_Handle StickySectionList(const ChildWidgets& children,
                              const StickyCallbacks& sticky) {
  if (sticky.header == nullptr || sticky.section == nullptr) {
    return Dart_Null();
  }
  Dart_Handle slivers =
      Dart_NewList(static_cast<intptr_t>(children.widgets.size()));
  for (size_t i = 0; i < children.widgets.size(); i++) {
    Dart_Handle item = children.widgets[i];
    DomNode* child = children.nodes[i];
    if (child != nullptr && IsStickyElement(child)) {
      Dart_Handle header = NewStickyHeader(child, item, sticky.header);
      if (Dart_IsError(header)) {
        ReportDartError("appservice NewStickyHeader", header);
      } else {
        item = header;
      }
    }
    Dart_ListSetAt(slivers, static_cast<intptr_t>(i), item);
  }
  Dart_Handle section = sticky.section(slivers, 1, 0.0, 0.0, 0.0, 0.0);
  if (Dart_IsError(section)) {
    ReportDartError("appservice NewStickySection", section);
    return Dart_Null();
  }
  Dart_Handle list = Dart_NewList(1);
  Dart_ListSetAt(list, 0, section);
  return list;
}

uint8_t RefresherStyleIndex(const DomNode* node) {
  const std::string refresher_style =
      node->attrs.Text("refresher-default-style", "black");
  uint8_t refresher_style_index = 0;
  if (refresher_style == "white") {
    refresher_style_index = 1;
  } else if (refresher_style == "none") {
    refresher_style_index = 2;
  }
  return refresher_style_index;
}

// A custom refresher header (`<view slot="refresher">`) is a sibling of
// the adapter `scrollview` on the component wrapper.  The base library
// passes it to NewScrollView as the refresherHeader widget; rendering it
// as ordinary content pushes the whole page below the header.
Dart_Handle BuildRefresherHeader(DomNode* node, const RuntimeCallbacks& cb) {
  if (node->parent == nullptr) return Dart_Null();
  for (DomNode* sibling : node->parent->children) {
    if (sibling == nullptr || sibling == node || sibling->released ||
        sibling->style.display_none || !IsRefresherHeaderNode(sibling)) {
      continue;
    }
    if (node->measured_w > 0.0f) {
      MeasureNode(sibling, node->measured_w, true, kInf, false);
    }
    Dart_Handle header_widget = BuildAtOrigin(sibling, sibling->measured_h, cb);
    if (header_widget != nullptr && !Dart_IsError(header_widget) &&
        !Dart_IsNull(header_widget)) {
      SKY_LOG(kDebug, kLogOps, "scrollview #%u refresher header #%u", node->id,
              sibling->id);
      return header_widget;
    }
    break;
  }
  return Dart_Null();
}

}  // namespace

bool MatchesListGridView(const DomNode* node, const RuntimeCallbacks& cb) {
  return (IsListViewName(node->name) && cb.new_list_view != nullptr) ||
         (IsGridViewName(node->name) && cb.new_grid_view != nullptr);
}

// `<list-view>`/`<grid-view>` produce a virtualized sliver.  Its items
// are top-level YGNodes (a sliver cannot host a ParentDataWidget).
WidgetContent BuildListGridViewContent(DomNode* node,
                                       const RuntimeCallbacks& cb) {
  const AppStyle& style = node->style;
  const bool is_list_view =
      IsListViewName(node->name) && cb.new_list_view != nullptr;
  const bool is_grid_view =
      IsGridViewName(node->name) && cb.new_grid_view != nullptr;
  std::vector<DomNode*> items;
  CollectListItems(node, &items);
  const GridViewType grid_type =
      GridIsMasonry(node) ? GridViewType::kMasonry : GridViewType::kAligned;
  int cross_axis_count = std::max(
      1, static_cast<int>(node->attrs.Number("cross-axis-count", 2.0)));
  const double grid_main_spacing = GridMainGap(node);
  const double grid_cross_spacing = GridCrossGap(node);
  float slot_width = node->measured_w > 0.0f ? node->measured_w : 0.0f;
  if (is_grid_view) {
    // Match Flutter's delegate (fixed count, or derived from
    // maxCrossAxisExtent) and the page-wide packing pass.
    cross_axis_count = GridColumnCount(node, ContentBoxWidth(node));
    slot_width = GridSlotWidth(node, cross_axis_count);
    if (slot_width <= 0.0f) slot_width = node->measured_w;
  }
  std::vector<Dart_Handle> item_widgets;
  item_widgets.reserve(items.size());
  for (DomNode* item : items) {
    // Flutter's slivers position items themselves, so lay each item's
    // subtree out at the origin (the page-wide pass gave it an absolute y).
    if (slot_width > 0.0f) {
      MeasureNode(item, slot_width, true, kInf, false);
    }
    Dart_Handle widget = BuildAtOrigin(item, item->measured_h, cb);
    if (widget != nullptr && !Dart_IsError(widget)) {
      item_widgets.push_back(widget);
    }
  }
  Dart_Handle child_list = NewWidgetList(item_widgets);
  Dart_Handle sliver = Dart_Null();
  if (is_list_view) {
    sliver = cb.new_list_view(
        node->address, child_list, style.padding[0], style.padding[1],
        style.padding[2], style.padding[3],
        style.has_background ? style.background : 0u, nullptr, nullptr);
  } else {
    sliver = cb.new_grid_view(
        node->address, child_list, DartIndex(grid_type), cross_axis_count,
        static_cast<float>(grid_main_spacing),
        static_cast<float>(grid_cross_spacing),
        static_cast<float>(node->attrs.Number("max-cross-axis-extent", 0.0)),
        style.padding[0], style.padding[1], style.padding[2], style.padding[3],
        style.has_background ? style.background : 0u);
  }
  if (Dart_IsError(sliver)) {
    ReportDartError("appservice list/grid view", sliver);
    sliver = Dart_Null();
  }
  const bool inside_scroll = InsideSliverContext(node);
  if (SKY_LOG_ENABLED(kDebug)) {
    const float first_h = items.empty() ? -1.0f : items[0]->measured_h;
    const float first_w = items.empty() ? -1.0f : items[0]->measured_w;
    SKY_LOG(kDebug, kLogOps, "%s #%u: %zu items inside=%d first=%gx%g",
            is_list_view ? "listview" : "gridview", node->id,
            item_widgets.size(), inside_scroll ? 1 : 0,
            static_cast<double>(first_w), static_cast<double>(first_h));
  }
  if (inside_scroll) {
    // The parent scroll view consumes this widget as a sliver directly.
    return StandaloneContent(sliver);
  }
  return HostedContent(HostSliverInScrollView(node, cb, sliver), true);
}

bool MatchesScrollView(const DomNode* node, const RuntimeCallbacks& cb) {
  return IsScrollViewName(node->name) && cb.new_scroll_view != nullptr &&
         !IsScrollViewComponentWrapper(node);
}

WidgetContent BuildScrollViewContent(DomNode* node,
                                     const RuntimeCallbacks& cb) {
  StickyCallbacks sticky;
  if (g_page != nullptr && g_page->holder != nullptr) {
    sticky.header = PageCallbacks().new_sticky_header;
    sticky.section = PageCallbacks().new_sticky_section;
  }
  ChildWidgets children;
  BuildChildWidgets(node, cb, true, sticky, &children);
  ScrollViewType scroll_type = ScrollViewTypeFor(node, children.has_sliver);
  Dart_Handle list = Dart_Null();
  if (children.has_sticky && !children.has_sticky_section) {
    list = StickySectionList(children, sticky);
    if (!Dart_IsNull(list)) scroll_type = ScrollViewType::kCustom;
  } else if (children.has_sticky_section) {
    scroll_type = ScrollViewType::kCustom;
  }
  if (Dart_IsNull(list)) list = NewWidgetList(children.widgets);
  const bool scroll_x_attr = node->attrs.Bool("scroll-x", false);
  const bool scroll_y_attr = node->attrs.Bool("scroll-y", false);
  // List/grid slivers require a CustomScrollView; plain box children are
  // wrapped in SliverToBoxAdapter by SkylineScrollView.
  SKY_LOG(kDebug, kLogOps,
          "scrollview #%u scrollX=%d scrollY=%d scrollEnabled=%d type=%u "
          "(slivers=%d sticky=%d) children=%zu top=%g",
          node->id, scroll_x_attr ? 1 : 0, scroll_y_attr ? 1 : 0,
          node->attrs.Bool("scroll-enabled", true) ? 1 : 0,
          static_cast<unsigned>(scroll_type), children.has_sliver ? 1 : 0,
          children.has_sticky ? 1 : 0, children.widgets.size(),
          node->attrs.Number("scroll-top", 0.0));
  for (size_t i = 0; i < children.nodes.size() && i < 8; i++) {
    DomNode* child = children.nodes[i];
    SKY_LOG(kDebug, kLogOps, "  child[%zu]=%s/%s", i,
            child != nullptr ? child->tag.c_str() : "?",
            child != nullptr ? child->name.c_str() : "?");
  }
  const uint8_t refresher_style_index = RefresherStyleIndex(node);
  Dart_Handle refresher_header = BuildRefresherHeader(node, cb);
  NativeGestureRecognizerNative recognizer =
      MakeScrollGestureRecognizer(node->id, scroll_x_attr);
  // The base library prefixes the two-level refresher attributes with
  // `refresher` (`refresherTwoLevelEnabled` / `...Triggered`); accept the
  // short names too so both the appservice ops and the public widget
  // API drive the native scroll view.
  const bool two_level_enabled =
      node->attrs.Bool("refresher-two-level-enabled",
                       node->attrs.Bool("two-level-enabled", false));
  const bool two_level_triggered =
      node->attrs.Bool("refresher-two-level-triggered",
                       node->attrs.Bool("two-level-triggered", false));
  const double two_level_threshold =
      node->attrs.Number("refresher-two-level-threshold",
                         node->attrs.Number("two-level-threshold", 150.0));
  const double two_level_close_threshold =
      node->attrs.Number("refresher-two-level-close-threshold",
                         node->attrs.Number("two-level-close-threshold", 80.0));
  Dart_Handle scroll = cb.new_scroll_view(
      node->address, node->id, DartIndex(scroll_type), scroll_x_attr ? 1 : 0,
      scroll_y_attr ? 1 : 0, node->attrs.Number("scroll-top", 0.0),
      node->attrs.Number("scroll-left", 0.0), 0,
      node->attrs.Number("lower-threshold", 50.0),
      node->attrs.Number("upper-threshold", 50.0),
      node->attrs.Bool("refresher-enabled", false) ? 1 : 0,
      node->attrs.Number("refresher-threshold", 50.0),
      ParseColorString(node->attrs.Text("refresher-background", "").c_str(),
                       0u),
      refresher_style_index,
      node->attrs.Bool("refresher-triggered", false) ? 1 : 0, 0, 0, 0,
      two_level_enabled ? 1 : 0, two_level_triggered ? 1 : 0,
      two_level_threshold, two_level_close_threshold,
      node->attrs.Bool("scroll-enabled", true) ? 1 : 0,
      node->attrs.Bool("bounces", true) ? 1 : 0, 0, 0, 0, 0.0,
      const_cast<NativeGestureRecognizerNative*>(&recognizer), 1,
      refresher_header, 0, 0.0, 0.0, 0.0, 0.0, 0.0, 0, 0 /* paint order */,
      1 /* scrollAnchoring */, 0 /* innerCorrectionMode */,
      reinterpret_cast<void*>(&ScrollNoopContentSize),
      reinterpret_cast<void*>(&ScrollStartEvent),
      reinterpret_cast<void*>(&ScrollEvent),
      reinterpret_cast<void*>(&ScrollEndEvent),
      reinterpret_cast<void*>(&ScrollNoopPtr),
      reinterpret_cast<void*>(&ScrollNoopPtr),
      reinterpret_cast<void*>(&RefresherPulling),
      reinterpret_cast<void*>(&RefresherWillRefresh),
      reinterpret_cast<void*>(&RefresherRefresh),
      reinterpret_cast<void*>(&RefresherRestore),
      reinterpret_cast<void*>(&RefresherAbort),
      reinterpret_cast<void*>(&RefresherStatusChange),
      reinterpret_cast<void*>(&ScrollNoopPtr), list);
  if (Dart_IsError(scroll)) {
    ReportDartError("appservice NewScrollView", scroll);
    return HostedContent(Dart_Null(), true);
  }
  HandlesOf(node).scroll_view_p = Dart_NewPersistentHandle(scroll);
  InstallScrollCallbacks(node);
  return HostedContent(scroll, true);
}

bool MatchesBox(const DomNode* node, const RuntimeCallbacks& cb) {
  return true;
}

WidgetContent BuildBoxContent(DomNode* node, const RuntimeCallbacks& cb) {
  ChildWidgets children;
  BuildChildWidgets(node, cb, false, StickyCallbacks{}, &children);
  if (children.widgets.empty()) return HostedContent(Dart_Null(), true);
  Dart_Handle list = NewWidgetList(children.widgets);
  // `z-index` only takes effect when the connector paints through
  // StackingRenderBoxObjectMixin; otherwise siblings paint in tree order
  // (e.g. the previewer's white preview list covered its navigation bar).
  bool stacking = false;
  for (DomNode* child : children.nodes) {
    if (child != nullptr && child->style.z_index != 0) {
      stacking = true;
      break;
    }
  }
  Dart_Handle connector = cb.new_yg_connector(stacking ? 1 : 0, list);
  if (Dart_IsError(connector)) {
    ReportDartError("appservice NewYGConnector", connector);
    return HostedContent(Dart_Null(), true);
  }
  HandlesOf(node).connector = connector;
  return HostedContent(connector, true);
}

}  // namespace appservice
