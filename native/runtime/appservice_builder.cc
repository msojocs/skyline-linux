// List/grid builder incremental materialization and sync.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_builder.hh"

namespace appservice {

// Finds the captured node that backs `index`.  Items may declare an explicit
// `index` attribute; otherwise the captured order is the index order.
DomNode* FindBuilderItemNode(DomNode* builder, int index) {
  int sequential = 0;
  for (DomNode* child : builder->children) {
    if (child->released || child->style.display_none) continue;
    if (child->name != "listbuilderitem" && child->name != "gridbuilderitem" &&
        child->name != "list-item" && child->name != "grid-item" &&
        child->name != "builderitem") {
      continue;
    }
    int item_index = sequential;
    if (const std::string* value = child->attrs.Find("index")) {
      item_index = std::atoi(value->c_str());
    }
    if (item_index == index) return child;
    sequential++;
  }
  return nullptr;
}

uint64_t HashBytes(uint64_t seed, const void* data, size_t size) {
  const auto* bytes = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < size; i++) {
    seed ^= bytes[i];
    seed *= 1099511628211ull;
  }
  return seed;
}

uint64_t HashString(uint64_t seed, const std::string& value) {
  seed = HashBytes(seed, value.data(), value.size());
  const uint8_t separator = 0xFF;
  return HashBytes(seed, &separator, 1);
}

// Content signature used to notice builder-item changes without rebuilding the
// whole page.  Attributes are sorted so unordered_map iteration order does not
// leak into the result.
uint64_t NodeContentSignature(const DomNode* node) {
  if (node == nullptr) return 0;
  uint64_t hash = 1469598103934665603ull;
  hash = HashString(hash, node->tag);
  hash = HashString(hash, node->name);
  hash = HashString(hash, node->text);
  hash = HashString(hash, node->inline_style);
  for (const std::string& klass : node->classes) hash = HashString(hash, klass);
  std::vector<std::string> keys;
  keys.reserve(node->attrs.size());
  for (const auto& entry : node->attrs) keys.push_back(entry.first);
  std::sort(keys.begin(), keys.end());
  for (const std::string& key : keys) {
    hash = HashString(hash, key);
    hash = HashString(hash, *node->attrs.Find(key));
  }
  for (const DomNode* child : node->children) {
    if (child == nullptr || child->released) continue;
    hash = HashBytes(hash, &child->id, sizeof(child->id));
    const uint64_t child_hash = NodeContentSignature(child);
    hash = HashBytes(hash, &child_hash, sizeof(child_hash));
  }
  return hash;
}

namespace {

// Builder item requests and disposals for the JS side: the base library
// registers `onBuildChild` / `onDisposeChild` on the builder element and
// creates or removes the item subtree in a later batch.  Without a JSON sink
// (recorded fixtures) these are no-ops.
void EmitBuilderEvent(const char* type, const DomNode* builder, int index) {
  EmitJsonEvent(std::string("{\"type\":\"") + type +
                "\",\"nodeId\":" + std::to_string(builder->id) +
                ",\"index\":" + std::to_string(index) + "}");
}

}  // namespace

// Mounts the item node for `index`; true when it was mounted.  A missing node
// is requested from JS once and mounted by the batch that creates it.
bool MaterializeBuilderItem(RuntimeHolder* holder, intptr_t address,
                            int index) {
  if (g_page == nullptr) return false;
  const auto& by_address = g_page->builders.by_address;
  auto found = by_address.find(address);
  if (found == by_address.end() || found->second == nullptr) return false;
  DomNode* builder = found->second;
  NodeBuilder& state = BuilderOf(builder);
  if (builder->released || state.builder_p == nullptr) return false;
  if (state.items.count(index) != 0) return false;
  state.pending.erase(index);
  DomNode* item = FindBuilderItemNode(builder, index);
  if (item == nullptr) {
    if (state.requested.insert(index).second) {
      EmitBuilderEvent("builderBuildChild", builder, index);
      SKY_LOG(kDebug, kLogRuntime, "builder request: #%u index=%d",
              builder->id, index);
    }
    return false;
  }

  const RuntimeCallbacks& cb = CallbacksOf(holder);
  const bool grid = state.kind == 1;
  auto* newItem = grid ? cb.new_grid_builder_item : cb.new_list_builder_item;
  auto* append =
      grid ? cb.grid_builder_append_child : cb.list_builder_append_child;
  if (cb.new_yg_node == nullptr || cb.new_yg_connector == nullptr ||
      cb.new_text == nullptr || cb.new_text_span == nullptr ||
      cb.new_decorated_box == nullptr || cb.new_opacity == nullptr ||
      newItem == nullptr || append == nullptr) {
    return false;
  }

  const MediaEnvironment media = SharedMedia();
  float width = builder->measured_w > 0.0f
                    ? builder->measured_w
                    : static_cast<float>(media.viewport_width);
  if (width <= 0.0f) width = 320.0f;
  if (state.kind == 1) {
    const int columns = std::max(1, state.cross_axis_count);
    width = (width - state.cross_spacing * (columns - 1)) /
            static_cast<float>(columns);
    if (width < 0.0f) width = 0.0f;
  }
  PrepareLayoutBuffers(item);
  MeasureNode(item, width, true, kInf, false);
  if (state.child_height > 0.0f) {
    item->measured_h = state.child_height;
  }
  if (item->measured_w <= 0.0f) item->measured_w = width;
  std::vector<NodeMetric> metrics;
  LayoutNode(item, 0.0f, 0.0f, item->measured_w, item->measured_h, media,
             &metrics, item->abs_x, item->abs_y);
  item->sliver_layout = true;
  WriteLayoutMetrics(metrics);

  Dart_Handle widget = BuildWidget(item, cb, true);
  if (widget == nullptr || Dart_IsError(widget)) return false;
  Dart_Handle children = Dart_NewList(1);
  Dart_ListSetAt(children, 0, widget);
  Dart_Handle item_widget = newItem(children, index);
  if (item_widget == nullptr || Dart_IsError(item_widget)) {
    ReportDartError("appservice builder item", item_widget);
    return false;
  }
  Dart_Handle builder_widget = Dart_HandleFromPersistent(state.builder_p);
  Dart_Handle pivot = nullptr;
  int pivot_index = -1;
  for (const auto& entry : state.items) {
    if (entry.first <= index) continue;
    if (pivot_index < 0 || entry.first < pivot_index) {
      pivot_index = entry.first;
      pivot = Dart_HandleFromPersistent(entry.second);
    }
  }
  auto* insert_before =
      grid ? cb.grid_builder_insert_before : cb.list_builder_insert_before;
  if (pivot != nullptr && insert_before != nullptr) {
    insert_before(builder_widget, item_widget, pivot);
    SKY_LOG(
        kDebug, kLogRuntime, "%s: #%u index=%d before=%d",
        state.kind == 1 ? "GridBuilderInsertBefore" : "ListBuilderInsertBefore",
        builder->id, index, pivot_index);
  } else {
    append(builder_widget, item_widget);
    SKY_LOG(
        kDebug, kLogRuntime, "%s: #%u index=%d",
        state.kind == 1 ? "GridBuilderAppendChild" : "ListBuilderAppendChild",
        builder->id, index);
  }
  state.items[index] = Dart_NewPersistentHandle(item_widget);
  state.item_nodes[index] = item;
  state.item_signatures[index] = NodeContentSignature(item);
  state.requested.erase(index);
  state.disposed.erase(index);
  // Items created after the page build have no baseline yet; without one the
  // next targeted update would fall back to a page rebuild.
  RecordStyleBaseline(item);
  SKY_LOG(kDebug, kLogRuntime, "builder mount: #%u index=%d (%gx%g)",
          builder->id, index, static_cast<double>(item->measured_w),
          static_cast<double>(item->measured_h));
  return true;
}

void OnBuilderBuildChild(intptr_t address, int32_t index) {
  if (g_page == nullptr || g_page->holder == nullptr) return;
  DomNode* builder = nullptr;
  const auto& by_address = g_page->builders.by_address;
  auto found = by_address.find(address);
  if (found != by_address.end()) builder = found->second;
  if (builder == nullptr) return;
  NodeBuilder& state = BuilderOf(builder);
  if (state.items.count(index) != 0 || state.pending.count(index) != 0) return;
  state.pending.insert(index);
  RuntimeHolder* holder = g_page->holder;
  auto runner = UiTaskRunner();
  if (!runner) {
    state.pending.erase(index);
    return;
  }
  runner->PostTask([holder, address, index]() {
    DartApiScope scope;
    MaterializeBuilderItem(holder, address, index);
  });
}

void OnBuilderDisposeChild(intptr_t address, int32_t index) {
  if (g_page == nullptr || g_page->holder == nullptr) return;
  RuntimeHolder* holder = g_page->holder;
  auto runner = UiTaskRunner();
  if (!runner) return;
  runner->PostTask([holder, address, index]() {
    DartApiScope scope;
    if (g_page == nullptr) return;
    const auto& by_address = g_page->builders.by_address;
    auto found = by_address.find(address);
    if (found == by_address.end() || found->second == nullptr) return;
    DomNode* builder = found->second;
    NodeBuilder& state = BuilderOf(builder);
    auto item = state.items.find(index);
    if (item == state.items.end()) return;
    const RuntimeCallbacks& cb = CallbacksOf(holder);
    auto* remove = state.kind == 1 ? cb.grid_builder_remove_child
                                   : cb.list_builder_remove_child;
    if (remove != nullptr && state.builder_p != nullptr) {
      remove(Dart_HandleFromPersistent(state.builder_p),
             Dart_HandleFromPersistent(item->second));
    }
    Dart_DeletePersistentHandle(item->second);
    state.items.erase(item);
    state.item_nodes.erase(index);
    state.item_signatures.erase(index);
    state.disposed.insert(index);
    EmitBuilderEvent("builderDisposeChild", builder, index);
    SKY_LOG(kDebug, kLogRuntime, "builder dispose: #%u index=%d", builder->id,
            index);
  });
}

// Rebuilds one materialized builder item's content and returns a fresh
// SkylineListBuilderItem/GridBuilderItem widget.  The caller swaps it into the
// builder through ListBuilderUpdateChildren; the item-level callback is also
// invoked for API parity.
Dart_Handle RebuildBuilderItemContent(RuntimeHolder* holder, DomNode* builder,
                                      int index, DomNode* item,
                                      Dart_Handle item_widget) {
  if (holder == nullptr || builder == nullptr || item == nullptr ||
      item_widget == nullptr) {
    return nullptr;
  }
  ResetNodeHandles(item, true);
  NodeBuilder& state = BuilderOf(builder);
  PrepareLayoutBuffers(item);
  const MediaEnvironment media = SharedMedia();
  float width = builder->measured_w > 0.0f
                    ? builder->measured_w
                    : static_cast<float>(media.viewport_width);
  if (width <= 0.0f) width = 320.0f;
  if (state.kind == 1) {
    const int columns = std::max(1, state.cross_axis_count);
    width = (width - state.cross_spacing * (columns - 1)) /
            static_cast<float>(columns);
    if (width < 0.0f) width = 0.0f;
  }
  MeasureNode(item, width, true, kInf, false);
  if (state.child_height > 0.0f) {
    item->measured_h = state.child_height;
  }
  if (item->measured_w <= 0.0f) item->measured_w = width;
  std::vector<NodeMetric> metrics;
  LayoutNode(item, 0.0f, 0.0f, item->measured_w, item->measured_h, media,
             &metrics, item->abs_x, item->abs_y);
  item->sliver_layout = true;
  WriteLayoutMetrics(metrics);

  const RuntimeCallbacks& cb = CallbacksOf(holder);
  const bool grid = state.kind == 1;
  auto* update_children = grid ? cb.grid_builder_item_update_children
                               : cb.list_builder_item_update_children;
  auto* new_item = grid ? cb.new_grid_builder_item : cb.new_list_builder_item;
  auto* mark_needs_layout = cb.mark_yg_node_needs_layout;
  if (cb.new_yg_node == nullptr || new_item == nullptr) return nullptr;

  Dart_Handle widget = BuildWidget(item, cb, true);
  if (widget == nullptr || Dart_IsError(widget)) return nullptr;
  Dart_Handle children = Dart_NewList(1);
  Dart_ListSetAt(children, 0, widget);
  Dart_Handle updated = new_item(children, index);
  if (updated == nullptr || Dart_IsError(updated)) return nullptr;
  // Keep the item-level callback in the path even though Flutter rebuilds the
  // item through the builder's UpdateChildren below (the reconstructed widget
  // does not wire proxySetState for item-local updates).
  if (update_children != nullptr) update_children(updated, children);
  if (mark_needs_layout != nullptr) mark_needs_layout(updated);
  state.item_signatures[index] = NodeContentSignature(item);
  RecordStyleBaseline(item);
  SKY_LOG(kDebug, kLogRuntime, "%s: #%u index=%d",
          state.kind == 1 ? "GridBuilderItemUpdateChildren"
                          : "ListBuilderItemUpdateChildren",
          builder->id, index);
  return updated;
}

namespace {

// Pushes the builder's changed child count, grid/list geometry and
// background color to its widget; true when a callback was issued.
bool SyncBuilderMetadata(const RuntimeCallbacks& cb, DomNode* builder,
                         NodeBuilder& state, Dart_Handle builder_widget) {
  const bool grid = state.kind == 1;
  bool changed = false;

  const int child_count = static_cast<int>(builder->attrs.Number(
      "child-count", static_cast<double>(state.synced_child_count)));
  if (child_count != state.synced_child_count) {
    auto* update = grid ? cb.grid_builder_update_child_count
                        : cb.list_builder_update_child_count;
    if (update != nullptr) {
      update(builder_widget, child_count);
      state.child_count = child_count;
      state.synced_child_count = child_count;
      changed = true;
      SKY_LOG(
          kDebug, kLogRuntime, "%s: #%u childCount=%d",
          grid ? "GridBuilderUpdateChildCount" : "ListBuilderUpdateChildCount",
          builder->id, child_count);
    }
  }

  if (grid) {
    const int cross = std::max(
        1, static_cast<int>(builder->attrs.Number("cross-axis-count", 2.0)));
    if (cross != state.synced_cross_axis_count) {
      auto* update = cb.grid_builder_update_cross_axis_count;
      if (update != nullptr) {
        update(builder_widget, cross);
        state.cross_axis_count = cross;
        state.synced_cross_axis_count = cross;
        changed = true;
        SKY_LOG(kDebug, kLogRuntime,
                "GridBuilderUpdateCrossAxisCount: #%u count=%d", builder->id,
                cross);
      }
    }
    const float main_spacing = static_cast<float>(GridMainGap(builder));
    if (std::fabs(main_spacing - state.synced_main_spacing) > 0.01f) {
      auto* update = cb.grid_builder_update_main_axis_spacing;
      if (update != nullptr) {
        update(builder_widget, main_spacing);
        state.main_spacing = main_spacing;
        state.synced_main_spacing = main_spacing;
        changed = true;
      }
    }
    const float cross_spacing = static_cast<float>(GridCrossGap(builder));
    if (std::fabs(cross_spacing - state.synced_cross_spacing) > 0.01f) {
      auto* update = cb.grid_builder_update_cross_axis_spacing;
      if (update != nullptr) {
        update(builder_widget, cross_spacing);
        state.cross_spacing = cross_spacing;
        state.synced_cross_spacing = cross_spacing;
        changed = true;
      }
    }
    const float max_extent =
        static_cast<float>(builder->attrs.Number("max-cross-axis-extent", 0.0));
    if (std::fabs(max_extent - state.synced_max_cross_extent) > 0.01f) {
      auto* update = cb.grid_builder_update_max_cross_axis_extent;
      if (update != nullptr) {
        update(builder_widget, max_extent);
        state.max_cross_extent = max_extent;
        state.synced_max_cross_extent = max_extent;
        changed = true;
      }
    }
  } else {
    const float child_height =
        static_cast<float>(builder->attrs.Number("child-height", 0.0));
    if (std::fabs(child_height - state.synced_child_height) > 0.01f) {
      auto* update = cb.list_builder_update_child_height;
      if (update != nullptr) {
        update(builder_widget, child_height);
        state.child_height = child_height;
        state.synced_child_height = child_height;
        changed = true;
        SKY_LOG(kDebug, kLogRuntime,
                "ListBuilderUpdateChildHeight: #%u height=%g", builder->id,
                child_height);
      }
    }
  }

  const uint32_t background =
      builder->style.has_background ? builder->style.background : 0u;
  if (background != state.synced_background) {
    auto* update = grid ? cb.grid_builder_update_background_color
                        : cb.list_builder_update_background_color;
    if (update != nullptr) {
      update(builder_widget, background);
      state.background = background;
      state.synced_background = background;
      changed = true;
    }
  }
  return changed;
}

// Mounts requested items whose node arrived, forgets disposed items JS has
// removed, re-indexes, rebuilds (item-level callbacks) and removes the
// builder's materialized items, then hands Flutter the updated item list;
// true when the builder absorbed a change.
bool SyncBuilderItems(RuntimeHolder* holder, const RuntimeCallbacks& cb,
                      DomNode* builder, NodeBuilder& state,
                      Dart_Handle builder_widget) {
  const bool grid = state.kind == 1;
  bool changed = false;

  std::vector<int> arrived;
  for (int index : state.requested) {
    if (FindBuilderItemNode(builder, index) != nullptr) {
      arrived.push_back(index);
    }
  }
  std::sort(arrived.begin(), arrived.end());
  for (int index : arrived) {
    changed |= MaterializeBuilderItem(holder, builder->address, index);
  }
  for (auto it = state.disposed.begin(); it != state.disposed.end();) {
    if (FindBuilderItemNode(builder, *it) == nullptr) {
      it = state.disposed.erase(it);
      changed = true;
    } else {
      ++it;
    }
  }

  std::vector<int> indexes;
  indexes.reserve(state.items.size());
  for (const auto& entry : state.items) {
    indexes.push_back(entry.first);
  }
  std::sort(indexes.begin(), indexes.end());
  int content_updates = 0;
  std::vector<int> removed;
  for (int index : indexes) {
    auto item_handle = state.items.find(index);
    if (item_handle == state.items.end()) continue;
    DomNode* item = nullptr;
    auto node_entry = state.item_nodes.find(index);
    if (node_entry != state.item_nodes.end()) item = node_entry->second;
    if (item == nullptr || item->released) {
      item = FindBuilderItemNode(builder, index);
      if (item == nullptr) {
        removed.push_back(index);
        continue;
      }
      state.item_nodes[index] = item;
    }
    const int declared_index = static_cast<int>(
        item->attrs.Number("index", static_cast<double>(index)));
    if (declared_index != index) {
      auto* update_index = grid ? cb.grid_builder_item_update_index
                                : cb.list_builder_item_update_index;
      if (update_index != nullptr) {
        update_index(Dart_HandleFromPersistent(item_handle->second),
                     declared_index);
        SKY_LOG(
            kDebug, kLogRuntime, "%s: #%u index %d -> %d",
            grid ? "GridBuilderItemUpdateIndex" : "ListBuilderItemUpdateIndex",
            builder->id, index, declared_index);
      }
    }
    const uint64_t signature = NodeContentSignature(item);
    auto signature_entry = state.item_signatures.find(index);
    if (signature_entry == state.item_signatures.end() ||
        signature_entry->second != signature) {
      Dart_Handle updated = RebuildBuilderItemContent(
          holder, builder, index, item,
          Dart_HandleFromPersistent(item_handle->second));
      if (updated != nullptr) {
        Dart_DeletePersistentHandle(item_handle->second);
        state.items[index] = Dart_NewPersistentHandle(updated);
        content_updates++;
        changed = true;
      }
    }
  }
  for (int index : removed) {
    auto item = state.items.find(index);
    if (item == state.items.end()) continue;
    auto* remove =
        grid ? cb.grid_builder_remove_child : cb.list_builder_remove_child;
    if (remove != nullptr) {
      remove(builder_widget, Dart_HandleFromPersistent(item->second));
    }
    Dart_DeletePersistentHandle(item->second);
    state.items.erase(item);
    state.item_nodes.erase(index);
    state.item_signatures.erase(index);
    changed = true;
    SKY_LOG(kDebug, kLogRuntime, "%s: #%u remove index=%d",
            grid ? "GridBuilderRemoveChild" : "ListBuilderRemoveChild",
            builder->id, index);
  }
  if (content_updates > 0) {
    // Hand Flutter one consistent item list; this is the callback that makes
    // the rebuilt item widgets visible to the sliver.
    auto* update_children = grid ? cb.grid_builder_update_children
                                 : cb.list_builder_update_children;
    if (update_children != nullptr) {
      std::vector<Dart_Handle> handles;
      handles.reserve(state.items.size());
      for (int index : indexes) {
        auto item = state.items.find(index);
        if (item == state.items.end()) continue;
        handles.push_back(Dart_HandleFromPersistent(item->second));
      }
      Dart_Handle list = Dart_NewList(static_cast<intptr_t>(handles.size()));
      for (size_t i = 0; i < handles.size(); i++) {
        Dart_ListSetAt(list, static_cast<intptr_t>(i), handles[i]);
      }
      update_children(builder_widget, list);
      SKY_LOG(kDebug, kLogRuntime, "%s: #%u (%d item(s), %zu updated)",
              grid ? "GridBuilderUpdateChildren" : "ListBuilderUpdateChildren",
              builder->id, static_cast<int>(handles.size()),
              static_cast<size_t>(content_updates));
    }
  }
  return changed;
}

}  // namespace

// Applies post-attach builder metadata/item changes without rebuilding the
// whole attached subtree.  Returns true when the builders absorbed a change
// (a callback was issued, or a disposed item's node went away).
bool SyncAppServiceBuilders(RuntimeHolder* holder) {
  if (g_page == nullptr || holder == nullptr) return false;
  // Most pages have no materialized builder: skip the style pass.
  if (g_page->builders.by_address.empty()) return false;
  const RuntimeCallbacks& cb = CallbacksOf(holder);
  DomNode* root = FindNode(g_page->root_id);
  if (root != nullptr) ResolveStyles(root, nullptr);
  if (root != nullptr) ComputeInlineWhitespace(root);
  bool changed = false;
  std::vector<DomNode*> builders;
  builders.reserve(g_page->builders.by_address.size());
  for (const auto& entry : g_page->builders.by_address) {
    if (entry.second != nullptr) builders.push_back(entry.second);
  }
  for (DomNode* builder : builders) {
    if (builder == nullptr || builder->released) continue;
    NodeBuilder& state = BuilderOf(builder);
    if (state.builder_p == nullptr) continue;
    Dart_Handle builder_widget = Dart_HandleFromPersistent(state.builder_p);
    changed |= SyncBuilderMetadata(cb, builder, state, builder_widget);
    changed |= SyncBuilderItems(holder, cb, builder, state, builder_widget);
  }
  return changed;
}

}  // namespace appservice

