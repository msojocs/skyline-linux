// Resource/font/HTTP platform channels.

#include "internal/skyline_runtime_module.hh"

#ifdef SKYLINE_EMBEDDED
// ---------------------------------------------------------------------------
// Resource loading (platform channel)
//
// `package:skyline` calls these when a font/image resource is requested.  Paths
// resolve against `SKYLINE_RESOURCE_ROOT` (absolute paths and file:// are used
// as-is).  Async results are delivered on the UI task runner by invoking the
// registered `NotifyResourceLoad` callback; calling back into Dart inside the
// original FFI call would violate the VM's callback rules.
// ---------------------------------------------------------------------------

namespace {

std::string ResourcePathFromDart(Dart_Handle value) {
  if (!Dart_IsString(value)) return {};
  const char* text = nullptr;
  if (Dart_IsError(Dart_StringToCString(value, &text)) || text == nullptr) {
    return {};
  }
  return text;
}


Dart_Handle NewResourceData(const std::vector<uint8_t>& bytes) {
  Dart_Handle data =
      Dart_NewTypedData(Dart_TypedData_kUint8,
                        static_cast<intptr_t>(bytes.size()));
  if (Dart_IsError(data)) return data;
  if (bytes.empty()) return data;
  Dart_TypedData_Type type = Dart_TypedData_kInvalid;
  void* raw = nullptr;
  intptr_t length = 0;
  Dart_Handle status = Dart_TypedDataAcquireData(data, &type, &raw, &length);
  if (!Dart_IsError(status) && type == Dart_TypedData_kUint8 &&
      raw != nullptr && length == static_cast<intptr_t>(bytes.size())) {
    std::memcpy(raw, bytes.data(), bytes.size());
  }
  Dart_TypedDataReleaseData(data);
  return data;
}

// Font/resource cache.  `package:skyline` may request the same font or asset
// repeatedly; keep small payloads in memory for the replay lifetime.
std::unordered_map<std::string, std::vector<uint8_t>>& ResourceCache() {
  static auto* cache =
      new std::unordered_map<std::string, std::vector<uint8_t>>();
  return *cache;
}

bool LoadResourceBytes(const std::string& path, std::vector<uint8_t>* out,
                       bool* from_cache) {
  if (from_cache != nullptr) *from_cache = false;
  auto& cache = ResourceCache();
  const auto found = cache.find(path);
  if (found != cache.end()) {
    *out = found->second;
    if (from_cache != nullptr) *from_cache = true;
    return true;
  }
  if (!ReadResourceBytes(path, out)) return false;
  constexpr size_t kMaxCachedBytes = 4u * 1024u * 1024u;
  if (out->size() <= kMaxCachedBytes) cache.emplace(path, *out);
  return true;
}

}  // namespace

SKYLINE_EXPORT extern "C" Dart_Handle LoadResourceSync(void* /*runtime_ptr*/,
                                                       Dart_Handle path) {
  const std::string requested = ResourcePathFromDart(path);
  const std::string resolved = ResolveResourcePath(requested);
  std::vector<uint8_t> bytes;
  bool from_cache = false;
  const bool ok = LoadResourceBytes(resolved, &bytes, &from_cache);
  SKY_LOG(kDebug, kLogRuntime, "LoadResourceSync: %s -> %s (%s, %zu bytes%s)",
          requested.c_str(), resolved.c_str(), ok ? "ok" : "missing",
          bytes.size(), from_cache ? ", cache" : "");
  return NewResourceData(bytes);
}
SKYLINE_FFI_CHECK(LoadResourceSync);

// `callback_id` is an IntPtr in the Dart signature; NotifyResourceLoad takes
// it back as a byte.
SKYLINE_EXPORT extern "C" void LoadResourceAsync(void* runtime_ptr,
                                                 void* /*window_ptr*/,
                                                 Dart_Handle path,
                                                 intptr_t callback_id) {
  const std::string requested = ResourcePathFromDart(path);
  auto* runtime = static_cast<Runtime*>(runtime_ptr);
  RuntimeHolder* holder = runtime != nullptr ? runtime->holder : &g_fallback_holder;
  auto runner = UiTaskRunner();
  if (!runner) return;
  runner->PostTask([holder, requested, callback_id]() {
    DartApiScope scope;
    const std::string resolved = ResolveResourcePath(requested);
    std::vector<uint8_t> bytes;
    bool from_cache = false;
    const bool ok = LoadResourceBytes(resolved, &bytes, &from_cache);
    Dart_Handle payload = NewResourceData(bytes);
    auto* callback = CallbacksOf(holder).notify_resource_load;
    if (callback != nullptr && payload != nullptr && !Dart_IsError(payload)) {
      callback(static_cast<uint8_t>(callback_id), payload);
    }
    SKY_LOG(kDebug, kLogRuntime,
            "LoadResourceAsync: %s -> %s (%s, %zu bytes, id=%d, notified=%s%s)",
            requested.c_str(), resolved.c_str(), ok ? "ok" : "missing",
            bytes.size(), static_cast<int>(callback_id),
            callback != nullptr ? "yes" : "no", from_cache ? ", cache" : "");
  });
}
SKYLINE_FFI_CHECK(LoadResourceAsync);

// ---------------------------------------------------------------------------
// In-memory font state
//
// `FontFace.load()` (package:skyline/utils/font_face.dart) registers families
// with `AddPendingFont` while the @font-face request is in flight and calls
// `RemovePendingFont` once FontLoader resolves.  Loading proceeds with the
// fallback chain in the meantime; when the family stops being pending we
// re-apply the text widgets that reference it so the newly registered font is
// picked up without rebuilding (and re-loading) the whole page.  Layout
// measured that text with the fallback fonts, so the page is laid out again
// in place.
// ---------------------------------------------------------------------------

bool TextUsesFontFamily(const appservice::DomNode* node,
                        const std::string& family) {
  if (node == nullptr) return false;
  for (const std::string& candidate : node->style.font_families) {
    if (candidate == family) return true;
  }
  return false;
}

bool PageUsesFontFamily(const std::string& family) {
  if (appservice::g_page == nullptr) return false;
  for (const auto& entry : appservice::g_page->nodes) {
    if (TextUsesFontFamily(entry.second, family)) return true;
  }
  return false;
}

void RelayoutTextForFont(RuntimeHolder* holder, const std::string& family) {
  if (holder == nullptr || appservice::g_page == nullptr) return;
  auto* apply = CallbacksOf(holder).text_apply_update;
  auto* mark_needs_layout = CallbacksOf(holder).mark_yg_node_needs_layout;
  size_t relaid_out = 0;
  for (const auto& entry : appservice::g_page->nodes) {
    appservice::DomNode* node = entry.second;
    if (node == nullptr || node->tag != "text" ||
        !TextUsesFontFamily(node, family)) {
      continue;
    }
    if (apply != nullptr && HandlesOf(node).text_widget_p != nullptr) {
      apply(Dart_HandleFromPersistent(HandlesOf(node).text_widget_p), 0);
      relaid_out++;
    }
    if (mark_needs_layout != nullptr &&
        HandlesOf(node).yoga_node_p != nullptr) {
      mark_needs_layout(Dart_HandleFromPersistent(HandlesOf(node).yoga_node_p));
    }
  }
  if (relaid_out > 0 && appservice::TextMetricsFollowFonts()) {
    appservice::RelayoutAppServicePage(holder);
  }
  SKY_LOG(kInfo, kLogRuntime, "font relayout: %s (%zu text node(s))",
          family.c_str(), relaid_out);
}

SKYLINE_EXPORT extern "C" void AddPendingFont(void* /*runtime_ptr*/,
                                              Dart_Handle family_handle) {
  const char* text = nullptr;
  if (Dart_IsError(Dart_StringToCString(family_handle, &text)) ||
      text == nullptr) {
    return;
  }
  const std::string family(text);
  appservice::Fonts().pending.insert(family);
  appservice::Fonts().status[family] = -1;
  SKY_LOG(kInfo, kLogRuntime, "AddPendingFont: %s (pending=%zu)",
          family.c_str(), appservice::Fonts().pending.size());
}
SKYLINE_FFI_CHECK(AddPendingFont);

SKYLINE_EXPORT extern "C" void RemovePendingFont(void* /*runtime_ptr*/,
                                                 Dart_Handle family_handle) {
  const char* text = nullptr;
  if (Dart_IsError(Dart_StringToCString(family_handle, &text)) ||
      text == nullptr) {
    return;
  }
  const std::string family(text);
  appservice::Fonts().pending.erase(family);
  // Text measured while the family was pending used its fallbacks.
  appservice::ClearTextMetricsCache();
  const bool used = PageUsesFontFamily(family);
  const auto status_it = appservice::Fonts().status.find(family);
  const int last_status =
      status_it != appservice::Fonts().status.end() ? status_it->second : -2;
  SKY_LOG(kInfo, kLogRuntime,
          "RemovePendingFont: %s (pending=%zu, used=%d, status=%d)",
          family.c_str(), appservice::Fonts().pending.size(), used ? 1 : 0,
          last_status);
  if (!used || appservice::g_page == nullptr ||
      appservice::g_page->holder == nullptr) {
    return;
  }
  RuntimeHolder* holder = appservice::g_page->holder;
  auto runner = UiTaskRunner();
  if (!runner) return;
  runner->PostTask([holder, family]() {
    DartApiScope scope;
    RelayoutTextForFont(holder, family);
  });
}
SKYLINE_FFI_CHECK(RemovePendingFont);

SKYLINE_EXPORT extern "C" void NotifyFontFaceLoad(void* /*runtime_ptr*/,
                                                  int32_t callback_id,
                                                  int32_t status) {
  std::string family;
  const auto found = appservice::Fonts().callback_families.find(callback_id);
  if (found != appservice::Fonts().callback_families.end()) {
    family = found->second;
    appservice::Fonts().status[family] = status;
    appservice::Fonts().callback_families.erase(found);
  }
  SKY_LOG(kInfo, kLogRuntime,
          "NotifyFontFaceLoad: id=%d status=%d family=%s (pending=%zu)",
          callback_id, status, family.c_str(),
          appservice::Fonts().pending.size());
}
SKYLINE_FFI_CHECK(NotifyFontFaceLoad);

// ---------------------------------------------------------------------------
// HTTP platform channel
//
// `HttpForwarder.httpGet` (package:skyline/utils/http_forwarder.dart) calls the
// `ForwardHttpGet` export.  The actual request is performed by Dart's own
// `RequestHttpResource` implementation (`dart:io` HttpClient for DevTools), so
// the native side only bridges the two: it hands Dart a C callback and later
// forwards the payload to `OnForwardHttpGetResponse` on the UI runner.
// ---------------------------------------------------------------------------

namespace {

struct PendingHttpGet {
  Dart_PersistentHandle callback = nullptr;
  RuntimeHolder* holder = nullptr;
  std::string url;
  bool via_shell = false;
};

std::unordered_map<uint32_t, PendingHttpGet> g_pending_http_gets;
uint32_t g_next_http_get_id = kHttpGetRequestIdBase;

void DeliverPendingHttpGet(uint32_t request_id, std::vector<uint8_t> bytes);

extern "C" void OnHttpResourceResponse(intptr_t /*runtime_ptr*/,
                                       uint32_t request_id, Dart_Handle data,
                                       uint8_t /*from_cache*/);

void IssueDartHttpGet(RuntimeHolder* holder, uint32_t request_id,
                      const std::string& url) {
  auto* request = CallbacksOf(holder).request_http_resource;
  if (request == nullptr) {
    SKY_LOG(kWarning, kLogRuntime,
            "ForwardHttpGet: RequestHttpResource callback missing");
    DeliverPendingHttpGet(request_id, {});
    return;
  }
  Dart_Handle url_handle = Dart_NewStringFromCString(url.c_str());
  request(request_id, url_handle,
          reinterpret_cast<void*>(&OnHttpResourceResponse));
}

void StartDartHttpGet(RuntimeHolder* holder, uint32_t request_id,
                      const std::string& url) {
  auto runner = UiTaskRunner();
  if (!runner) {
    DeliverPendingHttpGet(request_id, {});
    return;
  }
  runner->PostTask([holder, request_id, url]() {
    DartApiScope scope;
    IssueDartHttpGet(holder, request_id, url);
  });
}

extern "C" void OnHttpResourceResponse(intptr_t /*runtime_ptr*/,
                                       uint32_t request_id, Dart_Handle data,
                                       uint8_t /*from_cache*/) {
  std::vector<uint8_t> bytes;
  if (data != nullptr && !Dart_IsNull(data) && !Dart_IsError(data)) {
    Dart_TypedData_Type type = Dart_TypedData_kInvalid;
    void* raw = nullptr;
    intptr_t length = 0;
    if (!Dart_IsError(Dart_TypedDataAcquireData(data, &type, &raw, &length)) &&
        raw != nullptr && length > 0) {
      bytes.assign(static_cast<uint8_t*>(raw),
                   static_cast<uint8_t*>(raw) + length);
    }
    Dart_TypedDataReleaseData(data);
  }
  DeliverPendingHttpGet(request_id, std::move(bytes));
}

void DeliverPendingHttpGet(uint32_t request_id, std::vector<uint8_t> bytes) {
  auto found = g_pending_http_gets.find(request_id);
  if (found == g_pending_http_gets.end()) return;
  PendingHttpGet pending = found->second;
  if (bytes.empty() && pending.via_shell) {
    pending.via_shell = false;
    g_pending_http_gets[request_id] = pending;
    SKY_LOG(kInfo, kLogRuntime,
            "ForwardHttpGet %u: shell fetch empty, falling back to dart:io",
            request_id);
    StartDartHttpGet(pending.holder, request_id, pending.url);
    return;
  }
  g_pending_http_gets.erase(found);
  auto runner = UiTaskRunner();
  if (!runner) {
    if (pending.callback != nullptr) Dart_DeletePersistentHandle(pending.callback);
    return;
  }
  runner->PostTask([pending, bytes = std::move(bytes)]() {
    DartApiScope scope;
    Dart_Handle payload = Dart_Null();
    if (!bytes.empty()) {
      payload = Dart_NewTypedData(Dart_TypedData_kUint8,
                                  static_cast<intptr_t>(bytes.size()));
      if (!Dart_IsError(payload)) {
        Dart_TypedData_Type type = Dart_TypedData_kInvalid;
        void* raw = nullptr;
        intptr_t length = 0;
        if (!Dart_IsError(Dart_TypedDataAcquireData(payload, &type, &raw,
                                                   &length)) &&
            raw != nullptr) {
          std::memcpy(raw, bytes.data(),
                      std::min<size_t>(bytes.size(),
                                       static_cast<size_t>(length)));
          Dart_TypedDataReleaseData(payload);
        }
      }
    }
    auto* callback = CallbacksOf(pending.holder).on_forward_http_get_response;
    if (callback != nullptr && pending.callback != nullptr) {
      callback(payload, Dart_HandleFromPersistent(pending.callback));
    }
    if (pending.callback != nullptr)
      Dart_DeletePersistentHandle(pending.callback);
  });
}

}  // namespace

SKYLINE_EXPORT extern "C" void SkylineSetHttpRequestSink(
    SkylineHttpRequestSink sink, SkylineHasHttpRequestCallbackFn has) {
  SharedState().http_request_sink.store(sink);
  SharedState().http_available.store(has);
}

// Addon JS thread -> runtime: the DevTools pageframe finished a shell fetch.
SKYLINE_EXPORT extern "C" void SkylineNotifyHttpRequestComplete(
    uint32_t request_id, const uint8_t* data, int32_t length,
    uint8_t /*from_cache*/) {
  std::vector<uint8_t> bytes;
  if (data != nullptr && length > 0) {
    bytes.assign(data, data + length);
  }
  // Called from the addon JS thread: hop onto the engine UI task runner.
  PostToUiIfReady([request_id, bytes = std::move(bytes)]() {
    if (request_id >= kHttpGetRequestIdBase) {
      DeliverPendingHttpGet(request_id, bytes);
    } else {
      appservice::DeliverImagePayload(request_id, std::move(bytes));
    }
  });
}

SKYLINE_EXPORT extern "C" void ForwardHttpGet(void* runtime_ptr,
                                              void* /*window_ptr*/,
                                              Dart_Handle url,
                                              Dart_Handle callback) {
  if (callback == nullptr || Dart_IsNull(callback)) return;
  auto* runtime = static_cast<Runtime*>(runtime_ptr);
  RuntimeHolder* holder = runtime != nullptr ? runtime->holder : &g_fallback_holder;
  const std::string requested = ResourcePathFromDart(url);
  const uint32_t request_id = ++g_next_http_get_id;
  const bool via_shell = ShellHttpAvailable();
  PendingHttpGet pending;
  pending.callback = Dart_NewPersistentHandle(callback);
  pending.holder = holder;
  pending.url = requested;
  pending.via_shell = via_shell;
  g_pending_http_gets[request_id] = pending;

  auto runner = UiTaskRunner();
  if (!runner) {
    g_pending_http_gets.erase(request_id);
    Dart_DeletePersistentHandle(pending.callback);
    return;
  }
  SKY_LOG(kDebug, kLogRuntime, "ForwardHttpGet: id=%u url=%s%s", request_id,
          requested.c_str(), via_shell ? " (shell)" : "");
  runner->PostTask([holder, request_id, requested, via_shell, runner]() {
    if (via_shell) {
      RequestShellHttp(request_id, requested);
      runner->PostDelayedTask(
          [holder, request_id, requested]() {
            auto found = g_pending_http_gets.find(request_id);
            if (found == g_pending_http_gets.end() ||
                !found->second.via_shell) {
              return;
            }
            found->second.via_shell = false;
            SKY_LOG(kWarning, kLogRuntime,
                    "ForwardHttpGet %u: shell timeout, falling back to dart:io",
                    request_id);
            StartDartHttpGet(holder, request_id, requested);
          },
          fml::TimeDelta::FromMilliseconds(2000));
      return;
    }
    DartApiScope scope;
    IssueDartHttpGet(holder, request_id, requested);
  });
}
SKYLINE_FFI_CHECK(ForwardHttpGet);
#endif  // SKYLINE_EMBEDDED
#ifdef SKYLINE_EMBEDDED
SKYLINE_EXPORT extern "C" void HandleGestureEvent(void* /*runtime_ptr*/,
                                                  int32_t handler_id,
                                                  int32_t gesture_type,
                                                  void* /*data*/,
                                                  int32_t /*bytes*/) {
  SKY_LOG(kDebug, kLogRuntime, "HandleGestureEvent: handler=%d type=%d",
          handler_id, gesture_type);
}
SKYLINE_FFI_CHECK(HandleGestureEvent);
#endif
