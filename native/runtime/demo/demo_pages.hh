#pragma once
// Synthetic pages behind SKYLINE_STUB_PAGE / SKYLINE_STUB_PAGE_JSON, compiled
// into debug engines only (SKYLINE_RUNTIME_DEMO).
#include "internal/skyline_runtime_appservice.hh"

namespace appservice {

// Builds the stub page named by `stub_page` ("text", "card", a JSON
// descriptor or `@<file>`; anything else draws the stripes).  Called on the UI
// thread inside a DartApiScope once package:skyline registered its callbacks.
void CreateStubPage(RuntimeHolder* holder, const char* stub_page);

// Yoga layout buffers (the 9-float metrics YogaCalculateLayout fills) of the
// demo pages' YGNodes, keyed by node address.
extern std::unordered_map<intptr_t, float*> g_yoga_metrics;

// Builds the page described by the JSON `descriptor` (or `@<file>`) in
// demo_json_page.cc.
void CreateJsonPage(RuntimeHolder* holder, const char* descriptor);

// Lays the JSON page out in a `width` x `height` viewport; false when no JSON
// page was built.
bool LayoutJsonPage(float width, float height);

}  // namespace appservice
