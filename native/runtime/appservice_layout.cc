// Layout buffers: writes the computed rects into the YGNode buffers and keeps
// sliver-hosted subtrees origin-relative.

#include "internal/skyline_runtime_module.hh"

namespace appservice {

void WriteLayoutMetrics(const std::vector<NodeMetric>& metrics) {
  for (const NodeMetric& metric : metrics) {
    if (metric.node == nullptr ||
        HandlesOf(metric.node).layout_buffer_p == nullptr) {
      continue;
    }
    Dart_Handle buffer =
        Dart_HandleFromPersistent(HandlesOf(metric.node).layout_buffer_p);
    Dart_TypedData_Type type = Dart_TypedData_kInvalid;
    void* data = nullptr;
    intptr_t length = 0;
    Dart_Handle status =
        Dart_TypedDataAcquireData(buffer, &type, &data, &length);
    if (!Dart_IsError(status) && type == Dart_TypedData_kFloat32 &&
        length == 9 && data != nullptr) {
      float* values = static_cast<float*>(data);
      values[0] = metric.y;
      values[1] = metric.x;
      values[2] = metric.w;
      values[3] = metric.h;
      values[4] = static_cast<float>(metric.node->style.z_index);
      for (int i = 5; i < 9; i++) values[i] = 0.0f;
      Dart_TypedDataReleaseData(buffer);
    }
  }
}

// Flutter places slivers itself, so a sliver child's YGNode buffer must hold
// positions relative to the sliver origin.  The page-wide pass stores them
// relative to the enclosing box; replaying that buffer inside a sliver makes
// YGNodeRenderObject.paint add the offset a second time (a header after a
// 166 px block painted at 332 px).  Re-run the subtree's layout at the origin
// before handing it to NewStickySection / NewScrollView.
void ResetNodeLayoutToOrigin(DomNode* node) {
  if (node == nullptr) return;
  node->sliver_layout = true;
  std::vector<NodeMetric> metrics;
  // Keep the window-absolute origin: only the YGNode paint/hit buffers must be
  // sliver-relative, while selector queries need viewport coordinates.
  LayoutNode(node, 0.0f, 0.0f, node->measured_w, node->measured_h,
             SharedMedia(), &metrics, node->abs_x, node->abs_y);
  WriteLayoutMetrics(metrics);
}

// Restores origin-relative buffers for every sliver-hosted subtree after a
// page-wide LayoutNode/WriteLayoutMetrics pass (targeted updates, animations).
// Scroll-view children are Flutter slivers: the sliver positions them by their
// widget size and ignores the layout offsets.  Restore the vertical margins in
// the root YGNode's layout buffer so each child reserves `margin-top` above and
// `margin-bottom` below its content (otherwise the list extent is short and the
// last rows cannot scroll fully into view).
void ApplySliverMargins(DomNode* node) {
  if (node == nullptr || HandlesOf(node).layout_buffer_p == nullptr) return;
  const AppStyle& style = node->style;
  const float margin_top = style.margin[0];
  const float margin_bottom = style.margin[2];
  const float margin_left = style.margin[3];
  const float margin_right = style.margin[1];
  if (margin_top == 0.0f && margin_bottom == 0.0f && margin_left == 0.0f &&
      margin_right == 0.0f) {
    return;
  }
  Dart_Handle buffer =
      Dart_HandleFromPersistent(HandlesOf(node).layout_buffer_p);
  if (buffer == nullptr || Dart_IsError(buffer) || Dart_IsNull(buffer)) return;
  Dart_TypedData_Type type = Dart_TypedData_kInvalid;
  void* data = nullptr;
  intptr_t length = 0;
  if (Dart_IsError(Dart_TypedDataAcquireData(buffer, &type, &data, &length))) {
    return;
  }
  if (type == Dart_TypedData_kFloat32 && length >= 9 && data != nullptr) {
    float* values = static_cast<float*>(data);
    values[0] = margin_top;                  // paint y offset
    values[1] = margin_left;                 // paint x offset
    values[7] = margin_top + margin_bottom;  // root size margin block
    values[8] = margin_left + margin_right;  // root size margin inline
  }
  Dart_TypedDataReleaseData(buffer);
}

void RestoreSliverLayoutMetrics() {
  if (g_page == nullptr) return;
  const MediaEnvironment media = SharedMedia();
  for (auto& entry : g_page->nodes) {
    DomNode* node = entry.second;
    if (node == nullptr || node->released || !node->sliver_layout) continue;
    if (node->parent != nullptr && node->parent->sliver_layout) continue;
    std::vector<NodeMetric> metrics;
    LayoutNode(node, 0.0f, 0.0f, node->measured_w, node->measured_h, media,
               &metrics, node->abs_x, node->abs_y);
    WriteLayoutMetrics(metrics);
    ApplySliverMargins(node);
  }
}

// A structural rebuild re-derives the sliver roots while building widgets.
void ClearSliverLayoutMarks() {
  if (g_page == nullptr) return;
  for (auto& entry : g_page->nodes) {
    if (entry.second != nullptr) entry.second->sliver_layout = false;
  }
}

}  // namespace appservice
