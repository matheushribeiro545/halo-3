#pragma once
#include "aim.h"
#include "behavior.h"
#include "navigation.h"
#include <math.h>

namespace h3bots {

// Honest human-equivalent sensory rules for Halo 3 bots:
// 1. Visual detection requires line-of-sight AND lying inside the bot's Field of View cone
//    (~116 deg on foot, ~156 deg in 3rd-person vehicle seats, plus close footstep/hull proximity).
// 2. Taking fire from outside FOV produces a directional Damage-Indicator cue (like Halo 3's red
//    HUD arrow) so the bot turns at human angular speed before acquiring visual lock.
// 3. Unsuppressed gunfire within 18 WU or active 25m Motion-Tracker blips produce a spatial belief
//    cue for pre-aiming / investigating corners, never wallhack visual lock.

struct SensoryContact {
    bool in_fov;
    bool radar_blip;
    bool audible_gunfire;
    bool damage_cue;
    float cue_yaw;
    float cue_pitch;
};

inline bool in_field_of_view(bot_point eye, float look_yaw, float look_pitch, bot_point target,
                             bool third_person_seat, bool alert_turning = false) {
    const float dx = target.x - eye.x;
    const float dy = target.y - eye.y;
    const float dz = target.z - eye.z;
    const float dist_sq = dx * dx + dy * dy + dz * dz;
    if (dist_sq < 2.25f)
        return true; // < 1.5 WU physical contact / breathing distance
    const float dist = sqrtf(dist_sq);
    const float cp = cosf(look_pitch);
    const float fx = cosf(look_yaw) * cp;
    const float fy = sinf(look_yaw) * cp;
    const float fz = sinf(look_pitch);
    const float cos_ang = (dx * fx + dy * fy + dz * fz) / dist;

    if (third_person_seat) {
        // 3rd-person camera sits behind the vehicle and sees wide around the hull (~156 deg, full close hull).
        if (dist < 4.5f)
            return true;
        return cos_ang >= -0.22f;
    }
    if (dist < 3.8f) {
        // Peripheral + close footstep awareness (~145 deg).
        return cos_ang >= -0.30f;
    }
    // Standard 1st-person Halo 3 Spartan awareness (~116 deg normal, ~132 deg while actively scanning).
    return cos_ang >= (alert_turning ? 0.38f : 0.48f);
}

inline SensoryContact evaluate_sensory_contact(bot_point eye, float look_yaw, float look_pitch,
                                               bool third_person_seat, bool alert_turning,
                                               bot_point target_pos, float crouch_amount,
                                               float speed_sq, float primary_trigger,
                                               bool attacking_us) {
    SensoryContact out = {};
    const float dx = target_pos.x - eye.x;
    const float dy = target_pos.y - eye.y;
    const float dz = target_pos.z - eye.z;
    const float horiz = sqrtf(dx * dx + dy * dy);
    const float range = sqrtf(dx * dx + dy * dy + dz * dz);

    out.cue_yaw = (dx != 0.f || dy != 0.f) ? atan2f(dy, dx) : look_yaw;
    out.cue_pitch = (horiz > 1e-4f || dz != 0.f) ? atan2f(dz, horiz) : 0.f;
    out.in_fov = in_field_of_view(eye, look_yaw, look_pitch, target_pos, third_person_seat, alert_turning);
    out.radar_blip = radar_blip_visible(range, crouch_amount, speed_sq, primary_trigger);
    out.audible_gunfire = primary_trigger > 0.1f && range <= 18.5f;
    out.damage_cue = attacking_us;
    return out;
}

} // namespace h3bots
