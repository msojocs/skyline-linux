// The op-stream DOM operations (core/dom_ops.cc).

#include "core/dom_ops.hh"
#include "core_test_support.hh"

namespace coretest {

TEST_SUITE("dom ops") {
  TEST_CASE("IsDomOpKind names exactly the kinds ApplyDomOperation handles") {
    const char* kinds[] = {
        "createElement", "createContext", "appendStyleSheet",
        "createElementDone", "setText", "setAttribute", "setAttributeValue",
        "setAttributes", "removeAttribute", "setStyle", "addClass",
        "removeClass", "setStyleScope", "setClass", "setId", "appendChild",
        "insertBefore", "removeChild", "replaceChild", "splice", "release",
        // Not DOM operations.
        "attach", "attachCustomRoute", "addAnimatedStyle", "startMapper",
        "startRender", "notifyNavigateTo", "setScrollTop", "dispatchTouch",
        "",
    };
    rapidjson::Document op;
    op.SetObject();
    for (const char* kind : kinds) {
      CAPTURE(kind);
      DomDocument doc;
      MediaEnvironment media;
      CHECK(IsDomOpKind(kind) ==
            ApplyDomOperation(doc, kind, op, media, nullptr));
    }
  }
}

}  // namespace coretest
