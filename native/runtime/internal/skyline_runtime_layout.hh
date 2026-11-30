// Layout metrics written to the Dart layout buffers and sliver metric
// handling; measurement and layout themselves live in core/layout.hh.

#pragma once
#include "core/box.hh"
#include "core/layout.hh"
#include "skyline_runtime_appservice.hh"

namespace appservice {
void ClearSliverLayoutMarks();
void ResetNodeLayoutToOrigin(DomNode* node);
void ApplySliverMargins(DomNode* node);
void RestoreSliverLayoutMetrics();
void WriteLayoutMetrics(const std::vector<NodeMetric>& metrics);
}  // namespace appservice
