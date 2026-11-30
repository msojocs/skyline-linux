// CSS selectors, stylesheet parsing and style resolution.

#pragma once
#include "core/dom.hh"
#include "core/environment.hh"

namespace appservice {
bool NodeHasClass(const DomNode* node, const std::string& name);
// Appends the rules (and @font-face requests) of `css` to `doc`.  Rules only
// match elements of `style_scope` (0: unscoped) created by `context_id`.
// `@media` blocks are kept or dropped by `media` when they are parsed.
void ParseStyleSheet(DomDocument& doc, const std::string& css,
                     const MediaEnvironment& media, int style_scope = 0,
                     uint64_t context_id = 0);
// Cascades `doc`'s rules and the inline styles over the subtree of `node`,
// inheriting text properties from `parent`; lengths resolve against `media`.
// A node with an entry in `overrides` (running animations) keeps that style
// instead.
void ResolveStyles(
    const DomDocument& doc, DomNode* node, const AppStyle* parent,
    const MediaEnvironment& media,
    const std::unordered_map<uint32_t, AppStyle>* overrides = nullptr);
}  // namespace appservice
