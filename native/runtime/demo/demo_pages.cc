// Synthetic Skyline pages selected by SKYLINE_STUB_PAGE (stripes, text, card)
// or a JSON descriptor (SKYLINE_STUB_PAGE / SKYLINE_STUB_PAGE_JSON).
// The descriptor page lives in demo_json_page.cc.
//
// Debug engines only: native/runtime/sources.txt lists this file under [demo],
// which the engine build compiles with SKYLINE_RUNTIME_DEMO=1 into the debug
// runtime.  The pages call the real `package:skyline` constructors directly:
//
//   CreatePageRoute
//     +- YGNode (root, yoga layout buffer)
//          +- DecoratedBox (solid #FF3366)
//
// and YogaCalculateLayout fills their 9-float metrics buffers.

#include "demo/demo_pages.hh"

#include "internal/skyline_runtime_module.hh"

namespace appservice {

std::unordered_map<intptr_t, float*> g_yoga_metrics;

namespace {

enum class DemoMode { kStripes, kText, kCard };
DemoMode g_demo_mode = DemoMode::kStripes;

// Layout model for the synthetic page: a vertical column of stripes.
struct DemoNode {
  intptr_t address;
  int index;  // 0 = root, 1..n = child stripes (top to bottom)
};
std::vector<DemoNode> g_demo_nodes;

}  // namespace

// Forward declaration: the text page builder follows.
void CreateTextPage(RuntimeHolder* holder);

void CreateStubPage(RuntimeHolder* holder, const char* stub_page) {
  const RuntimeCallbacks& cb = CallbacksOf(holder);
  auto* newDecoratedBox = cb.new_decorated_box;
  auto* newYGNode = cb.new_yg_node;
  auto* createPageRoute = cb.create_page_route;
  const char* descriptor = config::IsSet(config::kStubPageJson)
                               ? config::String(config::kStubPageJson).c_str()
                               : nullptr;
  if (descriptor == nullptr && stub_page != nullptr &&
      (stub_page[0] == '{' || stub_page[0] == '@')) {
    descriptor = stub_page;
  }
  if (descriptor != nullptr) {
    CreateJsonPage(holder, descriptor);
    return;
  }
  const char* mode = stub_page;
  if (mode != nullptr && std::strcmp(mode, "text") == 0) {
    g_demo_mode = DemoMode::kText;
    CreateTextPage(holder);
    return;
  }
  if (mode != nullptr && std::strcmp(mode, "card") == 0) {
    g_demo_mode = DemoMode::kCard;
    CreateTextPage(holder);
    return;
  }
  g_demo_mode = DemoMode::kStripes;

  auto* newYGConnector = CallbacksOf(holder).new_yg_connector;
  if (newYGConnector == nullptr) {
    SKY_LOG(kWarning, kLogRuntime, "demo page: NewYGConnector not registered");
    return;
  }

  Dart_Handle empty = Dart_NewStringFromCString("");
  constexpr int kChildCount = 3;
  const uint32_t colors[kChildCount] = {0xFFFF3366u, 0xFF33CC66u, 0xFF3366FFu};
  g_demo_nodes.clear();

  Dart_Handle children = Dart_NewList(kChildCount);
  if (Dart_IsError(children)) {
    ReportDartError("Dart_NewList", children);
    return;
  }

  for (int i = 0; i < kChildCount; i++) {
    const intptr_t child_address =
        kDemoChildAddressBase + i * kNodeAddressStride;
    Dart_Handle yoga_layout = Dart_NewTypedData(Dart_TypedData_kFloat32, 9);
    if (Dart_IsError(yoga_layout)) {
      ReportDartError("Dart_NewTypedData(child)", yoga_layout);
      return;
    }
    Dart_Handle decorated = newDecoratedBox(
        child_address, colors[i], 0.0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 0, 0,
        0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 0, 0,
        Dart_Null(), 0, 0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0.0, 0.0, 0, 0,
        Dart_Null(), 0, Dart_Null(), 0, nullptr, nullptr, nullptr, nullptr,
        Dart_Null());
    if (Dart_IsError(decorated)) {
      ReportDartError("NewDecoratedBox(child)", decorated);
      return;
    }

    Dart_Handle child_node =
        newYGNode(child_address, yoga_layout, 0, 0, 0, 0, 1, Dart_Null(), 0.0,
                  0.0, 0.0, 0.0, 1, 0, 0, Dart_Null(), Dart_Null(), decorated);
    if (Dart_IsError(child_node)) {
      ReportDartError("NewYGNode(child)", child_node);
      return;
    }
    Dart_Handle set_status = Dart_ListSetAt(children, i, child_node);
    if (Dart_IsError(set_status)) {
      ReportDartError("Dart_ListSetAt", set_status);
      return;
    }

    Dart_TypedData_Type type = Dart_TypedData_kInvalid;
    void* data = nullptr;
    intptr_t length = 0;
    Dart_Handle status =
        Dart_TypedDataAcquireData(yoga_layout, &type, &data, &length);
    if (!Dart_IsError(status) && type == Dart_TypedData_kFloat32 &&
        length == 9 && data != nullptr) {
      g_yoga_metrics[child_address] = static_cast<float*>(data);
      // AcquireData starts a VM "no callback" scope; release immediately.  The
      // YGNode keeps the Float32List alive and typed-data memory does not move.
      Dart_TypedDataReleaseData(yoga_layout);
    } else {
      SKY_LOG(kInfo, kLogRuntime, "demo page: bad child yoga buffer");
    }
    g_demo_nodes.push_back(DemoNode{child_address, i + 1});
  }

  Dart_Handle connector = newYGConnector(0, children);
  if (Dart_IsError(connector)) {
    ReportDartError("NewYGConnector", connector);
    return;
  }

  const intptr_t root_address = kDemoRootAddress;
  Dart_Handle root_layout = Dart_NewTypedData(Dart_TypedData_kFloat32, 9);
  if (Dart_IsError(root_layout)) {
    ReportDartError("Dart_NewTypedData(root)", root_layout);
    return;
  }
  Dart_Handle root =
      newYGNode(root_address, root_layout, 1, 0, 0, 0, 1, Dart_Null(), 0.0, 0.0,
                0.0, 0.0, 1, 0, 0, Dart_Null(), Dart_Null(), connector);
  if (Dart_IsError(root)) {
    ReportDartError("NewYGNode(root)", root);
    return;
  }
  {
    Dart_TypedData_Type type = Dart_TypedData_kInvalid;
    void* data = nullptr;
    intptr_t length = 0;
    Dart_Handle status =
        Dart_TypedDataAcquireData(root_layout, &type, &data, &length);
    if (!Dart_IsError(status) && type == Dart_TypedData_kFloat32 &&
        length == 9 && data != nullptr) {
      g_yoga_metrics[root_address] = static_cast<float*>(data);
      Dart_TypedDataReleaseData(root_layout);
    } else {
      SKY_LOG(kInfo, kLogRuntime, "demo page: bad root yoga buffer");
    }
  }
  g_demo_nodes.push_back(DemoNode{root_address, 0});

  static char page_url[] = "pages/index";
  static SkylinePageConfig config;
  config.backgroundColorContent = 0xFFFFFFFFu;
  config.pageUrl = page_url;

  SKY_LOG(kInfo, kLogRuntime, "demo page -> CreatePageRoute");
  createPageRoute(0, DartIndex(RouteOpenType::kNavigateTo), 0, 0, 1, 1, 1, 0, 0,
                  0, 0, 0, empty, 1, 1, 0, 0, 0, 0, 0, 0, empty, empty,
                  Dart_Null(), root, &config);
}

void CreateTextPage(RuntimeHolder* holder) {
  auto* newYGNode = CallbacksOf(holder).new_yg_node;
  auto* newYGConnector = CallbacksOf(holder).new_yg_connector;
  auto* createPageRoute = CallbacksOf(holder).create_page_route;
  auto* newText = CallbacksOf(holder).new_text;
  auto* newTextSpan = CallbacksOf(holder).new_text_span;
  auto* newDecoratedBox = CallbacksOf(holder).new_decorated_box;
  if (newYGNode == nullptr || newYGConnector == nullptr ||
      createPageRoute == nullptr || newText == nullptr ||
      newTextSpan == nullptr ||
      (g_demo_mode == DemoMode::kCard && newDecoratedBox == nullptr)) {
    SKY_LOG(kWarning, kLogRuntime, "text page: callbacks not registered");
    return;
  }

  g_demo_nodes.clear();
  Dart_Handle empty = Dart_NewStringFromCString("");
  Dart_Handle text_handle = Dart_NewStringFromCString("Skyline on Linux");
  Dart_Handle no_children = Dart_NewList(0);
  if (Dart_IsError(text_handle) || Dart_IsError(no_children)) {
    SKY_LOG(kWarning, kLogRuntime, "text page: cannot create strings");
    return;
  }

  const intptr_t text_node_address = kDemoTextAddress;
  const double nan = std::nan("");
  Dart_Handle span = newTextSpan(
      text_node_address, text_handle, 0xFF000000u, 0, 0, 0, 0, 0.0, nullptr, 0,
      32.0, 3 /* FontWeight.w400 */, 0 /* FontStyle.normal */, Dart_Null(), nan,
      nan, nan, 0 /* WordBreak.normal */, Dart_Null(), no_children);
  if (Dart_IsError(span)) {
    SKY_LOG(kWarning, kLogRuntime, "text page: NewTextSpan failed");
    return;
  }
  Dart_Handle spans = Dart_NewList(1);
  Dart_ListSetAt(spans, 0, span);
  Dart_Handle text_widget =
      newText(text_node_address, reinterpret_cast<void*>(&TextNoopMarkDirty),
              reinterpret_cast<void*>(&TextNoopCreateParagraph),
              0 /* TextAlign.left */, 1 /* TextDirection.ltr */, 0 /* clip */,
              1 /* softWrap */, 0 /* maxLines */, 0 /* userSelect */,
              0 /* selectOnGesture */, 0 /* enableNativeParagraph */, spans);
  if (Dart_IsError(text_widget)) {
    SKY_LOG(kWarning, kLogRuntime, "text page: NewText failed");
    return;
  }

  Dart_Handle node_child = text_widget;
  if (g_demo_mode == DemoMode::kCard) {
    node_child = newDecoratedBox(
        text_node_address, 0xFFF5F5F5u, 3.0, 3.0, 3.0, 3.0, 0xFF3366FFu,
        0xFF3366FFu, 0xFF3366FFu, 0xFF3366FFu, 1, 1, 1, 1, 16.0, 16.0, 16.0,
        16.0, 16.0, 16.0, 16.0, 16.0, 0, 0, 0, 0, 0, 0, 0, 0, Dart_Null(), 0, 0,
        0.0, 0.0, 0.0, 0.0, 0, 0, 0.0, 0.0, 0, 0, Dart_Null(), 0, Dart_Null(),
        0, nullptr, nullptr, nullptr, nullptr, text_widget);
    if (Dart_IsError(node_child)) {
      SKY_LOG(kWarning, kLogRuntime, "card page: NewDecoratedBox failed");
      return;
    }
  }

  Dart_Handle text_layout = Dart_NewTypedData(Dart_TypedData_kFloat32, 9);
  Dart_Handle text_node =
      newYGNode(text_node_address, text_layout, 0, 0, 0, 0, 1, Dart_Null(), 0.0,
                0.0, 0.0, 0.0, 1, 0, 0, Dart_Null(), Dart_Null(), node_child);
  if (Dart_IsError(text_node)) {
    SKY_LOG(kWarning, kLogRuntime, "text page: text YGNode failed");
    return;
  }
  {
    Dart_TypedData_Type type = Dart_TypedData_kInvalid;
    void* data = nullptr;
    intptr_t length = 0;
    Dart_Handle status =
        Dart_TypedDataAcquireData(text_layout, &type, &data, &length);
    if (!Dart_IsError(status) && type == Dart_TypedData_kFloat32 &&
        length == 9 && data != nullptr) {
      g_yoga_metrics[text_node_address] = static_cast<float*>(data);
      Dart_TypedDataReleaseData(text_layout);
    }
  }
  g_demo_nodes.push_back(DemoNode{text_node_address, 1});

  Dart_Handle children = Dart_NewList(1);
  Dart_ListSetAt(children, 0, text_node);
  Dart_Handle connector = newYGConnector(0, children);
  if (Dart_IsError(connector)) {
    SKY_LOG(kWarning, kLogRuntime, "text page: NewYGConnector failed");
    return;
  }

  const intptr_t root_address = kDemoRootAddress;
  Dart_Handle root_layout = Dart_NewTypedData(Dart_TypedData_kFloat32, 9);
  Dart_Handle root =
      newYGNode(root_address, root_layout, 1, 0, 0, 0, 1, Dart_Null(), 0.0, 0.0,
                0.0, 0.0, 1, 0, 0, Dart_Null(), Dart_Null(), connector);
  if (Dart_IsError(root)) {
    SKY_LOG(kWarning, kLogRuntime, "text page: root YGNode failed");
    return;
  }
  {
    Dart_TypedData_Type type = Dart_TypedData_kInvalid;
    void* data = nullptr;
    intptr_t length = 0;
    Dart_Handle status =
        Dart_TypedDataAcquireData(root_layout, &type, &data, &length);
    if (!Dart_IsError(status) && type == Dart_TypedData_kFloat32 &&
        length == 9 && data != nullptr) {
      g_yoga_metrics[root_address] = static_cast<float*>(data);
      Dart_TypedDataReleaseData(root_layout);
    }
  }
  g_demo_nodes.push_back(DemoNode{root_address, 0});

  static char page_url_text[] = "pages/text";
  static char page_url_card[] = "pages/card";
  static SkylinePageConfig config;
  config.backgroundColorContent = 0xFFFFFFFFu;
  config.pageUrl =
      g_demo_mode == DemoMode::kCard ? page_url_card : page_url_text;

  SKY_LOG(kInfo, kLogRuntime, "%s page -> CreatePageRoute",
          g_demo_mode == DemoMode::kCard ? "card" : "text");
  createPageRoute(0, DartIndex(RouteOpenType::kNavigateTo), 0, 0, 1, 1, 1, 0, 0,
                  0, 0, 0, empty, 1, 1, 0, 0, 0, 0, 0, 0, empty, empty,
                  Dart_Null(), root, &config);
}

// Lays out the synthetic page; recorded and live op pages write their layout
// buffers directly and only lay Hero shuttles out here.
SKYLINE_EXPORT extern "C" void YogaCalculateLayout(intptr_t nodeAddress,
                                                   double maxWidth,
                                                   double maxHeight) {
  LayoutHeroShuttle(nodeAddress, maxWidth, maxHeight);
  if (LayoutJsonPage(static_cast<float>(maxWidth),
                     static_cast<float>(maxHeight))) {
    return;
  }
  if (g_demo_nodes.empty()) {
    return;
  }
  const size_t child_count = g_demo_nodes.size() - 1;
  const float stripe_height = child_count == 0
                                  ? static_cast<float>(maxHeight)
                                  : static_cast<float>(maxHeight) / child_count;
  const float inset = 20.0f;
  const float text_width = static_cast<float>(maxWidth) - 2 * inset > 0
                               ? static_cast<float>(maxWidth) - 2 * inset
                               : 0.0f;
  const float text_height = static_cast<float>(maxHeight) - 2 * inset > 0
                                ? static_cast<float>(maxHeight) - 2 * inset
                                : 0.0f;
  for (const DemoNode& node : g_demo_nodes) {
    const auto found = g_yoga_metrics.find(node.address);
    if (found == g_yoga_metrics.end() || found->second == nullptr) {
      continue;
    }
    float* metrics = found->second;
    // [top, left, width, height, zIndex, isLayoutDirty, displayNone,
    //  marginBlock, marginInline] -- see package:skyline/widgets/yoga.dart.
    if (node.index == 0) {
      metrics[0] = 0.0f;
      metrics[1] = 0.0f;
      metrics[2] = static_cast<float>(maxWidth);
      metrics[3] = static_cast<float>(maxHeight);
    } else if (g_demo_mode == DemoMode::kText) {
      metrics[0] = inset;
      metrics[1] = inset;
      metrics[2] = text_width;
      metrics[3] = text_height;
    } else if (g_demo_mode == DemoMode::kCard) {
      constexpr float card_inset = 40.0f;
      const float card_width =
          static_cast<float>(maxWidth) - 2 * card_inset > 0
              ? static_cast<float>(maxWidth) - 2 * card_inset
              : 0.0f;
      const float card_height =
          static_cast<float>(maxHeight) - 2 * card_inset > 0
              ? static_cast<float>(maxHeight) - 2 * card_inset
              : 0.0f;
      metrics[0] = card_inset;
      metrics[1] = card_inset;
      metrics[2] = card_width;
      metrics[3] = card_height;
    } else {
      metrics[0] = static_cast<float>(node.index - 1) * stripe_height;
      metrics[1] = 0.0f;
      metrics[2] = static_cast<float>(maxWidth);
      metrics[3] = stripe_height;
    }
    metrics[4] = 0.0f;
    metrics[5] = 0.0f;
    metrics[6] = 0.0f;
    metrics[7] = 0.0f;
    metrics[8] = 0.0f;
  }
}
SKYLINE_FFI_CHECK(YogaCalculateLayout);

}  // namespace appservice
