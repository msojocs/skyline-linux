// Node tree operations, attributes, text metrics and node predicates.

#pragma once
#include "skyline_runtime_appservice.hh"

namespace appservice {
DomNode* FindNode(uint32_t id);
DomNode* NewNode(uint32_t id, const std::string& tag, const std::string& name);
bool AttachDetachedPortalContent(DomNode* root);
bool FlattenFragments(DomNode* node);
bool GridIsMasonry(const DomNode* node);
bool HasExplicitHeight(const AppStyle& style);
bool HasExplicitWidth(const AppStyle& style);
bool InsideSelectionContext(const DomNode* node);
bool InsideSliverContext(const DomNode* node);
bool IsBuilderName(const std::string& name);
bool IsBuilderSubtree(const DomNode* node);
bool IsGridBuilderName(const std::string& name);
bool IsGridViewName(const std::string& name);
bool IsImageName(const std::string& name);
bool IsInlineFlowContainer(DomNode* node);
bool IsListBuilderName(const std::string& name);
bool IsListViewName(const std::string& name);
bool IsPickerViewColumnNode(const DomNode* node);
bool IsScrollViewComponentWrapper(const DomNode* node);
bool IsScrollViewName(const std::string& name);
bool IsRefresherHeaderNode(const DomNode* node);
bool IsSelectionNode(const DomNode* node);
bool IsShareElementNode(const DomNode* node);
bool IsSwiperNode(const DomNode* node);
bool ResolveInset(const AppStyle& style, int index, float content_extent,
                  float* out);
double GridCrossGap(const DomNode* node);
double GridMainGap(const DomNode* node);
double TextIntrinsicWidth(const std::string& text, const AppStyle& style);
double TextLineHeight(const AppStyle& style);
float MainGap(const AppStyle& style);
int CountTextLines(const std::string& text, double max_width, const AppStyle& style);
int EffectiveAlign(const AppStyle& parent, const AppStyle& child);
std::string NodeNormalizedText(const DomNode* node);
std::vector<DomNode*> OrderedFlowChildren(DomNode* node);
std::vector<std::string> SplitClasses(const std::string& names);
uint32_t NextCodepoint(const std::string& text, size_t* index);
void AppendChild(DomNode* parent, DomNode* child);
void ApplyAttribute(DomNode* node, const std::string& name,
                    const std::string& value);
void CollectListItems(DomNode* parent, std::vector<DomNode*>* out);
void CollectSubtreeNodes(DomNode* node, std::unordered_set<DomNode*>* out);
void ComputeInlineWhitespace(DomNode* node);
void DeletePersistent(Dart_PersistentHandle* handle);
void DetachFromParent(DomNode* node);
void InsertBefore(DomNode* parent, DomNode* child, DomNode* before);
void PrepareLayoutBuffers(DomNode* node);
void RemoveChild(DomNode* parent, DomNode* child);
void ResetNodeHandles(DomNode* node, bool include_layout);
void ResetNodeHandlesSkipping(DomNode* node, bool include_layout,
                              const std::unordered_set<DomNode*>& covered);
void SetClasses(DomNode* node, const std::vector<std::string>& classes);
void Splice(DomNode* parent, int position, int count,
            const std::vector<DomNode*>& items);
}  // namespace appservice
