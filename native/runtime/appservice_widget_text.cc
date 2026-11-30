// Text and input content: NewText / NewTextSpan runs, the SkylineInput state
// widget, and the WidgetBuilders for `text` and the builtin `<input>`.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_widget_builders.hh"

namespace appservice {

// -- text widgets ------------------------------------------------------------

// No-op native callbacks passed to NewText.  They are only invoked when the
// text needs a dirty notification / native paragraph; neither affects the
// Flutter-rendered text path (enableNativeParagraph=false).
extern "C" void TextNoopMarkDirty(intptr_t /*ptr*/) {}
extern "C" void TextNoopCreateParagraph(intptr_t /*ptr*/,
                                        Dart_Handle /*paragraph*/,
                                        float /*maxWidth*/,
                                        uint8_t /*isDryLayout*/) {}

// True when the (whitespace-normalized) run consists only of emoji
// codepoints, ZWJ/skin-tone/keycap modifiers and spaces.  The FFI has no
// primary `fontFamily` argument, so emoji-only runs get a marker-prefixed
// color-emoji family that app_compat/ffi-registry.patch turns into
// TextStyle.fontFamily (the SkParagraph FontCollection patch lets that family
// win over DejaVu's monochrome U+2764).  Mixed text keeps the previous
// default-font behaviour.
bool IsEmojiOnlyText(const char* value) {
  if (value == nullptr || *value == '\0') return false;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(value);
  bool saw_emoji = false;
  while (*p != 0) {
    uint32_t codepoint = *p;
    if (codepoint < 0x80) {
      ++p;
      if (codepoint == ' ' || codepoint == '\t' || codepoint == '\n' ||
          codepoint == '\r') {
        continue;
      }
      return false;
    }
    size_t length = 0;
    if ((codepoint & 0xE0) == 0xC0) {
      length = 2;
      codepoint &= 0x1Fu;
    } else if ((codepoint & 0xF0) == 0xE0) {
      length = 3;
      codepoint &= 0x0Fu;
    } else if ((codepoint & 0xF8) == 0xF0) {
      length = 4;
      codepoint &= 0x07u;
    } else {
      return false;
    }
    for (size_t i = 1; i < length; ++i) {
      if ((p[i] & 0xC0) != 0x80) return false;
      codepoint = (codepoint << 6) | (p[i] & 0x3Fu);
    }
    p += length;
    const bool emoji =
        (codepoint >= 0x00A9 && codepoint <= 0x00AE) || codepoint == 0x203C ||
        codepoint == 0x2049 || codepoint == 0x2122 || codepoint == 0x2139 ||
        (codepoint >= 0x2190 && codepoint <= 0x21FF) ||
        (codepoint >= 0x2300 && codepoint <= 0x23FF) ||
        (codepoint >= 0x25A0 && codepoint <= 0x25FF) ||
        (codepoint >= 0x2600 && codepoint <= 0x27BF) ||
        (codepoint >= 0x2900 && codepoint <= 0x297F) ||
        (codepoint >= 0x2B00 && codepoint <= 0x2BFF) || codepoint == 0x3030 ||
        codepoint == 0x303D || codepoint == 0x3297 || codepoint == 0x3299 ||
        codepoint == 0x200D || codepoint == 0x20E3 || codepoint == 0xFE0E ||
        codepoint == 0xFE0F || (codepoint >= 0x1F000 && codepoint <= 0x1FAFF) ||
        (codepoint >= 0x1F1E6 && codepoint <= 0x1F1FF) ||
        (codepoint >= 0x1F3FB && codepoint <= 0x1F3FF);
    if (!emoji) return false;
    saw_emoji = true;
  }
  return saw_emoji;
}

// Public engines do not apply the private TextStyle flags, but they do honour
// the public `fontFamilyFallback` list.  The CSS families come first (the
// first is the preferred family); common CJK/system families follow so
// Chinese text does not fall back to tofu when the host has them.
std::vector<std::string> TextFontFamilies(
    const char* text, const std::vector<std::string>& css_families) {
  static const char* kFallbackFamilies[] = {
      "Noto Sans CJK SC", "Noto Sans CJK", "Noto Sans", "DejaVu Sans"};
  std::vector<std::string> families;
  // A leading U+0001 marks a primary family (the FFI has no fontFamily
  // argument); app_compat/ffi-registry.patch strips the marker into
  // TextStyle's fontFamily and keeps the rest as the fallback chain.
  if (IsEmojiOnlyText(text)) {
    families.push_back(std::string(1, '\x01') + "Noto Color Emoji");
  }
  for (const std::string& family : css_families) {
    if (family.empty()) continue;
    if (std::find(families.begin(), families.end(), family) ==
        families.end()) {
      families.push_back(family);
    }
  }
  for (const char* family : kFallbackFamilies) {
    if (std::find(families.begin(), families.end(), family) ==
        families.end()) {
      families.push_back(family);
    }
  }
  return families;
}

Dart_Handle CreateTextWidget(NewTextFn newText, NewTextSpanFn newTextSpan,
                             intptr_t address, const char* value,
                             double fontSize, uint32_t color, int fontWeight,
                             int fontStyle, double letterSpacing,
                             double lineHeight, int textAlign, int maxLines,
                             int overflow, bool softWrap, bool userSelect,
                             const std::vector<std::string>& fontFamilies,
                             Dart_Handle* out_span) {
  Dart_Handle text_handle = Dart_NewStringFromCString(value);
  Dart_Handle no_children = Dart_NewList(0);
  if (Dart_IsError(text_handle) || Dart_IsError(no_children)) {
    return Dart_IsError(text_handle) ? text_handle : no_children;
  }
  Dart_Handle fallback = Dart_Null();
  {
    const std::vector<std::string> families =
        TextFontFamilies(value, fontFamilies);
    Dart_Handle list = Dart_NewList(static_cast<intptr_t>(families.size()));
    if (!Dart_IsError(list)) {
      for (size_t i = 0; i < families.size(); i++) {
        Dart_Handle family = Dart_NewStringFromCString(families[i].c_str());
        if (!Dart_IsError(family)) {
          Dart_ListSetAt(list, static_cast<intptr_t>(i), family);
        }
      }
      fallback = list;
    }
  }
  const double nan = std::nan("");
  Dart_Handle span = newTextSpan(
      address, text_handle, color, 0, 0, 0, 0, 0.0, nullptr, 0, fontSize,
      static_cast<uint8_t>(fontWeight), static_cast<uint8_t>(fontStyle),
      fallback, std::isnan(lineHeight) ? nan : lineHeight,
      std::isnan(letterSpacing) ? nan : letterSpacing, nan,
      // Skyline's default WordBreak is breakAll (the official engine breaks
      // long English words at the character that overflows).
      1, Dart_Null(), no_children);
  if (Dart_IsError(span)) {
    return span;
  }
  if (out_span != nullptr) *out_span = span;
  Dart_Handle spans = Dart_NewList(1);
  Dart_ListSetAt(spans, 0, span);
  return newText(address, reinterpret_cast<void*>(&TextNoopMarkDirty),
                 reinterpret_cast<void*>(&TextNoopCreateParagraph),
                 static_cast<uint8_t>(textAlign), 1 /* ltr */,
                 static_cast<uint8_t>(overflow), softWrap ? 1 : 0,
                 static_cast<uint32_t>(maxLines), userSelect ? 1 : 0,
                 userSelect ? 1 : 0, 0 /* Flutter text */, spans);
}

// -- native input handle -----------------------------------------------------
//
// The replay renders text nodes directly, but the real SkylineInput widget is
// still created (off-tree) so the native Input* callbacks have a valid Dart
// handle.  This is what makes InputHoldKeyboard / InputCursor /
// InputSelectionStart/End observable instead of log-only.
void InputNoopMarkDirty(intptr_t) {}
void InputNoopOnInput(intptr_t, Dart_Handle, uint32_t, uint32_t) {}
void InputNoopOnFocus(intptr_t, Dart_Handle, uint32_t) {}
void InputNoopOnBlur(intptr_t, Dart_Handle, Dart_Handle, Dart_Handle) {}
void InputNoopOnLineChange(intptr_t, uint32_t, uint32_t, uint32_t) {}
void InputNoopOnConfirm(intptr_t, Dart_Handle) {}
void InputNoopOnKeyboardHeightChange(intptr_t, uint32_t, uint32_t) {}
void InputNoopOnSelectionChange(intptr_t, uint32_t, uint32_t) {}
void InputNoopOnComposition(intptr_t, Dart_Handle) {}
void InputNoopOnPageBottomPaddingChange(intptr_t, double) {}

Dart_Handle CreateInputStateWidget(NewInputFn newInput, DomNode* node) {
  if (newInput == nullptr || node == nullptr) return nullptr;
  // The builtin input forwards its resolved props as camelCase attributes on
  // the `native-input` element (`placeholder`, `cursorColor`, `maxlength`,
  // ...).
  std::string value_text = node->text;
  if (value_text.empty()) value_text = node->attrs.Text("value", "");
  const std::string type_text = node->attrs.Text("type", "text");
  Dart_Handle value = Dart_NewStringFromCString(value_text.c_str());
  Dart_Handle type = Dart_NewStringFromCString(type_text.c_str());
  const std::string placeholder_text = node->attrs.Text("placeholder", "");
  Dart_Handle placeholder = Dart_NewStringFromCString(placeholder_text.c_str());
  const std::string confirm_text = node->attrs.Text("confirm-type", "done");
  Dart_Handle confirm = Dart_NewStringFromCString(confirm_text.c_str());
  if (Dart_IsError(value) || Dart_IsError(type) || Dart_IsError(placeholder) ||
      Dart_IsError(confirm)) {
    return nullptr;
  }
  const AppStyle& style = node->style;
  const double line_height = style.line_height > 0.0
                                 ? style.line_height / style.font_size
                                 : style.line_height_factor;
  const double letter_spacing =
      std::isnan(style.letter_spacing) ? std::nan("") : style.letter_spacing;
  const uint8_t focus =
      g_page != nullptr && g_page->input.focused_input_id == node->id ? 1 : 0;
  const double placeholder_font_size =
      node->attrs.Number("placeholder-font-size", style.font_size);
  const uint32_t placeholder_color = ParseColorString(
      node->attrs.Text("placeholder-color", "").c_str(), 0xFF808080u);
  const uint32_t cursor_color = ParseColorString(
      node->attrs.Text("cursor-color", "").c_str(), 0xFF000000u);
  const int32_t max_length =
      static_cast<int32_t>(node->attrs.Number("maxlength", 140.0));
  return newInput(
      node->address, reinterpret_cast<void*>(&InputNoopMarkDirty), 1, node->id,
      0 /* multiLine */, value, type,
      node->attrs.Bool("password", false) ? 1 : 0, placeholder,
      placeholder_font_size, static_cast<uint8_t>(style.font_weight),
      placeholder_color,
      node->attrs.Bool("disabled", false) || node->attrs.Bool("disable", false)
          ? 1
          : 0,
      max_length,
      static_cast<int32_t>(node->attrs.Number("cursor-spacing", 0.0)),
      cursor_color, focus, node->attrs.Bool("auto-height", false) ? 1 : 0,
      confirm, node->attrs.Bool("confirm-hold", false) ? 1 : 0,
      InputOf(node).cursor, InputOf(node).selection_start,
      InputOf(node).selection_end,
      node->attrs.Bool("show-confirm-bar", false) ? 1 : 0,
      node->attrs.Bool("adjust-position", true) ? 1 : 0,
      InputOf(node).hold_keyboard ? 1 : 0,
      static_cast<uint8_t>(style.text_align), style.color,
      0 /* backgroundColor */, 0 /* textDecoration */,
      0 /* textDecorationStyle */, 0u /* decorationColor */,
      0.0 /* decorationThickness */, nullptr, 0, style.font_size, line_height,
      static_cast<uint8_t>(style.font_weight),
      static_cast<uint8_t>(style.font_style), Dart_Null(), letter_spacing,
      std::nan(""), Dart_Null(), reinterpret_cast<void*>(&InputNoopOnInput),
      reinterpret_cast<void*>(&InputNoopOnFocus),
      reinterpret_cast<void*>(&InputNoopOnBlur),
      reinterpret_cast<void*>(&InputNoopOnLineChange),
      reinterpret_cast<void*>(&InputNoopOnConfirm),
      reinterpret_cast<void*>(&InputNoopOnKeyboardHeightChange),
      reinterpret_cast<void*>(&InputNoopOnSelectionChange),
      reinterpret_cast<void*>(&InputNoopOnComposition),
      reinterpret_cast<void*>(&InputNoopOnComposition),
      reinterpret_cast<void*>(&InputNoopOnComposition),
      reinterpret_cast<void*>(&InputNoopOnComposition),
      reinterpret_cast<void*>(&InputNoopOnPageBottomPaddingChange));
}

namespace {

// Creates the node's SkylineInput state widget and keeps its handle; nullptr
// when the page has no NewInput or the call failed.
Dart_Handle CreateNodeInputWidget(DomNode* node) {
  auto* newInput = PageCallbacks().new_input;
  if (newInput == nullptr) return nullptr;
  NodeHandles& handles = HandlesOf(node);
  DeletePersistent(&handles.input_widget_p);
  Dart_Handle input_widget = CreateInputStateWidget(newInput, node);
  if (input_widget != nullptr && !Dart_IsError(input_widget) &&
      !Dart_IsNull(input_widget)) {
    handles.input_widget = input_widget;
    handles.input_widget_p = Dart_NewPersistentHandle(input_widget);
    return input_widget;
  }
  if (Dart_IsError(input_widget)) {
    ReportDartError("appservice NewInput", input_widget);
  }
  return nullptr;
}

// Skyline lays inline text out inside the element's content box, but the
// paragraph widget itself paints at its own origin.  Host it in a non-root
// YGNode positioned at the content-box origin so padding/border inset the
// text like the official engine (expanded-scroll-view's `课程` tab uses
// `padding:10px 15px`; without this the glyphs painted at the border-box
// origin and were clipped by the viewport).  Padded text is a leaf, so the
// wrapper is only needed when the inset is non-zero.
Dart_Handle InsetTextToContentBox(DomNode* node, const RuntimeCallbacks& cb,
                                  Dart_Handle inner) {
  const AppStyle& style = node->style;
  const float inset_x = EffectiveBorderWidth(style, 3) + style.padding[3];
  const float inset_y = EffectiveBorderWidth(style, 0) + style.padding[0];
  if (!((inset_x > 0.0f || inset_y > 0.0f) && node->measured_w > 0.0f &&
        node->measured_h > 0.0f)) {
    return inner;
  }
  const float content_w =
      std::max(0.0f, node->measured_w - inset_x -
                         EffectiveBorderWidth(style, 1) - style.padding[1]);
  const float content_h =
      std::max(0.0f, node->measured_h - inset_y -
                         EffectiveBorderWidth(style, 2) - style.padding[2]);
  Dart_Handle metrics = Dart_NewTypedData(Dart_TypedData_kFloat32, 9);
  bool ready = !Dart_IsError(metrics);
  if (ready) {
    Dart_TypedData_Type type = Dart_TypedData_kInvalid;
    void* data = nullptr;
    intptr_t length = 0;
    ready = !Dart_IsError(
                Dart_TypedDataAcquireData(metrics, &type, &data, &length)) &&
            type == Dart_TypedData_kFloat32 && length == 9 && data != nullptr;
    if (ready) {
      float* values = static_cast<float*>(data);
      values[0] = inset_y;
      values[1] = inset_x;
      values[2] = content_w;
      values[3] = content_h;
      for (int i = 4; i < 9; i++) values[i] = 0.0f;
      Dart_TypedDataReleaseData(metrics);
    }
  }
  if (!ready) return inner;
  Dart_Handle content_node =
      cb.new_yg_node(node->address, metrics, 0 /* not root */, 0, 0, 0,
                     DartIndex(WidgetType::kYogaNode), Dart_Null(), 0.0, 0.0,
                     0.0, 0.0, 1, 0, 0, Dart_Null(), Dart_Null(), inner);
  if (Dart_IsError(content_node) || Dart_IsNull(content_node)) {
    ReportDartError("appservice text content node", content_node);
    return inner;
  }
  Dart_Handle list = Dart_NewList(1);
  Dart_ListSetAt(list, 0, content_node);
  Dart_Handle connector = cb.new_yg_connector(0, list);
  if (Dart_IsError(connector) || Dart_IsNull(connector)) {
    ReportDartError("appservice text content connector", connector);
    return inner;
  }
  return connector;
}

}  // namespace

bool MatchesText(const DomNode* node, const RuntimeCallbacks& cb) {
  return node->tag == "text";
}

WidgetContent BuildTextContent(DomNode* node, const RuntimeCallbacks& cb) {
  NodeHandles& handles = HandlesOf(node);
  const AppStyle& style = node->style;
  if (node->name == "input" && g_page != nullptr && g_page->holder != nullptr) {
    CreateNodeInputWidget(node);
  }
  const std::string text = NodeNormalizedText(node);
  // NewTextSpan's `height` is the Flutter line-height multiplier, while CSS
  // line-height is in pixels; convert back to a multiplier.
  const double line_height = style.line_height > 0.0
                                 ? style.line_height / style.font_size
                                 : style.line_height_factor;
  Dart_Handle span_handle = nullptr;
  // CSS white-space nowrap/pre disable wrapping; text-overflow is the
  // Flutter TextOverflow index (ellipsis = 2).
  const bool soft_wrap = style.white_space != WhiteSpace::kNowrap &&
                         style.white_space != WhiteSpace::kPre;
  const bool user_select =
      node->attrs.Bool("user-select", node->attrs.Bool("selectable", false)) ||
      InsideSelectionContext(node);
  Dart_Handle inner = CreateTextWidget(
      cb.new_text, cb.new_text_span, node->address, text.c_str(),
      style.font_size, style.color, style.font_weight, style.font_style,
      std::isnan(style.letter_spacing) ? std::nan("") : style.letter_spacing,
      line_height, style.text_align, static_cast<int>(style.max_lines),
      style.text_overflow, soft_wrap, user_select, style.font_families,
      &span_handle);
  if (Dart_IsError(inner)) {
    ReportDartError("appservice text widget", inner);
    return StandaloneContent(Dart_Null());
  }
  handles.text_widget = inner;
  handles.text_widget_p = Dart_NewPersistentHandle(inner);
  if (span_handle != nullptr) {
    handles.text_span_p = Dart_NewPersistentHandle(span_handle);
  }
  // Text elements paint their CSS box (background, border, opacity) like any
  // other box: the official engine fills `text{background:#EEE}` across the
  // whole border box.
  return HostedContent(InsetTextToContentBox(node, cb, inner), true);
}

bool MatchesNativeInput(const DomNode* node, const RuntimeCallbacks& cb) {
  return node->name == "native-input" && node->tag == "input" &&
         g_page != nullptr && g_page->holder != nullptr;
}

// Builtin `<input>` renders its native editor here (`native-input` is the
// input component's shadow child).  The DevTools replay used to keep this
// widget off-tree, so the grey footer pill had no placeholder text.
WidgetContent BuildNativeInputContent(DomNode* node,
                                      const RuntimeCallbacks& cb) {
  Dart_Handle input_widget = CreateNodeInputWidget(node);
  return HostedContent(input_widget != nullptr ? input_widget : Dart_Null());
}

}  // namespace appservice
