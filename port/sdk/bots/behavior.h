#pragma once

namespace h3bots {
constexpr float sight_grace = 1.25f;

struct Opponent {
    float range, shields;
    bool visible, hit_by_us, attacking_us;
};

// The current opponent can be alive but hidden. Its range and shields then come
// from the last sighting. All challengers must be visible.
inline int choose_opponent(const Opponent *opponents, int count, int current, float engaged, float unseen,
                           bool opportunistic_cleanup = false) {
    int nearest = -1, emergency = -1, oneshot = -1;
    for (int i = 0; i < count; ++i) {
        const auto &other = opponents[i];
        if (i == current || !other.visible)
            continue;
        if (nearest < 0 || other.range < opponents[nearest].range)
            nearest = i;
        if (opportunistic_cleanup && other.shields <= .15f && other.range < 24.f &&
            (oneshot < 0 || other.range < opponents[oneshot].range))
            oneshot = i;
        if (current < 0)
            continue;
        const auto &old = opponents[current];
        bool immediate = other.range < 4.5f && other.range * 1.7f < old.range;
        bool close_attacker = other.attacking_us && other.range < 9.f && old.range > 13.f && old.shields > .5f;
        if ((immediate || close_attacker) && (emergency < 0 || other.range < opponents[emergency].range))
            emergency = i;
    }
    if (current < 0)
        return oneshot >= 0 ? oneshot : nearest;
    if (emergency >= 0)
        return emergency;
    const auto &old = opponents[current];
    if (opportunistic_cleanup && oneshot >= 0 && old.shields > .35f && old.range > 4.5f)
        return oneshot;
    if (!old.visible)
        return unseen <= sight_grace ? current : nearest;
    if (engaged < 2.f || nearest < 0)
        return current;
    // A challenger must be substantially closer. Damage dealt and missing
    // shields both increase the distance advantage needed to abandon the kill.
    float missing_shield = old.shields < 1.f ? 1.f - old.shields : 0.f;
    float committed_range = old.range * .65f - 2.f - 9.f * missing_shield - (old.hit_by_us ? 5.f : 0.f);
    return opponents[nearest].range < committed_range ? nearest : current;
}

inline float airborne_gravity_lead_z(float enemy_vz, float lead_sec, bool airborne) {
    if (!airborne || lead_sec <= 0.f)
        return enemy_vz * lead_sec;
    const float t = lead_sec > .45f ? .45f : lead_sec;
    // Halo 3 gravity in world units (~3.55 wu/s^2) to track mid-air Gandhi-hops.
    return enemy_vz * t - .5f * 3.55f * t * t;
}

enum class WeaponKind { ordinary, precision, plasma_pistol, laser, sniper, shotgun, explosive, melee, flame };

constexpr float meters_per_world_unit = 3.048f;
constexpr float mp_emp_range = 32.f / meters_per_world_unit;

inline bool emp_target(float shields, bool mounted, float range) {
    // Match the HUD conversion from map coordinates to meters.
    return (shields > .01f || mounted) && range < mp_emp_range;
}

// Equal priorities retain the current weapon. An EMP gives its own target a
// short follow-up window while the bolt is still in flight.
inline int weapon_priority(WeaponKind kind, float shields, bool mounted, float range, bool followup,
                           float emp_reach = mp_emp_range) {
    if ((kind == WeaponKind::precision || kind == WeaponKind::sniper) &&
        (followup || (shields <= .01f && !mounted)))
        return 3;
    if (kind == WeaponKind::plasma_pistol)
        return !followup && (shields > .01f || mounted) && range < emp_reach ? 2 : 0;
    return 1;
}

inline bool grenade_target(float shields, bool vehicle, bool heavy, int cluster, bool charging) {
    return !charging && (shields > .1f || vehicle || heavy || cluster >= 2);
}

inline int select_grenade(int desired, const signed char (&counts)[4]) {
    if ((unsigned)desired < 4 && counts[desired] > 0)
        return desired;
    for (int i = 0; i < 4; ++i)
        if (counts[i] > 0)
            return i;
    return -1;
}

inline bool duel_crouch(float shields, float range, bool dipping) {
    return (shields < .15f && range > 7.f) || (dipping && range > 7.f && range < 32.f);
}

enum class VehicleRole { transport, crew, armed };

inline VehicleRole vehicle_role(bool driver, bool armed_driver, bool separate_gunner) {
    if (armed_driver || (!driver && separate_gunner))
        return VehicleRole::armed;
    return separate_gunner ? VehicleRole::crew : VehicleRole::transport;
}

inline bool transport_only(VehicleRole role, bool teams) {
    return role == VehicleRole::transport || (role == VehicleRole::crew && !teams);
}

constexpr float invite_seconds = 4.f;
inline bool inviting_gunner(float elapsed, bool gunner_seated, bool teammate_near, bool urgent) {
    return !gunner_seated && teammate_near && !urgent && elapsed < invite_seconds;
}

inline bool honk(float elapsed) {
    return elapsed < .45f || (elapsed >= 2.f && elapsed < 2.45f);
}

inline bool board_transport(float destination_range, bool close_combat) {
    return destination_range > 34.f && !close_combat;
}
inline bool leave_transport(float destination_range, bool close_combat) {
    return destination_range <= 14.f || close_combat;
}

enum class Archetype : unsigned char { slayer = 0, anchor = 1, wheelman = 2, objective = 3 };
inline Archetype bot_archetype(int slot) { return static_cast<Archetype>(slot & 3); }

enum class SquadRole : unsigned char {
    slayer = 0,
    carrier = 1,
    escort = 2,
    interceptor = 3,
    hill_anchor = 4,
    wheelman = 5,
};

inline bool should_take_cover(bool in_cover, float my_shields, float enemy_shields, int visible_threats,
                              bool finisher, bool urgent_objective) {
    if (finisher || urgent_objective)
        return false;
    if (in_cover)
        return my_shields < .75f;
    if (visible_threats >= 2 && my_shields < .35f)
        return true;
    if (my_shields <= .15f && enemy_shields > .55f)
        return true;
    return false;
}

inline bool should_strongside(bool retreating_to_cover, float my_shields, bool enemy_visible,
                              float enemy_range) {
    return retreating_to_cover && my_shields <= .15f && enemy_visible && enemy_range > 13.5f;
}

// Choose which carried weapon slot (0 or 1) to swap out for a candidate map pickup,
// or -1 if picking up the candidate would degrade our 2-weapon Halo 3 loadout.
inline int loadout_swap_slot(const int (&values)[2], const bool (&precision)[2], int cand_val,
                             bool cand_precision) {
    if (cand_val <= 0)
        return -1;
    if (values[1] <= 0)
        return 1;
    if (values[0] <= 0)
        return 0;
    // If we have zero precision rifles and find a BR/Carbine, swap out our weaker non-power weapon.
    if (!precision[0] && !precision[1] && cand_precision) {
        int weaker = values[0] <= values[1] ? 0 : 1;
        return values[weaker] < 5 ? weaker : -1;
    }
    // Protect our sole precision utility rifle (BR/Carbine) when paired with a non-precision weapon:
    // drop the non-precision slot instead unless both slots would become Tier-5 power weapons.
    if (precision[0] != precision[1] && !cand_precision) {
        int prec_slot = precision[0] ? 0 : 1;
        int other_slot = 1 - prec_slot;
        if (cand_val > values[other_slot])
            return other_slot;
        if (cand_val >= 5 && values[other_slot] >= 5 && cand_val > values[prec_slot])
            return prec_slot;
        return -1;
    }
    int weaker = values[0] <= values[1] ? 0 : 1;
    return cand_val > values[weaker] ? weaker : -1;
}

inline float threat_gated_loot_score(int gain, int cand_val, bool is_powerup, bool needs_precision,
                                     bool cand_precision, float dist, bool under_fire, bool close_fight) {
    if (under_fire || close_fight) {
        if (dist > 2.0f)
            return 0.f;
        return is_powerup ? 24.f / (1.f + dist * .3f) : 0.f;
    }
    if (is_powerup) {
        if (dist > 40.f)
            return 0.f;
        return 25.f / (1.f + dist * .12f);
    }
    if (cand_val >= 5 && gain > 0) {
        if (dist > 42.f)
            return 0.f;
        return (15.f + gain * 1.6f) / (1.f + dist * .11f);
    }
    if (cand_precision && needs_precision) {
        if (dist > 22.f)
            return 0.f;
        return 16.f / (1.f + dist * .18f);
    }
    if (cand_val == 4 && gain > 0) {
        if (dist > 18.f)
            return 0.f;
        return (10.f + gain * 2.f) / (1.f + dist * .20f);
    }
    if (gain <= 0 || dist > 15.f)
        return 0.f;
    return (gain * 3.5f + 2.f) / (1.f + dist * .23f);
}

// MLG Halo 3 power-weapon & powerup pad timing ("OS / Rockets up in 10, set up!"):
// - Live item on pad: contest immediately (54 if missing Tier-5 power, 32 to anchor/deny).
// - Imminent respawn (0..12s left on pad timer): pre-rotate with top priority (68) before it spawns!
// - Recently looted empty pad (>12s until respawn): deprioritize (4) instead of camping an empty stand.
inline float power_spot_score(int max_carried_val, bool item_live, float seconds_until_respawn) {
    if (item_live)
        return max_carried_val < 5 ? 54.f : 32.f;
    if (seconds_until_respawn >= 0.f) {
        if (seconds_until_respawn <= 12.f)
            return 68.f;
        return 4.f;
    }
    return max_carried_val < 5 ? 36.f : 22.f;
}

// Halo 3 Melee Bleedthrough & "Shot-Beatdown" 1-2 Punch discipline:
// Never whiff air at 5m (1.75 wu) or trade raw front melees against full-shield Spartans while holding ammo.
// Fire first until enemy shields drop into bleedthrough lethality (<=0.48 normal, <=0.62 bladed), then snap melee!
inline bool should_melee_lunge(float enemy_range, bool melee_prompt, float enemy_shields, bool behind_enemy,
                               bool carrying, bool bladed_gun, bool out_of_ammo, bool primary_firing) {
    if (!melee_prompt && enemy_range >= 1.15f)
        return false;
    if (behind_enemy || carrying || out_of_ammo)
        return true;
    if (enemy_shields <= (bladed_gun ? .62f : .48f))
        return true;
    return enemy_range < (primary_firing ? .78f : .88f);
}

// MLG CTF / Oddball / Assault "Drop-to-Slay" carrier self-defense:
// - CTF / Assault: when challenged outside melee range without an escort or immediate cap, drop to 4-shot.
// - Team Oddball: keep ball near escorts & 1-hit melee close threats; only drop if isolated & pressured close-mid.
// - FFA Oddball: prioritize kiting to safety for ball time & 1-hit melee close threats; only drop when trapped/low.
inline bool should_carrier_drop_to_fight(bool carrying, bool in_vehicle, bool fight, bool under_fire,
                                         float my_shields, float enemy_range, float goal_distance,
                                         bool escort_nearby, bool oddball = false, bool has_teams = true) {
    if (!carrying || in_vehicle || !fight || escort_nearby)
        return false;
    if (enemy_range <= 2.6f)
        return false; // keep skull/flag/bomb for 1-hit melee!
    if (oddball) {
        if (!has_teams)
            return enemy_range < 9.5f && (my_shields < .45f || (under_fire && my_shields < .65f));
        return enemy_range < 11.5f && (my_shields < .55f || (under_fire && my_shields < .75f));
    }
    if (enemy_range >= 16.f)
        return false;
    if (goal_distance >= 0.f && goal_distance <= 5.0f)
        return false;
    return under_fire || my_shields < .82f;
}

// Score candidate map spots for an Oddball carrier:
// - FFA: maximize distance from the closest enemy (plus average enemy distance and vantage cover).
// - Team: stay near allies while keeping distance from enemy pressure.
inline float oddball_spot_safety_score(float min_enemy_dist, float avg_enemy_dist, float nearest_ally_dist,
                                       float self_dist, bool has_teams, bool is_vantage) {
    if (!has_teams)
        return min_enemy_dist * 2.2f + avg_enemy_dist * .50f + (is_vantage ? 2.5f : 0.f) - self_dist * .22f;
    return min_enemy_dist * 1.6f - nearest_ally_dist * 1.35f + (is_vantage ? 1.5f : 0.f) - self_dist * .18f;
}

// MLG Target Focus Priority: shred enemy Flag/Bomb/Skull carriers (0.55x effective distance) and exposed
// Warthog/Prowler turret gunners (0.62x) first, followed by visible Rocket/Laser heavy threats (0.78x).
inline float priority_target_range_scale(bool enemy_carrier, bool exposed_turret_gunner,
                                         bool heavy_weapon_threat) {
    if (enemy_carrier)
        return .55f;
    if (exposed_turret_gunner)
        return .62f;
    if (heavy_weapon_threat)
        return .78f;
    return 1.f;
}

// Authentic Halo 3 25-meter (8.20 wu) Motion Tracker (Radar) visibility:
// Crouching or slow-walking hides Spartans from radar unless firing an unsuppressed weapon.
constexpr float mp_radar_range = 25.f / meters_per_world_unit;
inline bool radar_blip_visible(float range, float crouch_amount, float speed_sq, float primary_trigger) {
    if (range > mp_radar_range)
        return false;
    if (primary_trigger > .1f)
        return true;
    return crouch_amount < .5f && speed_sq > .22f;
}

// Matador Anti-Splatter Dodge: detect a hostile vehicle charging toward our position at splatter speed!
inline bool should_dodge_splatter(bool enemy_in_vehicle, float enemy_range, float closing_speed) {
    return enemy_in_vehicle && enemy_range < 8.5f && closing_speed > 2.1f;
}

// Prefer sticky/incendiary grenades (Plasma [1] -> Spike [2] -> Firebomb [3]) against enemy vehicles!
inline int select_anti_vehicle_grenade(int fallback_desired, const signed char (&counts)[4]) {
    for (int g = 1; g <= 3; ++g)
        if (counts[g] > 0)
            return g;
    return select_grenade(fallback_desired, counts);
}

// CTF Base Standoff: when carrying the enemy flag near home base while our own flag is away,
// hide in cover near base instead of standing exposed on top of the empty flag stand.
inline bool should_hide_flag_standoff(bool carrying, bool home_flag_away, float dist_to_home) {
    return carrying && home_flag_away && dist_to_home >= 0.f && dist_to_home < 14.f;
}

// Difficulty-scaled Halo 3 flag juggling across uncontested open ground (Heroic+ / difficulty >= 2).
inline bool should_flag_juggle(bool carrying, bool in_vehicle, int difficulty, bool fight,
                               float dist_to_home, int carry_ticks) {
    return carrying && !in_vehicle && difficulty >= 2 && !fight && dist_to_home > 10.f && carry_ticks >= 24;
}

// Mid-duel crouch-dips (Heroic+) during mid-range BR/Carbine fights to throw off enemy headshots.
inline bool should_duel_crouch_dip(int difficulty, bool fight, bool precision_weapon,
                                   float enemy_range, int tick, int slot) {
    if (difficulty < 2 || !fight || !precision_weapon || enemy_range < 4.5f || enemy_range > 22.f)
        return false;
    int phase = (tick + slot * 11) % 42;
    return phase >= 0 && phase < 6;
}

// Proactive tactical reload when safe out of combat instead of entering the next duel nearly empty.
inline bool should_tactical_reload(bool fight, float ammo_frac, int unseen_ticks) {
    return !fight && unseen_ticks >= 20 && ammo_frac > 0.f && ammo_frac < 0.65f;
}

// Defensive backtrack frag grenade when retreating at low shields with a pursuer closing in.
inline bool should_backtrack_grenade(bool retreat, bool taking_fire, float my_shields,
                                     int frags, float chaser_range) {
    return retreat && taking_fire && my_shields < 0.45f && frags > 0 &&
           chaser_range >= 3.5f && chaser_range <= 9.5f;
}

// Environmental hazard evasion (Trip Mines, burning Fusion Coils, incoming Wraith mortars).
inline bool should_evade_hazard(float dist_to_hazard, float danger_radius) {
    return dist_to_hazard >= 0.f && dist_to_hazard < danger_radius;
}

// Outnumbered discipline: back off to cover when peeking into 3+ enemies alone (or 2+ with damaged shields)
// instead of ego-challenging a firing squad.
inline bool should_backoff_outnumbered(int visible_threats, float my_shields, bool ally_nearby) {
    if (ally_nearby)
        return false;
    return visible_threats >= 3 || (visible_threats >= 2 && my_shields < 0.75f);
}

// SWAT / No-Shields trait awareness: use body vitality when shields are disabled so bots never
// think they are permanently broken-shield.
inline float effective_vitality(float shields, float body, bool no_shields) {
    return no_shields ? body : shields;
}

// VIP self-preservation: a VIP bot retreats early (< 0.58 vitality) to stay alive for the team.
inline bool should_vip_retreat(bool is_vip, float eff_vitality, bool fight) {
    return is_vip && fight && eff_vitality < 0.58f;
}

// Assault arming hold: stay inside the enemy bomb arming zone without dropping the bomb once planting starts.
inline bool should_hold_bomb_arming(bool is_assault, bool carrying, float dist_to_plant) {
    return is_assault && carrying && dist_to_plant >= 0.f && dist_to_plant < 3.5f;
}

// Cover escape sprint discipline: duck briefly (~0.45s / 14 ticks) on shield break to throw off the lethal
// headshot, then stand up and run at full speed when cover is still > 1.6 WU away (never crab-walk across open lanes).
inline bool should_uncrouch_for_cover_run(bool retreating_to_cover, float cover_distance, int broken_shield_ticks) {
    return retreating_to_cover && cover_distance > 1.6f && broken_shield_ticks >= 14;
}

// Halo 3 Dual-Wield CQC policy: pair two dual-wieldable weapons (SMG, Spiker, Plasma Rifle, Magnum, Mauler)
// when fighting/roaming close without sacrificing a precision rifle, and drop the off-hand beyond CQC range.
inline bool should_pickup_dual_wield(bool held_can_dw, bool cand_can_dw, bool already_dual_wielding,
                                     bool carrying_objective, float nearest_enemy_range) {
    if (!held_can_dw || !cand_can_dw || already_dual_wielding || carrying_objective)
        return false;
    return nearest_enemy_range < 0.f || nearest_enemy_range <= 10.5f;
}

inline bool should_drop_dual_wield(bool dual_wielding, float enemy_range, bool want_grenade) {
    if (!dual_wielding)
        return false;
    return want_grenade || enemy_range > 11.0f;
}

// Authentic Halo 3 weapon trigger cadence (30 Hz ticks, synced to game_time_last_fired):
// Returns hold window and post-shot recovery pause scaled by difficulty so skilled bots never
// suffer blind-timer phase-slip aliasing against Halo 3's weapon cyclic rates.
inline void weapon_trigger_cadence(WeaponKind kind, int reporting_type, float range, float rrr,
                                   int &out_hold_ticks, int &out_gap_ticks, int difficulty = 2) {
    if (kind == WeaponKind::sniper) {
        out_hold_ticks = 2;
        out_gap_ticks = difficulty >= 4 ? 10 : (difficulty >= 3 ? 12 : (difficulty >= 2 ? 15 : 20));
        return;
    }
    if (kind == WeaponKind::shotgun || kind == WeaponKind::explosive) {
        out_hold_ticks = 3;
        out_gap_ticks = difficulty >= 3 ? 0 : (difficulty >= 2 ? 3 : 6);
        return;
    }
    if (kind == WeaponKind::precision) {
        if (reporting_type == 11 /* battle_rifle */) {
            out_hold_ticks = 4;
            out_gap_ticks = difficulty >= 3 ? 0 : (difficulty >= 2 ? 2 : 5);
        } else {
            out_hold_ticks = 2;
            const int base_gap = difficulty >= 4 ? 0 : (difficulty >= 3 ? 1 : (difficulty >= 2 ? 2 : 4));
            out_gap_ticks = (difficulty < 3 && rrr > 0.f && range > rrr * 0.85f) ? (base_gap + 2) : base_gap;
        }
        return;
    }
    if (difficulty < 3 && rrr > 0.f && range > rrr * 0.92f) {
        out_hold_ticks = 6;
        out_gap_ticks = 2;
    } else {
        out_hold_ticks = 12;
        out_gap_ticks = 0;
    }
}
}
