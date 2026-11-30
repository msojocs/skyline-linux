// skyline_layout_cli: replays the DOM operations of an op fixture
// (test/fixtures/*.ops.json) through runtime/core and prints the layout
// snapshots in the SKYLINE_LAYOUT_DUMP format, without an engine.
//
//   skyline_layout_cli [--viewport WxH] <fixture.ops.json>
//
// Every batch (the fixture's `ops`, then each `updates[].ops`) is applied,
// styled and laid out in the viewport like the runtime's page attach, and one
// `{"seq":N,"nodes":[...]}` line is printed per distinct state.  Snapshots
// carry no `widgets`: materialization (builders, images, animations, sliver
// re-layout) belongs to the engine, so these states are the
// materialization-independent part of the layout goldens
// (native/test/layout-cli.test.js).

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "core/dom_ops.hh"
#include "core/environment.hh"
#include "core/layout.hh"
#include "core/snapshot.hh"
#include "core/stylesheet.hh"
#include "core/text.hh"

namespace {

using namespace appservice;

constexpr int kExitOk = 0;
constexpr int kExitBadArguments = 78;
constexpr int kExitBadFixture = 65;

struct Replay {
  DomDocument doc;
  MediaEnvironment media;
  uint32_t root_id = 0;
  uint32_t app_bar_root_id = 0;
  std::string last;
  int sequence = 0;
};

// Styles and lays out the tree under `root_id` in the viewport.
void LayoutRoot(Replay& replay, uint32_t root_id) {
  DomNode* root = FindNode(replay.doc, root_id);
  if (root == nullptr) return;
  AttachDetachedPortalContent(replay.doc, root);
  FlattenFragments(root);
  ResolveStyles(replay.doc, root, nullptr, replay.media);
  ComputeInlineWhitespace(root);
  const float width = replay.media.LayoutWidth();
  const float height = replay.media.LayoutHeight();
  MeasureNode(root, width, true, height, true);
  root->measured_w = width;
  root->measured_h = height;
  std::vector<NodeMetric> metrics;
  LayoutNode(root, 0.0f, 0.0f, width, height, replay.media, &metrics);
}

void ApplyBatch(Replay& replay, const rapidjson::Value& ops) {
  if (!ops.IsArray()) return;
  for (const rapidjson::Value& op : ops.GetArray()) {
    if (!op.IsObject()) continue;
    const char* kind = MemberText(op, "op");
    if (std::strcmp(kind, "attach") == 0) {
      replay.root_id = MemberUint(op, "root", 0);
    } else if (std::strcmp(kind, "attachAppBar") == 0) {
      replay.app_bar_root_id = MemberUint(op, "root", 0);
    } else {
      // Everything else is either a DOM operation or has no layout effect
      // without an engine.
      ApplyDomOperation(replay.doc, kind, op, replay.media, nullptr);
    }
  }
  if (replay.root_id == 0) return;
  LayoutRoot(replay, replay.root_id);
  if (replay.app_bar_root_id != 0) LayoutRoot(replay, replay.app_bar_root_id);

  const std::string body = LayoutSnapshot(replay.doc);
  if (body == replay.last) return;
  replay.last = body;
  std::printf("{\"seq\":%d,\"nodes\":[%s]}\n", replay.sequence++, body.c_str());
}

int Usage() {
  std::fprintf(
      stderr,
      "usage: skyline_layout_cli [--viewport WxH] <fixture.ops.json>\n");
  return kExitBadArguments;
}

}  // namespace

int main(int argc, char** argv) {
  double width = 320.0;
  double height = 240.0;
  const char* fixture = nullptr;
  for (int i = 1; i < argc; i++) {
    if (std::strcmp(argv[i], "--viewport") == 0 && i + 1 < argc) {
      if (std::sscanf(argv[++i], "%lfx%lf", &width, &height) != 2 ||
          width <= 0.0 || height <= 0.0) {
        return Usage();
      }
    } else if (argv[i][0] == '-' || fixture != nullptr) {
      return Usage();
    } else {
      fixture = argv[i];
    }
  }
  if (fixture == nullptr) return Usage();

  std::ifstream input(fixture, std::ios::binary);
  if (!input) {
    std::fprintf(stderr, "skyline_layout_cli: cannot read %s\n", fixture);
    return kExitBadFixture;
  }
  std::stringstream text;
  text << input.rdbuf();
  rapidjson::Document document;
  document.Parse(text.str().c_str());
  if (document.HasParseError() || !document.IsObject()) {
    std::fprintf(stderr, "skyline_layout_cli: %s is not a JSON object\n",
                 fixture);
    return kExitBadFixture;
  }

  Replay replay;
  replay.media.viewport_width = width;
  replay.media.viewport_height = height;
  const auto ops = document.FindMember("ops");
  if (ops != document.MemberEnd()) ApplyBatch(replay, ops->value);
  const auto updates = document.FindMember("updates");
  if (updates != document.MemberEnd() && updates->value.IsArray()) {
    for (const rapidjson::Value& update : updates->value.GetArray()) {
      if (!update.IsObject()) continue;
      const auto batch = update.FindMember("ops");
      if (batch != update.MemberEnd()) ApplyBatch(replay, batch->value);
    }
  }
  return kExitOk;
}
