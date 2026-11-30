#pragma once
// Layout snapshots: one JSON object per live node with its id, parent, tag,
// classes, text, laid-out border box and a summary of the resolved style.
// SKYLINE_LAYOUT_DUMP writes them per layout state (test/golden/layout) and
// skyline_layout_cli prints the same format without an engine.
#include "core/dom.hh"

namespace appservice {

// The widgets materialized for a node as JSON list items (`"box","text"`);
// empty when it has none.
using SnapshotWidgetsFn = std::string (*)(const DomNode* node);

// The live nodes of `doc` in id order, comma-separated (the body of the
// snapshot's `nodes` array).  Without `widgets_of` no `widgets` are listed.
std::string LayoutSnapshot(const DomDocument& doc,
                           SnapshotWidgetsFn widgets_of = nullptr);

}  // namespace appservice
