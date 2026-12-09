#pragma once

#include <math.h>
#include "aim.h"
#include "navigation.h"

namespace h3bots {

struct DynamicVehicleObstacle {
    float x, y;
    float vx, vy;
    float radius;
};

struct VehicleDriverInput {
    bot_point pos;
    float vx, vy;
    float veh_yaw;
    float raw_slope;
    float bounding_radius;
    bot_point target;
    float target_heading;
    float turn_ahead;
    float prev_steer;
    float max_yaw_rate;
    float grip;
    float target_speed;
    float corridor_half_width; // Explicit hull half-width when > 0 (avoids bounding_radius miscalibration)
    DynamicVehicleObstacle obstacles[8];
    int obstacle_count;
    float recklessness; // 0.0 = composed, 1.0 = daredevil (full-send over hills/dunes when clear!)
};

struct VehicleDriverOutput {
    float steer;          // Chosen smooth steering curvature in [-1, +1] (+left, -right)
    float desired_yaw;    // Smooth camera yaw for Halo 3 wheeled vehicles
    float throttle;       // Forward/brake throttle in [-0.5, +1.0]
    float move_y;         // Lateral stick assist (0 on straightaways to prevent fishtailing)
    float best_hit_time;  // Earliest obstacle hit time along winning arc (seconds; >= horizon if clear)
    bool need_reverse;    // True when boxed in and a 3-point turn reverse arc is needed
    int reverse_steer;    // +1 or -1 for reverse arc
};

// Predictive Kinematic Arc Rollout (MPC) local driver for Halo 3 wheeled vehicles.
// Simulates 9 curved forward steering trajectories (accounting for current velocity & sand drift)
// plus 2 reverse 3-point-turn arcs, scoring each by path progress, obstacle clearance, and
// steering smoothness (jerk penalty) so vehicles curve early around rocks instead of swerving
// or slamming head-on into walls.
//
// `chord_clear(bot_point a, bot_point b, float seg_yaw, float half_w)` must return [0..1]
// where 1.0 means the swept corridor from `a` to `b` is clear of obstacles.
template <typename ChordClearFn>
inline VehicleDriverOutput plan_vehicle_arc(const VehicleDriverInput &in, ChordClearFn &&chord_clear) {
    constexpr int kSteps = 5;
    constexpr float kDt = 0.32f;
    constexpr float kHorizon = kSteps * kDt; // 1.60s predictive horizon (~12-14 WU at Warthog cruise)
    const float heading_err = angle(in.target_heading - in.veh_yaw);
    const float path_steer = limit(heading_err / 0.85f, 1.f);
    const float candidates[10] = {path_steer, 0.f, 0.25f, -0.25f, 0.50f, -0.50f, 0.78f, -0.78f, 1.0f, -1.0f};

    const float vspeed = sqrtf(in.vx * in.vx + in.vy * in.vy);
    // Halo 3 world-unit scale: 1.0 WU = ~10 ft (~3.05 m). Prefer calibrated corridor_half_width when provided.
    const float raw_hw = in.corridor_half_width > 0.05f ? in.corridor_half_width : (in.bounding_radius * 0.55f);
    const float half_w = limit(raw_hw, 1.45f) < 0.38f ? 0.38f : limit(raw_hw, 1.45f);
    float slope_z = in.raw_slope + 0.08f;
    if (slope_z < -0.12f)
        slope_z = -0.12f;
    if (slope_z > 0.38f)
        slope_z = 0.38f;

    const float start_dist = sqrtf((in.target.x - in.pos.x) * (in.target.x - in.pos.x) +
                                   (in.target.y - in.pos.y) * (in.target.y - in.pos.y));
    const float max_yr = in.max_yaw_rate > 0.4f ? in.max_yaw_rate : 1.55f;
    const float grip = in.grip > 0.5f ? in.grip : 2.6f;
    const float cruise_spd = in.target_speed > 2.f ? in.target_speed : 7.2f;

    // Slight high-speed turn-rate taper matching Warthog turning circle.
    const float spd_taper = vspeed > 4.5f ? (1.f / (1.f + (vspeed - 4.5f) * 0.08f)) : 1.f;
    const float eff_yr = max_yr * spd_taper;

    float best_score = -1e9f;
    float best_steer = path_steer;
    float best_hit = kHorizon;
    float straight_hit = kHorizon;
    float best_end_yaw = in.veh_yaw;

    for (int ci = 0; ci < 10; ++ci) {
        const float steer = candidates[ci];
        float px = in.pos.x, py = in.pos.y, pz = in.pos.z + 0.50f;
        float yaw = in.veh_yaw;
        // Ensure a minimum rollout speed even from standstill so we always look ahead before accelerating.
        float cvx = vspeed > 2.5f ? in.vx : cosf(yaw) * 3.0f;
        float cvy = vspeed > 2.5f ? in.vy : sinf(yaw) * 3.0f;
        float desired_spd = cruise_spd * (1.f - 0.35f * fabsf(steer));
        if (desired_spd < 3.2f)
            desired_spd = 3.2f;

        float hit_time = kHorizon;
        float mid_dist = start_dist;
        for (int s = 0; s < kSteps; ++s) {
            yaw = angle(yaw + steer * eff_yr * kDt);
            float des_vx = cosf(yaw) * desired_spd;
            float des_vy = sinf(yaw) * desired_spd;
            float blend = grip * kDt;
            if (blend > 1.f)
                blend = 1.f;
            cvx += (des_vx - cvx) * blend;
            cvy += (des_vy - cvy) * blend;

            float step_dx = cvx * kDt;
            float step_dy = cvy * kDt;
            float step_len = sqrtf(step_dx * step_dx + step_dy * step_dy);
            bot_point a = {px, py, pz};
            bot_point b = {px + step_dx, py + step_dy, pz + step_len * slope_z};
            float seg_yaw = step_len > 0.1f ? atan2f(step_dy, step_dx) : yaw;
            float c = chord_clear(a, b, seg_yaw, half_w);
            // Dynamic separation: predict nearby moving vehicles & Elephants forward to time t!
            float t_step = (float)(s + 1) * kDt;
            for (int oi = 0; oi < in.obstacle_count; ++oi) {
                const auto &ob = in.obstacles[oi];
                float ox = ob.x + ob.vx * t_step;
                float oy = ob.y + ob.vy * t_step;
                float min_r = ob.radius + half_w;
                float ddx = b.x - ox, ddy = b.y - oy;
                if (ddx * ddx + ddy * ddy < min_r * min_r) {
                    if (0.5f < c)
                        c = 0.5f;
                }
            }
            if (c < 0.99f) {
                hit_time = ((float)s + c) * kDt;
                px = a.x + step_dx * c;
                py = a.y + step_dy * c;
                pz = a.z + (b.z - a.z) * c;
                break;
            }
            px = b.x;
            py = b.y;
            pz = b.z;
            if (s == 1) {
                mid_dist = sqrtf((in.target.x - px) * (in.target.x - px) +
                                 (in.target.y - py) * (in.target.y - py));
            }
        }

        if (ci == 0)
            straight_hit = hit_time;
        const float end_dist = sqrtf((in.target.x - px) * (in.target.x - px) +
                                     (in.target.y - py) * (in.target.y - py));
        const float progress = (start_dist - end_dist) + 0.35f * (start_dist - mid_dist);
        const float end_align = cosf(angle(in.target_heading - yaw));

        float collision_pen = 0.f;
        if (hit_time < kHorizon) {
            float urgency = 1.f - (hit_time / kHorizon);
            collision_pen = 12.f + 42.f * urgency * urgency;
        }
        const float dsteer = steer - in.prev_steer;
        const float jerk_pen = 3.8f * dsteer * dsteer;
        const float path_bonus = (ci == 0 && hit_time >= kHorizon) ? 1.15f : 0.f;

        const float score = progress * 1.15f + end_align * 2.2f + path_bonus - collision_pen - jerk_pen;
        if (score > best_score) {
            best_score = score;
            best_steer = steer;
            best_hit = hit_time;
            best_end_yaw = yaw;
        }
    }

    VehicleDriverOutput out = {};
    // When stopped/crawling, crank the wheels immediately like a human driver before accelerating;
    // at cruise speed, slew smoothly on straightaways and snap decisively around obstacles.
    const float threat_hit = best_hit < straight_hit ? best_hit : straight_hit;
    float max_step = vspeed < 2.0f ? 0.65f : (threat_hit < 0.85f ? 0.36f : (threat_hit < 1.30f ? 0.26f : 0.14f));
    float ds = best_steer - in.prev_steer;
    if (ds > max_step)
        out.steer = in.prev_steer + max_step;
    else if (ds < -max_step)
        out.steer = in.prev_steer - max_step;
    else
        out.steer = best_steer;
    out.steer = limit(out.steer, 1.f);
    out.best_hit_time = best_hit;

    // Boxed-in check: trigger a clean 3-point turn reverse arc before nosing onto a rock/wall right in front of us!
    if (best_hit < 0.50f && vspeed < 1.8f) {
        float best_rev_score = -1e9f;
        int best_rev_dir = 1;
        const int kRevDirs[2] = {1, -1};
        for (int ri = 0; ri < 2; ++ri) {
            int rdir = kRevDirs[ri];
            float rpx = in.pos.x, rpy = in.pos.y, rpz = in.pos.z + 0.50f;
            float ryaw = in.veh_yaw;
            float rhit = 1.0f;
            for (int s = 0; s < 3; ++s) {
                // Backing up while steering swings the nose opposite to the rear arc.
                ryaw = angle(ryaw - (float)rdir * eff_yr * 0.75f * 0.35f);
                float back_yaw = angle(ryaw + 3.14159265f);
                bot_point a = {rpx, rpy, rpz};
                bot_point b = {rpx + cosf(back_yaw) * 1.65f, rpy + sinf(back_yaw) * 1.65f, rpz};
                float c = chord_clear(a, b, back_yaw, half_w);
                if (c < 0.99f) {
                    rhit = ((float)s + c) / 3.f;
                    break;
                }
                rpx = b.x;
                rpy = b.y;
            }
            float nose_align = cosf(angle(in.target_heading - ryaw));
            float rscore = rhit * 8.f + nose_align * 2.5f;
            if (rscore > best_rev_score) {
                best_rev_score = rscore;
                best_rev_dir = rdir;
            }
        }
        out.need_reverse = true;
        out.reverse_steer = best_rev_dir;
        out.desired_yaw = angle(in.veh_yaw - (float)best_rev_dir * 0.95f);
        out.throttle = -1.f;
        out.move_y = (float)best_rev_dir * 0.75f;
        return out;
    }

    // Continuous smooth camera look yaw for Halo 3 wheeled steering:
    // On clear straightaways, lock straight onto target_heading; when curving around an obstacle,
    // lead veh_yaw decisively so Halo 3's camera-steered tires carve around trees & boulders early!
    if (threat_hit >= kHorizon && fabsf(out.steer - path_steer) < 0.14f && fabsf(heading_err) < 0.50f) {
        out.desired_yaw = in.target_heading;
    } else {
        float lead_gain = threat_hit < kHorizon ? 1.12f : 0.85f;
        out.desired_yaw = angle(in.veh_yaw + out.steer * lead_gain);
    }

    // Speed & braking controller:
    // Brake hard if an obstacle is imminent (< 0.45s), ease into sharp hairpins to stop spin-outs,
    // and FULL-SEND on clear straightaways and drivable hills (especially for daredevil drivers)!
    const float reck = in.recklessness < 0.f ? 0.f : (in.recklessness > 1.f ? 1.f : in.recklessness);
    const bool launching_hill = best_hit >= kHorizon && in.raw_slope > 0.10f && fabsf(out.steer) < 0.45f;
    if (best_hit < 0.45f && vspeed > 3.2f) {
        out.throttle = -0.65f;
    } else if (best_hit < 0.72f && vspeed > 4.8f) {
        out.throttle = 0.25f;
    } else if (fabsf(heading_err) > 1.25f) {
        out.throttle = 0.38f;
    } else if (best_hit < 1.05f && vspeed > 5.8f) {
        out.throttle = 0.58f;
    } else if (launching_hill && reck > 0.30f) {
        out.throttle = 1.0f; // Full send over the hill crest like a ramp!
    } else {
        float curve_mag = fabsf(out.steer);
        float ahead_mag = in.turn_ahead / 1.55f;
        if (ahead_mag > curve_mag)
            curve_mag = ahead_mag;
        if (curve_mag > 0.85f)
            out.throttle = 0.58f + reck * 0.14f;
        else if (curve_mag > 0.52f)
            out.throttle = 0.82f + reck * 0.14f;
        else
            out.throttle = 1.0f;
    }

    // Pure Halo 3 camera-steered wheeled driving: NEVER inject lateral move_y while driving forward (stops fishtails!).
    out.move_y = 0.f;
    (void)best_end_yaw;
    return out;
}

// Obstacle-safe combat drive blender for nose-aimed vehicles (Ghost / Brute Chopper):
// Keeps cannons aimed at the enemy when the MPC forward/strafe arc is clear, and smoothly
// yields throttle/yaw to the safe MPC avoidance arc when a rock, wall, or cliff is imminent.
struct HoverCombatBlend {
    float desired_yaw;
    float throttle;
    float move_y;
};

inline HoverCombatBlend blend_nose_aimed_combat(const VehicleDriverOutput &mpc, float aim_yaw,
                                                float enemy_range, float ideal_range,
                                                bool hover_strafer, float strafe_sign,
                                                bool boost_ramming) {
    HoverCombatBlend out = {};
    if (mpc.need_reverse) {
        // Boxed in against a rock/wall: execute the MPC reverse escape cleanly before re-engaging!
        return {mpc.desired_yaw, mpc.throttle, mpc.move_y};
    }
    if (mpc.best_hit_time < 0.55f && !boost_ramming) {
        // Imminent obstacle/cliff (< 0.55s): steer along the safe MPC avoidance arc!
        out.desired_yaw = mpc.desired_yaw;
        out.throttle = mpc.throttle > 0.45f ? 0.45f : mpc.throttle;
        out.move_y = hover_strafer ? limit(mpc.steer * 0.85f, 1.f) : 0.f;
        return out;
    }
    out.desired_yaw = aim_yaw;
    if (boost_ramming) {
        out.throttle = 1.0f;
        out.move_y = 0.f;
        return out;
    }
    // Maintain standoff band while keeping nose guns on target.
    if (enemy_range < ideal_range * 0.55f)
        out.throttle = -0.65f;
    else if (enemy_range > ideal_range * 1.15f)
        out.throttle = 0.90f;
    else
        out.throttle = 0.25f;
    if (mpc.best_hit_time < 0.90f && out.throttle > 0.35f)
        out.throttle = 0.35f;
    out.move_y = hover_strafer ? (strafe_sign >= 0.f ? 0.85f : -0.85f) : 0.f;
    return out;
}

} // namespace h3bots
