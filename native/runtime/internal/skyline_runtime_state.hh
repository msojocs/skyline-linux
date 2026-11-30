#pragma once
// Runtime state shared between the engine UI thread and the threads that call
// the skyline/runtime_api.h exports (the addon's JS thread, host threads).
//
// Everything else in the replay (appservice::g_page and the node maps, image,
// font and animation state) belongs to the UI thread: the exports post their
// work there, and the functions that touch it start with
// SKY_DCHECK_UI_THREAD().
#include "core/environment.hh"
#include "skyline_runtime_abi.hh"

// Layout geometry published for the appservice selector-query APIs
// (`createSelectorQuery().boundingClientRect`).  The appservice JS queries node
// geometry synchronously from the NAPI thread while the UI thread may be
// building a page, so keep an immutable, mutex-protected snapshot instead of
// walking the live tree.
struct NodeRectSnapshot {
  float left = 0.0f;
  float top = 0.0f;
  float width = 0.0f;
  float height = 0.0f;
  // Stacking order among siblings; the appservice hit test uses it to pick the
  // visually topmost target (e.g. a navigation bar above a full-screen image).
  float z_index = 0.0f;
  // 1 when CSS pointer-events: none; the appservice mirror hit test must skip
  // this node and its subtree.
  float pointer_events = 0.0f;
};
struct RuntimeState {
  // The engine UI task runner and the live-ops handoff, guarded by `mutex`.
  std::mutex mutex;
  fml::RefPtr<fml::TaskRunner> ui_runner;
  // Set once the Dart app runs (NotifyFlutterReady); bridge calls are posted
  // to `ui_runner` only from then on.
  bool live_ready = false;
  // The batch that arrived before `live_ready`, applied when it is set.
  std::string pending_live_ops;
  // The media environment of style resolution and layout: the viewport from
  // CreateWindow and the safe-area insets from SkylineSetSafeAreaInsets.
  appservice::MediaEnvironment media;

  // Sinks installed through runtime_api.h.
  std::atomic<SkylineScrollEventSink> scroll_sink{nullptr};
  std::atomic<SkylineWidgetEventSink> widget_sink{nullptr};
  std::atomic<SkylineJsonEventSink> json_sink{nullptr};
  std::atomic<SkylineAccessibilitySink> accessibility_sink{nullptr};
  // DevTools shell HTTP bridge: the addon proxies `setHttpRequestCallback`
  // (window.fetch in the pageframe renderer) so network requests show up in
  // the DevTools Network panel instead of an in-engine dart:io socket.
  std::atomic<SkylineHttpRequestSink> http_request_sink{nullptr};
  std::atomic<SkylineHasHttpRequestCallbackFn> http_available{nullptr};
  // The accessibility state Dart reports (UpdateAccessibility,
  // OnAccessibilityFeaturesChanged) or automation requests; the host reads it
  // through SkylineGetAccessibilityState.
  std::atomic<int32_t> accessibility_enabled{0};
  std::atomic<int32_t> accessibility_bold_text{0};

  // Node geometry for SkylineGetNodeRect, published by the UI thread
  // (PublishNodeRects), guarded by `rect_mutex`.
  std::mutex rect_mutex;
  std::unordered_map<uint32_t, NodeRectSnapshot> rects;
};

RuntimeState& SharedState();

// A copy of the UI task runner; null until the runtime has run on the UI
// thread.
fml::RefPtr<fml::TaskRunner> SharedUiRunner();
// UI thread: records the current task runner as the UI runner.
void RememberUiRunner();
// A copy of the current media environment.
appservice::MediaEnvironment SharedMedia();
// Whether the caller runs on the UI thread (true while it is not known yet).
bool OnUiThread();

// Debug engines report a UI-thread-only function that runs elsewhere, once
// per function, as an error log line (tests fail on it).
#ifndef NDEBUG
void DcheckUiThread(const char* function);
#define SKY_DCHECK_UI_THREAD() DcheckUiThread(__func__)
#else
#define SKY_DCHECK_UI_THREAD() static_cast<void>(0)
#endif
