#pragma once
// Element attributes.
//
// Attribute names are normalized when they enter a node: camelCase becomes
// kebab-case (`scrollY` and `scroll-y` are the same attribute) and the
// historical aliases below map to one name.  Readers only use the canonical
// spelling, so a lookup never has to try several keys.
#include <string>
#include <unordered_map>

namespace appservice {

// `scrollTop` -> `scroll-top`.
std::string CamelToKebab(const std::string& key);
// CamelToKebab plus the aliases in appservice_node.cc (`imageUrl` -> `src`).
std::string CanonicalAttrName(const std::string& name);

// String attributes keyed by canonical name.
class AttributeMap {
 public:
  using Map = std::unordered_map<std::string, std::string>;

  const std::string* Find(const std::string& name) const {
    const auto found = values_.find(name);
    return found == values_.end() ? nullptr : &found->second;
  }
  bool Has(const std::string& name) const { return values_.count(name) != 0; }
  void Set(const std::string& name, std::string value) {
    values_[name] = std::move(value);
  }
  void Erase(const std::string& name) { values_.erase(name); }

  // The value, or `fallback` when the attribute is missing or empty.
  std::string Text(const std::string& name, const char* fallback) const;
  // The value parsed with strtod, or `fallback` when missing or not a number.
  double Number(const std::string& name, double fallback) const;
  // `1`/`true`/`True` are true, any other value is false.
  bool Bool(const std::string& name, bool fallback) const;

  size_t size() const { return values_.size(); }
  Map::const_iterator begin() const { return values_.begin(); }
  Map::const_iterator end() const { return values_.end(); }

 private:
  Map values_;
};

}  // namespace appservice
