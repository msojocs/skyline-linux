// Attribute name normalization and typed attribute reads.

#include "core/attrs.hh"

#include "core/css.hh"

namespace appservice {

// Historical spellings that mean the same attribute, after CamelToKebab.
// `<image>` takes its source from any of src/url/imageUrl/image/path, and the
// accessibility attributes have ARIA, `semantics*` and bare `role` forms.
const std::unordered_map<std::string, std::string>& AttributeAliases() {
  static const auto* aliases = new std::unordered_map<std::string, std::string>{
      {"url", "src"},
      {"image-url", "src"},
      {"image", "src"},
      {"path", "src"},
      {"semantics-label", "aria-label"},
      {"role", "aria-role"},
      {"semantics-role", "aria-role"},
      {"semantics-hidden", "aria-hidden"},
      {"semantics-disabled", "aria-disabled"},
      {"semantics-disable", "aria-disabled"},
      {"onframe", "on-frame"},
      {"max-length", "maxlength"},
  };
  return *aliases;
}

std::string CamelToKebab(const std::string& key) {
  std::string out;
  out.reserve(key.size() + 4);
  for (char c : key) {
    if (c >= 'A' && c <= 'Z') {
      out.push_back('-');
      out.push_back(static_cast<char>(c - 'A' + 'a'));
    } else {
      out.push_back(c);
    }
  }
  return out;
}

std::string CanonicalAttrName(const std::string& name) {
  std::string kebab = CamelToKebab(name);
  const auto& aliases = AttributeAliases();
  const auto alias = aliases.find(kebab);
  return alias == aliases.end() ? kebab : alias->second;
}

std::string AttributeMap::Text(const std::string& name,
                               const char* fallback) const {
  const std::string* value = Find(name);
  if (value == nullptr || value->empty()) return fallback;
  return *value;
}

double AttributeMap::Number(const std::string& name, double fallback) const {
  const std::string* value = Find(name);
  double number = fallback;
  if (value == nullptr || !ParseNumber(*value, &number)) return fallback;
  return number;
}

bool AttributeMap::Bool(const std::string& name, bool fallback) const {
  const std::string* value = Find(name);
  if (value == nullptr) return fallback;
  return *value == "1" || *value == "true" || *value == "True";
}

}  // namespace appservice
