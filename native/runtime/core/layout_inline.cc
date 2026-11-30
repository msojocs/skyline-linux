// Inline formatting: block containers whose in-flow children are all
// inline-level boxes wrap them into line boxes (IsInlineFlowContainer).

#include "core/box.hh"
#include "core/layout_internal.hh"

namespace appservice {

SizeF MeasureInlineContent(DomNode* node, float content_avail_w) {
  float line_main = 0.0f;
  float line_cross = 0.0f;
  float max_line_main = 0.0f;
  float total_cross = 0.0f;
  for (DomNode* child : OrderedFlowChildren(node)) {
    if (child == nullptr) continue;
    const SizeF measured =
        MeasureNode(child, content_avail_w, false, kInf, false);
    const float outer_main =
        measured.w + child->style.margin[1] + child->style.margin[3];
    const float outer_cross =
        measured.h + child->style.margin[0] + child->style.margin[2];
    if (line_main > 0.0f && content_avail_w < kInf &&
        line_main + outer_main > content_avail_w + 0.01f) {
      max_line_main = std::max(max_line_main, line_main);
      total_cross += line_cross;
      line_main = 0.0f;
      line_cross = 0.0f;
    }
    line_main += outer_main;
    line_cross = std::max(line_cross, outer_cross);
  }
  max_line_main = std::max(max_line_main, line_main);
  total_cross += line_cross;
  return SizeF{max_line_main, total_cross};
}

void LayoutInlineFlow(const LayoutBox& box) {
  struct InlineItem {
    DomNode* node = nullptr;
    float x = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float margin_top = 0.0f;
    float margin_bottom = 0.0f;
  };
  const AppStyle& style = box.node->style;
  const float content_x = box.content_x;
  const float content_w = box.content_w;
  std::vector<InlineItem> line;
  float cursor_x = content_x;
  float line_top = box.content_y;
  float line_height = 0.0f;
  auto flush_line = [&]() {
    // text-align positions each line's inline boxes inside the container.
    const float line_width = cursor_x - content_x;
    float align_offset = 0.0f;
    if (content_w < kInf && line_width < content_w) {
      if (style.text_align == 2) {
        align_offset = (content_w - line_width) / 2.0f;
      } else if (style.text_align == 1) {
        align_offset = content_w - line_width;
      }
    }
    for (const InlineItem& item : line) {
      // inline-block boxes align their bottom margin edge with the line
      // bottom (baseline for the common no-text case).
      const float offset =
          line_height - (item.h + item.margin_top + item.margin_bottom);
      const float child_x = item.x + align_offset;
      const float child_y = line_top + item.margin_top + offset;
      PlaceChild(box, item.node, child_x, child_y, item.w, item.h);
    }
    line_top += line_height;
    line_height = 0.0f;
    cursor_x = content_x;
    line.clear();
  };
  for (DomNode* child : OrderedFlowChildren(box.node)) {
    const SizeF measured = MeasureNode(child, content_w, false, kInf, false);
    const float margin_left = child->style.margin[3];
    const float margin_right = child->style.margin[1];
    const float margin_top = child->style.margin[0];
    const float margin_bottom = child->style.margin[2];
    const float outer_w = measured.w + margin_left + margin_right;
    const float outer_h = measured.h + margin_top + margin_bottom;
    if (!line.empty() && content_w < kInf &&
        cursor_x - content_x + outer_w > content_w + 0.01f) {
      flush_line();
    }
    line.push_back({child, cursor_x + margin_left, measured.w, measured.h,
                    margin_top, margin_bottom});
    line_height = std::max(line_height, outer_h);
    cursor_x += outer_w;
  }
  flush_line();
}

}  // namespace appservice
