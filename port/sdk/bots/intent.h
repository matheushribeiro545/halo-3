#pragma once
#include "navigation.h"
#include <math.h>

namespace h3bots {

// Hysteretic intent layer between TeamMind / tactical scoring and motor execution.
// Prevents 1-tick goal thrashing by holding non-emergency tactical commitments for a short
// human-like window unless preempted by survival, carrier duties, or a clearly superior opportunity.
enum class IntentKind : unsigned char {
    none = 0,
    survive_cover = 1,
    deliver_objective = 2,
    contest_objective = 3,
    commander_order = 4,
    board_vehicle = 5,
    crew_rally = 6,
    secure_loot = 7,
    combat_engage = 8,
    tactical_position = 9,
    roam = 10,
};

struct BotIntent {
    IntentKind kind = IntentKind::none;
    bot_point goal = {};
    long target_object = -1;
    int sub_id = -1;
    float priority = 0.f;
    int commit_until_tick = 0;

    void clear() { *this = BotIntent{}; }
};

inline bool should_replace_intent(const BotIntent &current, const BotIntent &candidate, int tick) {
    if (candidate.kind == IntentKind::none)
        return false;
    if (current.kind == IntentKind::none || tick >= current.commit_until_tick)
        return true;
    // Survival cover and active objective delivery always preempt lower-priority intents immediately.
    if (candidate.kind == IntentKind::survive_cover || candidate.kind == IntentKind::deliver_objective)
        return true;
    if (current.kind == IntentKind::survive_cover && candidate.priority < current.priority + 15.f)
        return false;
    // Same object/intent updates target coordinates smoothly in place.
    if (current.kind == candidate.kind && current.target_object == candidate.target_object &&
        current.sub_id == candidate.sub_id)
        return true;
    // Require meaningful priority margin to break an active commitment.
    return candidate.priority > current.priority * 1.22f + 2.5f;
}

inline void commit_intent(BotIntent &state, const BotIntent &candidate, int tick, int hold_ticks) {
    if (!should_replace_intent(state, candidate, tick))
        return;
    const bool same_track = (state.kind == candidate.kind && state.target_object == candidate.target_object &&
                             state.sub_id == candidate.sub_id);
    const int prev_until = state.commit_until_tick;
    state = candidate;
    state.commit_until_tick = same_track && prev_until > tick ? prev_until : (tick + hold_ticks);
}

} // namespace h3bots
