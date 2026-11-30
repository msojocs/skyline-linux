#pragma once
// FFI types shared by the embedded runtime modules.  The Dart callback
// signatures, hashes and RuntimeCallbacks are generated from the kernel
// inventory (ffi/skyline_ffi_callbacks.hh, included by skyline_runtime_abi.hh).
#include "skyline_runtime_abi.hh"
#include "skyline_runtime_state.hh"

// The callbacks registered into `holder`'s FFI table; an empty set when the
// holder or its table is missing, so call sites only test the member.
inline const RuntimeCallbacks& CallbacksOf(const RuntimeHolder* holder) {
  static const RuntimeCallbacks kNone;
  return holder != nullptr && holder->ffi_table != nullptr
             ? holder->ffi_table->callbacks
             : kNone;
}

// `ExternalGradientStop` (package:skyline/core/ffi_registry.dart): the stops
// array passed to NewLinearGradient / NewRadialGradient.
struct GradientStopNative {
  double value;
  uint8_t isPercent;
};

// `OnSnapshotCallbackNative`: (ptr, Uint8List data), the callback handed to
// YGNodeTakeSnapshot / SnapshotTakeSnapshot.
using NodeSnapshotCallback = void (*)(intptr_t ptr, Dart_Handle data);

// Accessibility state is shared between the Dart runtime layer and the host
// embedder, which installs `SkylineSetAccessibilitySink` (kinds in
// skyline/runtime_api.h).
inline std::atomic<int32_t> g_accessibility_enabled{0};
inline std::atomic<int32_t> g_accessibility_bold_text{0};
inline bool ShellHttpAvailable() {
  auto* has = SharedState().http_available.load();
  return has != nullptr && has() != 0;
}

inline void RequestShellHttp(uint32_t request_id, const std::string& url) {
  auto sink = SharedState().http_request_sink.load();
  if (sink != nullptr) sink(request_id, url.c_str());
}
// SnapshotTakeSnapshot is synchronous: SceneToImage runs inside the call, so
// this carries the DevTools request id into the snapshot callback.
inline std::atomic<int32_t> g_pending_node_snapshot_request{0};
