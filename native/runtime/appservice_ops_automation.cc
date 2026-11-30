// DevTools automation (tree dumps, GC, snapshots, runner messages,
// accessibility, app lifecycle) and its op family.

#include "internal/skyline_runtime_module.hh"
#include "internal/skyline_runtime_ops.hh"

namespace appservice {

// ---------------------------------------------------------------------------
// D10: DevTools automation (tree dumps, GC, snapshots, runner messages)
// ---------------------------------------------------------------------------

std::string EncodeBase64(const uint8_t* data, size_t size) {
  static const char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((size + 2) / 3) * 4);
  for (size_t i = 0; i < size; i += 3) {
    const uint32_t b0 = data[i];
    const uint32_t b1 = i + 1 < size ? data[i + 1] : 0;
    const uint32_t b2 = i + 2 < size ? data[i + 2] : 0;
    const uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
    out.push_back(kAlphabet[(triple >> 18) & 0x3F]);
    out.push_back(kAlphabet[(triple >> 12) & 0x3F]);
    out.push_back(i + 1 < size ? kAlphabet[(triple >> 6) & 0x3F] : '=');
    out.push_back(i + 2 < size ? kAlphabet[triple & 0x3F] : '=');
  }
  return out;
}

bool ReadDartBytes(Dart_Handle data, std::vector<uint8_t>* out) {
  if (data == nullptr || Dart_IsError(data) || Dart_IsNull(data)) return false;
  Dart_TypedData_Type type = Dart_TypedData_kInvalid;
  void* bytes = nullptr;
  intptr_t length = 0;
  if (Dart_IsError(Dart_TypedDataAcquireData(data, &type, &bytes, &length)) ||
      bytes == nullptr || length <= 0) {
    return false;
  }
  out->assign(static_cast<uint8_t*>(bytes),
              static_cast<uint8_t*>(bytes) + length);
  Dart_TypedDataReleaseData(data);
  return true;
}

bool WriteSnapshotFile(const char* prefix, uint32_t request_id,
                       const std::string& extension,
                       const std::vector<uint8_t>& bytes) {
  const std::string& dir = config::String(config::kSnapshotDir);
  if (dir.empty()) return false;
  char path[512];
  std::snprintf(path, sizeof(path), "%s/%s-%u.%s", dir.c_str(), prefix,
                request_id, extension.c_str());
  std::ofstream file(path, std::ios::binary);
  if (!file) return false;
  file.write(reinterpret_cast<const char*>(bytes.data()),
             static_cast<std::streamsize>(bytes.size()));
  return file.good();
}

void EmitSnapshotJson(const char* type, uint32_t request_id, int32_t width,
                      int32_t height, const char* format,
                      const std::vector<uint8_t>& bytes) {
  const std::string encoded = EncodeBase64(bytes.data(), bytes.size());
  std::string json = "{\"type\":\"";
  json += type;
  json += "\",\"requestId\":";
  json += std::to_string(request_id);
  if (width > 0 && height > 0) {
    json += ",\"width\":";
    json += std::to_string(width);
    json += ",\"height\":";
    json += std::to_string(height);
  }
  json += ",\"format\":\"";
  json += format;
  json += "\",\"byteLength\":";
  json += std::to_string(bytes.size());
  json += ",\"data\":\"";
  json += encoded;
  json += "\"}";
  EmitJsonEvent(json);
}

// Dart calls this back from `takeAppSnapshot` with (ptr, width, height, data).
void OnAppSnapshotResult(intptr_t ptr, int32_t width, int32_t height,
                         Dart_Handle data) {
  std::vector<uint8_t> bytes;
  const bool ok = ReadDartBytes(data, &bytes);
  const char* format = "rgba";
  if (!bytes.empty() && bytes.size() >= 8 && bytes[0] == 0x89 &&
      bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G') {
    format = "png";
  }
  SKY_LOG(kInfo, kLogRuntime,
          "app snapshot: request=%ld %dx%d format=%s bytes=%zu ok=%d",
          static_cast<long>(ptr), width, height, format, bytes.size(),
          ok ? 1 : 0);
  if (!ok) return;
  WriteSnapshotFile("snapshot-app", static_cast<uint32_t>(ptr),
                    std::strcmp(format, "png") == 0 ? "png" : "rgba", bytes);
  EmitSnapshotJson("appSnapshot", static_cast<uint32_t>(ptr), width, height,
                   format, bytes);
}

// Dart calls this back from `YGNodeTakeSnapshot` with (ptr, data).
void OnNodeSnapshotResult(intptr_t ptr, Dart_Handle data) {
  std::vector<uint8_t> bytes;
  const bool ok = ReadDartBytes(data, &bytes);
  const char* format = "rgba";
  if (!bytes.empty() && bytes.size() >= 8 && bytes[0] == 0x89 &&
      bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G') {
    format = "png";
  }
  SKY_LOG(kInfo, kLogRuntime,
          "node snapshot: request=%ld format=%s bytes=%zu ok=%d",
          static_cast<long>(ptr), format, bytes.size(), ok ? 1 : 0);
  if (!ok) return;
  WriteSnapshotFile("snapshot-node", static_cast<uint32_t>(ptr),
                    std::strcmp(format, "png") == 0 ? "png" : "rgba", bytes);
  EmitSnapshotJson("nodeSnapshot", static_cast<uint32_t>(ptr), 0, 0, format,
                   bytes);
}

void DumpTree(bool elements) {
  SKY_DCHECK_UI_THREAD();
  const RuntimeCallbacks& cb = AutomationCallbacks();
  auto* dump = elements ? cb.dump_element_tree : cb.dump_render_tree;
  SKY_LOG(kInfo, kLogRuntime, "%s requested (callback=%s)",
          elements ? "DumpElementTree" : "DumpRenderTree",
          dump != nullptr ? "yes" : "no");
  if (dump != nullptr) dump();
}

void CollectGarbage() {
  SKY_DCHECK_UI_THREAD();
  auto* collect = AutomationCallbacks().collect_garbage;
  SKY_LOG(kInfo, kLogRuntime, "CollectGarbage requested (callback=%s)",
          collect != nullptr ? "yes" : "no");
  if (collect != nullptr) collect();
}

void SendMessageToRunner(const std::string& message) {
  SKY_DCHECK_UI_THREAD();
  auto* send = AutomationCallbacks().send_message_to_runner;
  SKY_LOG(kInfo, kLogRuntime, "SendMessageToRunner: \"%s\" (callback=%s)",
          message.c_str(), send != nullptr ? "yes" : "no");
  if (send != nullptr) {
    Dart_Handle text = Dart_NewStringFromCString(message.c_str());
    if (!Dart_IsError(text)) send(text);
  }
}

void TakeAppSnapshot(uint32_t request_id, double scale, bool compressed) {
  SKY_DCHECK_UI_THREAD();
  auto* take = AutomationCallbacks().take_app_snapshot;
  SKY_LOG(kInfo, kLogRuntime,
          "TakeAppSnapshot: request=%u scale=%g compressed=%d (callback=%s)",
          request_id, scale, compressed ? 1 : 0,
          take != nullptr ? "yes" : "no");
  if (take == nullptr) return;
  take(static_cast<intptr_t>(request_id), scale, compressed ? 1 : 0,
       reinterpret_cast<void*>(&OnAppSnapshotResult));
}

void SnapshotNode(uint32_t node_id, uint8_t format, uint32_t request_id) {
  SKY_DCHECK_UI_THREAD();
  DomNode* node = FindNode(node_id);
  if (node == nullptr) {
    SKY_LOG(kWarning, kLogRuntime, "node snapshot: node #%u not found",
            node_id);
    return;
  }
  // `<snapshot>` elements carry a SkylineSnapshot widget; SnapshotTakeSnapshot
  // paints it offscreen and calls back through SceneToImage.
  if (HandlesOf(node).snapshot_p != nullptr) {
    auto* take = AutomationCallbacks().snapshot_take_snapshot;
    SKY_LOG(
        kInfo, kLogRuntime,
        "snapshot widget request: node=#%u format=%u request=%u (callback=%s)",
        node_id, static_cast<unsigned>(format), request_id,
        take != nullptr ? "yes" : "no");
    if (take == nullptr) return;
    g_pending_node_snapshot_request = static_cast<int32_t>(request_id);
    const uint8_t ok =
        take(Dart_HandleFromPersistent(HandlesOf(node).snapshot_p), format,
             reinterpret_cast<intptr_t>(&OnNodeSnapshotResult));
    g_pending_node_snapshot_request = 0;
    SKY_LOG(kInfo, kLogRuntime, "snapshot widget: node=#%u accepted=%u",
            node_id, static_cast<unsigned>(ok));
    return;
  }
  if (HandlesOf(node).yoga_node_p == nullptr) {
    SKY_LOG(kInfo, kLogRuntime, "node snapshot: node #%u not materialized",
            node_id);
    return;
  }
  auto* take = AutomationCallbacks().yg_node_take_snapshot;
  SKY_LOG(kInfo, kLogRuntime,
          "node snapshot request: node=#%u format=%u request=%u (callback=%s)",
          node_id, static_cast<unsigned>(format), request_id,
          take != nullptr ? "yes" : "no");
  if (take == nullptr) return;
  // YGNodeRenderObject.takeSnapshotAsync asserts that the render object is a
  // repaint boundary; DevTools asks for snapshots lazily, so enable it now.
  auto* set_boundary = AutomationCallbacks().yg_node_set_is_repaint_boundary;
  Dart_Handle yoga = Dart_HandleFromPersistent(HandlesOf(node).yoga_node_p);
  if (set_boundary != nullptr) set_boundary(yoga, 1);
  take(yoga, format, static_cast<intptr_t>(request_id),
       reinterpret_cast<void*>(&OnNodeSnapshotResult));
}

void SetUserGesture(bool in_progress) {
  SKY_DCHECK_UI_THREAD();
  const RuntimeCallbacks& cb = AutomationCallbacks();
  auto* callback = in_progress ? cb.start_user_gesture : cb.stop_user_gesture;
  SKY_LOG(kInfo, kLogRuntime, "user gesture: %s (callback=%s)",
          in_progress ? "start" : "stop", callback != nullptr ? "yes" : "no");
  if (callback != nullptr) callback();
  char buffer[96];
  std::snprintf(buffer, sizeof(buffer),
                "{\"type\":\"userGesture\",\"inProgress\":%s}",
                in_progress ? "true" : "false");
  EmitJsonEvent(buffer);
}

void RelaunchApp(uint8_t open_type) {
  SKY_DCHECK_UI_THREAD();
  auto* relaunch = AutomationCallbacks().relaunch_app;
  SKY_LOG(kInfo, kLogRuntime, "RelaunchApp: openType=%u (callback=%s)",
          static_cast<unsigned>(open_type), relaunch != nullptr ? "yes" : "no");
  if (relaunch != nullptr) relaunch(open_type);
}

void ShutdownApplication() {
  SKY_DCHECK_UI_THREAD();
  auto* shutdown = AutomationCallbacks().shutdown_application;
  SKY_LOG(kInfo, kLogRuntime, "ShutdownApplication requested (callback=%s)",
          shutdown != nullptr ? "yes" : "no");
  if (shutdown != nullptr) shutdown();
}

bool QueryAccessibilityBoldText() {
  auto* bold = AutomationCallbacks().accessibility_bold_text_enabled;
  if (bold == nullptr) return false;
  return bold() != 0;
}

void NotifyAccessibilitySink(int32_t kind, int32_t value) {
  SkylineAccessibilitySink sink = SharedState().accessibility_sink.load();
  if (sink != nullptr) sink(kind, value);
}

bool IsAutomationOpKind(const char* kind) {
  return kind != nullptr && (std::strcmp(kind, "accessibility") == 0 ||
                             std::strcmp(kind, "dumpElementTree") == 0 ||
                             std::strcmp(kind, "dumpRenderTree") == 0 ||
                             std::strcmp(kind, "collectGarbage") == 0 ||
                             std::strcmp(kind, "sendMessageToRunner") == 0 ||
                             std::strcmp(kind, "takeAppSnapshot") == 0 ||
                             std::strcmp(kind, "snapshotNode") == 0 ||
                             std::strcmp(kind, "userGesture") == 0 ||
                             std::strcmp(kind, "relaunchApp") == 0 ||
                             std::strcmp(kind, "shutdownApplication") == 0);
}

bool ApplyAutomationOperation(const char* kind, const rapidjson::Value& op) {
  if (std::strcmp(kind, "accessibility") == 0) {
    const bool enabled = MemberNumber(op, "enabled", 0.0f) != 0.0f;
    SharedState().accessibility_enabled.store(enabled ? 1 : 0);
    SKY_LOG(kInfo, kLogRuntime, "accessibility: enabled=%d (automation)",
            enabled ? 1 : 0);
    // Enable the semantics tree before the accessibility feature flag: the
    // page's root `ExcludeSemantics` wrapper rebuilds when MediaQuery reports
    // accessibleNavigation, and it must observe semanticsEnabled == true then.
    NotifyAccessibilitySink(SKYLINE_ACCESSIBILITY_SEMANTICS, enabled ? 1 : 0);
    NotifyAccessibilitySink(SKYLINE_ACCESSIBILITY_FEATURES, enabled ? 1 : 0);
  } else if (std::strcmp(kind, "dumpElementTree") == 0) {
    DumpTree(true);
  } else if (std::strcmp(kind, "dumpRenderTree") == 0) {
    DumpTree(false);
  } else if (std::strcmp(kind, "collectGarbage") == 0) {
    CollectGarbage();
  } else if (std::strcmp(kind, "sendMessageToRunner") == 0) {
    SendMessageToRunner(MemberText(op, "message", ""));
  } else if (std::strcmp(kind, "takeAppSnapshot") == 0) {
    TakeAppSnapshot(MemberUint(op, "requestId", 0),
                    static_cast<double>(MemberNumber(op, "scale", 1.0f)),
                    MemberNumber(op, "compressed", 1.0f) != 0.0f);
  } else if (std::strcmp(kind, "snapshotNode") == 0) {
    SnapshotNode(MemberUint(op, "id", 0),
                 static_cast<uint8_t>(MemberNumber(op, "format", 4.0f)),
                 MemberUint(op, "requestId", 0));
  } else if (std::strcmp(kind, "userGesture") == 0) {
    SetUserGesture(MemberNumber(op, "active", 0.0f) != 0.0f);
  } else if (std::strcmp(kind, "relaunchApp") == 0) {
    RelaunchApp(static_cast<uint8_t>(MemberNumber(op, "openType", 0.0f)));
  } else if (std::strcmp(kind, "shutdownApplication") == 0) {
    ShutdownApplication();
  } else {
    return false;
  }
  return true;
}

}  // namespace appservice
