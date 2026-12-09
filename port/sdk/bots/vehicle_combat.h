#ifndef H3BOTS_VEHICLE_COMBAT_H
#define H3BOTS_VEHICLE_COMBAT_H

namespace h3bots {

// Archetype-driven vehicle combat profiles derived from Bungie's Halo 3 campaign
// vehicle AI (ai_vehicles.cpp, actor_combat.cpp, actor_moving_flying_vehicle_obstacle_avoidance.cpp).
enum class VehicleArchetype {
    none = 0,
    wraith,     // Long-range parabolic artillery mortar + boost away from boarders
    scorpion,   // Long-range cannon + coaxial MG
    banshee,    // High-speed strafe + Banshee Bomb (secondary trigger) + early pull-up
    hornet,     // Cruise-altitude VTOL + autocannons + missile salvo (secondary trigger)
    ghost,      // Agile hover strafe + boost-ram on clear lane
    chopper,    // Heavy cannon strafe + boost-ram
    warthog,    // Crew/transport wheelman
    turret,     // Stationary/mounted gun
    other
};

struct VehicleCombatProfile {
    VehicleArchetype archetype;
    float engage_min;        // Preferred minimum standoff distance (WU)
    float engage_ideal;      // Preferred combat distance (WU)
    float engage_max;        // Maximum engagement distance (WU)
    bool use_ballistic_arc;  // Solve parabolic launch angle via Halo 3's projectile_aim
    bool has_secondary_bomb; // Fires Banshee Bomb / Hornet Missiles on secondary trigger
    float secondary_min;     // Min range for secondary weapon (WU)
    float secondary_max;     // Max range for secondary weapon (WU)
    int secondary_hold_ticks;// Ticks to hold secondary trigger (pausing primary) so bomb/missiles launch
    int secondary_cooldown;  // Ticks between secondary volleys
    bool can_boost_ram;      // Ghost / Chopper boost-ram against exposed foot targets
    float ram_max_range;     // Max range to initiate boost-ram (WU)
    bool evade_close_enemies;// Wraith backs up / boosts away when enemy closes to boarding range
};

inline VehicleArchetype classify_vehicle(int vehicle_type, int reporting_type, bool heavy_tank_flag) {
    // Exact Halo 3 e_vehicle_type values (include/units/vehicle_types.h):
    // 0: human_tank (Scorpion), 1: human_jeep (Warthog/Mongoose), 2: human_boat,
    // 3: alien_scout (Ghost/Wraith/Prowler), 4: alien_fighter (Banshee), 5: turret,
    // 6: mantis, 7: vtol (Hornet), 8: chopper, 9: guardian
    if (reporting_type == 34 /* _damage_reporting_type_wraith */ || (vehicle_type == 3 && heavy_tank_flag))
        return VehicleArchetype::wraith;
    if (vehicle_type == 0)
        return VehicleArchetype::scorpion;
    if (vehicle_type == 4)
        return VehicleArchetype::banshee;
    if (vehicle_type == 7)
        return VehicleArchetype::hornet;
    if (vehicle_type == 8)
        return VehicleArchetype::chopper;
    if (vehicle_type == 3)
        return VehicleArchetype::ghost;
    if (vehicle_type == 5)
        return VehicleArchetype::turret;
    if (vehicle_type == 1)
        return VehicleArchetype::warthog;
    return VehicleArchetype::other;
}

inline VehicleCombatProfile vehicle_combat_profile(VehicleArchetype arch) {
    switch (arch) {
    case VehicleArchetype::wraith:
        return {arch, 12.f, 26.f, 54.f, true,  false, 0.f,  0.f,  0,  0,   false, 0.f,  true};
    case VehicleArchetype::scorpion:
        return {arch, 10.f, 28.f, 56.f, true,  false, 0.f,  0.f,  0,  0,   false, 0.f,  false};
    case VehicleArchetype::banshee:
        return {arch, 11.f, 22.f, 40.f, false, true,  8.f,  34.f, 5,  110, false, 0.f,  false};
    case VehicleArchetype::hornet:
        return {arch, 10.f, 24.f, 42.f, false, true,  10.f, 40.f, 6,  72,  false, 0.f,  false};
    case VehicleArchetype::ghost:
        return {arch, 7.f,  15.f, 28.f, false, false, 0.f,  0.f,  0,  0,   true,  14.f, false};
    case VehicleArchetype::chopper:
        return {arch, 7.f,  16.f, 28.f, false, false, 0.f,  0.f,  0,  0,   true,  15.f, false};
    case VehicleArchetype::turret:
        return {arch, 0.f,  18.f, 36.f, false, false, 0.f,  0.f,  0,  0,   false, 0.f,  false};
    case VehicleArchetype::warthog:
        return {arch, 10.f, 18.f, 32.f, false, false, 0.f,  0.f,  0,  0,   false, 0.f,  false};
    default:
        return {arch, 5.f,  14.f, 26.f, false, false, 0.f,  0.f,  0,  0,   false, 0.f,  false};
    }
}

// Heavy artillery vehicles (Wraith/Scorpion) hold standoff distance and reverse away from close boarders.
inline bool should_tank_reverse(const VehicleCombatProfile &vc, float enemy_range) {
    if (vc.archetype != VehicleArchetype::wraith && vc.archetype != VehicleArchetype::scorpion)
        return false;
    return enemy_range > 0.f && enemy_range < vc.engage_min;
}

// Banshee triggers evasive barrel-roll / backflip when taking fire or damaged (off cooldown).
inline bool should_banshee_evade(VehicleArchetype arch, bool taking_fire, float health_frac,
                                 int tick, int last_trick_tick) {
    if (arch != VehicleArchetype::banshee)
        return false;
    if (tick - last_trick_tick < 75)
        return false;
    return taking_fire || health_frac < 0.65f;
}

// Ghost / Chopper boost-ram on clear foot target, Chopper one-shot ram on light enemy vehicles,
// or boost-escape when hull is low.
inline bool should_vehicle_boost(const VehicleCombatProfile &vc, bool fight, bool enemy_on_foot,
                                 float enemy_range, float aim_err, bool low_health,
                                 bool enemy_light_vehicle = false) {
    if (!vc.can_boost_ram)
        return false;
    if (low_health)
        return true;
    if (!fight)
        return false;
    if (vc.archetype == VehicleArchetype::chopper && enemy_light_vehicle &&
        enemy_range > 3.5f && enemy_range < 22.f && aim_err < 0.22f)
        return true;
    return enemy_on_foot && enemy_range > 2.5f && enemy_range < vc.ram_max_range && aim_err < 0.25f;
}

// Ghost hover circle-strafe at medium range (8..22 WU) when not boost-ramming.
inline bool should_ghost_circle_strafe(VehicleArchetype arch, bool fight, float enemy_range) {
    return arch == VehicleArchetype::ghost && fight && enemy_range >= 7.5f && enemy_range <= 22.f;
}

// Wraith boosts away when a boarder closes inside 10 WU or hull is critical.
inline bool should_wraith_boost_escape(VehicleArchetype arch, bool fight, float enemy_range, float health_frac) {
    if (arch != VehicleArchetype::wraith)
        return false;
    return (fight && enemy_range > 0.f && enemy_range < 10.f) || health_frac < 0.32f;
}

// Hornet VTOL aerial circle-strafe at 12..36 WU standoff to dodge lasers/rockets while firing.
inline bool should_hornet_circle_strafe(VehicleArchetype arch, bool fight, float enemy_range) {
    return arch == VehicleArchetype::hornet && fight && enemy_range >= 12.f && enemy_range <= 36.f;
}

// Banshee boost-climbs out of close strafing dives or low-altitude pull-ups.
inline bool should_banshee_boost_climb(VehicleArchetype arch, bool fight, float enemy_range,
                                       float ground_clear, bool firing_bomb) {
    if (arch != VehicleArchetype::banshee || firing_bomb)
        return false;
    return ground_clear < 0.45f || (fight && enemy_range > 0.f && enemy_range < 13.5f);
}

// Per-ride grit policy: bots shouldn't ALWAYS cowardly bail out of smoking vehicles.
// Air pilots almost always ride the Banshee/Hornet down in flames; combat crews stay
// in to finish killable fights and frequently go down swinging!
inline bool should_bail_doomed_vehicle(VehicleArchetype arch, float health_frac, bool fight,
                                       float enemy_shields, float enemy_range, bool flying,
                                       float altitude_clear, bool armed_combat_seat,
                                       unsigned grit_seed) {
    if (health_frac >= 0.14f)
        return false;
    const unsigned roll = grit_seed % 100u;
    if (flying || arch == VehicleArchetype::banshee || arch == VehicleArchetype::hornet) {
        // Never jump out of a Banshee/Hornet mid-air or mid-strafe — go down in an epic fireball!
        if (fight || altitude_clear > 0.50f)
            return false;
        return health_frac < 0.10f && roll < 20u;
    }
    if (armed_combat_seat) {
        if (fight && enemy_shields < 0.65f && enemy_range < 28.f)
            return false;
        return health_frac < 0.12f && roll < 35u;
    }
    // Unarmed solo transport (Mongoose / empty Warthog): more willing to hop out before exploding.
    return roll < 65u;
}

// Calibrated per-vehicle Halo 3 kinematic & corridor parameters (replaces broken `bounding_radius < 1.35f`
// checks where retail Warthog=1.00 and Chopper=1.307 were misclassified as Mongooses).
struct VehicleKinematics {
    float nav_corridor_width; // Width passed to bot_nav_route (selects kAreaVehicle / Wide / Heavy)
    float hull_half_width;    // Swept bumper half-width for MPC obstacle rays (WU)
    float max_yaw_rate;       // Effective turning rate (rad/s)
    float grip;               // Lateral velocity convergence rate (1/s)
    float cruise_speed;       // Target straightaway speed (WU/s)
    bool hover_strafer;       // Uses independent lateral hover/strafe stick (Ghost / Wraith)
    bool nose_aimed_guns;     // Fixed forward driver cannons (Ghost / Chopper)
};

inline VehicleKinematics vehicle_kinematics(int vehicle_type, bool heavy_tank_flag, bool separate_gunner) {
    // 0: human_tank (Scorpion), 1: human_jeep (Warthog/Mongoose), 3: alien_scout (Ghost/Wraith/Prowler),
    // 4: alien_fighter (Banshee), 7: vtol (Hornet), 8: chopper
    if (vehicle_type == 0) {
        return {2.75f, 1.18f, 0.98f, 3.8f, 4.3f, false, false}; // Scorpion
    }
    if (vehicle_type == 3 && heavy_tank_flag) {
        return {2.75f, 1.20f, 1.08f, 2.5f, 4.9f, true, false};  // Wraith
    }
    if (vehicle_type == 3 && separate_gunner) {
        return {2.15f, 0.86f, 1.42f, 2.25f, 6.9f, false, false}; // Brute Prowler
    }
    if (vehicle_type == 3) {
        return {1.40f, 0.58f, 2.65f, 3.4f, 7.8f, true, true};   // Ghost
    }
    if (vehicle_type == 8) {
        return {1.85f, 0.72f, 1.35f, 1.95f, 8.0f, false, true}; // Brute Chopper
    }
    if (vehicle_type == 1 && separate_gunner) {
        return {1.95f, 0.74f, 1.58f, 2.45f, 7.8f, false, false}; // Warthog / Gauss Hog
    }
    if (vehicle_type == 1) {
        return {1.25f, 0.48f, 2.35f, 3.2f, 8.8f, false, false};  // Mongoose
    }
    return {1.90f, 0.72f, 1.55f, 2.5f, 7.2f, false, false};
}

} // namespace h3bots

#endif
