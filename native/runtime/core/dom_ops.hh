#pragma once
// The DOM operations of the appservice op stream (createElement, setAttribute,
// appendChild, appendStyleSheet, ...) applied to a DomDocument.  The runtime
// observes them to keep its per-node side tables in step; the layout CLI and
// the unit tests apply them without an engine.
#include "core/dom.hh"
#include "core/environment.hh"
#include "rapidjson/document.h"

namespace appservice {

// Op argument readers: the member, or `fallback` when it is missing or has
// another type.
uint32_t MemberUint(const rapidjson::Value& object, const char* key,
                    uint32_t fallback);
uint64_t MemberUint64(const rapidjson::Value& object, const char* key,
                      uint64_t fallback);
const char* MemberText(const rapidjson::Value& object, const char* key,
                       const char* fallback = "");
float MemberNumber(const rapidjson::Value& object, const char* key,
                   float fallback);

// Notified while DOM operations apply.
class DomOpObserver {
 public:
  virtual ~DomOpObserver() = default;
  virtual void NodeCreated(DomNode* node) {}
  // After a setAttribute/setAttributes value was stored under its canonical
  // `name`.  `changed` is true when a stored plain attribute changed; values
  // of other types are reported without being stored.
  virtual void AttributeSet(DomNode* node, const std::string& name,
                            const rapidjson::Value& value, bool changed) {}
  virtual void AttributeRemoved(DomNode* node, const std::string& name) {}
  // Before a released node leaves the tree.
  virtual void NodeReleasing(DomNode* node) {}
};

// True when ApplyDomOperation handles `kind`.
bool IsDomOpKind(const char* kind);

// Applies `op` when `kind` is a DOM operation; false for any other kind.
// `appendStyleSheet` keeps or drops its `@media` blocks by `media`.
bool ApplyDomOperation(DomDocument& doc, const char* kind,
                       const rapidjson::Value& op,
                       const MediaEnvironment& media, DomOpObserver* observer);

}  // namespace appservice
