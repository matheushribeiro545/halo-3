#pragma once

#include <math.h>
#include "aim.h"
#include "navigation.h"
#include "vehicle_combat.h"

namespace h3bots {

// Purposeful multi-stop battle plans for vehicle drivers so bots drive with intent
// ("sweep the outer highway circuit and let the gunner rack up kills", "hold a commanding
// tank ridge overlooking the battlefront", "run fast flank loops", "patrol the skies")
// instead of picking random dead-end points and spinning out every 1.5 seconds.
enum class VehiclePlanKind : int {
    none = 0,
    warthog_rampage = 1, // Crewed Warthog/Prowler: high-speed flowing battlefront circuit
    armor_overwatch = 2, // Scorpion/Wraith: commanding wide firing ridges overlooking the fight
    raider_circuit = 3,  // Ghost/Chopper/Mongoose: fast flank sweeps & hill runs
    air_superiority = 4, // Banshee/Hornet: sweeping aerial patrol over battlefront & enemy side
};

struct VehicleTour {
    static constexpr int kMaxStops = 4;
    VehiclePlanKind kind;
    bot_point stops[kMaxStops];
    int stop_count;
    int stop_index;
    int built_tick;
    int route_lock_until;
    int pass_lock_until;
    float pass_sign;
    bool reckless;
};

inline VehiclePlanKind choose_vehicle_plan_kind(VehicleArchetype arch, bool crewed, bool flying) {
    if (flying || arch == VehicleArchetype::banshee || arch == VehicleArchetype::hornet)
        return VehiclePlanKind::air_superiority;
    if (arch == VehicleArchetype::scorpion || arch == VehicleArchetype::wraith)
        return VehiclePlanKind::armor_overwatch;
    if (crewed || arch == VehicleArchetype::warthog)
        return VehiclePlanKind::warthog_rampage;
    return VehiclePlanKind::raider_circuit;
}

inline void reset_vehicle_tour(VehicleTour &tour) {
    tour.kind = VehiclePlanKind::none;
    tour.stop_count = 0;
    tour.stop_index = 0;
    tour.built_tick = 0;
    tour.route_lock_until = 0;
    tour.pass_lock_until = 0;
    tour.pass_sign = 1.f;
    tour.reckless = false;
}

// Builds a pre-verified multi-stop vehicle itinerary ("I want to go there, and then there...").
// `leg_valid(from, to)` confirms the vehicle physically fits along the route from `from` to `to`
// before committing to the stop.
template <typename LegValidFn>
inline bool build_vehicle_tour(VehicleTour &tour, VehiclePlanKind kind, bot_point start_pos, float start_yaw,
                               const bot_point *candidates, int cand_count, bot_point focus_pos, bool has_focus,
                               int tick, unsigned seed, LegValidFn &&leg_valid) {
    if (!candidates || cand_count <= 0)
        return false;

    const int desired_stops = (kind == VehiclePlanKind::armor_overwatch) ? 3 : VehicleTour::kMaxStops;
    const float min_leg = (kind == VehiclePlanKind::air_superiority) ? 24.f : 14.f;
    const float max_leg = (kind == VehiclePlanKind::air_superiority) ? 110.f : 78.f;

    bool used[64] = {};
    const int limit = cand_count < 64 ? cand_count : 64;

    tour.kind = kind;
    tour.stop_count = 0;
    tour.stop_index = 0;
    tour.built_tick = tick;

    bot_point cur_pos = start_pos;
    float cur_yaw = start_yaw;

    for (int leg = 0; leg < desired_stops; ++leg) {
        // Rank up to top 6 candidate spots for this leg, then pre-verify vehicle fit via `leg_valid`.
        int ranked[6] = {-1, -1, -1, -1, -1, -1};
        float ranked_score[6] = {-1e9f, -1e9f, -1e9f, -1e9f, -1e9f, -1e9f};

        for (int i = 0; i < limit; ++i) {
            if (used[i])
                continue;
            const bot_point &c = candidates[i];
            float dx = c.x - cur_pos.x, dy = c.y - cur_pos.y;
            float d = sqrtf(dx * dx + dy * dy);
            if (d < min_leg || d > max_leg)
                continue;

            // Keep stops well separated so the tour forms a real sweeping loop instead of oscillating.
            bool too_close = false;
            for (int k = 0; k < tour.stop_count; ++k) {
                float sx = c.x - tour.stops[k].x, sy = c.y - tour.stops[k].y;
                if (sx * sx + sy * sy < 144.f) { // < 12 WU
                    too_close = true;
                    break;
                }
            }
            if (too_close)
                continue;

            // Forward momentum alignment: strongly prefer sweeping forward curves over 180-deg spin-outs!
            float dir_yaw = atan2f(dy, dx);
            float align = cosf(angle(dir_yaw - cur_yaw));
            float sc = align * 18.f;
            if (align < -0.35f)
                sc -= 20.f; // discourage sudden U-turn reversals

            // Ideal leg length (~24-45 WU for ground, ~40-70 WU for air).
            float ideal_d = (kind == VehiclePlanKind::air_superiority) ? 52.f : 32.f;
            sc -= fabsf(d - ideal_d) * 0.22f;

            // Battle-plan focus attraction (active battlefront hotzone or enemy side of map).
            if (has_focus) {
                float fx = c.x - focus_pos.x, fy = c.y - focus_pos.y;
                float df = sqrtf(fx * fx + fy * fy);
                if (kind == VehiclePlanKind::warthog_rampage || kind == VehiclePlanKind::air_superiority) {
                    // First/second legs sweep right through the outer ring of the action!
                    float want_r = (leg == 0) ? 14.f : 24.f;
                    sc += 24.f / (1.f + fabsf(df - want_r) * 0.08f);
                } else if (kind == VehiclePlanKind::armor_overwatch) {
                    // Hold commanding medium-long range ridges (18-32 WU from action) + slight elevation bonus.
                    sc += 26.f / (1.f + fabsf(df - 24.f) * 0.08f) + (c.z - start_pos.z) * 1.4f;
                } else {
                    // Raider circuit: sweep flanks around the fight.
                    sc += 20.f / (1.f + fabsf(df - 20.f) * 0.07f);
                }
            }

            // Deterministic per-driver variation so multiple friendly vehicles spread onto distinct circuits.
            unsigned h = (seed ^ (unsigned)(i * 2654435761u) ^ (unsigned)(leg * 40503u));
            sc += static_cast<float>(h % 100u) * 0.07f;

            // Insert into top-6 shortlist.
            int worst = 0;
            for (int r = 1; r < 6; ++r)
                if (ranked_score[r] < ranked_score[worst])
                    worst = r;
            if (sc > ranked_score[worst]) {
                ranked[worst] = i;
                ranked_score[worst] = sc;
            }
        }

        // Sort top-6 shortlist descending so we test the highest-value legs first.
        for (int a = 0; a < 6; ++a) {
            for (int b = a + 1; b < 6; ++b) {
                if (ranked_score[b] > ranked_score[a]) {
                    int ti = ranked[a];
                    ranked[a] = ranked[b];
                    ranked[b] = ti;
                    float ts = ranked_score[a];
                    ranked_score[a] = ranked_score[b];
                    ranked_score[b] = ts;
                }
            }
        }

        int chosen = -1;
        for (int r = 0; r < 6; ++r) {
            if (ranked[r] < 0)
                continue;
            if (leg_valid(cur_pos, candidates[ranked[r]])) {
                chosen = ranked[r];
                break;
            }
        }
        if (chosen < 0)
            break;

        used[chosen] = true;
        tour.stops[tour.stop_count++] = candidates[chosen];
        float ndx = candidates[chosen].x - cur_pos.x;
        float ndy = candidates[chosen].y - cur_pos.y;
        cur_yaw = atan2f(ndy, ndx);
        cur_pos = candidates[chosen];
    }

    return tour.stop_count > 0;
}

inline bool current_tour_stop(const VehicleTour &tour, bot_point &out_pos) {
    if (tour.stop_count <= 0 || tour.stop_index < 0 || tour.stop_index >= tour.stop_count)
        return false;
    out_pos = tour.stops[tour.stop_index];
    return true;
}

// Smoothly advances to the next stop BEFORE the vehicle brakes to a halt so circuits flow continuously.
inline bool advance_vehicle_tour(VehicleTour &tour, bot_point here, float advance_radius) {
    if (tour.stop_count <= 0 || tour.stop_index < 0 || tour.stop_index >= tour.stop_count)
        return false;
    const bot_point &cur = tour.stops[tour.stop_index];
    float dx = cur.x - here.x, dy = cur.y - here.y;
    if (dx * dx + dy * dy <= advance_radius * advance_radius) {
        tour.stop_index = (tour.stop_index + 1) % tour.stop_count;
        return true;
    }
    return false;
}

} // namespace h3bots
