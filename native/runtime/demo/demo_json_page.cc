// Descriptor-driven stub page (SKYLINE_STUB_PAGE={...} / `@<file>` /
// SKYLINE_STUB_PAGE_JSON): nested row/column flex boxes built from the real
// package:skyline constructors and laid out by LayoutJsonPage, plus the
// delayed style updates and root `append` / `remove` ops the descriptor asks
// for.
//
// Debug engines only (the [demo] section of native/runtime/sources.txt).

#include "demo/demo_pages.hh"
#include "internal/skyline_runtime_module.hh"

namespace appservice {

namespace {

// Descriptor-driven page (`SKYLINE_STUB_PAGE={...}`): nested row/column flex.
struct JsonNode {
  intptr_t address = 0;
  bool row = false;
  float padding = 0.0f;
  float gap = 0.0f;
  float flex = 0.0f;
  float main_size = 0.0f;  // NaN when flexible
  std::vector<JsonNode> children;
};
JsonNode g_json_root;
bool g_json_active = false;

struct PendingColorUpdate {
  Dart_PersistentHandle decorated_box;
  uint32_t color;
  int delay_ms;
};
std::vector<PendingColorUpdate> g_pending_color_updates;

Dart_PersistentHandle g_json_root_connector = nullptr;
struct RootChildRecord {
  Dart_PersistentHandle handle;
  intptr_t address;
};
std::vector<RootChildRecord> g_json_root_child_records;

enum class StyleUpdateKind { kOpacity, kBorder };
struct PendingStyleUpdate {
  Dart_PersistentHandle handle;
  StyleUpdateKind kind;
  double value;
  double width;
  uint32_t color;
  int delay_ms;
};
std::vector<PendingStyleUpdate> g_pending_style_updates;
OpacityUpdateOpacityFn g_update_opacity = nullptr;
DecoratedBoxUpdateBorderFn g_update_border = nullptr;
intptr_t g_json_next_address = kDemoChildAddressBase;

// The package:skyline callbacks the page uses; the delayed op tasks capture a
// copy.
struct JsonPageCallbacks {
  NewYGNodeFn new_yg_node = nullptr;
  NewYGConnectorFn new_yg_connector = nullptr;
  NewTextFn new_text = nullptr;
  NewTextSpanFn new_text_span = nullptr;
  NewDecoratedBoxFn new_decorated_box = nullptr;
  NewOpacityFn new_opacity = nullptr;
  NewClipRRectFn new_clip_rrect = nullptr;
  NewLinearGradientFn new_linear_gradient = nullptr;
  NewBoxShadowFn new_box_shadow = nullptr;
  YGConnectorUpdateChildrenFn yg_connector_update_children = nullptr;
  MarkYGNodeNeedsLayoutFn mark_yg_node_needs_layout = nullptr;
};

void SchedulePendingStyleUpdates() {
  if (g_pending_style_updates.empty()) {
    return;
  }
  auto task_runner = UiTaskRunner();
  if (!task_runner) {
    g_pending_style_updates.clear();
    return;
  }
  for (const PendingStyleUpdate& update : g_pending_style_updates) {
    task_runner->PostDelayedTask(
        [update]() {
          if (Dart_CurrentIsolate() == nullptr && g_isolate == nullptr) {
            return;
          }
          DartApiScope scope;
          Dart_Handle handle = Dart_HandleFromPersistent(update.handle);
          if (update.kind == StyleUpdateKind::kOpacity) {
            if (g_update_opacity != nullptr) {
              g_update_opacity(handle, update.value);
            }
          } else if (g_update_border != nullptr) {
            const uint8_t style = update.width > 0 ? 1 : 0;
            g_update_border(handle, update.width, update.width, update.width,
                            update.width, update.color, update.color,
                            update.color, update.color, style, style, style,
                            style);
          }
          Dart_DeletePersistentHandle(update.handle);
        },
        fml::TimeDelta::FromMilliseconds(update.delay_ms));
  }
  g_pending_style_updates.clear();
}

struct BuiltJsonNode {
  JsonNode layout;
  Dart_Handle widget = nullptr;
};

BuiltJsonNode BuildJsonNode(const rapidjson::Value& entry, int depth,
                            intptr_t address, const JsonPageCallbacks& cb,
                            intptr_t* next_address);

// Builds the entry's `children` into `layout` and their YGConnector into
// `connector` (left untouched without children); false when a child failed.
bool BuildJsonChildren(const rapidjson::Value& entry, int depth,
                       const JsonPageCallbacks& cb, intptr_t* next_address,
                       JsonNode* layout, Dart_Handle* connector) {
  const auto children_member = entry.FindMember("children");
  if (children_member != entry.MemberEnd() &&
      children_member->value.IsArray() && children_member->value.Size() > 0) {
    const rapidjson::Value& entries = children_member->value;
    Dart_Handle list = Dart_NewList(static_cast<intptr_t>(entries.Size()));
    if (Dart_IsError(list)) {
      SKY_LOG(kWarning, kLogRuntime, "json page: Dart_NewList failed");
      return false;
    }
    for (rapidjson::SizeType i = 0; i < entries.Size(); i++) {
      const rapidjson::Value& child_entry = entries[i];
      if (!child_entry.IsObject()) {
        SKY_LOG(kInfo, kLogRuntime, "json page: child %u is not an object",
                static_cast<unsigned>(i));
        return false;
      }
      const intptr_t child_address = *next_address;
      *next_address += kNodeAddressStride;
      BuiltJsonNode child = BuildJsonNode(child_entry, depth + 1, child_address,
                                          cb, next_address);
      if (child.widget == nullptr) {
        return false;
      }
      if (depth == 0) {
        g_json_root_child_records.push_back(RootChildRecord{
            Dart_NewPersistentHandle(child.widget), child.layout.address});
      }
      layout->children.push_back(child.layout);
      layout->children.back().flex = MemberNumber(child_entry, "flex", 0.0f);
      const auto size_member = child_entry.FindMember("size");
      layout->children.back().main_size =
          (size_member != child_entry.MemberEnd() &&
           size_member->value.IsNumber())
              ? static_cast<float>(size_member->value.GetDouble())
              : std::nan("");
      if (Dart_IsError(
              Dart_ListSetAt(list, static_cast<intptr_t>(i), child.widget))) {
        SKY_LOG(kWarning, kLogRuntime, "json page: Dart_ListSetAt failed");
        return false;
      }
    }
    *connector = cb.new_yg_connector(0, list);
    if (Dart_IsError(*connector)) {
      SKY_LOG(kWarning, kLogRuntime, "json page: NewYGConnector failed");
      return false;
    }
    if (depth == 0) {
      g_json_root_connector = Dart_NewPersistentHandle(*connector);
    }
  }
  return true;
}

// The entry's `gradient` as a LinearGradient: Dart_Null() without one, a Dart
// error when the constructor failed.
Dart_Handle BuildJsonGradient(const rapidjson::Value& entry,
                              const JsonPageCallbacks& cb) {
  Dart_Handle gradient_handle = Dart_Null();
  const auto gradient_member = entry.FindMember("gradient");
  if (gradient_member != entry.MemberEnd() &&
      gradient_member->value.IsObject()) {
    const rapidjson::Value& gradient = gradient_member->value;
    const auto colors_member = gradient.FindMember("colors");
    if (colors_member != gradient.MemberEnd() &&
        colors_member->value.IsArray() && colors_member->value.Size() > 0) {
      const rapidjson::Value& colors = colors_member->value;
      Dart_Handle color_list =
          Dart_NewList(static_cast<intptr_t>(colors.Size()));
      std::vector<GradientStopNative> stops;
      const auto stops_member = gradient.FindMember("stops");
      for (rapidjson::SizeType i = 0; i < colors.Size(); i++) {
        const char* color_string =
            colors[i].IsString() ? colors[i].GetString() : "#000000";
        Dart_ListSetAt(color_list, static_cast<intptr_t>(i),
                       Dart_NewInteger(static_cast<int64_t>(
                           ParseColorString(color_string, 0xFF000000u))));
        double value = colors.Size() > 1
                           ? static_cast<double>(i) / (colors.Size() - 1)
                           : 0.0;
        if (stops_member != gradient.MemberEnd() &&
            stops_member->value.IsArray() && i < stops_member->value.Size() &&
            stops_member->value[i].IsNumber()) {
          value = stops_member->value[i].GetDouble();
        }
        stops.push_back(GradientStopNative{value, 1});
      }
      gradient_handle = cb.new_linear_gradient(
          MemberNumber(gradient, "angle", 0.0f), color_list, stops.data(), -1.0,
          -1.0 /* FittingSize.none -> fill the box */, 0, 0, 0, 0, 0.0, 0.0,
          0.0, 0.0, 0);
      if (Dart_IsError(gradient_handle)) {
        SKY_LOG(kWarning, kLogRuntime, "json page: NewLinearGradient failed");
        return gradient_handle;
      }
    }
  }
  return gradient_handle;
}

// The entry's `shadow` as a one-element BoxShadow list: Dart_Null() without
// one, a Dart error when the constructor failed.
Dart_Handle BuildJsonShadows(const rapidjson::Value& entry,
                             const JsonPageCallbacks& cb) {
  Dart_Handle shadows_handle = Dart_Null();
  const auto shadow_member = entry.FindMember("shadow");
  if (shadow_member != entry.MemberEnd() && shadow_member->value.IsObject()) {
    const rapidjson::Value& shadow = shadow_member->value;
    Dart_Handle box_shadow = cb.new_box_shadow(
        ParseColorString(MemberText(shadow, "color", "#00000080"), 0x80000000u),
        MemberNumber(shadow, "offsetX", 0.0f),
        MemberNumber(shadow, "offsetY", 0.0f),
        MemberNumber(shadow, "blur", 0.0f),
        MemberNumber(shadow, "spread", 0.0f),
        MemberNumber(shadow, "inset", 0.0f) > 0 ? 1 : 0);
    if (Dart_IsError(box_shadow)) {
      SKY_LOG(kWarning, kLogRuntime, "json page: NewBoxShadow failed");
      return box_shadow;
    }
    Dart_Handle shadow_list = Dart_NewList(1);
    Dart_ListSetAt(shadow_list, 0, box_shadow);
    shadows_handle = shadow_list;
  }
  return shadows_handle;
}

// Paints a `view` entry's color, border, radius, gradient and shadow around
// `inner` and queues its `updateColor` / `updateBorder` tasks; nullptr when a
// constructor failed.
Dart_Handle WrapJsonVisual(const rapidjson::Value& entry, intptr_t address,
                           const JsonPageCallbacks& cb, Dart_Handle inner) {
  const bool has_visual =
      entry.HasMember("color") || entry.HasMember("borderColor") ||
      entry.HasMember("borderWidth") || entry.HasMember("radius") ||
      entry.HasMember("gradient") || entry.HasMember("shadow");

  Dart_Handle gradient_handle = BuildJsonGradient(entry, cb);
  if (Dart_IsError(gradient_handle)) return nullptr;
  Dart_Handle shadows_handle = BuildJsonShadows(entry, cb);
  if (Dart_IsError(shadows_handle)) return nullptr;

  if (has_visual) {
    const uint32_t background =
        ParseColorString(MemberText(entry, "color", "#00000000"), 0u);
    const uint32_t border =
        ParseColorString(MemberText(entry, "borderColor", ""), 0u);
    const double border_width = MemberNumber(entry, "borderWidth", 0.0f);
    const double radius = MemberNumber(entry, "radius", 0.0f);
    const uint8_t border_style = border_width > 0 ? 1 : 0;
    inner = cb.new_decorated_box(
        address, background, border_width, border_width, border_width,
        border_width, border, border, border, border, border_style,
        border_style, border_style, border_style, radius, radius, radius,
        radius, radius, radius, radius, radius, 0, 0, 0, 0, 0, 0, 0, 0,
        Dart_Null(), 0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0.0, 0.0, 0, 0,
        gradient_handle, 0, shadows_handle, 0, nullptr, nullptr, nullptr,
        nullptr, inner);
    if (Dart_IsError(inner)) {
      SKY_LOG(kWarning, kLogRuntime, "json page: DecoratedBox failed");
      return nullptr;
    }
    const auto update_member = entry.FindMember("updateColor");
    if (update_member != entry.MemberEnd() && update_member->value.IsString()) {
      g_pending_color_updates.push_back(PendingColorUpdate{
          Dart_NewPersistentHandle(inner),
          ParseColorString(update_member->value.GetString(), 0xFFFFFFFFu),
          static_cast<int>(MemberNumber(entry, "updateAfterMs", 300.0f))});
    }
    const auto border_update = entry.FindMember("updateBorder");
    if (border_update != entry.MemberEnd() && border_update->value.IsObject()) {
      g_pending_style_updates.push_back(PendingStyleUpdate{
          Dart_NewPersistentHandle(inner), StyleUpdateKind::kBorder, 0.0,
          MemberNumber(border_update->value, "width", 4.0f),
          ParseColorString(MemberText(border_update->value, "color", "#FFFF00"),
                           0xFFFFFF00u),
          static_cast<int>(
              MemberNumber(border_update->value, "afterMs", 300.0f))});
    }
  }
  return inner;
}

// Wraps the children's `connector` in the entry's `type` widget (opacity,
// clip, text or a decorated view); nullptr when a constructor failed.
Dart_Handle BuildJsonContent(const rapidjson::Value& entry, intptr_t address,
                             const JsonPageCallbacks& cb,
                             Dart_Handle connector) {
  Dart_Handle inner = connector != nullptr ? connector : Dart_Null();
  const char* type = MemberText(entry, "type", "view");
  if (std::strcmp(type, "opacity") == 0) {
    inner = cb.new_opacity(MemberNumber(entry, "opacity", 1.0f), inner);
    if (Dart_IsError(inner)) {
      SKY_LOG(kWarning, kLogRuntime, "json page: NewOpacity failed");
      return nullptr;
    }
    const auto opacity_update = entry.FindMember("updateOpacity");
    if (opacity_update != entry.MemberEnd() &&
        opacity_update->value.IsObject()) {
      g_pending_style_updates.push_back(PendingStyleUpdate{
          Dart_NewPersistentHandle(inner), StyleUpdateKind::kOpacity,
          MemberNumber(opacity_update->value, "value", 0.5f), 0.0, 0u,
          static_cast<int>(
              MemberNumber(opacity_update->value, "afterMs", 300.0f))});
    }
  } else if (std::strcmp(type, "clip") == 0) {
    const double radius = MemberNumber(entry, "radius", 0.0f);
    const uint8_t disable_clip =
        MemberNumber(entry, "disableClip", 0.0f) > 0 ? 1 : 0;
    inner = cb.new_clip_rrect(disable_clip, radius, radius, radius, radius,
                              radius, radius, radius, radius, 0, 0, 0, 0, 0, 0,
                              0, 0, 0.0, 0.0, 0.0, 0.0, inner);
    if (Dart_IsError(inner)) {
      SKY_LOG(kWarning, kLogRuntime, "json page: NewClipRRect failed");
      return nullptr;
    }
  } else if (std::strcmp(type, "text") == 0) {
    std::vector<std::string> families;
    std::string family = MemberText(entry, "fontFamily", "");
    if (family.empty()) family = MemberText(entry, "font-family", "");
    if (!family.empty()) families.push_back(family);
    inner = CreateTextWidget(
        cb.new_text, cb.new_text_span, address,
        MemberText(entry, "text", "Text"),
        MemberNumber(entry, "fontSize", 20.0f),
        ParseColorString(MemberText(entry, "color", "#000000"), 0xFF000000u),
        static_cast<int>(MemberNumber(entry, "fontWeight", 3.0f)),
        static_cast<int>(MemberNumber(entry, "fontStyle", 0.0f)),
        MemberNumber(entry, "letterSpacing", std::nan("")),
        MemberNumber(entry, "lineHeight", std::nan("")),
        static_cast<int>(MemberNumber(entry, "textAlign", 0.0f)),
        static_cast<int>(MemberNumber(entry, "maxLines", 0.0f)), 0, true, false,
        families);
    if (Dart_IsError(inner)) {
      SKY_LOG(kWarning, kLogRuntime, "json page: text widget failed");
      return nullptr;
    }
  } else {
    return WrapJsonVisual(entry, address, cb, inner);
  }
  return inner;
}

BuiltJsonNode BuildJsonNode(const rapidjson::Value& entry, int depth,
                            intptr_t address, const JsonPageCallbacks& cb,
                            intptr_t* next_address) {
  BuiltJsonNode built;
  built.layout.address = address;
  built.layout.row =
      std::strcmp(MemberText(entry, "direction", "column"), "row") == 0;
  built.layout.padding = MemberNumber(entry, "padding", 0.0f);
  built.layout.gap = MemberNumber(entry, "gap", 0.0f);

  Dart_Handle connector = nullptr;
  if (!BuildJsonChildren(entry, depth, cb, next_address, &built.layout,
                         &connector)) {
    return BuiltJsonNode();
  }
  Dart_Handle inner = BuildJsonContent(entry, address, cb, connector);
  if (inner == nullptr) return BuiltJsonNode();

  Dart_Handle buffer = Dart_NewTypedData(Dart_TypedData_kFloat32, 9);
  if (Dart_IsError(buffer)) {
    SKY_LOG(kWarning, kLogRuntime, "json page: typed data failed");
    return BuiltJsonNode();
  }
  Dart_Handle node = cb.new_yg_node(address, buffer, depth == 0 ? 1 : 0, 0, 0,
                                    0, 1, Dart_Null(), 0.0, 0.0, 0.0, 0.0, 1, 0,
                                    0, Dart_Null(), Dart_Null(), inner);
  if (Dart_IsError(node)) {
    SKY_LOG(kWarning, kLogRuntime, "json page: NewYGNode failed");
    return BuiltJsonNode();
  }

  Dart_TypedData_Type data_type = Dart_TypedData_kInvalid;
  void* data = nullptr;
  intptr_t length = 0;
  Dart_Handle status =
      Dart_TypedDataAcquireData(buffer, &data_type, &data, &length);
  if (!Dart_IsError(status) && data_type == Dart_TypedData_kFloat32 &&
      length == 9 && data != nullptr) {
    g_yoga_metrics[address] = static_cast<float*>(data);
    Dart_TypedDataReleaseData(buffer);
  }
  built.widget = node;
  return built;
}

void LayoutJsonNode(const JsonNode& node, float left, float top, float width,
                    float height) {
  const auto found = g_yoga_metrics.find(node.address);
  if (found != g_yoga_metrics.end() && found->second != nullptr) {
    float* m = found->second;
    m[0] = top;
    m[1] = left;
    m[2] = width;
    m[3] = height;
    for (int k = 4; k < 9; k++) m[k] = 0.0f;
  }
  if (node.children.empty()) {
    return;
  }
  // Child offsets are stored relative to this node (the YGNode render object
  // writes boxParentData.offset from the buffer), not relative to the viewport.
  const float content_left = node.padding;
  const float content_top = node.padding;
  const float content_width =
      width - 2 * node.padding > 0 ? width - 2 * node.padding : 0.0f;
  const float content_height =
      height - 2 * node.padding > 0 ? height - 2 * node.padding : 0.0f;
  const size_t count = node.children.size();
  const float main_extent =
      (node.row ? content_width : content_height) -
      (count > 1 ? node.gap * static_cast<float>(count - 1) : 0.0f);
  float fixed_sum = 0.0f;
  float flex_sum = 0.0f;
  for (const JsonNode& child : node.children) {
    if (std::isnan(child.main_size)) {
      flex_sum += child.flex;
    } else {
      fixed_sum += child.main_size;
    }
  }
  float remaining = main_extent - fixed_sum;
  if (remaining < 0.0f) remaining = 0.0f;
  float cursor = node.row ? content_left : content_top;
  for (const JsonNode& child : node.children) {
    const float main =
        std::isnan(child.main_size)
            ? (flex_sum > 0.0f ? remaining * child.flex / flex_sum : 0.0f)
            : child.main_size;
    if (node.row) {
      LayoutJsonNode(child, cursor, content_top, main, content_height);
    } else {
      LayoutJsonNode(child, content_left, cursor, content_width, main);
    }
    cursor += main + node.gap;
  }
}

// Posts the descriptor's `updateColor` tasks.
void ScheduleColorUpdates(DecoratedBoxUpdateColorFn updateColor) {
  if (updateColor != nullptr && !g_pending_color_updates.empty()) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    auto task_runner = fml::MessageLoop::GetCurrent().GetTaskRunner();
#pragma GCC diagnostic pop
    if (task_runner) {
      for (const PendingColorUpdate& update : g_pending_color_updates) {
        SKY_LOG(kInfo, kLogRuntime, "json page: color update in %d ms",
                update.delay_ms);
        task_runner->PostDelayedTask(
            [updateColor, update]() {
              if (Dart_CurrentIsolate() == nullptr && g_isolate == nullptr) {
                return;
              }
              DartApiScope scope;
              Dart_Handle decorated =
                  Dart_HandleFromPersistent(update.decorated_box);
              updateColor(decorated, update.color);
              Dart_DeletePersistentHandle(update.decorated_box);
            },
            fml::TimeDelta::FromMilliseconds(update.delay_ms));
      }
    }
  }
}

// `append` op: builds `child_json` as a new root child and swaps the root
// connector's children.
void AppendJsonRootChild(const std::string& child_json,
                         const JsonPageCallbacks& cb) {
  if (g_json_root_connector == nullptr ||
      (Dart_CurrentIsolate() == nullptr && g_isolate == nullptr)) {
    return;
  }
  DartApiScope scope;
  rapidjson::Document doc;
  doc.Parse(child_json.c_str());
  if (doc.HasParseError() || !doc.IsObject()) {
    SKY_LOG(kInfo, kLogRuntime, "append op: bad child json");
    return;
  }
  const intptr_t address = g_json_next_address;
  g_json_next_address += kNodeAddressStride;
  BuiltJsonNode child =
      BuildJsonNode(doc, 1, address, cb, &g_json_next_address);
  if (child.widget == nullptr) {
    return;
  }
  child.layout.flex = static_cast<float>(MemberNumber(doc, "flex", 0.0f));
  const auto size_member = doc.FindMember("size");
  child.layout.main_size =
      (size_member != doc.MemberEnd() && size_member->value.IsNumber())
          ? static_cast<float>(size_member->value.GetDouble())
          : std::nan("");
  SchedulePendingStyleUpdates();
  Dart_PersistentHandle persistent = Dart_NewPersistentHandle(child.widget);
  g_json_root.children.push_back(child.layout);
  g_json_root_child_records.push_back(
      RootChildRecord{persistent, child.layout.address});
  Dart_Handle list =
      Dart_NewList(static_cast<intptr_t>(g_json_root_child_records.size()));
  for (intptr_t i = 0;
       i < static_cast<intptr_t>(g_json_root_child_records.size()); i++) {
    Dart_ListSetAt(
        list, i,
        Dart_HandleFromPersistent(g_json_root_child_records[i].handle));
  }
  Dart_Handle connector = Dart_HandleFromPersistent(g_json_root_connector);
  cb.yg_connector_update_children(connector, 0, list);
  if (cb.mark_yg_node_needs_layout != nullptr) {
    for (const RootChildRecord& item : g_json_root_child_records) {
      cb.mark_yg_node_needs_layout(Dart_HandleFromPersistent(item.handle));
    }
  }
}

// `remove` op: drops the root child built at `address`.
void RemoveJsonRootChild(intptr_t address, const JsonPageCallbacks& cb) {
  if (g_json_root_connector == nullptr ||
      (Dart_CurrentIsolate() == nullptr && g_isolate == nullptr)) {
    return;
  }
  DartApiScope scope;
  const auto record = std::find_if(g_json_root_child_records.begin(),
                                   g_json_root_child_records.end(),
                                   [address](const RootChildRecord& item) {
                                     return item.address == address;
                                   });
  if (record == g_json_root_child_records.end()) {
    return;
  }
  const size_t remaining = g_json_root_child_records.size() - 1;
  Dart_Handle list = Dart_NewList(static_cast<intptr_t>(remaining));
  intptr_t index = 0;
  for (const RootChildRecord& item : g_json_root_child_records) {
    if (item.address == address) {
      continue;
    }
    Dart_ListSetAt(list, index++, Dart_HandleFromPersistent(item.handle));
  }
  Dart_PersistentHandle persistent = record->handle;
  g_json_root.children.erase(
      std::remove_if(
          g_json_root.children.begin(), g_json_root.children.end(),
          [address](const JsonNode& node) { return node.address == address; }),
      g_json_root.children.end());
  g_json_root_child_records.erase(record);
  Dart_DeletePersistentHandle(persistent);
  Dart_Handle connector = Dart_HandleFromPersistent(g_json_root_connector);
  cb.yg_connector_update_children(connector, 0, list);
  if (cb.mark_yg_node_needs_layout != nullptr) {
    for (const RootChildRecord& item : g_json_root_child_records) {
      cb.mark_yg_node_needs_layout(Dart_HandleFromPersistent(item.handle));
    }
  }
}

// Posts the descriptor's root `append` / `remove` ops.
void ScheduleJsonOps(const rapidjson::Value& doc, const JsonPageCallbacks& cb) {
  const auto ops_member = doc.FindMember("ops");
  if (ops_member != doc.MemberEnd() && ops_member->value.IsArray()) {
    auto task_runner = UiTaskRunner();
    if (task_runner) {
      const rapidjson::Value& ops = ops_member->value;
      for (rapidjson::SizeType i = 0; i < ops.Size(); i++) {
        const rapidjson::Value& op = ops[i];
        if (!op.IsObject()) {
          continue;
        }
        const char* kind = MemberText(op, "op", "");
        const int delay_ms =
            static_cast<int>(MemberNumber(op, "afterMs", 300.0f));
        if (std::strcmp(kind, "append") == 0 &&
            cb.yg_connector_update_children != nullptr) {
          const auto child_member = op.FindMember("child");
          if (child_member == op.MemberEnd() ||
              !child_member->value.IsObject()) {
            continue;
          }
          rapidjson::StringBuffer buffer;
          rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
          child_member->value.Accept(writer);
          const std::string child_json(buffer.GetString(), buffer.GetLength());
          task_runner->PostDelayedTask(
              [child_json, cb]() { AppendJsonRootChild(child_json, cb); },
              fml::TimeDelta::FromMilliseconds(delay_ms));
          SKY_LOG(kInfo, kLogRuntime, "json page: append child in %d ms",
                  delay_ms);
        } else if (std::strcmp(kind, "remove") == 0 &&
                   cb.yg_connector_update_children != nullptr) {
          const int index = static_cast<int>(MemberNumber(op, "index", 0.0f));
          if (index < 0 ||
              index >= static_cast<int>(g_json_root_child_records.size())) {
            continue;
          }
          const intptr_t address = g_json_root_child_records[index].address;
          task_runner->PostDelayedTask(
              [address, cb]() { RemoveJsonRootChild(address, cb); },
              fml::TimeDelta::FromMilliseconds(delay_ms));
          SKY_LOG(kInfo, kLogRuntime, "json page: remove child in %d ms",
                  delay_ms);
        }
      }
    }
  }
}

}  // namespace

void CreateJsonPage(RuntimeHolder* holder, const char* descriptor) {
  g_json_active = true;
  const RuntimeCallbacks& callbacks = CallbacksOf(holder);
  JsonPageCallbacks cb;
  cb.new_yg_node = callbacks.new_yg_node;
  cb.new_yg_connector = callbacks.new_yg_connector;
  cb.new_text = callbacks.new_text;
  cb.new_text_span = callbacks.new_text_span;
  cb.new_decorated_box = callbacks.new_decorated_box;
  cb.new_opacity = callbacks.new_opacity;
  cb.new_clip_rrect = callbacks.new_clip_rrect;
  cb.new_linear_gradient = callbacks.new_linear_gradient;
  cb.new_box_shadow = callbacks.new_box_shadow;
  cb.yg_connector_update_children = callbacks.yg_connector_update_children;
  cb.mark_yg_node_needs_layout = callbacks.mark_yg_node_needs_layout;
  auto* createPageRoute = callbacks.create_page_route;
  auto* updateColor = callbacks.decorated_box_update_color;
  g_update_opacity = callbacks.opacity_update_opacity;
  g_update_border = callbacks.decorated_box_update_border;
  if (cb.new_yg_node == nullptr || cb.new_yg_connector == nullptr ||
      createPageRoute == nullptr || cb.new_text == nullptr ||
      cb.new_text_span == nullptr || cb.new_decorated_box == nullptr ||
      cb.new_opacity == nullptr || cb.new_clip_rrect == nullptr ||
      cb.new_linear_gradient == nullptr || cb.new_box_shadow == nullptr) {
    SKY_LOG(kWarning, kLogRuntime, "json page: callbacks not registered");
    return;
  }

  g_pending_color_updates.clear();
  g_pending_style_updates.clear();
  g_json_root_connector = nullptr;
  g_json_root_child_records.clear();

  std::string json;
  if (!ReadDescriptor(descriptor, &json)) {
    SKY_LOG(kWarning, kLogRuntime, "json page: cannot read %s", descriptor);
    return;
  }
  rapidjson::Document doc;
  doc.Parse(json.c_str());
  if (doc.HasParseError() || !doc.IsObject()) {
    SKY_LOG(kWarning, kLogRuntime, "json page: parse error at %zu",
            static_cast<size_t>(doc.GetErrorOffset()));
    return;
  }

  intptr_t next_address = kDemoChildAddressBase;
  BuiltJsonNode root =
      BuildJsonNode(doc, 0, kDemoRootAddress, cb, &next_address);
  if (root.widget == nullptr) {
    SKY_LOG(kWarning, kLogRuntime, "json page: build failed");
    return;
  }
  g_json_root = root.layout;
  g_json_next_address = next_address;

  static char page_url[] = "pages/json";
  static SkylinePageConfig config;
  config.backgroundColorContent = 0xFFFFFFFFu;
  config.pageUrl = page_url;
  Dart_Handle empty = Dart_NewStringFromCString("");

  SKY_LOG(kInfo, kLogRuntime, "json page -> CreatePageRoute");
  createPageRoute(0, DartIndex(RouteOpenType::kNavigateTo), 0, 0, 1, 1, 1, 0, 0,
                  0, 0, 0, empty, 1, 1, 0, 0, 0, 0, 0, 0, empty, empty,
                  Dart_Null(), root.widget, &config);
  SchedulePendingStyleUpdates();
  ScheduleColorUpdates(updateColor);
  ScheduleJsonOps(doc, cb);
}

// Lays the JSON page out at the viewport origin.
bool LayoutJsonPage(float width, float height) {
  if (!g_json_active) return false;
  LayoutJsonNode(g_json_root, 0.0f, 0.0f, width, height);
  return true;
}

}  // namespace appservice
