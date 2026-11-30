// MeasureNode / LayoutNode: box-level measurement and the dispatch to the
// layout sub-algorithms (core/layout_*.cc), plus the builtin components whose
// size or placement Flutter dictates (list/grid builders, images, swiper).

#include "core/layout.hh"

#include "core/box.hh"
#include "core/css.hh"
#include "core/layout_internal.hh"
#include "core/text.hh"

namespace appservice {

namespace {

ImageSizeFn g_image_size = nullptr;

// The border-box width known before the content is measured; -1 when it
// depends on the content.
float InitialWidth(const DomNode* node, bool is_text, const std::string& text,
                   float avail_w, bool stretch_w) {
  const AppStyle& style = node->style;
  float width = -1.0f;
  if (style.width_percent >= 0.0f) {
    width = ResolvePercentExtent(avail_w, style.width_percent);
    if (width >= 0.0f) width += ContentBoxInset(style, true);
  } else if (style.width >= 0.0f) {
    width = DeclaredWidth(style);
  } else if (is_text) {
    const double intrinsic = TextIntrinsicWidth(text, style);
    // Block-level text stretches to the containing block width; that is what
    // makes white-space:normal wrap and nowrap + ellipsis clip inside the box.
    if (stretch_w && avail_w < kInf) {
      width = avail_w;
    } else {
      width = static_cast<float>(intrinsic) + BorderBoxExtra(style, true);
    }
  } else if (stretch_w && avail_w < kInf) {
    width = avail_w;
  }
  if (width >= 0.0f) width = ClampBoxWidth(style, width);
  return width;
}

// List/grid builders are slivers: Flutter positions their items, so measure
// the builder box from its declared child count instead of recursing into
// the (possibly huge) captured item table.
SizeF MeasureBuilder(DomNode* node, float width, bool stretch_w, float avail_w,
                     float avail_h) {
  const AppStyle& style = node->style;
  float height = style.height >= 0.0f ? DeclaredHeight(style) : -1.0f;
  if (height < 0.0f && style.height_percent >= 0.0f) {
    height = ResolvePercentExtent(avail_h, style.height_percent);
    if (height >= 0.0f) height += ContentBoxInset(style, false);
  }
  if (height < 0.0f) {
    int child_count = 0;
    double child_height = 0.0;
    if (const std::string* count = node->attrs.Find("child-count")) {
      child_count = std::atoi(count->c_str());
    }
    if (const std::string* item_height = node->attrs.Find("child-height")) {
      child_height = std::atof(item_height->c_str());
    }
    if (IsGridBuilderName(node->name)) {
      double cross = 1.0;
      if (const std::string* count = node->attrs.Find("cross-axis-count")) {
        cross = std::atof(count->c_str());
      }
      const int columns = static_cast<int>(cross > 0 ? cross : 1);
      const int rows = (child_count + columns - 1) / columns;
      height = static_cast<float>(rows * child_height);
    } else {
      height = static_cast<float>(child_count * child_height);
    }
    height += ContentBoxInset(style, false);
  }
  if (width < 0.0f) width = stretch_w ? avail_w : 0.0f;
  node->measured_w = width;
  node->measured_h = height;
  return SizeF{width, height};
}

// Images: `widthFix` preserves the intrinsic aspect ratio, so the height is
// derived from the decoded bitmap rather than the CSS box.  False when the
// image keeps its CSS box.
bool MeasureWidthFixImage(DomNode* node, float width, SizeF* size) {
  const AppStyle& style = node->style;
  int image_w = 0;
  int image_h = 0;
  const bool sized =
      g_image_size != nullptr && g_image_size(node, &image_w, &image_h);
  if (!(width >= 0.0f && ImageUsesWidthFix(node) && sized && image_w > 0)) {
    return false;
  }
  const double ratio =
      static_cast<double>(image_h) / static_cast<double>(image_w);
  const float content_width =
      std::max(0.0f, width - BorderBoxExtra(style, true));
  const float height =
      ClampBoxHeight(style, static_cast<float>(content_width * ratio) +
                                BorderBoxExtra(style, false));
  node->measured_w = width;
  node->measured_h = height;
  *size = SizeF{width, height};
  return true;
}

SizeF MeasureText(DomNode* node, const std::string& text, float width) {
  const AppStyle& style = node->style;
  const float content_w =
      width >= 0.0f ? width - BorderBoxExtra(style, true)
                    : static_cast<float>(TextIntrinsicWidth(text, style));
  const int lines = CountTextLines(text, content_w, style);
  const float height = ClampBoxHeight(
      style, style.height >= 0.0f
                 ? DeclaredHeight(style)
                 : static_cast<float>(lines * TextLineHeight(style)) +
                       BorderBoxExtra(style, false));
  if (width < 0.0f) width = content_w + BorderBoxExtra(style, true);
  node->measured_w = width;
  node->measured_h = height;
  return SizeF{width, height};
}

// Builtin swiper: each item is a full-size page; `current` selects which one
// sits at the viewport origin.  The parent clips the overflow.
void LayoutSwiper(const LayoutBox& box) {
  int current = 0;
  if (const std::string* value = box.node->attrs.Find("current")) {
    current = std::atoi(value->c_str());
  }
  if (current < 0) current = 0;
  int index = 0;
  for (DomNode* child : box.node->children) {
    if (child == nullptr || child->released || child->style.display_none) {
      continue;
    }
    const float offset = static_cast<float>(index - current) * box.content_w;
    MeasureNode(child, box.content_w, true, box.content_h, true);
    PlaceChild(box, child, box.content_x + offset, box.content_y, box.content_w,
               box.content_h);
    index += 1;
  }
}

}  // namespace

void SetImageSizeProvider(ImageSizeFn fn) { g_image_size = fn; }

bool ImageUsesWidthFix(const DomNode* node) {
  static const char* kKeys[] = {"mode", "object-fit"};
  for (const char* key : kKeys) {
    const std::string* value = node->attrs.Find(key);
    if (value != nullptr && *value == "widthFix") return true;
  }
  return false;
}

uint32_t LayoutDebugNodeId() {
  static const uint32_t debug_node_id =
      static_cast<uint32_t>(config::Int(config::kLayoutDebugId));
  return debug_node_id;
}

SizeF MeasureNode(DomNode* node, float avail_w, bool stretch_w, float avail_h,
                  bool stretch_h, float containing_w) {
  if (node->released || node->style.display_none) {
    node->measured_w = 0.0f;
    node->measured_h = 0.0f;
    return SizeF{0.0f, 0.0f};
  }
  const uint32_t debug_node_id = LayoutDebugNodeId();
  const bool debug_node = debug_node_id != 0 && node->id == debug_node_id;
  if (containing_w < 0.0f) containing_w = avail_w;
  ResolveBoxEdges(&node->style, containing_w);
  const AppStyle& style = node->style;

  const bool is_text = node->tag == "text";
  const std::string text = is_text ? NodeNormalizedText(node) : std::string();
  float width = InitialWidth(node, is_text, text, avail_w, stretch_w);
  if (IsListBuilderName(node->name) || IsGridBuilderName(node->name)) {
    return MeasureBuilder(node, width, stretch_w, avail_w, avail_h);
  }
  if (IsImageName(node->name)) {
    SizeF size;
    if (MeasureWidthFixImage(node, width, &size)) return size;
  }
  if (is_text) return MeasureText(node, text, width);

  const float content_avail_w =
      width >= 0.0f ? std::max(0.0f, width - BorderBoxExtra(style, true))
                    : avail_w;
  // Reads `width` when called: the second pass below sees the used width.
  auto measure_content = [&]() {
    return IsInlineFlowContainer(node)
               ? MeasureInlineContent(node, content_avail_w)
               : MeasureFlexContent(node, width, content_avail_w, avail_h);
  };

  const SizeF content = measure_content();
  const float extra_w = BorderBoxExtra(style, true);
  const float extra_h = BorderBoxExtra(style, false);
  if (width < 0.0f) width = ClampBoxWidth(style, content.w + extra_w);
  float height = -1.0f;
  if (style.height_percent >= 0.0f) {
    height = ResolvePercentExtent(avail_h, style.height_percent);
    if (height >= 0.0f) height += ContentBoxInset(style, false);
  } else if (style.height >= 0.0f) {
    height = DeclaredHeight(style);
  } else if (stretch_h && avail_h < kInf) {
    height = avail_h;
  }
  const bool width_definite =
      HasExplicitWidth(style) || (stretch_w && avail_w < kInf);
  const bool height_definite =
      HasExplicitHeight(style) || (stretch_h && avail_h < kInf);
  ApplyAspectRatio(style, width_definite, height_definite, &width, &height);
  if (height < 0.0f) {
    const SizeF remeasured = measure_content();
    height = ClampBoxHeight(style, remeasured.h + extra_h);
  }
  // A border box can never be smaller than its borders (and padding).  This
  // matters for CSS border triangles: `width:0;height:0;border:20px` is a
  // 40x40 box, not a zero-size one.
  if (width >= 0.0f && width < extra_w) width = extra_w;
  if (height >= 0.0f && height < extra_h) height = extra_h;

  node->measured_w = width;
  node->measured_h = height;
  if (debug_node) {
    SKY_LOG(kDebug, kLogOps,
            "measure #%u tag=%s children=%zu inline=%d flow=%zu "
            "avail=%.1fx%.1f stretch=%d,%d -> %.1fx%.1f content_h=%.1f",
            node->id, node->tag.c_str(), node->children.size(),
            IsInlineFlowContainer(node) ? 1 : 0,
            OrderedFlowChildren(node).size(), static_cast<double>(avail_w),
            static_cast<double>(avail_h), stretch_w ? 1 : 0, stretch_h ? 1 : 0,
            static_cast<double>(width), static_cast<double>(height),
            static_cast<double>(content.h));
  }
  return SizeF{width, height};
}

void PlaceChild(const LayoutBox& box, DomNode* child, float x, float y, float w,
                float h) {
  LayoutNode(child, x, y, w, h, *box.media, box.metrics, box.abs_x + x,
             box.abs_y + y, box.cb_abs_x, box.cb_abs_y, box.cb_w, box.cb_h);
}

// Collects the final rects instead of writing through cached typed-data
// pointers: Dart's GC may move typed data between API calls, so each buffer is
// acquired only for the duration of its own write.
//
// `abs_x`/`abs_y` are the node's border-box origin relative to the viewport.
// They let `position: fixed` resolve against the viewport of `media` instead
// of the parent's content box.
//
// `cb_*` describe the viewport-space containing block used by absolutely
// positioned descendants (the padding box of the nearest positioned ancestor,
// CSS 2.1 §10.1).  A negative width means "not established yet": the starting
// node becomes the containing block.
void LayoutNode(DomNode* node, float x, float y, float w, float h,
                const MediaEnvironment& media, std::vector<NodeMetric>* metrics,
                float abs_x, float abs_y, float cb_abs_x, float cb_abs_y,
                float cb_w, float cb_h) {
  node->abs_x = abs_x;
  node->abs_y = abs_y;
  const uint32_t debug_node_id = LayoutDebugNodeId();
  if (debug_node_id != 0 && node->id == debug_node_id) {
    SKY_LOG(kDebug, kLogOps,
            "layout #%u tag=%s -> x=%g y=%g w=%g h=%g measured=%gx%g", node->id,
            node->tag.c_str(), static_cast<double>(x), static_cast<double>(y),
            static_cast<double>(w), static_cast<double>(h),
            static_cast<double>(node->measured_w),
            static_cast<double>(node->measured_h));
  }
  // Keep the measured size in sync with the final laid-out box.  MeasureNode
  // reports intrinsic sizes, so flex-grown children (e.g. the album component
  // host with `height: 0; flex: 1`) would otherwise publish a zero rect and
  // the mirrored hit test could not descend into them.
  node->measured_w = w;
  node->measured_h = h;
  if (metrics != nullptr) {
    metrics->push_back(NodeMetric{node, x, y, w, h});
  }

  const AppStyle& style = node->style;
  // `position: relative` also establishes a containing block for its
  // absolutely positioned descendants even though it stays in flow.
  if (style.position != CssPosition::kStatic || cb_w < 0.0f) {
    cb_abs_x = abs_x + EffectiveBorderWidth(style, 3);
    cb_abs_y = abs_y + EffectiveBorderWidth(style, 0);
    cb_w = std::max(0.0f, w - EffectiveBorderWidth(style, 3) -
                              EffectiveBorderWidth(style, 1));
    cb_h = std::max(0.0f, h - EffectiveBorderWidth(style, 0) -
                              EffectiveBorderWidth(style, 2));
  }

  if (node->children.empty()) return;
  // Builders materialize items on demand; the Flutter sliver owns placement.
  if (IsListBuilderName(node->name) || IsGridBuilderName(node->name)) return;

  LayoutBox box;
  box.node = node;
  box.media = &media;
  box.metrics = metrics;
  box.abs_x = abs_x;
  box.abs_y = abs_y;
  box.cb_abs_x = cb_abs_x;
  box.cb_abs_y = cb_abs_y;
  box.cb_w = cb_w;
  box.cb_h = cb_h;
  box.content_x = EffectiveBorderWidth(style, 3) + style.padding[3];
  box.content_y = EffectiveBorderWidth(style, 0) + style.padding[0];
  box.content_w = std::max(0.0f, w - BorderBoxExtra(style, true));
  box.content_h = std::max(0.0f, h - BorderBoxExtra(style, false));

  // Swiper pages and grid-view items replace the in-flow layout, positioned
  // children included.
  if (IsSwiperNode(node)) {
    LayoutSwiper(box);
    return;
  }
  if (IsGridViewName(node->name)) {
    LayoutGridView(box);
    return;
  }
  if (IsInlineFlowContainer(node)) {
    LayoutInlineFlow(box);
  } else {
    LayoutFlex(box);
  }
  LayoutPositionedChildren(box);
}

}  // namespace appservice
