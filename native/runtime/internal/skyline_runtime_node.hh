// The page's DOM entry points (core/dom.hh on g_page) and the per-node Dart
// handles.

#pragma once
#include "core/box.hh"
#include "core/dom.hh"
#include "core/stylesheet.hh"
#include "core/text.hh"
#include "skyline_runtime_appservice.hh"

namespace appservice {
// g_page's node `id`, or null.
DomNode* FindNode(uint32_t id);
bool AttachDetachedPortalContent(DomNode* root);
// ParseStyleSheet / ResolveStyles on g_page (animation overrides included).
void ParseStyleSheet(const std::string& css, int style_scope = 0,
                     uint64_t context_id = 0);
void ResolveStyles(DomNode* node, const AppStyle* parent);
void DeletePersistent(Dart_PersistentHandle* handle);
void PrepareLayoutBuffers(DomNode* node);
void ResetNodeHandles(DomNode* node, bool include_layout);
void ResetNodeHandlesSkipping(DomNode* node, bool include_layout,
                              const std::unordered_set<DomNode*>& covered);
}  // namespace appservice
