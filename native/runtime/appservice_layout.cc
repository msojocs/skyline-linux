// Layout buffers: writes the computed rects into the YGNode buffers, keeps
// sliver-hosted subtrees origin-relative and lays Hero shuttles out.

#include <algorithm>
#include <cmath>
#include <utility>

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

// ListWheel positions items at `itemExtent` steps and lays each one out as a
// root YGNode within the indicator height: an auto or percentage height
// resolves against the slot, a declared height is kept and overflows it (the
// item is top-aligned in its slot, like the official engine).  An auto width
// fills the column less the horizontal margins.
void MeasurePickerRow(DomNode* row) {
  const DomNode* column = row->parent;
  const double indicator_height = column->attrs.Number("indicator-height", 34.0);
  const float avail_w = column->measured_w - row->style.margin[1] -
                        row->style.margin[3];
  MeasureNode(row, avail_w > 0.0f ? avail_w : 0.0f, true,
              static_cast<float>(indicator_height), true);
}

namespace {

// Re-lays a sliver root out at the origin and restores its margins.  Picker
// rows are measured in their wheel slot again: the page pass stacked them as
// a flex column.
void RestoreSliverRoot(DomNode* node, const MediaEnvironment& media) {
  if (IsPickerViewColumnNode(node->parent)) MeasurePickerRow(node);
  std::vector<NodeMetric> metrics;
  LayoutNode(node, 0.0f, 0.0f, node->measured_w, node->measured_h, media,
             &metrics, node->abs_x, node->abs_y);
  WriteLayoutMetrics(metrics);
  ApplySliverMargins(node);
}

// The geometry LayoutNode writes into the DOM nodes it lays out.
struct NodeGeometry {
  DomNode* node;
  float measured_w;
  float measured_h;
  float abs_x;
  float abs_y;
};

void SaveGeometry(DomNode* node, std::vector<NodeGeometry>* out) {
  out->push_back(NodeGeometry{node, node->measured_w, node->measured_h,
                              node->abs_x, node->abs_y});
  for (DomNode* child : node->children) SaveGeometry(child, out);
}

}  // namespace

void RestoreSliverLayoutMetrics() {
  if (g_page == nullptr) return;
  const MediaEnvironment media = SharedMedia();
  // A root's layout rewrites the buffers of the roots nested in it (the rows
  // of a picker in a scroll-view item), so restore outer roots first; the
  // node map's order is arbitrary.
  std::vector<std::pair<int, DomNode*>> roots;
  for (auto& entry : g_page->nodes) {
    DomNode* node = entry.second;
    if (node == nullptr || node->released || !node->sliver_layout) continue;
    if (node->parent != nullptr && node->parent->sliver_layout) continue;
    int depth = 0;
    for (const DomNode* p = node->parent; p != nullptr; p = p->parent) depth++;
    roots.emplace_back(depth, node);
  }
  std::sort(roots.begin(), roots.end(),
            [](const std::pair<int, DomNode*>& a,
               const std::pair<int, DomNode*>& b) {
              return a.first != b.first ? a.first < b.first
                                        : a.second->id < b.second->id;
            });
  for (const auto& root : roots) RestoreSliverRoot(root.second, media);
}

// A structural rebuild re-derives the sliver roots while building widgets.
void ClearSliverLayoutMarks() {
  if (g_page == nullptr) return;
  for (auto& entry : g_page->nodes) {
    if (entry.second != nullptr) entry.second->sliver_layout = false;
  }
}

// A Hero flight lays the shuttle (the share-element's content, see WrapHero)
// out at the tweened rect.  The share-element's children are root YGNodes, so
// each asks for its layout at that size: re-run the share-element's layout
// there and write its subtree's buffers, but keep the DOM geometry (selector
// queries, the mirrored hit test) at the page layout.  As in Yoga, fixed-size
// content keeps its size and percentages follow the shuttle.  When the
// content is laid out at the page size again, the page layout is written back.
void LayoutHeroShuttle(intptr_t address, double max_w, double max_h) {
  if (g_page == nullptr || !std::isfinite(max_w) || !std::isfinite(max_h)) {
    return;
  }
  DomNode* child = FindNode(NodeIdAt(address));
  if (child == nullptr || child->released) return;
  DomNode* share = child->parent;
  if (!IsShareElementNode(share)) return;
  float w = static_cast<float>(max_w);
  float h = static_cast<float>(max_h);
  if (std::fabs(w - share->measured_w) < 0.5f &&
      std::fabs(h - share->measured_h) < 0.5f) {
    if (g_page->shuttle_layouts.erase(share->id) == 0) return;
    w = share->measured_w;
    h = share->measured_h;
  } else {
    g_page->shuttle_layouts.insert(share->id);
  }
  DartApiScope scope;
  std::vector<NodeGeometry> geometry;
  SaveGeometry(share, &geometry);
  const MediaEnvironment media = SharedMedia();
  std::vector<NodeMetric> metrics;
  LayoutNode(share, 0.0f, 0.0f, w, h, media, &metrics, share->abs_x,
             share->abs_y);
  // The share-element's own buffer keeps its page rect: the Hero placeholder
  // in the page reads it.
  metrics.erase(metrics.begin());
  WriteLayoutMetrics(metrics);
  for (const NodeMetric& metric : metrics) {
    DomNode* node = metric.node;
    if (node->sliver_layout &&
        (node->parent == nullptr || !node->parent->sliver_layout)) {
      RestoreSliverRoot(node, media);
    }
  }
  for (const NodeGeometry& saved : geometry) {
    saved.node->measured_w = saved.measured_w;
    saved.node->measured_h = saved.measured_h;
    saved.node->abs_x = saved.abs_x;
    saved.node->abs_y = saved.abs_y;
  }
  SKY_LOG(kDebug, kLogRuntime, "hero shuttle #%u layout %gx%g", share->id,
          static_cast<double>(w), static_cast<double>(h));
}

}  // namespace appservice
