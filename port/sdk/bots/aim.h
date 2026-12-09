#pragma once
#include "navigation.h"
#include <math.h>

namespace h3bots {
struct Skill {
    float reaction, speed, acceleration, error;
};
inline Skill skill(int level) {
    const Skill profiles[] = {
        {0.34f, 2.85f, 12.f, .028f},   // 0: easy
        {0.14f, 5.40f, 25.f, .0090f},  // 1: normal
        {0.085f, 7.50f, 38.f, .0042f}, // 2: heroic
        {0.055f, 9.60f, 54.f, .0025f}, // 3: legendary
        {0.025f, 12.2f, 72.f, .0016f}, // 4: mythic (pro-human: crisp tracking, still angular-rate bounded)
    };
    const int idx = level < 0 ? 0 : (level > 4 ? 4 : level);
    return profiles[idx];
}
inline float limit(float x, float max) { return x < -max ? -max : x > max ? max : x; }
inline float angle(float x) { return atan2f(sinf(x), cosf(x)); }
inline float signed_yaw(float yaw) { return angle(yaw); }
// The controller uses signed angles; player_action_encode quantizes yaw in [0, 2*pi].
inline float wire_yaw(float signed_yaw) {
    float wrapped = angle(signed_yaw);
    return wrapped < 0 ? wrapped + 6.2831855f : wrapped;
}
inline void turn(float target, float dt, const Skill &s, float &value, float &velocity,
                 bool responsive = false) {
    const float error = angle(target - value);
    if (fabsf(error) < .0004f && fabsf(velocity) < .06f) {
        velocity *= .45f;
        return;
    }
    const float gain = s.speed > 20.f ? 28.f : (responsive ? 14.5f : 9.0f);
    const float brake_cap = sqrtf(1.90f * s.acceleration * fabsf(error) + .008f);
    const float cap = brake_cap < s.speed ? brake_cap : s.speed;
    const float wanted = limit(error * gain, cap);
    velocity += limit(wanted - velocity, s.acceleration * dt);
    velocity = limit(velocity, s.speed);
    value = angle(value + velocity * dt);
}

// Bounded Ornstein-Uhlenbeck human hand micro-drift (replaces robotic sin/cos Lissajous figure-8s).
// Driven strictly by deterministic LCG `rng` so Theater films remain 100% bit-reproducible.
struct AimNoiseState {
    float yaw_offset;
    float pitch_offset;
};

inline float next_unit_signed(unsigned &rng) {
    rng = rng * 1664525u + 1013904223u;
    return static_cast<float>(static_cast<int>(rng >> 8) - 8388608) / 8388608.f;
}

inline void step_aim_noise(AimNoiseState &state, unsigned &rng, float sigma, float dt) {
    if (sigma <= 0.f) {
        state.yaw_offset = 0.f;
        state.pitch_offset = 0.f;
        return;
    }
    constexpr float kTheta = 5.5f;
    const float decay = 1.f - (kTheta * dt < 0.85f ? kTheta * dt : 0.85f);
    const float kick = sigma * sqrtf(2.f * kTheta * dt);
    state.yaw_offset = limit(state.yaw_offset * decay + next_unit_signed(rng) * kick, sigma * 2.1f);
    state.pitch_offset = limit(state.pitch_offset * decay + next_unit_signed(rng) * kick * 0.72f, sigma * 1.6f);
}

// Exact quadratic ballistic launch-angle solver for grenades, Brute Shot, Fuel Rod, and Wraith mortar:
// Given launch speed `v0` (WU/s) and downward acceleration `gravity` (WU/s^2), computes `out_pitch` (radians)
// and flight time `out_time` (seconds). Returns false when the target is physically out of range.
inline bool solve_ballistic_arc(bot_point origin, bot_point target, float v0, float gravity,
                                bool high_arc, float &out_pitch, float *out_time = nullptr) {
    const float dx = target.x - origin.x;
    const float dy = target.y - origin.y;
    const float dz = target.z - origin.z;
    const float x = sqrtf(dx * dx + dy * dy);
    if (v0 <= 0.1f)
        return false;
    if (x < 0.05f) {
        out_pitch = dz >= 0.f ? 1.25f : -1.25f;
        if (out_time)
            *out_time = fabsf(dz) / v0;
        return true;
    }
    if (gravity <= 1e-4f) {
        out_pitch = atan2f(dz, x);
        if (out_time)
            *out_time = sqrtf(x * x + dz * dz) / v0;
        return true;
    }
    const float v2 = v0 * v0;
    const float disc = v2 * v2 - gravity * (gravity * x * x + 2.f * dz * v2);
    if (disc < 0.f)
        return false;
    const float root = sqrtf(disc);
    const float tan_theta = (v2 + (high_arc ? root : -root)) / (gravity * x);
    out_pitch = atanf(tan_theta);
    if (out_time) {
        const float cp = cosf(out_pitch);
        *out_time = cp > 1e-3f ? (x / (v0 * cp)) : (x / v0);
    }
    return true;
}

inline bot_point sample_ballistic_point(bot_point origin, float yaw, float pitch,
                                        float v0, float gravity, float t) {
    const float cp = cosf(pitch);
    const float vx = cosf(yaw) * cp * v0;
    const float vy = sinf(yaw) * cp * v0;
    const float vz = sinf(pitch) * v0;
    return {
        origin.x + vx * t,
        origin.y + vy * t,
        origin.z + vz * t - 0.5f * gravity * t * t,
    };
}
} // namespace h3bots
