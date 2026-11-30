#pragma once
// Common includes of the engine-independent runtime core (runtime/core).
//
// The core is the DOM, CSS and layout model of the replay: plain C++17 with
// the shared configuration and logging (native/common) as its only
// dependencies.  It is compiled into the engine's embedded runtime and, by
// native/CMakeLists.txt, into the `skyline_core` static library behind the
// unit tests and skyline_layout_cli.  Nothing under core/ may include a
// Dart, Flutter or internal/ runtime header.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// Environment variables, read once (tools/env-vars.json).
#include "skyline/config.h"
namespace config = skyline::config;
// SKY_LOG; the categories keep the prefixes of the runtime's earlier output.
#include "skyline/log.h"
inline constexpr char kLogRuntime[] = "skyline-runtime";
inline constexpr char kLogOps[] = "ops-debug";
