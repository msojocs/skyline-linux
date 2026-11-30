#pragma once
// Synthetic pages behind SKYLINE_STUB_PAGE / SKYLINE_STUB_PAGE_JSON, compiled
// into debug engines only (SKYLINE_RUNTIME_DEMO).
#include "internal/skyline_runtime_appservice.hh"

namespace appservice {

// Builds the stub page named by `stub_page` ("text", "card", a JSON
// descriptor or `@<file>`; anything else draws the stripes).  Called on the UI
// thread inside a DartApiScope once package:skyline registered its callbacks.
void CreateStubPage(RuntimeHolder* holder, const char* stub_page);

}  // namespace appservice
