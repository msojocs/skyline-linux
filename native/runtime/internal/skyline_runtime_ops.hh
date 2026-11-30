// Appservice operation stream replay and DevTools automation.

#pragma once
#include "core/dom_ops.hh"
#include "skyline_runtime_appservice.hh"

namespace appservice {
bool IsAutomationOpKind(const char* kind);
bool QueryAccessibilityBoldText();
int Utf8CodepointCount(const std::string& text);
void ApplyOperation(const rapidjson::Value& op);
void ClampInputState(DomNode* node);
void CollapseInputSelection(DomNode* node);
void CollectGarbage();
void DumpTree(bool elements);
void NotifyAccessibilitySink(int32_t kind, int32_t value);
void NotifyInputState(DomNode* node);
void RelaunchApp(uint8_t open_type);
void SendMessageToRunner(const std::string& message);
void SetUserGesture(bool in_progress);
void ShutdownApplication();
void SnapshotNode(uint32_t node_id, uint8_t format, uint32_t request_id);
void TakeAppSnapshot(uint32_t request_id, double scale, bool compressed);
void Utf8Erase(std::string* text, int start, int end);
void Utf8Insert(std::string* text, int position, const std::string& value);
}  // namespace appservice
