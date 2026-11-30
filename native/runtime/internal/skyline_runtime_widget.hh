// Flutter widget materialization (BuildWidget and wrappers).

#pragma once
#include "skyline_runtime_appservice.hh"

namespace appservice {
Dart_Handle BuildBoxShadowList(const AppStyle& style);
Dart_Handle BuildGradientHandle(const AppStyle& style);
// Materializes `node` with the widget constructors in `cb` (the page holder's
// callbacks).
Dart_Handle BuildWidget(AppNode* node, const RuntimeCallbacks& cb,
                        bool is_root);
bool IsSemanticsAttribute(const std::string& name);
void UpdateNodeSemantics(AppNode* node);
}  // namespace appservice
