// Layout snapshots: the JSON form of a laid-out tree that the layout goldens
// compare.

#include "core/snapshot.hh"

#include "core/strings.hh"

namespace appservice {

namespace {

// Compact, stable number formatting for layout snapshots ("12.5", "3").
std::string SnapshotNumber(double value) {
  if (!std::isfinite(value)) return "null";
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%.2f", value);
  std::string text(buffer);
  while (text.back() == '0') text.pop_back();
  if (text.back() == '.') text.pop_back();
  if (text == "-0") text = "0";
  return text;
}

std::string SnapshotColor(uint32_t argb) {
  char buffer[16];
  std::snprintf(buffer, sizeof(buffer), "\"#%08x\"", argb);
  return buffer;
}

// One node of a layout snapshot: identity, laid-out border box (content
// coordinates, before transforms and scrolling), a summary of the resolved
// style (defaults omitted) and the widgets `widgets_of` reports for it.
void AppendSnapshotNode(std::string& out, const DomNode* node,
                        SnapshotWidgetsFn widgets_of) {
  const AppStyle& s = node->style;
  out += "{\"id\":" + std::to_string(node->id);
  out += ",\"parent\":" + std::to_string(node->parent ? node->parent->id : 0);
  out += ",\"tag\":\"" + JsonEscapeString(node->tag) + "\"";
  if (!node->name.empty())
    out += ",\"name\":\"" + JsonEscapeString(node->name) + "\"";
  if (!node->classes.empty()) {
    std::string classes;
    for (const std::string& name : node->classes) {
      if (!classes.empty()) classes += ' ';
      classes += name;
    }
    out += ",\"class\":\"" + JsonEscapeString(classes) + "\"";
  }
  if (!node->text.empty())
    out += ",\"text\":\"" + JsonEscapeString(node->text) + "\"";
  out += ",\"rect\":[" + SnapshotNumber(node->abs_x) + "," +
         SnapshotNumber(node->abs_y) + "," + SnapshotNumber(node->measured_w) +
         "," + SnapshotNumber(node->measured_h) + "]";

  std::string style;
  auto add = [&style](const char* key, const std::string& value) {
    if (!style.empty()) style += ',';
    style += '"';
    style += key;
    style += "\":";
    style += value;
  };
  const char* display = s.display_none   ? "none"
                        : s.inline_block ? "inline-block"
                        : s.inline_level ? "inline"
                        : s.flex_container
                            ? (s.row ? "flex-row" : "flex-column")
                            : nullptr;
  if (display != nullptr) add("display", std::string("\"") + display + "\"");
  if (s.position != CssPosition::kStatic) {
    add("position", std::to_string(static_cast<int>(s.position)));
  }
  if (s.z_index != 0) add("z", std::to_string(s.z_index));
  if (s.has_background) add("background", SnapshotColor(s.background));
  if (s.color != 0xFF000000u) add("color", SnapshotColor(s.color));
  if (s.font_size != 16.0) add("fontSize", SnapshotNumber(s.font_size));
  if (s.font_weight != 3) add("fontWeight", std::to_string(s.font_weight));
  if (s.opacity != 1.0) add("opacity", SnapshotNumber(s.opacity));
  if (s.border_width > 0.0f) {
    add("border", "[" + SnapshotNumber(s.border_width) + "," +
                      SnapshotColor(s.border_color) + "]");
  }
  if (s.radius > 0.0f) add("radius", SnapshotNumber(s.radius));
  if (s.clip) add("clip", "true");
  if (s.has_transform) add("transform", "true");
  if (s.has_shadow) add("shadow", "true");
  if (s.has_gradient) add("gradient", std::to_string(s.gradient_kind));
  if (!style.empty()) out += ",\"style\":{" + style + "}";

  const std::string widgets = widgets_of != nullptr ? widgets_of(node) : "";
  if (!widgets.empty()) out += ",\"widgets\":[" + widgets + "]";
  out += '}';
}

}  // namespace

std::string LayoutSnapshot(const DomDocument& doc,
                           SnapshotWidgetsFn widgets_of) {
  std::vector<const DomNode*> nodes;
  for (const auto& entry : doc.nodes) {
    if (entry.second != nullptr && !entry.second->released)
      nodes.push_back(entry.second);
  }
  std::sort(nodes.begin(), nodes.end(),
            [](const DomNode* a, const DomNode* b) { return a->id < b->id; });
  std::string body;
  for (const DomNode* node : nodes) {
    if (!body.empty()) body += ',';
    AppendSnapshotNode(body, node, widgets_of);
  }
  return body;
}

}  // namespace appservice
