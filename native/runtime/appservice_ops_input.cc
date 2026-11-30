// Synthetic input state (cursor, selection, IME composition) and the input op
// family: focus/blur, selection, composition, keys, keyboard and touches.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_ops.hh"

namespace appservice {

// -- synthetic input state ---------------------------------------------------

int Utf8CodepointCount(const std::string& text) {
  int count = 0;
  size_t index = 0;
  while (index < text.size()) {
    NextCodepoint(text, &index);
    count++;
  }
  return count;
}

size_t Utf8ByteOffset(const std::string& text, int codepoint_index) {
  if (codepoint_index <= 0) return 0;
  size_t index = 0;
  int count = 0;
  while (index < text.size() && count < codepoint_index) {
    NextCodepoint(text, &index);
    count++;
  }
  return index;
}

void Utf8Erase(std::string* text, int start, int end) {
  if (text == nullptr || start >= end) return;
  const size_t begin = Utf8ByteOffset(*text, start);
  const size_t finish = Utf8ByteOffset(*text, end);
  if (begin < finish) text->erase(begin, finish - begin);
}

void Utf8Insert(std::string* text, int position, const std::string& value) {
  if (text == nullptr || value.empty()) return;
  const size_t offset = Utf8ByteOffset(*text, position);
  text->insert(offset, value);
}

void ClampInputState(DomNode* node) {
  if (node == nullptr) return;
  NodeInput& state = InputOf(node);
  const int length = Utf8CodepointCount(node->text);
  auto clamp = [length](int value) {
    if (value < 0) return 0;
    if (value > length) return length;
    return value;
  };
  state.cursor = clamp(state.cursor);
  state.selection_start = clamp(state.selection_start);
  state.selection_end = clamp(state.selection_end);
}

void CollapseInputSelection(DomNode* node) {
  NodeInput& state = InputOf(node);
  state.selection_start = state.cursor;
  state.selection_end = state.cursor;
}

// Replaces the current selection (or inserts at the cursor) and collapses the
// selection after the inserted text.
void InsertInputText(DomNode* node, const std::string& value) {
  if (node == nullptr) return;
  NodeInput& state = InputOf(node);
  ClampInputState(node);
  int start = state.selection_start;
  int end = state.selection_end;
  if (start > end) std::swap(start, end);
  if (start == end) {
    start = end = state.cursor;
  }
  Utf8Erase(&node->text, start, end);
  Utf8Insert(&node->text, start, value);
  state.cursor = start + Utf8CodepointCount(value);
  state.composing = false;
  state.composition_base_text.clear();
  CollapseInputSelection(node);
}

// IME composition preview: the uncommitted text replaces the marked range of
// the original value until compositionEnd commits it.
void ReplaceComposition(DomNode* node, const std::string& value) {
  if (node == nullptr) return;
  NodeInput& state = InputOf(node);
  std::string text = state.composition_base_text;
  Utf8Erase(&text, state.composition_start, state.composition_end);
  Utf8Insert(&text, state.composition_start, value);
  node->text = text;
  state.composition_text = value;
  state.cursor = state.composition_start + Utf8CodepointCount(value);
  state.selection_start = state.composition_start;
  state.selection_end = state.cursor;
}

// Mirrors the state to a real SkylineInput when one was materialized.
void NotifyInputState(DomNode* node) {
  if (node == nullptr || HandlesOf(node).input_widget_p == nullptr ||
      g_page == nullptr || g_page->holder == nullptr) {
    if (node != nullptr) {
      SKY_LOG(kInfo, kLogRuntime,
              "InputHoldKeyboard: id=%u hold=%d (no native input widget)",
              node->id, InputOf(node).hold_keyboard ? 1 : 0);
    }
    return;
  }
  RuntimeHolder* holder = g_page->holder;
  Dart_Handle widget =
      Dart_HandleFromPersistent(HandlesOf(node).input_widget_p);
  auto* value = CallbacksOf(holder).input_value;
  auto* cursor = CallbacksOf(holder).input_cursor;
  auto* selection_start = CallbacksOf(holder).input_selection_start;
  auto* selection_end = CallbacksOf(holder).input_selection_end;
  auto* hold = CallbacksOf(holder).input_hold_keyboard;
  if (value != nullptr) {
    Dart_Handle text = Dart_NewStringFromCString(node->text.c_str());
    if (!Dart_IsError(text)) value(widget, text);
  }
  if (cursor != nullptr) cursor(widget, InputOf(node).cursor);
  if (selection_start != nullptr) {
    selection_start(widget, InputOf(node).selection_start);
  }
  if (selection_end != nullptr)
    selection_end(widget, InputOf(node).selection_end);
  if (hold != nullptr) {
    hold(widget, InputOf(node).hold_keyboard ? 1 : 0);
    SKY_LOG(kInfo, kLogRuntime, "InputHoldKeyboard: id=%u hold=%d", node->id,
            InputOf(node).hold_keyboard ? 1 : 0);
  }
}

namespace {

// `focusInput`: focuses the input and seeds its keyboard/cursor/selection
// state from the op.
void FocusInput(const rapidjson::Value& op) {
  auto op_int = [&](const char* key, int fallback) -> int {
    const auto member = op.FindMember(key);
    if (member == op.MemberEnd()) return fallback;
    if (member->value.IsInt()) return member->value.GetInt();
    if (member->value.IsUint()) {
      return static_cast<int>(member->value.GetUint());
    }
    if (member->value.IsDouble()) {
      return static_cast<int>(member->value.GetDouble());
    }
    if (member->value.IsBool()) return member->value.GetBool() ? 1 : 0;
    return fallback;
  };
  const uint32_t id = MemberUint(op, "id", 0);
  g_page->input.focused_input_id = id;
  DomNode* node = FindNode(id);
  if (node != nullptr) {
    InputOf(node).hold_keyboard =
        op_int("holdKeyboard", InputOf(node).hold_keyboard ? 1 : 0) != 0;
    const bool has_cursor = op.FindMember("cursor") != op.MemberEnd();
    const int cursor =
        op_int("cursor", has_cursor ? 0 : Utf8CodepointCount(node->text));
    const int start = op_int("selectionStart", cursor);
    const int end = op_int("selectionEnd", cursor);
    InputOf(node).cursor = cursor;
    InputOf(node).selection_start = start;
    InputOf(node).selection_end = end;
    ClampInputState(node);
    NotifyInputState(node);
    SetInputFocus(id, true);
  }
  SKY_LOG(kInfo, kLogRuntime, "focus input: id=%u",
          g_page->input.focused_input_id);
}

// `compositionStart/Update/End`: the IME preview replaces the marked range
// until compositionEnd commits it.
void ApplyComposition(const char* kind, const rapidjson::Value& op) {
  DomNode* node = FindNode(MemberUint(op, "id", 0));
  if (node != nullptr) {
    const bool start = std::strcmp(kind, "compositionStart") == 0;
    const bool end = std::strcmp(kind, "compositionEnd") == 0;
    if (start) {
      InputOf(node).composing = true;
      InputOf(node).composition_base_text = node->text;
      int range_start = InputOf(node).selection_start;
      int range_end = InputOf(node).selection_end;
      if (range_start > range_end) std::swap(range_start, range_end);
      if (range_start == range_end)
        range_start = range_end = InputOf(node).cursor;
      const auto start_member = op.FindMember("start");
      const auto end_member = op.FindMember("end");
      if (start_member != op.MemberEnd() && start_member->value.IsInt()) {
        range_start = start_member->value.GetInt();
      }
      if (end_member != op.MemberEnd() && end_member->value.IsInt()) {
        range_end = end_member->value.GetInt();
      }
      InputOf(node).composition_start = range_start;
      InputOf(node).composition_end = range_end;
    }
    if (start || InputOf(node).composing) {
      const std::string value = MemberText(op, "text");
      ReplaceComposition(node, value);
      if (end) {
        InputOf(node).composing = false;
        InputOf(node).composition_base_text.clear();
        InputOf(node).cursor =
            InputOf(node).composition_start +
            Utf8CodepointCount(InputOf(node).composition_text);
        CollapseInputSelection(node);
      }
      NotifyInputState(node);
      SKY_LOG(kDebug, kLogRuntime,
              "%s: id=%u text=\"%s\" cursor=%d selection=[%d,%d] value=\"%s\"",
              start ? "composition start"
                    : (end ? "composition end" : "composition update"),
              node->id, value.c_str(), InputOf(node).cursor,
              InputOf(node).selection_start, InputOf(node).selection_end,
              node->text.c_str());
    }
  }
}

}  // namespace

bool ApplyInputOperation(const char* kind, const rapidjson::Value& op) {
  if (std::strcmp(kind, "focusInput") == 0) {
    FocusInput(op);
  } else if (std::strcmp(kind, "blurInput") == 0) {
    const uint32_t id = MemberUint(op, "id", g_page->input.focused_input_id);
    if (id != 0) {
      SetInputFocus(id, false);
    } else if (g_page->input.focused_input_id != 0) {
      SetInputFocus(g_page->input.focused_input_id, false);
    }
    g_page->input.focused_input_id = 0;
    SKY_LOG(kInfo, kLogRuntime, "blur input: id=%u", id);
  } else if (std::strcmp(kind, "setSelection") == 0) {
    DomNode* node = FindNode(MemberUint(op, "id", 0));
    if (node != nullptr) {
      const int cursor = static_cast<int>(MemberNumber(op, "cursor", -1.0));
      const int start = static_cast<int>(MemberNumber(
          op, "start", cursor >= 0 ? cursor : InputOf(node).selection_start));
      const int end = static_cast<int>(MemberNumber(
          op, "end", cursor >= 0 ? cursor : InputOf(node).selection_end));
      InputOf(node).cursor = cursor >= 0 ? cursor : start;
      InputOf(node).selection_start = start;
      InputOf(node).selection_end = end;
      ClampInputState(node);
      NotifyInputState(node);
      SKY_LOG(kDebug, kLogRuntime,
              "setSelection: id=%u selection=[%d,%d] cursor=%d", node->id,
              InputOf(node).selection_start, InputOf(node).selection_end,
              InputOf(node).cursor);
    }
  } else if (std::strcmp(kind, "compositionStart") == 0 ||
             std::strcmp(kind, "compositionUpdate") == 0 ||
             std::strcmp(kind, "compositionEnd") == 0) {
    ApplyComposition(kind, op);
  } else if (std::strcmp(kind, "dispatchKey") == 0) {
    DomNode* input = FindNode(g_page->input.focused_input_id);
    const char* text = MemberText(op, "text");
    if (input != nullptr && text[0] != '\0') {
      InsertInputText(input, text);
      NotifyInputState(input);
      SKY_LOG(kDebug, kLogRuntime, "dispatchKey: id=%u text=%s cursor=%d",
              input->id, input->text.c_str(), InputOf(input).cursor);
    }
  } else if (std::strcmp(kind, "keyboardStatus") == 0) {
    g_page->input.keyboard_height = MemberNumber(op, "height", 0.0);
    const int32_t input_key =
        static_cast<int32_t>(MemberUint(op, "inputKey", 0));
    auto* callback = PageCallbacks().update_keyboard_status;
    if (callback != nullptr) {
      callback(input_key, g_page->input.keyboard_height);
      SKY_LOG(kInfo, kLogRuntime, "UpdateKeyboardStatus: key=%d height=%g",
              input_key, g_page->input.keyboard_height);
    }
  } else if (std::strcmp(kind, "dispatchTouch") == 0) {
    auto* callback = PageCallbacks().dispatch_touch_event;
    if (callback != nullptr) {
      const double x = MemberNumber(op, "x", 0.0);
      const double y = MemberNumber(op, "y", 0.0);
      const uint8_t type = static_cast<uint8_t>(MemberUint(op, "type", 0));
      callback(type, x, y);
      if (SKY_LOG_ENABLED(kDebug)) {
        auto* hit = PageCallbacks().get_node_from_point;
        const intptr_t address =
            hit != nullptr ? hit(x, y, 1) : static_cast<intptr_t>(0);
        SKY_LOG(kDebug, kLogRuntime,
                "appservice dispatchTouch: type=%u (%g,%g) hit=0x%lx",
                static_cast<unsigned>(type), x, y, static_cast<long>(address));
      }
    }
  } else {
    return false;
  }
  return true;
}

}  // namespace appservice
