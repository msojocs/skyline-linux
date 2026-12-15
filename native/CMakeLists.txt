cmake_minimum_required(VERSION 3.16)
project(skyline_node_native LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Sanitizer build (npm run native:build:asan -> native/build-asan): every
# target below is instrumented -- the addons, skyline_host, the stub runtime
# and runtime/core.  The engine, and the runtime embedded in it, are not.
set(SKYLINE_SANITIZE "" CACHE STRING
  "-fsanitize= list for every target, e.g. address,undefined (empty: none)")
if(SKYLINE_SANITIZE)
  add_compile_options(-fsanitize=${SKYLINE_SANITIZE} -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${SKYLINE_SANITIZE})
  message(STATUS "Sanitizers: ${SKYLINE_SANITIZE}")
endif()

find_program(NODE_EXECUTABLE node REQUIRED)
execute_process(
  COMMAND "${NODE_EXECUTABLE}" -p
    "require('path').join(require('path').dirname(process.execPath),'..','include','node')"
  OUTPUT_VARIABLE NODE_INCLUDE_DIR
  OUTPUT_STRIP_TRAILING_WHITESPACE
)
if(NOT EXISTS "${NODE_INCLUDE_DIR}/node_api.h")
  message(FATAL_ERROR "node_api.h not found under ${NODE_INCLUDE_DIR}; set NODE_INCLUDE_DIR")
endif()
message(STATUS "Node headers: ${NODE_INCLUDE_DIR}")

# Bootstrap source: the ordered parts under src/bootstrap (parts.txt) only
# declare functions (installXxx(ctx) and their helpers).  They are concatenated
# in place of the marker in entry.js, which wraps them in one IIFE that runs via
# napi_run_script; test/lib/bootstrap-source.js assembles the same script.
set(SKYLINE_BOOTSTRAP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/bootstrap")
file(STRINGS "${SKYLINE_BOOTSTRAP_DIR}/parts.txt" SKYLINE_BOOTSTRAP_PARTS)
set(SKYLINE_BOOTSTRAP_JS "")
set(_skyline_bootstrap_deps
  "${SKYLINE_BOOTSTRAP_DIR}/parts.txt" "${SKYLINE_BOOTSTRAP_DIR}/entry.js")
foreach(_part IN LISTS SKYLINE_BOOTSTRAP_PARTS)
  string(STRIP "${_part}" _part)
  if(_part STREQUAL "")
    continue()
  endif()
  set(_part_path "${SKYLINE_BOOTSTRAP_DIR}/${_part}")
  file(READ "${_part_path}" _part_text)
  string(APPEND SKYLINE_BOOTSTRAP_JS "${_part_text}")
  list(APPEND _skyline_bootstrap_deps "${_part_path}")
endforeach()
file(READ "${SKYLINE_BOOTSTRAP_DIR}/entry.js" _skyline_bootstrap_entry)
string(FIND "${_skyline_bootstrap_entry}" "/* @@BOOTSTRAP_PARTS@@ */" _skyline_marker)
if(_skyline_marker EQUAL -1)
  message(FATAL_ERROR "src/bootstrap/entry.js lacks the /* @@BOOTSTRAP_PARTS@@ */ marker")
endif()
string(REPLACE "/* @@BOOTSTRAP_PARTS@@ */" "${SKYLINE_BOOTSTRAP_JS}"
  SKYLINE_BOOTSTRAP_JS "${_skyline_bootstrap_entry}")
string(FIND "${SKYLINE_BOOTSTRAP_JS}" ")SKYLINEJS\"" _skyline_terminator)
if(NOT _skyline_terminator EQUAL -1)
  message(FATAL_ERROR "bootstrap contains the )SKYLINEJS\" raw-string terminator")
endif()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/bootstrap_js.h"
  "// Generated from src/bootstrap/entry.js + parts.txt\n"
  "static const char kSkylineBootstrapJs[] = R\"SKYLINEJS(\n${SKYLINE_BOOTSTRAP_JS}\n)SKYLINEJS\";\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${_skyline_bootstrap_deps})

# ---------------------------------------------------------------------------
# Linux Flutter Engine (phase 2).  When the pinned engine has been built, the
# N-API module links it and hosts windows in-process; otherwise it falls back
# to StubWindowBackend so contract tests still build on a source-only machine.
# ---------------------------------------------------------------------------
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
  set(SKYLINE_ENGINE_ARCH "x64")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
  set(SKYLINE_ENGINE_ARCH "arm64")
else()
  set(SKYLINE_ENGINE_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
endif()
set(SKYLINE_ENGINE_ROOT
  "${CMAKE_CURRENT_SOURCE_DIR}/engine/out/linux-${SKYLINE_ENGINE_ARCH}-debug"
  CACHE PATH "Staged libflutter_engine.so + flutter_embedder.h")
set(SKYLINE_ENGINE_LIB "${SKYLINE_ENGINE_ROOT}/libflutter_engine.so")
set(SKYLINE_ENGINE_HEADER "${SKYLINE_ENGINE_ROOT}/flutter_embedder.h")
find_package(Threads REQUIRED)

add_library(skyline_node MODULE
  src/main.cc
  src/napi_binding.cc
  src/window_backend_stub.cc
  common/config.cc
  common/log.cc
)
target_include_directories(skyline_node PRIVATE
  "${NODE_INCLUDE_DIR}"
  "${CMAKE_CURRENT_BINARY_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
if(EXISTS "${SKYLINE_ENGINE_LIB}" AND EXISTS "${SKYLINE_ENGINE_HEADER}")
  target_sources(skyline_node PRIVATE
    host/flutter_window_backend.cc
    host/embedder/embedder.cc
  )
  target_include_directories(skyline_node PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/host"
    "${SKYLINE_ENGINE_ROOT}"
  )
  target_compile_definitions(skyline_node PRIVATE
    SKYLINE_HAVE_ENGINE=1
    "SKYLINE_DEFAULT_ICU=\"${SKYLINE_ENGINE_ROOT}/icudtl.dat\""
  )
  target_link_libraries(skyline_node PRIVATE
    "${SKYLINE_ENGINE_LIB}"
    Threads::Threads
    ${CMAKE_DL_LIBS}
  )
  target_link_options(skyline_node PRIVATE
    "-Wl,-rpath,${SKYLINE_ENGINE_ROOT}"
  )
  message(STATUS "skyline_node: Linux Flutter Engine backend at ${SKYLINE_ENGINE_ROOT}")
else()
  message(STATUS
    "skyline_node: engine not built (${SKYLINE_ENGINE_ROOT}); using StubWindowBackend. "
    "Run native/engine/fetch-engine.sh && native/engine/build-engine.sh.")
endif()
set_target_properties(skyline_node PROPERTIES
  PREFIX ""
  SUFFIX ".node"
  OUTPUT_NAME "skyline"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  # Build tree only: there are no install rules.  native/engine/
  # stage-devtools-addon.sh rewrites RUNPATH to $ORIGIN when staging.
  BUILD_RPATH "${SKYLINE_ENGINE_ROOT}"
)
# Node-API symbols are provided by the host process at load time.
if(NOT APPLE)
  target_link_options(skyline_node PRIVATE "-Wl,--allow-shlib-undefined")
endif()
# Build stamp for tools/build-status.js (addon-debug / addon-release, checked
# by devtools:stage).  It runs after every build of this tree, so it records
# the sources the up-to-date skyline.node was built from.
add_custom_target(skyline_node_stamp ALL
  COMMAND "${NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../tools/build-status.js"
    stamp addon --dir "${CMAKE_BINARY_DIR}"
  VERBATIM)
add_dependencies(skyline_node_stamp skyline_node)

# ---------------------------------------------------------------------------
# sharedMemory addon (native/shared-memory).
#
# Vendored from https://github.com/msojocs/skyline-shared-memory so the
# repository no longer needs a sibling checkout, vcpkg, or spdlog.  The addon
# owns /dev/shm/skyline_<key>.dat and exchanges frames with skyline.node; it
# lands next to skyline.node in the build directory.
# ---------------------------------------------------------------------------
if(WIN32)
  message(STATUS
    "shared_memory: the in-repo addon is built on Linux only; Wine oracle runs "
    "load the official sharedMemory.module from the Windows resources")
else()
  set(SKYLINE_SHARED_MEMORY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shared-memory")
  add_library(shared_memory MODULE
    "${SKYLINE_SHARED_MEMORY_DIR}/src/main.cc"
    "${SKYLINE_SHARED_MEMORY_DIR}/src/logger.cc"
    "${SKYLINE_SHARED_MEMORY_DIR}/src/memory/set.cc"
    "${SKYLINE_SHARED_MEMORY_DIR}/src/memory/get.cc"
    "${SKYLINE_SHARED_MEMORY_DIR}/src/memory/remove.cc"
    "${SKYLINE_SHARED_MEMORY_DIR}/src/memory/manager.cc"
    "${SKYLINE_SHARED_MEMORY_DIR}/src/memory/compat.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/common/config.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/common/log.cc"
  )
  target_include_directories(shared_memory PRIVATE
    "${NODE_INCLUDE_DIR}"
    "${SKYLINE_SHARED_MEMORY_DIR}/third_party/node-addon-api"
    "${SKYLINE_SHARED_MEMORY_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
  )
  target_link_libraries(shared_memory PRIVATE Threads::Threads)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(shared_memory PRIVATE rt)
  endif()
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    # Keep the object layout stable across clean builds, as upstream did.
    target_compile_options(shared_memory PRIVATE
      "-frandom-seed=skyline_shared_memory")
  endif()
  if(NOT APPLE)
    target_link_options(shared_memory PRIVATE "-Wl,--allow-shlib-undefined")
  endif()
  set_target_properties(shared_memory PROPERTIES
    PREFIX ""
    SUFFIX ".node"
    OUTPUT_NAME "sharedMemory"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  message(STATUS
    "shared_memory: addon target enabled -> ${CMAKE_BINARY_DIR}/sharedMemory.node")
endif()

# ---------------------------------------------------------------------------
# Phase-3 stub of the private skyline.node runtime (Linux shared library).
#
# package:skyline resolves 73 symbols from this library and registers its Dart
# callbacks into an FFI table.  The stub implements the bootstrap surface and
# renders the Flutter UI; layout/paint/gesture behaviour is still a no-op.
# ---------------------------------------------------------------------------
# Runtime sources: the manifest is shared with the engine patch script and the
# conformance scanner.  Only [common] and [shared] translation units are
# compiled into the standalone libskyline.so; the engine embedder adds the
# [core] and [embedded] modules, and [core] also builds skyline_core below.
# [shared] paths are relative to native/.
set(SKYLINE_RUNTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/runtime")
file(STRINGS "${SKYLINE_RUNTIME_DIR}/sources.txt" SKYLINE_RUNTIME_MANIFEST)
set(_skyline_runtime_section "")
set(SKYLINE_RUNTIME_SOURCES "")
set(SKYLINE_CORE_SOURCES "")
foreach(_line IN LISTS SKYLINE_RUNTIME_MANIFEST)
  string(STRIP "${_line}" _line)
  if(_line STREQUAL "" OR _line MATCHES "^#")
    continue()
  endif()
  if(_line MATCHES "^\\[([a-z]+)\\]$")
    set(_skyline_runtime_section "${CMAKE_MATCH_1}")
    continue()
  endif()
  if(NOT _line MATCHES "\\.cc$")
    continue()
  endif()
  if(_skyline_runtime_section STREQUAL "common")
    list(APPEND SKYLINE_RUNTIME_SOURCES "${SKYLINE_RUNTIME_DIR}/${_line}")
  elseif(_skyline_runtime_section STREQUAL "core")
    list(APPEND SKYLINE_CORE_SOURCES "${SKYLINE_RUNTIME_DIR}/${_line}")
  elseif(_skyline_runtime_section STREQUAL "shared")
    list(APPEND SKYLINE_RUNTIME_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/${_line}")
  endif()
endforeach()
if(NOT SKYLINE_RUNTIME_SOURCES)
  message(FATAL_ERROR "runtime/sources.txt has no [common] sources")
endif()
if(NOT SKYLINE_CORE_SOURCES)
  message(FATAL_ERROR "runtime/sources.txt has no [core] sources")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${SKYLINE_RUNTIME_DIR}/sources.txt")

add_library(skyline_runtime SHARED ${SKYLINE_RUNTIME_SOURCES})
# Runtime headers are included relative to native/runtime (`ffi/...`,
# `internal/...`), like the engine copy (patch-skyline-runtime.sh).
target_include_directories(skyline_runtime PRIVATE
  "${SKYLINE_RUNTIME_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/include")
set_target_properties(skyline_runtime PROPERTIES
  PREFIX "lib"
  OUTPUT_NAME "skyline"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

set(SKYLINE_DART_DL_INCLUDE "")
foreach(candidate
    "${CMAKE_CURRENT_SOURCE_DIR}/engine/toolchain/dart-sdk/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/engine/checkout/engine/src/flutter/third_party/dart/runtime/include")
  if(EXISTS "${candidate}/dart_api_dl.h" AND EXISTS "${candidate}/dart_api_dl.c")
    set(SKYLINE_DART_DL_INCLUDE "${candidate}")
    break()
  endif()
endforeach()

if(SKYLINE_DART_DL_INCLUDE)
  target_sources(skyline_runtime PRIVATE "${SKYLINE_DART_DL_INCLUDE}/dart_api_dl.c")
  target_include_directories(skyline_runtime PRIVATE "${SKYLINE_DART_DL_INCLUDE}")
  message(STATUS "skyline_runtime: Dart API DL at ${SKYLINE_DART_DL_INCLUDE}")
else()
  message(STATUS "skyline_runtime: dart_api_dl.h not found; log messages will be opaque")
endif()

# ---------------------------------------------------------------------------
# runtime/core without the engine: the DOM, CSS, style resolution and layout
# depend on neither Dart nor Flutter, so the same [core] files the engine
# embeds build here as skyline_core.  It backs the doctest unit tests
# (native/test/core) and skyline_layout_cli, which replays op fixtures into
# layout snapshots (native/test/layout-cli.test.js).  rapidjson and doctest are
# vendored under native/third_party.
# ---------------------------------------------------------------------------
add_library(skyline_core STATIC
  ${SKYLINE_CORE_SOURCES}
  common/config.cc
  common/log.cc
)
target_include_directories(skyline_core PUBLIC
  "${SKYLINE_RUNTIME_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/rapidjson/include"
)
# The engine build defines it as well (flutter/third_party/rapidjson).
target_compile_definitions(skyline_core PUBLIC RAPIDJSON_HAS_STDSTRING=1)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  # The engine compiles core with -Wall -Wextra -Werror as well.
  set(SKYLINE_CORE_WARNINGS -Wall -Wextra -Werror -Wno-unused-parameter)
  target_compile_options(skyline_core PRIVATE ${SKYLINE_CORE_WARNINGS})
endif()

add_executable(skyline_layout_cli cli/layout_cli.cc)
target_link_libraries(skyline_layout_cli PRIVATE skyline_core)
target_compile_options(skyline_layout_cli PRIVATE ${SKYLINE_CORE_WARNINGS})

file(GLOB SKYLINE_CORE_TEST_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/test/core/*.cc")
add_executable(skyline_core_tests ${SKYLINE_CORE_TEST_SOURCES})
target_include_directories(skyline_core_tests PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/doctest")
target_link_libraries(skyline_core_tests PRIVATE skyline_core)
target_compile_options(skyline_core_tests PRIVATE ${SKYLINE_CORE_WARNINGS})
set_target_properties(skyline_layout_cli skyline_core_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# ---------------------------------------------------------------------------
# Headless Flutter engine host (phase 2).
#
# The engine is produced by native/engine/build-engine.sh into
# native/engine/out/linux-<arch>-debug/.  When it is absent we still define the
# target (as a stub returning exit 77) so CMake's generated build is stable and
# `npm run native:build` keeps working without the multi-GiB checkout.
# ---------------------------------------------------------------------------
option(SKYLINE_BUILD_HOST "Build the headless Flutter host" ON)

if(SKYLINE_BUILD_HOST)
  if(EXISTS "${SKYLINE_ENGINE_LIB}" AND EXISTS "${SKYLINE_ENGINE_HEADER}")
    add_executable(skyline_host
      host/main.cc
      host/frame_writer.cc
      host/embedder/embedder.cc
      common/config.cc
      common/log.cc
    )
    target_include_directories(skyline_host PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/host"
      "${CMAKE_CURRENT_SOURCE_DIR}/include"
      "${SKYLINE_ENGINE_ROOT}"
    )
    target_link_libraries(skyline_host PRIVATE
      "${SKYLINE_ENGINE_LIB}"
      Threads::Threads
      ${CMAKE_DL_LIBS}
    )
    set_target_properties(skyline_host PROPERTIES
      BUILD_RPATH "${SKYLINE_ENGINE_ROOT}"
    )
    message(STATUS "skyline_host: engine found at ${SKYLINE_ENGINE_ROOT}")
  else()
    add_executable(skyline_host host/unavailable_main.cc)
    message(STATUS
      "skyline_host: engine not built (${SKYLINE_ENGINE_ROOT}); using exit-77 stub. "
      "Run native/engine/fetch-engine.sh && native/engine/build-engine.sh.")
  endif()
endif()
