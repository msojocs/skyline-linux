// The DOM operations of the appservice op stream.

#include "core/dom_ops.hh"

#include "core/stylesheet.hh"

namespace appservice {

uint32_t MemberUint(const rapidjson::Value& object, const char* key,
                    uint32_t fallback) {
  const auto member = object.FindMember(key);
  if (member == object.MemberEnd() || !member->value.IsUint()) return fallback;
  return member->value.GetUint();
}

// App-bar/tab-bar render contexts use ids beyond uint32 (e.g. 2^32 + pageId),
// which rapidjson stores as Uint64 rather than Uint.
uint64_t MemberUint64(const rapidjson::Value& object, const char* key,
                      uint64_t fallback) {
  const auto member = object.FindMember(key);
  if (member == object.MemberEnd()) return fallback;
  const rapidjson::Value& value = member->value;
  if (value.IsUint64()) return value.GetUint64();
  if (value.IsInt64()) return static_cast<uint64_t>(value.GetInt64());
  if (value.IsUint()) return value.GetUint();
  return fallback;
}

const char* MemberText(const rapidjson::Value& object, const char* key,
                       const char* fallback) {
  const auto member = object.FindMember(key);
  if (member == object.MemberEnd() || !member->value.IsString())
    return fallback;
  return member->value.GetString();
}

// Numbers (and booleans as 0/1) read as float: the replay has always narrowed
// op arguments to float, and layout-visible values depend on it.
float MemberNumber(const rapidjson::Value& object, const char* key,
                   float fallback) {
  const auto member = object.FindMember(key);
  if (member == object.MemberEnd()) return fallback;
  if (member->value.IsBool()) return member->value.GetBool() ? 1.0f : 0.0f;
  if (!member->value.IsNumber()) return fallback;
  return static_cast<float>(member->value.GetDouble());
}

namespace {

// `raw_name` comes straight from the op stream; it is stored and compared in
// its canonical form (CanonicalAttrName).  Strings, numbers (`%g`) and
// booleans (`1`/`0`) are stored; the observer sees every value.
void SetNodeAttribute(DomNode* node, const char* raw_name,
                      const rapidjson::Value& value, DomOpObserver* observer) {
  const std::string name =
      CanonicalAttrName(raw_name != nullptr ? raw_name : "");
  bool changed = false;
  if (value.IsString()) {
    changed = SetAttribute(node, name, value.GetString());
  } else if (value.IsNumber()) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%g", value.GetDouble());
    changed = SetAttribute(node, name, buffer);
  } else if (value.IsBool()) {
    changed = SetAttribute(node, name, value.GetBool() ? "1" : "0");
  }
  if (observer != nullptr) observer->AttributeSet(node, name, value, changed);
}

}  // namespace

bool IsDomOpKind(const char* kind) {
  static constexpr const char* kKinds[] = {
      "createElement", "createContext", "appendStyleSheet", "createElementDone",
      "setText", "setAttribute", "setAttributeValue", "setAttributes",
      "removeAttribute", "setStyle", "addClass", "removeClass", "setStyleScope",
      "setClass", "setId", "appendChild", "insertBefore", "removeChild",
      "replaceChild", "splice", "release",
  };
  for (const char* known : kKinds) {
    if (std::strcmp(kind, known) == 0) return true;
  }
  return false;
}

bool ApplyDomOperation(DomDocument& doc, const char* kind,
                       const rapidjson::Value& op,
                       const MediaEnvironment& media, DomOpObserver* observer) {
  if (std::strcmp(kind, "createElement") == 0) {
    DomNode* node = CreateNode(doc, MemberUint(op, "id", 0),
                               MemberText(op, "tag"), MemberText(op, "name"));
    if (observer != nullptr) observer->NodeCreated(node);
  } else if (std::strcmp(kind, "createContext") == 0) {
    // Every appservice flush starts with this op so the native replay knows
    // which renderer context the batch belongs to.  The SDK also passes the
    // rendererOptions-derived feature flags (defaultContentBox, ...).
    doc.active_context_id = MemberUint64(op, "id", 0);
    const auto flags = op.FindMember("flags");
    if (flags != op.MemberEnd() && flags->value.IsObject()) {
      const auto flag = [&](const char* key) {
        const auto member = flags->value.FindMember(key);
        return member != flags->value.MemberEnd() && member->value.IsBool() &&
               member->value.GetBool();
      };
      if (flags->value.HasMember("defaultContentBox")) {
        doc.default_content_box = flag("defaultContentBox");
      }
    }
  } else if (std::strcmp(kind, "appendStyleSheet") == 0) {
    const auto member = op.FindMember("css");
    if (member != op.MemberEnd() && member->value.IsString()) {
      // `index` is the component style scope the sheet was compiled for
      // (glass-easel `compiledStyleSheet scope=N id=...`).
      ParseStyleSheet(doc, member->value.GetString(), media,
                      static_cast<int>(MemberUint(op, "index", 0)),
                      doc.active_context_id);
    }
  } else if (std::strcmp(kind, "createElementDone") == 0) {
    // Reserved.
  } else if (std::strcmp(kind, "setText") == 0) {
    DomNode* node = FindNode(doc, MemberUint(op, "id", 0));
    if (node != nullptr) node->text = MemberText(op, "text");
  } else if (std::strcmp(kind, "setAttribute") == 0 ||
             std::strcmp(kind, "setAttributeValue") == 0) {
    DomNode* node = FindNode(doc, MemberUint(op, "id", 0));
    const auto value = op.FindMember("value");
    if (node != nullptr && value != op.MemberEnd()) {
      SetNodeAttribute(node, MemberText(op, "name"), value->value, observer);
    }
  } else if (std::strcmp(kind, "setAttributes") == 0) {
    DomNode* node = FindNode(doc, MemberUint(op, "id", 0));
    const auto attrs = op.FindMember("attrs");
    if (node != nullptr && attrs != op.MemberEnd() && attrs->value.IsObject()) {
      for (auto it = attrs->value.MemberBegin(); it != attrs->value.MemberEnd();
           ++it) {
        SetNodeAttribute(node, it->name.GetString(), it->value, observer);
      }
    }
  } else if (std::strcmp(kind, "removeAttribute") == 0) {
    DomNode* node = FindNode(doc, MemberUint(op, "id", 0));
    if (node != nullptr) {
      const std::string attr = CanonicalAttrName(MemberText(op, "name"));
      node->attrs.Erase(attr);
      if (observer != nullptr) observer->AttributeRemoved(node, attr);
    }
  } else if (std::strcmp(kind, "setStyle") == 0) {
    DomNode* node = FindNode(doc, MemberUint(op, "id", 0));
    if (node != nullptr) SetAttribute(node, "style", MemberText(op, "value"));
  } else if (std::strcmp(kind, "addClass") == 0) {
    DomNode* node = FindNode(doc, MemberUint(op, "id", 0));
    if (node != nullptr) {
      const std::string klass = MemberText(op, "prefix");
      const int style_scope = static_cast<int>(MemberUint(op, "name", 0));
      bool present = false;
      for (size_t i = 0; i < node->classes.size(); i++) {
        if (node->classes[i] != klass) continue;
        const int existing =
            i < node->class_scopes.size() ? node->class_scopes[i] : 0;
        if (existing == style_scope) {
          present = true;
          break;
        }
      }
      if (!klass.empty() && !present) {
        node->classes.push_back(klass);
        node->class_scopes.push_back(style_scope);
      }
    }
  } else if (std::strcmp(kind, "removeClass") == 0) {
    DomNode* node = FindNode(doc, MemberUint(op, "id", 0));
    if (node != nullptr) {
      const std::string klass = MemberText(op, "prefix");
      const int style_scope = static_cast<int>(MemberUint(op, "name", 0));
      for (size_t i = 0; i < node->classes.size();) {
        const int existing =
            i < node->class_scopes.size() ? node->class_scopes[i] : 0;
        if (node->classes[i] == klass &&
            (style_scope == 0 || existing == style_scope)) {
          node->classes.erase(node->classes.begin() +
                              static_cast<std::ptrdiff_t>(i));
          if (i < node->class_scopes.size()) {
            node->class_scopes.erase(node->class_scopes.begin() +
                                     static_cast<std::ptrdiff_t>(i));
          }
          continue;
        }
        i++;
      }
    }
  } else if (std::strcmp(kind, "setStyleScope") == 0) {
    DomNode* node = FindNode(doc, MemberUint(op, "id", 0));
    if (node != nullptr) {
      node->style_scope = std::atoi(MemberText(op, "scope", "0"));
    }
  } else if (std::strcmp(kind, "setClass") == 0) {
    DomNode* node = FindNode(doc, MemberUint(op, "id", 0));
    if (node != nullptr) {
      SetClasses(node, SplitClasses(MemberText(op, "names")));
    }
  } else if (std::strcmp(kind, "setId") == 0) {
    DomNode* node = FindNode(doc, MemberUint(op, "id", 0));
    if (node != nullptr) node->attrs.Set("id", MemberText(op, "value"));
  } else if (std::strcmp(kind, "appendChild") == 0) {
    DomNode* parent = FindNode(doc, MemberUint(op, "id", 0));
    DomNode* child = FindNode(doc, MemberUint(op, "child", 0));
    if (parent != nullptr && child != nullptr) {
      if (child->tag == "fragment") {
        std::vector<DomNode*> nested = child->children;
        child->children.clear();
        for (DomNode* item : nested) AppendChild(parent, item);
      } else {
        AppendChild(parent, child);
      }
    }
  } else if (std::strcmp(kind, "insertBefore") == 0) {
    DomNode* parent = FindNode(doc, MemberUint(op, "id", 0));
    DomNode* child = FindNode(doc, MemberUint(op, "child", 0));
    DomNode* before = FindNode(doc, MemberUint(op, "before", 0));
    if (parent != nullptr && child != nullptr) {
      InsertBefore(parent, child, before);
    }
  } else if (std::strcmp(kind, "removeChild") == 0) {
    DomNode* parent = FindNode(doc, MemberUint(op, "id", 0));
    DomNode* child = FindNode(doc, MemberUint(op, "child", 0));
    RemoveChild(parent, child);
  } else if (std::strcmp(kind, "replaceChild") == 0) {
    DomNode* parent = FindNode(doc, MemberUint(op, "id", 0));
    DomNode* child = FindNode(doc, MemberUint(op, "child", 0));
    const auto index_member = op.FindMember("index");
    if (parent != nullptr && child != nullptr) {
      DetachFromParent(child);
      const int index =
          index_member != op.MemberEnd() && index_member->value.IsInt()
              ? index_member->value.GetInt()
              : static_cast<int>(parent->children.size());
      if (index >= 0 && index < static_cast<int>(parent->children.size())) {
        parent->children[static_cast<size_t>(index)]->parent = nullptr;
        parent->children[static_cast<size_t>(index)] = child;
      } else {
        parent->children.push_back(child);
      }
      child->parent = parent;
    }
  } else if (std::strcmp(kind, "splice") == 0) {
    DomNode* parent = FindNode(doc, MemberUint(op, "id", 0));
    const auto items_member = op.FindMember("items");
    std::vector<DomNode*> items;
    if (items_member != op.MemberEnd() && items_member->value.IsArray()) {
      for (const rapidjson::Value& item : items_member->value.GetArray()) {
        if (item.IsUint()) items.push_back(FindNode(doc, item.GetUint()));
      }
    }
    const auto pos_member = op.FindMember("pos");
    const auto count_member = op.FindMember("count");
    const int pos = pos_member != op.MemberEnd() && pos_member->value.IsInt()
                        ? pos_member->value.GetInt()
                        : -1;
    const int count =
        count_member != op.MemberEnd() && count_member->value.IsInt()
            ? count_member->value.GetInt()
            : 0;
    Splice(parent, pos, count, items);
  } else if (std::strcmp(kind, "release") == 0) {
    DomNode* node = FindNode(doc, MemberUint(op, "id", 0));
    if (node != nullptr) {
      if (observer != nullptr) observer->NodeReleasing(node);
      DetachFromParent(node);
      node->released = true;
    }
  } else {
    return false;
  }
  return true;
}

}  // namespace appservice
