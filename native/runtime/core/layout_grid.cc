// `<grid-view>`: Flutter's SkylineGridView packs the items into masonry
// columns (each item goes to the shortest column) or aligned rows.

#include "core/box.hh"
#include "core/layout_internal.hh"

namespace appservice {

// `<grid-view>` column count.  Flutter's `SkylineGridView` uses a fixed
// `crossAxisCount` unless `maxCrossAxisExtent` is set, in which case
// SliverSimpleGridDelegateWithMaxCrossAxisExtent selects
// `ceil(crossExtent / (maxExtent + spacing))`.
int GridColumnCount(const DomNode* node, float cross_extent) {
  const double max_extent = node->attrs.Number("max-cross-axis-extent", 0.0);
  if (max_extent > 0.0 && cross_extent > 0.0f) {
    const double stride = max_extent + GridCrossGap(node);
    if (stride > 0.0) {
      return std::max(1, static_cast<int>(std::ceil(
                             static_cast<double>(cross_extent) / stride)));
    }
  }
  return std::max(
      1, static_cast<int>(node->attrs.Number("cross-axis-count", 2.0)));
}

float GridSlotWidth(const DomNode* node, int columns) {
  const float content_w = ContentBoxWidth(node);
  if (columns <= 0 || content_w <= 0.0f) {
    return std::max(0.0f, node->measured_w);
  }
  const float gap = static_cast<float>(GridCrossGap(node));
  const float slot = (content_w - gap * static_cast<float>(columns - 1)) /
                     static_cast<float>(columns);
  return slot > 0.0f ? slot : node->measured_w;
}

// The page-wide pass must publish the same per-item rects as the Flutter
// grid, otherwise every card is stacked in a single column at x≈0 and the
// mirrored hit test never reaches the right-hand column.
void LayoutGridView(const LayoutBox& box) {
  DomNode* node = box.node;
  std::vector<DomNode*> items;
  CollectListItems(node, &items);
  if (items.empty()) return;
  const bool masonry = GridIsMasonry(node);
  const int columns = GridColumnCount(node, box.content_w);
  const float cross_gap = static_cast<float>(GridCrossGap(node));
  const float main_gap = static_cast<float>(GridMainGap(node));
  const float slot_w = GridSlotWidth(node, columns);
  std::vector<int> item_column(items.size(), 0);
  std::vector<float> item_main(items.size(), 0.0f);
  std::vector<float> item_height(items.size(), 0.0f);
  for (size_t i = 0; i < items.size(); i++) {
    MeasureNode(items[i], slot_w, true, kInf, false);
    item_height[i] = items[i]->measured_h;
  }
  if (masonry) {
    std::vector<float> column_main(static_cast<size_t>(columns), 0.0f);
    for (size_t i = 0; i < items.size(); i++) {
      // Smallest column, first index wins ties
      // (findSmallestIndexWithMinimumValue).
      int best = 0;
      for (int c = 1; c < columns; c++) {
        if (column_main[static_cast<size_t>(c)] <
            column_main[static_cast<size_t>(best)]) {
          best = c;
        }
      }
      item_column[i] = best;
      item_main[i] = column_main[static_cast<size_t>(best)];
      column_main[static_cast<size_t>(best)] =
          item_main[i] + item_height[i] + main_gap;
    }
  } else {
    float row_main = 0.0f;
    for (size_t start = 0; start < items.size();
         start += static_cast<size_t>(columns)) {
      const size_t end =
          std::min(items.size(), start + static_cast<size_t>(columns));
      float row_height = 0.0f;
      for (size_t i = start; i < end; i++) {
        row_height = std::max(row_height, item_height[i]);
      }
      for (size_t i = start; i < end; i++) {
        item_column[i] = static_cast<int>(i - start);
        item_main[i] = row_main;
      }
      row_main += row_height + main_gap;
    }
  }
  for (size_t i = 0; i < items.size(); i++) {
    DomNode* item = items[i];
    const float item_x = box.content_x + static_cast<float>(item_column[i]) *
                                             (slot_w + cross_gap);
    const float item_y = box.content_y + item_main[i];
    // Item widths/heights were measured above with the slot width; keep the
    // absolute coordinates so descendants publish matching rects.
    PlaceChild(box, item, item_x, item_y, item->measured_w, item->measured_h);
  }
}

}  // namespace appservice
