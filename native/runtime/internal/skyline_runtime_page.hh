// Page route materialization, scrolling and keyboard input.

#pragma once
#include "skyline_runtime_appservice.hh"

namespace appservice {
// Builds and pushes one page route for an `attach`: lays out the tree at
// `root_id` (or the custom-route host) and calls CreatePageRoute.
bool MaterializeAttachedPage(RuntimeHolder* holder, const RuntimeCallbacks& cb,
                             uint32_t root_id, RouteOpenType open_type,
                             int32_t page_id, int32_t callback_id);
// Builds the app-bar context tree and installs it as the window overlay.
bool MaterializeAppBar(RuntimeHolder* holder, const RuntimeCallbacks& cb);
void HandleKeyInput(RuntimeHolder* holder, int32_t kind, uint32_t logical, const std::string& text);
void ScrollNodeTo(uint32_t node_id, double top);
void ScrollIntoView(uint32_t scroll_node_id, uint32_t target_node_id,
                    bool within_extent, bool animated, double offset,
                    uint8_t alignment);
}  // namespace appservice
