// Layout metrics written to the Dart layout buffers, sliver metric handling
// and the paragraph-backed text metrics; measurement and layout themselves
// live in core/layout.hh.

#pragma once
#include "core/box.hh"
#include "core/layout.hh"
#include "skyline_runtime_appservice.hh"

namespace appservice {
void ClearSliverLayoutMarks();
void ResetNodeLayoutToOrigin(DomNode* node);
void ApplySliverMargins(DomNode* node);
// Measures a picker-view-column row in its wheel slot.
void MeasurePickerRow(DomNode* row);
void RestoreSliverLayoutMetrics();
void WriteLayoutMetrics(const std::vector<NodeMetric>& metrics);
// Dart's YogaCalculateLayout for a root YGNode: lays a share-element out at
// the Hero shuttle size when `address` is one of its children.
void LayoutHeroShuttle(intptr_t address, double max_w, double max_h);

// Installs the text metrics SKYLINE_TEXT_METRICS selects for core layout:
// `paragraph` (default) measures with the paragraph engine and fonts that
// paint the text, `glyph` keeps the core's glyph-advance table.
void InstallTextMetrics();
// True when layout measures text with the painting fonts, so a font that
// finishes loading changes the layout.
bool TextMetricsFollowFonts();
// Drops the cached paragraph measurements.
void ClearTextMetricsCache();
}  // namespace appservice
