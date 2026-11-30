// Style diffing, targeted updates, page rebuilds and transitions.

#pragma once
#include "skyline_runtime_appservice.hh"

namespace appservice {
// Suspends page-wide rebuilds while a swiper drag/animation is active.
void SetSwiperGestureActive(bool active);
bool IsStructuralOpKind(const char* kind);
void ClearTransitions();
// Patches style/text-only batches in place (appservice_update_targeted.cc);
// false when the page has to be rebuilt instead.
bool ApplyTargetedUpdates(RuntimeHolder* holder);
// Measures and lays out the page again with unchanged styles (text metrics
// changed under it) and invalidates every YGNode.
void RelayoutAppServicePage(RuntimeHolder* holder);
void DebugDumpNode(const DomNode* node, int depth);
void FlushAppServicePage(RuntimeHolder* holder, bool structural);
void RebuildAppServicePage(RuntimeHolder* holder);
void SchedulePendingAnimatedStyles(RuntimeHolder* holder);
// Records the subtree's current styles as the baseline of the next targeted
// update.
void RecordStyleBaseline(DomNode* node);
void StartTransitions(uint32_t root_id);
}  // namespace appservice
