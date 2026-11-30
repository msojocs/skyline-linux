// The page's DOM entry points and the per-node Dart handles.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_node.hh"

namespace appservice {

DomNode* FindNode(uint32_t id) {
  return g_page == nullptr ? nullptr : FindNode(*g_page, id);
}

bool AttachDetachedPortalContent(DomNode* root) {
  return g_page != nullptr && AttachDetachedPortalContent(*g_page, root);
}

void ParseStyleSheet(const std::string& css, int style_scope,
                     uint64_t context_id) {
  if (g_page != nullptr) {
    ParseStyleSheet(*g_page, css, SharedMedia(), style_scope, context_id);
  }
}

void ResolveStyles(DomNode* node, const AppStyle* parent) {
  static const DomDocument kNoDocument;
  const MediaEnvironment media = SharedMedia();
  if (g_page == nullptr) {
    ResolveStyles(kNoDocument, node, parent, media);
    return;
  }
  ResolveStyles(*g_page, node, parent, media, &g_page->animation.overrides);
}

void DeletePersistent(Dart_PersistentHandle* handle) {
  if (*handle != nullptr) {
    Dart_DeletePersistentHandle(*handle);
    *handle = nullptr;
  }
}

// Drops all persistent widget handles for a subtree.  Called before a coarse
// rebuild; `include_layout` also releases the 9-float buffers so new ones can
// be allocated for the rebuilt widgets.
void ResetNodeHandlesSelf(DomNode* node, bool include_layout) {
  NodeHandles& handles = HandlesOf(node);
  DeletePersistent(&handles.decorated_box_p);
  DeletePersistent(&handles.opacity_widget_p);
  DeletePersistent(&handles.clip_widget_p);
  DeletePersistent(&handles.text_widget_p);
  DeletePersistent(&handles.text_span_p);
  if (handles.texture_widget_p != nullptr) {
    // Let Dart clear SkylineTextureChannel state before the handle goes away.
    if (auto* dispose = PageCallbacks().texture_dispose) {
      Dart_Handle texture = Dart_HandleFromPersistent(handles.texture_widget_p);
      if (!Dart_IsError(texture)) dispose(texture);
    }
    DeletePersistent(&handles.texture_widget_p);
    handles.texture_widget = nullptr;
  }
  if (handles.texture_view_id >= 0) {
    SKY_LOG(kDebug, kLogRuntime, "native view dispose: viewId=%d",
            handles.texture_view_id);
    g_page->targets.textures.erase(handles.texture_view_id);
    handles.texture_view_id = -1;
  }
  DeletePersistent(&handles.yoga_node_p);
  DeletePersistent(&handles.scroll_view_p);
  DeletePersistent(&handles.transform_p);
  DeletePersistent(&handles.input_widget_p);
  DeletePersistent(&handles.semantics_p);
  DeletePersistent(&handles.snapshot_p);
  DeletePersistent(&handles.hero_p);
  handles.semantics_widget = nullptr;
  handles.snapshot_widget = nullptr;
  handles.hero_widget = nullptr;
  handles.input_widget = nullptr;
  NodeBuilder* builder = FindBuilder(node);
  if (builder != nullptr &&
      (builder->builder_p != nullptr || !builder->items.empty())) {
    g_page->builders.by_address.erase(node->address);
    for (auto& entry : builder->items) {
      Dart_DeletePersistentHandle(entry.second);
    }
    builder->items.clear();
    builder->item_nodes.clear();
    builder->item_signatures.clear();
    builder->pending.clear();
    builder->requested.clear();
    builder->disposed.clear();
    DeletePersistent(&builder->builder_p);
  }
  g_page->targets.images.erase(node->address);
  DeletePersistent(&handles.image_widget_p);
  g_page->targets.background_images.erase(node->address);
  if (include_layout) DeletePersistent(&handles.layout_buffer_p);
  handles.decorated_box = nullptr;
  handles.opacity_widget = nullptr;
  handles.text_widget = nullptr;
  handles.connector = nullptr;
}

void ResetNodeHandles(DomNode* node, bool include_layout) {
  if (node == nullptr) return;
  ResetNodeHandlesSelf(node, include_layout);
  for (DomNode* child : node->children) {
    ResetNodeHandles(child, include_layout);
  }
}

// Like `ResetNodeHandles`, but never descends into a covered route's subtree.
void ResetNodeHandlesSkipping(DomNode* node, bool include_layout,
                              const std::unordered_set<DomNode*>& covered) {
  if (node == nullptr || covered.count(node) != 0) return;
  ResetNodeHandlesSelf(node, include_layout);
  for (DomNode* child : node->children) {
    ResetNodeHandlesSkipping(child, include_layout, covered);
  }
}

void PrepareLayoutBuffers(DomNode* node) {
  if (node == nullptr || node->released || node->style.display_none) return;
  if (HandlesOf(node).layout_buffer_p == nullptr) {
    Dart_Handle buffer = Dart_NewTypedData(Dart_TypedData_kFloat32, 9);
    if (!Dart_IsError(buffer)) {
      Dart_TypedData_Type data_type = Dart_TypedData_kInvalid;
      void* data = nullptr;
      intptr_t length = 0;
      Dart_Handle status =
          Dart_TypedDataAcquireData(buffer, &data_type, &data, &length);
      if (!Dart_IsError(status) && data_type == Dart_TypedData_kFloat32 &&
          length == 9 && data != nullptr) {
        Dart_TypedDataReleaseData(buffer);
        HandlesOf(node).layout_buffer = buffer;
        HandlesOf(node).layout_buffer_p = Dart_NewPersistentHandle(buffer);
      }
    }
  }
  for (DomNode* child : node->children) PrepareLayoutBuffers(child);
}

}  // namespace appservice
