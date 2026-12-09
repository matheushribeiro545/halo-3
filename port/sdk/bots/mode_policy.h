#ifndef H3BOTS_MODE_POLICY_H
#define H3BOTS_MODE_POLICY_H

namespace h3bots {

// Orthogonal gamemode policy descriptor. Keeps general combat, movement, and
// vehicle logic decoupled from mode-specific rules and target priorities.
struct ModePolicy {
    const char *name;
    bool has_factions;              // Uses engine team_is_enemy even when has_teams() is false (e.g. Infection)
    bool allow_vehicle_for_infected;// Zombies stay on foot in Infection
    bool hunt_special_player;       // Prioritize Juggernaut or VIP player
    bool carrier_kites;             // Objective carrier kites away from enemies (Oddball)
    bool flag_or_bomb_carrier;      // Objective carrier delivers to goal (CTF / Assault)
    bool zone_control;              // Area capture/defense mode (King / Territories)
    bool allow_transport_pickup;    // Bots may use transport vehicles for long objective runs
    float special_target_scale;     // Range-priority multiplier for carrier / Juggernaut / VIP
};

// Engine type IDs match Halo 3's e_game_engine_type enum.
inline const ModePolicy &mode_policy(int engine_type) {
    static const ModePolicy k_slayer      = {"slayer",      false, true,  false, false, false, false, false, 0.72f};
    static const ModePolicy k_ctf         = {"ctf",         true,  true,  false, false, true,  false, true,  0.60f};
    static const ModePolicy k_oddball     = {"oddball",     false, true,  false, true,  false, false, true,  0.62f};
    static const ModePolicy k_king        = {"king",        false, true,  false, false, false, true,  true,  0.72f};
    static const ModePolicy k_sandbox     = {"sandbox",     false, true,  false, false, false, false, false, 0.75f};
    static const ModePolicy k_vip         = {"vip",         true,  true,  true,  false, false, false, true,  0.55f};
    static const ModePolicy k_juggernaut  = {"juggernaut",  true,  true,  true,  false, false, false, false, 0.52f};
    static const ModePolicy k_territories = {"territories", true,  true,  false, false, false, true,  true,  0.72f};
    static const ModePolicy k_assault     = {"assault",     true,  true,  false, false, true,  false, true,  0.60f};
    static const ModePolicy k_infection   = {"infection",   true,  false, false, false, false, false, false, 0.68f};

    switch (engine_type) {
    case 1:  return k_ctf;
    case 2:  return k_slayer;
    case 3:  return k_oddball;
    case 4:  return k_king;
    case 5:  return k_sandbox;
    case 6:  return k_vip;
    case 7:  return k_juggernaut;
    case 8:  return k_territories;
    case 9:  return k_assault;
    case 10: return k_infection;
    default: return k_slayer;
    }
}

struct TargetPriorityInput {
    bool is_carrier;
    bool is_special_player; // Juggernaut or VIP
    bool exposed_gunner;
    bool heavy_weapon;
    float mode_special_scale;
};

inline float evaluate_target_priority_scale(const TargetPriorityInput &in) {
    float scale = 1.0f;
    if (in.is_carrier || in.is_special_player)
        scale *= (in.mode_special_scale > 0.1f ? in.mode_special_scale : 0.60f);
    if (in.exposed_gunner)
        scale *= 0.80f;
    if (in.heavy_weapon)
        scale *= 0.85f;
    return scale;
}

} // namespace h3bots

#endif
