#if defined(HALO3_64BIT)
#include <time.h>
#include "bot_common.h"
#include "../../sdk/bots/aim.h"
#include "../../sdk/bots/combat.h"
#include "../../sdk/bots/intent.h"
#include "../../sdk/bots/mode_policy.h"
#include "../../sdk/bots/perception.h"
#include "../../sdk/bots/vehicle_combat.h"
#include "../../sdk/bots/vehicle_driver.h"
#include "../../sdk/bots/vehicle_plan.h"
#include "../../sdk/bots/geometry_path.h"
#include "../../sdk/bots/sight.h"
#include "../../sdk/bots/telemetry.h"
#include "../../sdk/bots/session.h"
#include "../../sdk/bots/team_mind.h"
#include "../../sdk/bots/campaign.h"
#include "ai/weapon_datum_types.h"
#include "objects/object_node_matrices_inline.h"
#include "items/weapons.h"
#include "items/equipment_definitions.h"
#include "game/aim_assist.h"
#include "game/game_engine_scoring_globals.h"
#include "game/game_engine_king_globals.h"
#include "game/game_engine_assault_globals.h"
#include "game/game_engine_territories_types.h"
#include "game/game_engine_infection.h"
#include "game/game_engine_juggernaut.h"
#include "game/game_engine_vip.h"
#include "game/game_engine_vip_types.h"
#include "game/game_engine_team_relationships.h"
#include "game/game_engine_team.h"
#include "game/game_allegiance.h"
#include "game/game_engine_team_inline.h"
#include "game/game_engine_variant.h"
#include "game/game_simulation_types.h"
#include "game/player_control_types.h"
#include "game/players.h"
#include "game/player_access.h"
#include "items/multiplayer_weapon_tracker.h"
#include "items/projectile_definitions.h"
#include "items/projectiles.h"
#include "items/weapon_definitions.h"
#include "memory/data.h"
#include "objects/object_iterator.h"
#include "objects/objects.h"
#include "math/real_math_globals.h"
#include "physics/collision_types.h"
#include "physics/collision_vector_query.h"
#include "sound/game_sound.h"
#include "sound/looping_sound_definitions.h"
#include "units/vehicle_definitions.h"
#include "simulation/simulation_world_types.h"
#include "simulation/simulation_globals.h"
#include "simulation/simulation_update_types.h"
#include "units/unit_types.h"
#include "units/units.h"
#include "units/vehicles.h"
#include "units/unit_seat_source.h"
#include "units/unit_seat_flags.h"
#include "units/unit_passenger_iterator.h"
#include "objects/object_placement.h"
#include "motor/action_system.h"
#include "motor/mover.h"
#include "math/real_math.h"
#include "math/real_math_functions.h"
#include "objects/damage_reporting_types.h"
#include "tag_files/tag_groups.h"
#include "tag_files/string_ids.h"
#include "interface/controller_types.h"

bool unit_seat_is_being_boarded(long unit_index, short seat_index);
e_multiplayer_team_designator assault_find_bomb_placed_post_team_designator(long object, c_area **area);
bool unit_get_aim_assist_parameters(long unit_index, c_flags<e_aim_assist_flags, unsigned char, 2> flags,
                                    short zoom_level, aim_assist_parameters *parameters);
bool aim_assist_compute(const aim_assist_parameters *parameters, const real_point3d *point,
                        const real_vector3d *direction, long object_index, e_game_team team,
                        long flag, s_aim_assist_target *target);

namespace {
const char *const names[] = {"Kestrel", "Rook",  "Mako", "Lynx",   "Osprey", "Viper", "Merlin", "Ibis",
                             "Falcon",  "Raven", "Orca", "Shrike", "Wolf",   "Pike",  "Heron"};
const unsigned char bot_id[6] = {'H', '3', 'B', 'O', 'T', 1};

struct SquadCallout {
    long enemy_unit;
    bot_point feet;
    real_vector3d velocity;
    float shields;
    int seen_tick;
    int spotter_slot;
};

struct SquadState {
    SquadCallout callouts[8];
    long carrier_unit;
    long enemy_carrier_unit;
    long ferry_vehicle;
    long ferry_driver_unit;
    bot_point hill_center;
    bool has_hill;
    int hill_anchors;
};

struct Brain {
    bot_telemetry stats;
    unsigned rng;
    int next_plan, check_tick, escape_until, react_tick, grenade_tick, last_fired;
    int last_seen_tick, focus_since, close_until, throw_until;
    int noob_combo_until, charge_release_until, crouch_until, next_dip;
    int strafe_until, strafe_dir, gandhi_until, cover_since, pre_nade_cooldown;
    int glance_until, next_glance, next_hop;
    float glance_yaw, glance_pitch;
    int reverse_until, reverse_steer, ferry_wait_since, secondary_until;
    long combo_target;
    float last_shields, prev_my_shields;
    int next_scan, geometry_routes, weakspot_inputs, strip_swaps, pop_swaps;
    int swap_until, pickup_until, next_precision, zoom_until, zoom_hold;
    short zoom;
    long inventory[4];
    long dropped_weapon;
    int dropped_until;
    long last_equipment;
    long last_camo_touch;
    int desired_swap_slot;
    bool cooling, taking_cover, has_real_cover, cover_entered_low, geometry_route;
    bool pre_nade_active, was_melee_tap, was_equip_tap, was_jump_tap, was_flag_passenger;
    real_vector3d target_velocity;
    bot_point last_aim, cover_goal, pre_nade_aim;
    int waypoint, count, link, link_tick, lift_cooldown, last_grenades;
    int desired_seat, entry_attempt, entry_since;
    long approach_object, objective_item, last_visible_enemy;
    long avoid_objects[8];
    int avoid_untils[8];
    long interact_object, route_platform;
    int interact_ticks, loot_near_ticks, launch_tick, still_windows, anchor_stuck_streak;
    int anchor_tick, staging_since, flag_pickup_tick;
    int human_wait_since, banshee_trick_tick, juggle_tick, gunner_no_driver_since;
    int vehicle_entered_tick, interest_commit_until;
    bot_point interest_goal;
    bool was_carrying;
    float escape_heading;
    float drive_avoid_offset, drive_steer;
    int drive_avoid_side, drive_avoid_until;
    bot_point launch_from, launch_exit, anchor_pos;
    bool melee_active, approaching_transport, riding_transport;
    unit_seat_source turret;
    int invite_since;
    long invitee;
    long interest;
    int visible_threats;
    h3bots::SquadRole role;
    bot_point radar_pos;
    float radar_range;
    int radar_tick;
    int difficulty;
    int archetype;
    bot_point check_position, goal, last_seen, seat_marker;
    float yaw, pitch, yaw_rate, pitch_rate;
    h3bots::AimNoiseState aim_noise;
    h3bots::BotIntent intent;
    float damage_cue_yaw, damage_cue_pitch;
    int damage_cue_until;
    int low_shield_ticks;
    int burst_hold_until, burst_gap_until;
    int dismount_ticks, dismount_latch_until;
    int claimed_spot;
    bool want_dual_wield_pickup;
    bool vehicle_has_gunner_seat;
    h3bots::VehicleTour vehicle_tour;
    unsigned vehicle_grit_seed;
    bot_waypoint route[128];
};
struct BotDirective {
    int kind;              // 0=none, 1=goto, 2=pilot
    int phase;             // pilot: 0=board, 1=drive, 2=dismount, 3=done; goto: 0=move, 1=done
    long object;           // platform (for goto) or vehicle (for pilot)
    bot_point target;      // world point (or local platform point when kind==1 && object!=NONE)
    float arrive_radius;
    bool done;
};
BotDirective g_directives[16] = {};
bool g_scarab_nav_attempted = false;
void add_avoid(Brain &b, long id, int until) {
    if (id == NONE)
        return;
    int slot = 0;
    int oldest = b.avoid_untils[0];
    for (int i = 0; i < 8; ++i) {
        if (b.avoid_untils[i] > 0 && b.avoid_objects[i] == id) {
            if (until > b.avoid_untils[i])
                b.avoid_untils[i] = until;
            return;
        }
        if (b.avoid_untils[i] < oldest) {
            oldest = b.avoid_untils[i];
            slot = i;
        }
    }
    b.avoid_objects[slot] = id;
    b.avoid_untils[slot] = until;
}
bool is_avoided(const Brain &b, long id, int tick) {
    if (id == NONE)
        return false;
    for (int i = 0; i < 8; ++i)
        if (b.avoid_untils[i] > tick && b.avoid_objects[i] == id)
            return true;
    return false;
}
void clear_avoids(Brain &b) {
    for (int i = 0; i < 8; ++i) {
        b.avoid_objects[i] = NONE;
        b.avoid_untils[i] = 0;
    }
}
struct WedgedVehicle {
    long id;
    int until;
    bot_point pos;
};
WedgedVehicle wedged_vehicles[8];
int wedged_vehicle_cursor;
void mark_vehicle_wedged(long id, bot_point pos, int until) {
    if (id == NONE)
        return;
    for (auto &w : wedged_vehicles) {
        if (w.id == id) {
            w.pos = pos;
            w.until = until;
            return;
        }
    }
    wedged_vehicles[wedged_vehicle_cursor & 7] = {id, until, pos};
    ++wedged_vehicle_cursor;
}
bool is_vehicle_wedged(long id, bot_point pos, int tick) {
    for (const auto &w : wedged_vehicles) {
        if (w.id == id && tick < w.until) {
            float dx = pos.x - w.pos.x, dy = pos.y - w.pos.y, dz = pos.z - w.pos.z;
            if (dx * dx + dy * dy + dz * dz < 9.0f)
                return true;
        }
    }
    return false;
}
Brain brains[16];
SquadState squads[8];
h3bots::TeamMind team_minds[8];
inline h3bots::TeamMind *team_mind_for(int team) {
    if (!tls_game_globals() || tls_game_globals()->options.game_mode != 2)
        return nullptr;
    if (tls_game_globals()->options.game_variant.engine_type == _game_engine_infection)
        return &team_minds[0];
    if (!tls_game_globals()->options.game_variant.has_teams())
        return nullptr;
    return (unsigned)team < 8 ? &team_minds[team] : nullptr;
}
int squad_update_tick;
struct MapSoundEvent {
    bot_point pos; // coarsely quantized to 4 WU cell (honest directional/area audio cue, never exact enemy coords)
    int tick;
    float radius;
    float weight;
};
MapSoundEvent map_sounds[12];
int map_sound_cursor;
bool map_spot_center_valid;
bot_point map_spot_center;
int spot_claimed_until[8][64];
bool spot_scanned;
int spot_scan_tick;
bool spot_live[64];
short spot_respawn_sec[64];
int spot_respawn_tick[64];
unsigned roster;
unsigned local_bot_mask;
bool local_bot_enabled;
int local_bot_tick[4];
player_action local_bot_action[4];
s_machine_identifier roster_machines[16];
s_player_identifier roster_ids[16];
char nav_status[512];
int difficulty;

h3bots::Archetype brain_archetype(const Brain &b) {
    if (b.archetype >= 0 && b.archetype < 4)
        return (h3bots::Archetype)b.archetype;
    return h3bots::bot_archetype(b.stats.slot);
}
bool campaign;
int campaign_tick, campaign_sample, campaign_deaths, campaign_reloads, campaign_pickups;
long campaign_inventory[4];
bool campaign_alive;
int campaign_rounds;
player_action campaign_action;

float distance(bot_point a, bot_point b) {
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return sqrtf(x * x + y * y + z * z);
}
bot_point point(real_point3d p) { return {p.x, p.y, p.z}; }
real_point3d world(bot_point p) { return {p.x, p.y, p.z}; }
bot_point origin(long object) {
    if (!bot_get_object_datum(object))
        return {};
    real_point3d p;
    object_get_origin(object, &p);
    return point(p);
}
float clearance(bot_point from, bot_point to, long ignore, long other = NONE) {
    real_point3d start = world(from);
    real_vector3d ray = {to.x - from.x, to.y - from.y, to.z - from.z};
    collision_result hit;
    return collision_test_vector(k_aim_assist_los_collision_flags, false, &start, &ray, ignore, other, NONE,
                                 &hit)
               ? hit.fraction
               : 1.f;
}
float vehicle_wall_clearance(bot_point from, bot_point to, long ignore, long other = NONE) {
    real_point3d start = world(from);
    real_vector3d ray = {to.x - from.x, to.y - from.y, to.z - from.z};
    collision_result hit;
    if (!collision_test_vector(k_aim_assist_los_collision_flags, false, &start, &ray, ignore, other, NONE, &hit))
        return 1.f;
    // Allow smooth Halo 3 hills & sand dunes (BSP slope up to ~50 deg) as drivable terrain/ramps
    // while catching steep rocks, cliffs, walls, trees, crates, and vehicles.
    if (hit.object_index == NONE && hit.plane.n.k >= 0.64f)
        return 1.f;
    return hit.fraction;
}

// 5-ray bumper-width sweep + low center rock/stump probe so thin Halo 3 tree trunks and
// low rocks/curbs cannot slip between fender rays.
float vehicle_swept_clearance(bot_point pa, bot_point pb, float seg_yaw, float hw, long veh_id, long unit_id) {
    const float sx = -sinf(seg_yaw), sy = cosf(seg_yaw);
    const float offsets[5] = {0.f, hw * 0.48f, -hw * 0.48f, hw * 1.02f, -hw * 1.02f};
    float best = 1.f;
    for (int i = 0; i < 5; ++i) {
        float lx = sx * offsets[i], ly = sy * offsets[i];
        float c = vehicle_wall_clearance({pa.x + lx, pa.y + ly, pa.z}, {pb.x + lx, pb.y + ly, pb.z}, veh_id, unit_id);
        if (c < best)
            best = c;
        if (best <= 0.05f)
            return best;
    }
    // Low center bumper check catches low rocks/stumps/crates/curbs below the upper chassis ray.
    float low_z_a = pa.z - 0.22f, low_z_b = pb.z - 0.22f;
    float c_low = vehicle_wall_clearance({pa.x, pa.y, low_z_a}, {pb.x, pb.y, low_z_b}, veh_id, unit_id);
    if (c_low < best)
        best = c_low;
    return best;
}

// Pre-flight vehicle route audit: walks a candidate vehicle polyline at actual vehicle width
// BEFORE the bot drives it, pre-bending waypoints cleanly around trees/rocks/pillars or truncating
// cleanly before an impassable infantry choke point ("park outside").
bool audit_vehicle_route(bot_waypoint *route, int &count, float hw, long veh_id, long unit_id,
                         bool allow_truncate) {
    if (count < 2)
        return false;
    auto seg_clear = [&](bot_point a, bot_point b) -> float {
        float dx = b.x - a.x, dy = b.y - a.y;
        float len = sqrtf(dx * dx + dy * dy);
        if (len < 0.25f)
            return 1.f;
        float yaw = atan2f(dy, dx);
        int steps = (int)ceilf(len / 4.5f);
        if (steps < 1)
            steps = 1;
        if (steps > 8)
            steps = 8;
        float worst = 1.f;
        bot_point prev = {a.x, a.y, a.z + 0.62f};
        for (int s = 1; s <= steps; ++s) {
            float t = (float)s / (float)steps;
            bot_point cur = {a.x + dx * t, a.y + dy * t, a.z + (b.z - a.z) * t + 0.62f};
            // Snap check height to real terrain so convex hills don't clip the 4.5 WU audit chord.
            real_point3d gs = {cur.x, cur.y, cur.z + 0.65f};
            real_vector3d gd = {0.f, 0.f, -2.8f};
            collision_result gh;
            if (collision_test_vector(k_biped_ground_collision_flags, false, &gs, &gd, veh_id, unit_id, NONE, &gh) &&
                gh.plane.n.k >= 0.55f) {
                cur.z = gh.point.z + 0.62f;
            }
            float c = vehicle_swept_clearance(prev, cur, yaw, hw, veh_id, unit_id);
            if (c < worst)
                worst = c;
            if (worst < 0.94f)
                return worst;
            prev = cur;
        }
        return worst;
    };

    float audited_dist = 0.f;
    for (int i = 0; i + 1 < count && audited_dist < 62.f; ++i) {
        if (route[i].link_kind >= 0 || route[i + 1].link_kind >= 0) {
            if (allow_truncate && i >= 1) {
                count = i + 1;
                return true;
            }
            return false;
        }
        bot_point a = route[i].position;
        bot_point b = route[i + 1].position;
        float dx = b.x - a.x, dy = b.y - a.y;
        float len = sqrtf(dx * dx + dy * dy);
        audited_dist += len;
        if (len < 0.35f)
            continue;
        if (seg_clear(a, b) >= 0.94f)
            continue;

        // Obstacle (tree trunk / boulder / doorway jamb) found along segment!
        // Try pre-bending the route laterally around it on solid drivable ground.
        float nx = -dy / len, ny = dx / len;
        bool fixed = false;
        const float shifts[6] = {1.8f, -1.8f, 3.2f, -3.2f, 4.8f, -4.8f};
        if (i + 1 < count - 1) {
            bot_point next_p = route[i + 2].position;
            for (float sh : shifts) {
                bot_point cand = {b.x + nx * sh, b.y + ny * sh, b.z};
                real_point3d gs = {cand.x, cand.y, cand.z + 1.2f};
                real_vector3d gd = {0.f, 0.f, -3.5f};
                collision_result gh;
                if (!collision_test_vector(k_biped_ground_collision_flags, false, &gs, &gd, veh_id, unit_id, NONE, &gh) ||
                    gh.plane.n.k < 0.62f)
                    continue;
                cand.z = gh.point.z;
                if (seg_clear(a, cand) >= 0.94f && seg_clear(cand, next_p) >= 0.94f) {
                    route[i + 1].position = cand;
                    fixed = true;
                    break;
                }
            }
        }
        if (!fixed) {
            if (allow_truncate) {
                if (i >= 1) {
                    count = i + 1;
                    return true;
                }
                continue; // Never truncate segment 0 into a 0-length route when leaving spawn/curb!
            }
            return false;
        }
    }
    return count >= 2;
}
unsigned random_choice(Brain &b) {
    b.rng = 1664525u * b.rng + 1013904223u;
    return b.rng >> 8;
}
int parse_difficulty() {
    const char *level = getenv("HALO3_BOT_DIFFICULTY");
    if (!level || !*level)
        return 2;
    if (!strcmp(level, "easy") || !strcmp(level, "recruit"))
        return 0;
    if (!strcmp(level, "normal"))
        return 1;
    if (!strcmp(level, "heroic"))
        return 2;
    if (!strcmp(level, "legendary") || !strcmp(level, "onyx") || !strcmp(level, "hyper"))
        return 3;
    if (!strcmp(level, "mythic"))
        return 4;
    return 2;
}
int requested_count() {
    const char *v = getenv("HALO3_BOTS");
    if (!v || !*v)
        return 0;
    char *end;
    long n = strtol(v, &end, 10);
    return !*end && n >= 1 && n <= 15 ? (int)n : 0;
}
bool bot_player(const game_player_options &p) {
    return p.valid && !p.left_game && p.configuration.client.bot && bot_identifier(p.player_identifier);
}
void add_slots(game_machine_options &machines, game_player_options *players, int wanted, bool team_game) {
    int seats = 4, machine = -1, number = 0;
    int teams[2] = {};
    for (int i = 0; i < 16; ++i)
        if (players[i].valid && (unsigned)players[i].configuration.host.team < 2)
            ++teams[players[i].configuration.host.team];
    for (int slot = 15; slot >= 0 && number < wanted; --slot) {
        if (players[slot].valid)
            continue;
        if (seats == 4) {
            for (machine = 15; machine >= 0 && (machines.valid_machine_mask & (1u << machine)); --machine) {
            }
            if (machine < 0)
                return;
            s_machine_identifier id = {{0x02, 'B', 'O', 'T', 0, (unsigned char)machine}};
            // A physical peer can have any locally administered MAC, including our preferred value.
            for (int m = 0; m < 16; ++m) {
                if ((machines.valid_machine_mask & (1u << m)) &&
                    !memcmp(&id, &machines.machines[m], sizeof(id))) {
                    ++id.data[4];
                    m = -1;
                }
            }
            machines.machines[machine] = id;
            machines.valid_machine_mask |= 1u << machine;
            seats = 0;
        }
        game_player_options &p = players[slot];
        p = game_player_options{};
        p.valid = true;
        p.machine_identifier = machines.machines[machine];
        p.user_index = p.controller_index = seats++;
        memcpy(p.player_identifier.data, bot_id, sizeof(bot_id));
        p.player_identifier.data[7] = (unsigned char)(number + 1);
        auto &client = p.configuration.client;
        client.bot = true;
        client.xuid = 0x4833424f54000000ull + number + 1;
        int team = teams[0] <= teams[1] ? 0 : 1;
        ++teams[team];
        client.desired_team_index = (signed char)team;
        p.configuration.host.user_team_index = team;
        p.configuration.host.team_index = team_game ? team : slot;
        for (int j = 0; names[number][j]; ++j)
            p.configuration.host.name[j] = client.name[j] = names[number][j];
        auto &a = client.appearance;
        // All bots are Spartans for now with randomized classic Halo 3 armor (no Recon=3, no Bungie chest=8).
        static const unsigned char kHelmets[] = {0, 1, 2, 4, 5, 6, 7, 8, 9, 10};
        static const unsigned char kShoulders[] = {0, 1, 2, 4, 5, 6, 7};
        static const unsigned char kChests[] = {0, 1, 2, 4, 5, 6, 7};
        if (!getenv("HALO3_SCENARIO")) {
            a.model_choice = 0;
            unsigned int seed = ((unsigned int)(number + 1) * 2654435761u) ^ ((unsigned int)time(nullptr) * 2246822519u);
            a.model_permutations[0][0] = kHelmets[seed % (sizeof(kHelmets) / sizeof(kHelmets[0]))];
            unsigned char lsh = kShoulders[(seed >> 5) % (sizeof(kShoulders) / sizeof(kShoulders[0]))];
            unsigned char rsh = ((seed >> 11) % 5 < 3)
                                    ? lsh
                                    : kShoulders[(seed >> 13) % (sizeof(kShoulders) / sizeof(kShoulders[0]))];
            a.model_permutations[0][1] = lsh;
            a.model_permutations[0][2] = rsh;
            a.model_permutations[0][3] = kChests[(seed >> 18) % (sizeof(kChests) / sizeof(kChests[0]))];
            a.primary_color = (signed char)((seed >> 2) % 30);
            a.secondary_color = (signed char)(((seed >> 9) + 7) % 30);
            a.tertiary_color = (signed char)(((seed >> 16) + 13) % 30);
        } else {
            a.model_choice = number % 2;
            a.primary_color = (number * 3 + 2) % 30;
            a.secondary_color = (number + 9) % 30;
        }
        a.service_tag[0] = L'B';
        a.service_tag[1] = (wchar_t)(L'0' + (number + 1) / 10);
        a.service_tag[2] = (wchar_t)(L'0' + (number + 1) % 10);
        a.foreground_emblem = number + 1;
        a.background_emblem = number % 8;
        a.emblem_primary_color = a.primary_color;
        a.emblem_background_color = a.secondary_color;
        ++number;
    }
}

using Contact = bot_contact;
bool recently_hit_by(const unit_datum &victim, long attacker, int tick, float dt, float seconds) {
    for (const auto &hit : victim.unit.damage_records)
        if (hit.player_index == attacker && hit.damage > 0 && (tick - hit.time) * dt <= seconds)
            return true;
    return false;
}

void record_callout(int team, int slot, long enemy_unit, bot_point feet, const real_vector3d &vel,
                    float shields, int tick) {
    if ((unsigned)team >= 8 || enemy_unit == NONE)
        return;
    team_minds[team].record_action(feet, 1.0f, tick);
    auto &sq = squads[team];
    int replace = 0;
    for (int i = 0; i < 8; ++i) {
        if (sq.callouts[i].enemy_unit == enemy_unit) {
            bool newly_weak = shields < .32f && sq.callouts[i].shields >= .32f;
            if (tick - sq.callouts[i].seen_tick > 45 || newly_weak)
                ++brains[slot].stats.callouts;
            sq.callouts[i] = {enemy_unit, feet, vel, shields, tick, slot};
            return;
        }
        if (sq.callouts[i].enemy_unit == NONE || sq.callouts[i].seen_tick < sq.callouts[replace].seen_tick)
            replace = i;
    }
    sq.callouts[replace] = {enemy_unit, feet, vel, shields, tick, slot};
    ++brains[slot].stats.callouts;
}

bool find_callout(int team, int exclude_slot, bot_point here, int tick, float dt, SquadCallout &out) {
    if ((unsigned)team >= 8)
        return false;
    const auto &sq = squads[team];
    float best_score = -1.f;
    bool found = false;
    for (const auto &c : sq.callouts) {
        if (c.enemy_unit == NONE || c.spotter_slot == exclude_slot)
            continue;
        float age = (tick - c.seen_tick) * dt;
        if (age > 3.5f)
            continue;
        const auto *u = bot_get_object_datum(c.enemy_unit);
        if (!u || u->body_vitality <= 0)
            continue;
        float d = distance(here, c.feet);
        if (d > 42.f)
            continue;
        float weak_bonus = c.shields < .32f ? 26.f : (c.shields < .65f ? 10.f : 0.f);
        float score = (18.f + weak_bonus) / (1.f + d * .08f + age * .5f);
        if (score > best_score) {
            best_score = score;
            out = c;
            found = true;
        }
    }
    return found;
}

bool unit_carrying_objective(const unit_datum &u) {
    if (u.unit.parent_seat_index != NONE) {
        for (long wid : u.unit.weapon_object_indices) {
            const auto *o = bot_get_object_datum(wid);
            if (!o || o->object_type != _object_type_weapon)
                continue;
            const auto *w = (const weapon_definition *)tag_get(0, o->definition_index);
            if (w && w->multiplayer_weapon_type != 0)
                return true;
        }
        return false;
    }
    long active = u.unit.current_weapon_indices[0] != NONE
                      ? u.unit.weapon_object_indices[(int)u.unit.current_weapon_indices[0]]
                      : NONE;
    const auto *o = bot_get_object_datum(active);
    if (!o || o->object_type != _object_type_weapon)
        return false;
    const auto *w = (const weapon_definition *)tag_get(0, o->definition_index);
    return w && w->multiplayer_weapon_type != 0;
}

bool has_free_passenger_seat(long vehicle) {
    if (vehicle == NONE || !bot_get_object_datum(vehicle))
        return false;
    unit_seat_source seats[64];
    short count = 0;
    unit_get_all_seats_internal(vehicle, seats, &count, 64, false);
    for (short i = 0; i < count; ++i) {
        if (!seats[i].definition || seats[i].definition->test_flag(_unit_seat_boarding_seat_bit) ||
            seats[i].definition->is_driver_seat() || seats[i].definition->test_flag(_unit_seat_gunner_bit))
            continue;
        if (unit_seat_get_occupant(seats[i].unit_index, seats[i].seat_index) == NONE)
            return true;
    }
    return false;
}

const weapon_definition *weapon_info(long w);
int pickup_value(const weapon_definition *w);
bool usable_weapon(long id, const weapon_definition *w);

bool get_map_center(bot_point &out) {
    if (!map_spot_center_valid) {
        int n = bot_nav_spot_count();
        if (n <= 0)
            return false;
        double sx = 0.0, sy = 0.0, sz = 0.0;
        int cnt = 0;
        int lim = n < 128 ? n : 128;
        for (int i = 0; i < lim; ++i) {
            bot_point sp = {};
            int sk = 0;
            if (bot_nav_spot(i, &sp, &sk)) {
                sx += sp.x;
                sy += sp.y;
                sz += sp.z;
                ++cnt;
            }
        }
        if (cnt == 0)
            return false;
        map_spot_center = {(float)(sx / cnt), (float)(sy / cnt), (float)(sz / cnt)};
        map_spot_center_valid = true;
    }
    out = map_spot_center;
    return true;
}

void record_map_sound(bot_point exact_pos, float radius, float weight, int tick) {
    // Snap to 4 WU cell center so gunfire/explosions convey general area, never exact enemy position.
    bot_point q = {floorf(exact_pos.x * 0.25f) * 4.f + 2.f, floorf(exact_pos.y * 0.25f) * 4.f + 2.f, exact_pos.z};
    for (auto &ev : map_sounds) {
        if (ev.tick > 0 && tick - ev.tick >= 0 && tick - ev.tick < 300 && distance(ev.pos, q) < 8.f) {
            ev.tick = tick;
            if (radius > ev.radius)
                ev.radius = radius;
            if (weight > ev.weight)
                ev.weight = weight;
            return;
        }
    }
    int dst = -1;
    for (int i = 0; i < 12; ++i) {
        if (map_sounds[i].tick <= 0 || tick - map_sounds[i].tick >= 330) {
            dst = i;
            break;
        }
    }
    if (dst < 0)
        dst = map_sound_cursor++ % 12;
    map_sounds[dst] = {q, tick, radius, weight};
}

float audible_action_attraction(bot_point listener, bot_point candidate, int tick) {
    float total = 0.f;
    for (const auto &ev : map_sounds) {
        if (ev.tick <= 0)
            continue;
        int age = tick - ev.tick;
        if (age < 0 || age >= 330)
            continue;
        // Honest hearing check: only react to shots/explosions audible from the bot's own position.
        if (distance(listener, ev.pos) > ev.radius)
            continue;
        float d = distance(candidate, ev.pos);
        if (d >= 22.f)
            continue;
        float fade = 1.f - (float)age / 330.f;
        float prox = 1.f - d / 22.f;
        total += fade * prox * ev.weight;
    }
    return total > 2.2f ? 2.2f : total;
}

void update_squad_tactics(int tick) {
    if (squad_update_tick == tick || campaign || !tls_player_data() || !tls_game_globals())
        return;
    squad_update_tick = tick;
    // Honest audible gunfire & explosion tracking (works in both Team games and FFA).
    if (tick % 6 == 0) {
        s_data_iterator sit;
        data_iterator_begin(&sit, tls_player_data());
        while (auto *sp = (player_datum *)data_iterator_next(&sit)) {
            if (sp->unit_index == NONE || (sp->flags & 2))
                continue;
            const auto *su = (const unit_datum *)bot_get_object_datum(sp->unit_index);
            if (!su || su->object.body_vitality <= 0.f)
                continue;
            if (su->unit.parent_seat_index != NONE && su->object.parent_object_index != NONE) {
                if (su->unit.primary_trigger > 0.1f)
                    record_map_sound(origin(su->object.parent_object_index), 68.f, 1.4f, tick);
            } else {
                long wid = unit_get_active_primary_weapon(sp->unit_index, nullptr);
                const auto *wd = (const weapon_datum *)bot_get_object_datum(wid);
                if (wd && wd->game_time_last_fired > 0 && tick - wd->game_time_last_fired <= 6) {
                    const auto *wi = weapon_info(wid);
                    auto wp = wi ? h3bots::weapon_profile(wi) : h3bots::WeaponProfile{};
                    bool loud = wp.blast > 0.f || wp.kind == h3bots::WeaponKind::sniper ||
                                wp.kind == h3bots::WeaponKind::laser || wp.kind == h3bots::WeaponKind::melee;
                    record_map_sound(point(su->object.position), loud ? 65.f : 34.f, loud ? 1.4f : 0.7f, tick);
                }
            }
        }
    }
    bool teams = tls_game_globals()->options.game_variant.has_teams();
    int mode = tls_game_globals()->options.game_variant.engine_type;
    for (int t = 0; t < 8; ++t) {
        squads[t].carrier_unit = NONE;
        squads[t].enemy_carrier_unit = NONE;
        squads[t].ferry_vehicle = NONE;
        squads[t].ferry_driver_unit = NONE;
        squads[t].has_hill = false;
        squads[t].hill_anchors = 0;
        team_minds[t].begin_tick(tick);
    }
    if (!teams && mode != _game_engine_infection) {
        for (int i = 0; i < 16; ++i)
            brains[i].role = h3bots::SquadRole::slayer;
        return;
    }
    if (game_engine_globals && game_engine_in_round()) {
        if (mode == _game_engine_king) {
            auto &areas = game_engine_globals->king().areas;
            c_area *hill = areas.find_selected_area();
            if (!hill && areas.exist())
                hill = areas.begin();
            if (hill) {
                real_point3d center;
                hill->get_center(&center);
                for (int t = 0; t < 8; ++t) {
                    squads[t].hill_center = point(center);
                    squads[t].has_hill = true;
                }
            }
        } else if (mode == _game_engine_ctf || mode == _game_engine_assault || mode == _game_engine_oddball) {
            for (short i = 0; i <= 8; ++i) {
                auto *item = game_engine_multiplayer_weapon_get(i);
                if (!item || item->carrier_unit_index == NONE || item->carrier_player_index == NONE)
                    continue;
                auto *cp = player_get(item->carrier_player_index);
                if (!cp)
                    continue;
                int ct = cp->configuration.host.team_index;
                if ((unsigned)ct < 8)
                    squads[ct].carrier_unit = item->carrier_unit_index;
                for (int t = 0; t < 8; ++t)
                    if (t != ct && game_engine_team_is_enemy((e_game_team)t, (e_game_team)ct))
                        squads[t].enemy_carrier_unit = item->carrier_unit_index;
            }
        }
    }
    unsigned active_bots = roster | local_bot_mask;
    s_data_iterator it;
    data_iterator_begin(&it, tls_player_data());
    while (auto *p = (player_datum *)data_iterator_next(&it)) {
        int slot = (unsigned short)it.index;
        if (slot >= 16)
            continue;
        int t = mode == _game_engine_infection ? 0 : p->configuration.host.team_index;
        if ((unsigned)t >= 8)
            continue;
        bool is_bot = (active_bots & (1u << slot)) != 0 || bot_identifier(p->player_identifier);
        const auto *u = (p->unit_index != NONE && !(p->flags & 2))
                            ? (const unit_datum *)bot_get_object_datum(p->unit_index)
                            : nullptr;
        bool alive = u != nullptr && u->object.body_vitality > 0;
        if (mode == _game_engine_infection && player_is_zombie(it.index))
            continue;
        long par = (alive && u->unit.parent_seat_index != NONE) ? u->object.parent_object_index : NONE;
        const auto *seat = (alive && par != NONE) ? unit_get_current_seat(p->unit_index) : nullptr;
        bool is_drv = seat && seat->test_flag(_unit_seat_driver_bit);
        bot_point mpos = alive ? (par != NONE ? origin(par) : point(u->object.position)) : bot_point{};
        bot_point mvel = {};
        if (alive) {
            const auto *vo = par != NONE ? bot_get_object_datum(par) : &u->object;
            if (vo)
                mvel = {vo->linear_velocity.i, vo->linear_velocity.j, vo->linear_velocity.k};
        }
        bool honking = alive && par != NONE && is_drv && u->unit.secondary_trigger > .5f &&
                       vehicle_get_type(par) == _vehicle_type_human_jeep;
        bool has_at = false;
        if (alive) {
            for (int ws = 0; ws < 2; ++ws) {
                long wid = u->unit.weapon_object_indices[ws];
                const auto *wi = weapon_info(wid);
                if (wi && usable_weapon(wid, wi) && h3bots::weapon_profile(wi).anti_tank()) {
                    has_at = true;
                    break;
                }
            }
        }
        team_minds[t].record_member(
            {slot, mpos, mvel, par, alive ? (int)u->unit.parent_seat_index : -1, alive, !is_bot, is_drv, honking,
             false, alive && unit_carrying_objective(*u), has_at},
            tick);
        if (!alive || !(active_bots & (1u << slot)))
            continue;
        if (par != NONE) {
            auto vtype = vehicle_get_type(par);
            if (is_drv && !seat->test_flag(_unit_seat_gunner_bit) &&
                vtype != _vehicle_type_turret && vtype != _vehicle_type_alien_fighter &&
                has_free_passenger_seat(par)) {
                bool pick = squads[t].ferry_vehicle == NONE;
                if (!pick && squads[t].carrier_unit != NONE && bot_get_object_datum(squads[t].carrier_unit)) {
                    bot_point cpos = origin(squads[t].carrier_unit);
                    pick = distance(origin(par), cpos) <
                           distance(origin(squads[t].ferry_vehicle), cpos);
                }
                if (pick) {
                    squads[t].ferry_vehicle = par;
                    squads[t].ferry_driver_unit = p->unit_index;
                }
            }
        }
    }
    if (game_engine_globals && game_engine_in_round() && mode == _game_engine_infection) {
        bot_point zombies[16];
        int z_count = 0;
        data_iterator_begin(&it, tls_player_data());
        while (auto *p = (player_datum *)data_iterator_next(&it)) {
            if (p->unit_index == NONE || (p->flags & 2) || !player_is_zombie(it.index))
                continue;
            const auto *u = bot_get_object_datum(p->unit_index);
            if (u && u->body_vitality > 0.f && z_count < 16)
                zombies[z_count++] = origin(p->unit_index);
        }
        bot_point spots[64];
        int sflags[64];
        int scount = 0;
        int total_spots = bot_nav_spot_count();
        for (int i = 0; i < total_spots && scount < 64; ++i) {
            bot_point sp = {};
            int sf = 0;
            if (bot_nav_spot(i, &sp, &sf) && (sf & (1 | 2))) {
                spots[scount] = sp;
                sflags[scount] = sf;
                ++scount;
            }
        }
        team_minds[0].assign_infection_posts(spots, sflags, scount, zombies, z_count);
    }
    if (teams && game_engine_globals && game_engine_in_round()) {
        for (int t = 0; t < 8; ++t) {
            h3bots::TeamMind::TeamDirective dir = {};
            if (mode == _game_engine_king && squads[t].has_hill) {
                dir.has_hill = true;
                dir.hill_center = squads[t].hill_center;
            }
            if (mode == _game_engine_ctf) {
                if (auto *own = game_engine_multiplayer_weapon_get((short)t)) {
                    if (auto *own_obj = bot_get_object_datum(own->weapon_index)) {
                        if (own->carrier_unit_index == NONE && own_obj->parent_object_index == NONE) {
                            dir.has_our_dropped_flag = true;
                            dir.our_dropped_flag = origin(own->weapon_index);
                        }
                    }
                }
                for (short i = 0; i <= 8; ++i) {
                    if (i == t)
                        continue;
                    if (auto *ef = game_engine_multiplayer_weapon_get(i)) {
                        if (ef->carrier_unit_index == NONE && bot_get_object_datum(ef->weapon_index)) {
                            dir.has_enemy_flag = true;
                            dir.enemy_flag_pos = origin(ef->weapon_index);
                            break;
                        }
                    }
                }
            }
            if (squads[t].carrier_unit != NONE && bot_get_object_datum(squads[t].carrier_unit)) {
                dir.has_our_carrier = true;
                dir.our_carrier_unit = squads[t].carrier_unit;
                dir.our_carrier_pos = origin(squads[t].carrier_unit);
            }
            if (squads[t].enemy_carrier_unit != NONE && bot_get_object_datum(squads[t].enemy_carrier_unit)) {
                dir.has_enemy_carrier = true;
                dir.enemy_carrier_pos = origin(squads[t].enemy_carrier_unit);
            }
            team_minds[t].assign_squad_jobs(dir);
            // RTS Commander: issue persistent multi-bot plays (WarthogFlagRun, AntiVehicleHunt, ElephantAssault, PowerWeaponSecure) every 0.5s on team games with >= 2 bots.
            int team_bots = 0;
            for (int bi = 0; bi < 16; ++bi)
                if ((active_bots & (1u << bi)) && brains[bi].stats.unit != NONE && brains[bi].stats.team == t)
                    ++team_bots;
            if (game_engine_has_teams() && team_bots >= 2 && tick % 15 == 0) {
                // Prune previously-spotted enemy vehicles once destroyed or captured by a teammate
                // (never update enemy vehicle positions here — positions ONLY update via visual spotting!).
                long tracked_threats[h3bots::TeamMind::kMaxVehicleThreats];
                int n_tracked = team_minds[t].active_vehicle_threat_ids(
                    tracked_threats, h3bots::TeamMind::kMaxVehicleThreats, tick);
                for (int ti = 0; ti < n_tracked; ++ti) {
                    const auto *to = bot_get_object_datum(tracked_threats[ti]);
                    if (!to || to->body_vitality <= 0.05f) {
                        team_minds[t].clear_vehicle_threat(tracked_threats[ti]);
                        continue;
                    }
                    const auto *tu = (const unit_datum *)to;
                    if (tu->unit.driver_object_index != NONE) {
                        const auto *du = (const unit_datum *)bot_get_object_datum(tu->unit.driver_object_index);
                        const auto *dp = du && du->unit.player_index != NONE ? player_get(du->unit.player_index) : nullptr;
                        if (dp && !game_engine_team_is_enemy((e_game_team)t, (e_game_team)dp->configuration.host.team_index))
                            team_minds[t].clear_vehicle_threat(tracked_threats[ti]);
                    }
                }
                h3bots::TeamMind::CommanderVehicle cmd_vehs[16];
                int veh_cnt = 0;
                h3bots::TeamMind::CommanderItem cmd_items[24];
                int item_cnt = 0;
                long enemy_el_id = NONE;
                bot_point enemy_el_pos = {};
                c_object_iterator<object_datum> objs;
                objs.begin((1 << _object_type_vehicle) | (1 << _object_type_weapon) | (1 << _object_type_equipment), 0);
                while (objs.next()) {
                    const auto *o = objs.get_datum();
                    if (!o || o->parent_object_index != NONE)
                        continue;
                    long oid = objs.get_index();
                    bot_point opos = point(o->position);
                    if (o->object_type == _object_type_vehicle) {
                        if (o->body_vitality <= 0.25f)
                            continue;
                        const auto *vu = (const unit_datum *)o;
                        if (o->bounding_radius >= 3.8f) {
                            // Walkable platform (Elephant): check if an enemy is driving it!
                            if (vu->unit.driver_object_index != NONE) {
                                const auto *du = (const unit_datum *)bot_get_object_datum(vu->unit.driver_object_index);
                                const auto *dp = du && du->unit.player_index != NONE ? player_get(du->unit.player_index) : nullptr;
                                if (dp && game_engine_team_is_enemy((e_game_team)t, (e_game_team)dp->configuration.host.team_index)) {
                                    enemy_el_id = oid;
                                    bot_point dpos = origin(vu->unit.driver_object_index);
                                    enemy_el_pos = {dpos.x - o->forward.i * 1.7f, dpos.y - o->forward.j * 1.7f,
                                                    dpos.z - 0.15f};
                                }
                            }
                            continue;
                        }
                        if (veh_cnt >= 16)
                            continue;
                        auto vtype = vehicle_get_type(oid);
                        if (vtype == _vehicle_type_turret)
                            continue;
                        bool is_air = (vtype == _vehicle_type_alien_fighter || vtype == _vehicle_type_vtol);
                        bool is_heavy = !is_air && h3bots::heavy_tank(oid, *o);
                        bool enemy_occ = false, friendly_drv = false;
                        int friders = 0;
                        c_multi_unit_passenger_iterator pit;
                        pit.begin(oid);
                        while (pit.next()) {
                            const auto *ru = (const unit_datum *)bot_get_object_datum(pit.m_passenger_index);
                            const auto *rp = ru && ru->unit.player_index != NONE ? player_get(ru->unit.player_index) : nullptr;
                            if (!rp)
                                continue;
                            if (game_engine_team_is_enemy((e_game_team)t, (e_game_team)rp->configuration.host.team_index)) {
                                enemy_occ = true;
                                break;
                            }
                            ++friders;
                            if (pit.m_passenger_index == vu->unit.driver_object_index)
                                friendly_drv = true;
                        }
                        if (enemy_occ)
                            continue;
                        unit_seat_source seats[32];
                        short scount = 0;
                        unit_get_all_seats_internal(oid, seats, &scount, 32, false);
                        bool has_gun = false, has_pass = false;
                        int usable_seats = 0;
                        for (short si = 0; si < scount; ++si) {
                            if (seats[si].definition->test_flag(_unit_seat_boarding_seat_bit))
                                continue;
                            ++usable_seats;
                            if (seats[si].definition->test_flag(_unit_seat_gunner_bit))
                                has_gun = true;
                            else if (!seats[si].definition->test_flag(_unit_seat_driver_bit))
                                has_pass = true;
                        }
                        if (has_gun || has_pass || is_air || is_heavy) {
                            cmd_vehs[veh_cnt++] = {oid, opos, usable_seats, has_gun, has_pass, friendly_drv, friders,
                                                   is_vehicle_wedged(oid, opos, tick), is_air, is_heavy};
                        }
                    } else if (o->object_type == _object_type_weapon && item_cnt < 24) {
                        const auto *wi = weapon_info(oid);
                        if (!wi || wi->multiplayer_weapon_type)
                            continue;
                        int val = pickup_value(wi);
                        auto wp = h3bots::weapon_profile(wi);
                        bool av = wp.anti_tank() || wp.kind == h3bots::WeaponKind::plasma_pistol;
                        if (val >= 4 || av)
                            cmd_items[item_cnt++] = {oid, opos, val, av, false};
                    } else if (o->object_type == _object_type_equipment && item_cnt < 24) {
                        if (equipment_definition_get_type(o->definition_index, 0) == 1)
                            cmd_items[item_cnt++] = {oid, opos, 5, false, true};
                    }
                }
                bot_point map_c = {};
                bool has_map_c = get_map_center(map_c);
                team_minds[t].update_commander(dir, cmd_vehs, veh_cnt, cmd_items, item_cnt, enemy_el_id, enemy_el_pos,
                                               tick, map_c, has_map_c);
            }
        }
    }
    if (game_engine_globals && game_engine_in_round() && mode == _game_engine_territories) {
        auto &terr = game_engine_globals->territories();
        for (int t = 0; t < 8; ++t) {
            bot_point zones[h3bots::TeamMind::kMaxZones];
            int zcount = 0;
            // On One-Sided Territories defense, prioritize actively contested territories first!
            if (terr.defending_team == t) {
                for (long i = 0; i < terr.get_area_count() && zcount < h3bots::TeamMind::kMaxZones; ++i) {
                    const auto &area = terr[i];
                    bool contested = false;
                    for (int et = 0; et < 8; ++et)
                        if (et != t && (area.capturing_teams[et] != 0 || area.capture_progress[et] > 0))
                            contested = true;
                    if (!contested)
                        continue;
                    real_point3d center;
                    const_cast<s_territory_data &>(area).get_center(&center);
                    zones[zcount++] = point(center);
                }
            }
            for (long i = 0; i < terr.get_area_count() && zcount < h3bots::TeamMind::kMaxZones; ++i) {
                const auto &area = terr[i];
                if (area.team_designator == t && terr.defending_team != t)
                    continue;
                real_point3d center;
                const_cast<s_territory_data &>(area).get_center(&center);
                zones[zcount++] = point(center);
            }
            team_minds[t].assign_zones(zones, zcount);
        }
    }
    for (int t = 0; t < 8; ++t) {
        int members[16], n = 0;
        for (int i = 0; i < 16; ++i) {
            if (!(active_bots & (1u << i)))
                continue;
            const auto &s = brains[i].stats;
            if (s.unit == NONE || s.team != t || !bot_get_object_datum(s.unit))
                continue;
            members[n++] = i;
            brains[i].role = h3bots::SquadRole::slayer;
        }
        if (!n)
            continue;
        if (mode == _game_engine_king && squads[t].has_hill) {
            // Closest 1-2 teammates hold the hill in cover; the rest hold perimeter power angles.
            int max_anchors = n <= 2 ? 1 : 2;
            for (int a = 0; a < max_anchors; ++a) {
                int pick = -1;
                float best_d = 1e9f;
                for (int k = 0; k < n; ++k) {
                    int s_idx = members[k];
                    if (brains[s_idx].role == h3bots::SquadRole::hill_anchor)
                        continue;
                    float d = distance(brains[s_idx].stats.position, squads[t].hill_center);
                    if (h3bots::bot_archetype(s_idx) == h3bots::Archetype::objective)
                        d *= .75f;
                    if (d < best_d) {
                        best_d = d;
                        pick = s_idx;
                    }
                }
                if (pick >= 0) {
                    brains[pick].role = h3bots::SquadRole::hill_anchor;
                    ++squads[t].hill_anchors;
                }
            }
        } else if (mode == _game_engine_ctf || mode == _game_engine_assault || mode == _game_engine_oddball) {
            int escorts = 0, interceptors = 0, carriers = 0;
            for (int k = 0; k < n; ++k) {
                int s_idx = members[k];
                long u_idx = brains[s_idx].stats.unit;
                if (u_idx == squads[t].carrier_unit) {
                    brains[s_idx].role = h3bots::SquadRole::carrier;
                    ++carriers;
                } else if (u_idx == squads[t].ferry_driver_unit) {
                    brains[s_idx].role = h3bots::SquadRole::wheelman;
                }
            }
            int max_interceptors = squads[t].carrier_unit != NONE ? (n >= 7 ? 3 : 2) : (n >= 7 ? 2 : 1);
            int max_escorts = n >= 7 ? 3 : (n >= 5 ? 2 : 1);
            int max_carriers = n >= 7 ? 4 : (n >= 5 ? 3 : 2);
            for (int k = 0; k < n; ++k) {
                int s_idx = members[k];
                if (brains[s_idx].role != h3bots::SquadRole::slayer)
                    continue;
                auto arch = h3bots::bot_archetype(s_idx);
                if (squads[t].enemy_carrier_unit != NONE && interceptors < max_interceptors) {
                    brains[s_idx].role = h3bots::SquadRole::interceptor;
                    ++interceptors;
                } else if (squads[t].carrier_unit != NONE && escorts < max_escorts) {
                    brains[s_idx].role = h3bots::SquadRole::escort;
                    ++escorts;
                } else if (mode != _game_engine_oddball && squads[t].ferry_vehicle == NONE &&
                           arch == h3bots::Archetype::wheelman && n >= 3) {
                    brains[s_idx].role = h3bots::SquadRole::wheelman;
                } else if (carriers < max_carriers) {
                    brains[s_idx].role = h3bots::SquadRole::carrier;
                    ++carriers;
                }
            }
        } else {
            for (int k = 0; k < n; ++k) {
                int s_idx = members[k];
                if (h3bots::bot_archetype(s_idx) == h3bots::Archetype::wheelman)
                    brains[s_idx].role = h3bots::SquadRole::wheelman;
            }
        }
    }
}

bool players_are_enemies(const player_datum &a, const player_datum &b) {
    if (&a == &b)
        return false;
    return game_engine_team_is_enemy((e_game_team)a.configuration.host.team_index,
                                     (e_game_team)b.configuration.host.team_index);
}

bool players_are_allies(const player_datum &a, const player_datum &b) {
    return &a != &b && !players_are_enemies(a, b);
}

bool is_invincible_platform(long vehicle_id) {
    const auto *vo = bot_get_object_datum(vehicle_id);
    if (!vo || vo->object_type != _object_type_vehicle)
        return false;
    // Walkable heavy platform vehicles (Sandtrap Elephant / behemoth) have an invincible hull;
    // the driver can only be harmed through the open rear of the cockpit.
    return vo->bounding_radius >= 3.8f || vo->maximum_body_vitality <= 0.f;
}

bot_point platform_world_to_local(long oid, const object_datum &o, bot_point wp);

bool elephant_driver_exposed(bot_point eye, long vehicle_id, bot_point driver_pos) {
    const auto *vo = bot_get_object_datum(vehicle_id);
    if (!vo || vo->object_type != _object_type_vehicle)
        return false;
    // The Elephant hull is invincible and armored on the front/sides/bottom; the driver can only
    // be harmed from behind the open rear of the cockpit.
    bot_point eye_l = platform_world_to_local(vehicle_id, *vo, eye);
    bot_point drv_l = platform_world_to_local(vehicle_id, *vo, driver_pos);
    float behind = drv_l.x - eye_l.x;
    if (behind < 0.35f)
        return false;
    float side = fabsf(eye_l.y - drv_l.y);
    return side <= behind * 0.85f + 0.75f && eye_l.z >= 1.75f;
}

bool find_nearby_enemy_elephant(const player_datum &me, bot_point here, float max_range, long &out_elephant,
                                bot_point &out_rear_cockpit) {
    c_object_iterator<object_datum> objects;
    objects.begin(1 << _object_type_vehicle, 0);
    float best_d = max_range;
    long best_id = NONE;
    bot_point best_rear = {};
    while (objects.next()) {
        long oid = objects.get_index();
        const auto *vo = objects.get_datum();
        if (!vo || vo->parent_object_index != NONE || !is_invincible_platform(oid))
            continue;
        const auto *vu = (const unit_datum *)vo;
        if (vu->unit.driver_object_index == NONE)
            continue;
        const auto *du = (const unit_datum *)bot_get_object_datum(vu->unit.driver_object_index);
        if (!du || du->object.body_vitality <= 0.f || du->unit.player_index == NONE)
            continue;
        const auto *dp = player_get(du->unit.player_index);
        if (!dp || !players_are_enemies(me, *dp))
            continue;
        float d = distance(here, point(vo->position));
        if (d < best_d) {
            best_d = d;
            best_id = oid;
            bot_point dpos = origin(vu->unit.driver_object_index);
            // Stand on the upper cockpit bridge directly behind the open rear of the driver's seat.
            float dz = (dpos.z - vo->position.z) < 1.90f ? (vo->position.z + 1.95f) : (dpos.z - 0.15f);
            best_rear = {dpos.x - vo->forward.i * 1.25f, dpos.y - vo->forward.j * 1.25f, dz};
        }
    }
    if (best_id == NONE)
        return false;
    out_elephant = best_id;
    out_rear_cockpit = best_rear;
    return true;
}

Contact see_enemy(long player_index, const player_datum &me, const unit_datum &unit, bot_point eye, Brain &b,
                  int tick, float dt, h3bots::WeaponKind kind, bool precision, bool &visible,
                  bool &close_combat) {
    Contact contacts[16];
    h3bots::Opponent opponents[16];
    int count = 0, current = -1, threats = 0;
    const auto &forward = unit.unit.aiming_vector;
    bool teams = tls_game_globals()->options.game_variant.has_teams();
    int mode = tls_game_globals()->options.game_variant.engine_type;
    int my_team = me.configuration.host.team_index;
    float best_radar_d = 1e9f;
    bot_point best_radar_pt = {};
    s_data_iterator it;
    data_iterator_begin(&it, tls_player_data());
    while (auto *p = (player_datum *)data_iterator_next(&it)) {
        if (it.index == player_index || p->unit_index == NONE || (p->flags & 2))
            continue;
        if (!players_are_enemies(me, *p))
            continue;
        const auto *other = (const unit_datum *)bot_get_object_datum(p->unit_index);
        if (!other || other->object.body_vitality <= 0)
            continue;
        bot_point feet = origin(p->unit_index);
        real_point3d head;
        unit_get_head_position(p->unit_index, &head);
        bot_point head_pt = point(head);
        bot_point target = head_pt;
        long vehicle = other->unit.parent_seat_index == NONE ? NONE : object_get_ultimate_parent(p->unit_index);
        // Sniper/Beam aim for 1-shot cranium at range, or upper chest inside 2.2 wu for No-Scope Beatdowns!
        if (kind == h3bots::WeaponKind::sniper) {
            if (distance(eye, head_pt) < 2.2f && other->object.shield_vitality > .38f)
                target.z = feet.z + .74f * (target.z - feet.z);
        } else if (!precision) {
            target.z = feet.z + .70f * (target.z - feet.z);
        } else if (other->object.shield_vitality > .32f) {
            // Precision 4-shot rhythm: track upper chest on bursts 1-2, rise to neck on burst 3, finish on head.
            target.z = feet.z + .74f * (target.z - feet.z);
        } else if (other->object.shield_vitality > .10f) {
            target.z = feet.z + .86f * (target.z - feet.z);
        }
        float range = distance(eye, target);
        const bool third_person_seat = unit.object.parent_object_index != NONE;
        // `b.yaw` / `b.pitch` are always world-space look angles (seat-local conversion happens on `a.facing`).
        const float look_yaw = third_person_seat ? b.yaw : atan2f(forward.j, forward.i);
        const float look_pitch = third_person_seat ? b.pitch : asinf(h3bots::limit(forward.k, 1.f));
        const bool alert_turning = tick < b.damage_cue_until || (b.radar_tick > 0 && (tick - b.radar_tick) <= 12);
        const auto &velocity = other->object.linear_velocity;
        float speed_sq = velocity.i * velocity.i + velocity.j * velocity.j;
        bool incumbent = p->unit_index == b.stats.target;
        bool attacking = range < 9.f && recently_hit_by(unit, it.index, tick, dt, .8f);
        bool hit_from_anywhere = range < 82.f && recently_hit_by(unit, it.index, tick, dt, 1.4f);
        bool camo = p->invisibility_time > 0 && p->invisibility_duration > 0.f &&
                    (tick - p->invisibility_time) * dt < p->invisibility_duration &&
                    other->unit.primary_trigger <= .1f && other->object.shield_stun_ticks == 0 && range > 10.f;
        const auto sens = h3bots::evaluate_sensory_contact(
            eye, look_yaw, look_pitch, third_person_seat, alert_turning, target,
            other->unit.crouch_amount, speed_sq, other->unit.primary_trigger, hit_from_anywhere);
        bool radar_blip = sens.radar_blip;
        // Honest human FOV: enemies outside our field of view behind us are NOT instantly seen in 0 ticks.
        // Instead, taking fire from behind triggers a directional damage-indicator turn cue!
        if (sens.damage_cue && !sens.in_fov && !camo) {
            b.damage_cue_yaw = sens.cue_yaw;
            b.damage_cue_pitch = sens.cue_pitch;
            b.damage_cue_until = tick + 24;
        }
        bool veh_nose_fov = false;
        if (third_person_seat) {
            // Halo 3's 3rd-person orbit camera gives full close-hull peripheral visibility (< 11 WU)
            // plus wide forward visibility along the vehicle's heading.
            if (range < 11.0f) {
                veh_nose_fov = true;
            } else if (const auto *pveh = bot_get_object_datum(unit.object.parent_object_index)) {
                veh_nose_fov = (target.x - eye.x) * pveh->forward.i + (target.y - eye.y) * pveh->forward.j >=
                               -0.15f * range;
            }
        }
        bool in_view = incumbent || sens.in_fov || veh_nose_fov ||
                       (!third_person_seat && (target.x - eye.x) * unit.object.forward.i +
                                                      (target.y - eye.y) * unit.object.forward.j >=
                                                  0.48f * range);
        long ignore_self = unit.object.parent_object_index != NONE
                               ? object_get_ultimate_parent(me.unit_index)
                               : me.unit_index;
        bool veh_invincible = vehicle != NONE && is_invincible_platform(vehicle);
        // Never x-ray or peek through front/side window slits of an invincible Elephant:
        // the driver can only be harmed from the open rear of the cockpit.
        bool rear_exposed = !veh_invincible || elephant_driver_exposed(eye, vehicle, head_pt);
        long ignore_other = (vehicle != NONE && !veh_invincible) ? vehicle : p->unit_index;
        bool chest_clear = !camo && in_view && rear_exposed && range < 82.f &&
                           clearance(eye, target, ignore_self, ignore_other) >= .995f;
        bool head_clear = !chest_clear && !camo && in_view && rear_exposed && range < 82.f &&
                          clearance(eye, head_pt, ignore_self, ignore_other) >= .995f;
        if (!chest_clear && !head_clear && !camo && in_view && third_person_seat && range < 15.f) {
            // Halo 3's 3rd-person vehicle orbit camera sits slightly above & behind the driver,
            // clearing the rollbar, hood, and gentle terrain crests without peeking through walls/ceilings.
            real_point3d cam_3p = {eye.x, eye.y, eye.z + 0.82f};
            if (const auto *pveh = bot_get_object_datum(unit.object.parent_object_index)) {
                real_point3d cand_cam = {eye.x - pveh->forward.i * 1.1f, eye.y - pveh->forward.j * 1.1f,
                                         eye.z + 0.88f};
                if (clearance(eye, point(cand_cam), ignore_self, me.unit_index) >= .98f)
                    cam_3p = cand_cam;
            }
            real_point3d dst_3p = {head_pt.x, head_pt.y, head_pt.z};
            real_vector3d ray_3p = {dst_3p.x - cam_3p.x, dst_3p.y - cam_3p.y, dst_3p.z - cam_3p.z};
            collision_result hit_3p;
            if (!collision_test_vector(k_aim_assist_los_collision_flags, false, &cam_3p, &ray_3p,
                                       ignore_self, me.unit_index, NONE, &hit_3p)) {
                head_clear = true;
            } else if (hit_3p.fraction >= .995f || hit_3p.object_index == p->unit_index ||
                       hit_3p.object_index == ignore_other ||
                       (hit_3p.object_index != NONE &&
                        object_get_ultimate_parent(hit_3p.object_index) == ignore_self)) {
                head_clear = true;
            }
        }
        if (head_clear)
            target = head_pt;
        bool seen = chest_clear || head_clear;
        if (!seen && (radar_blip || sens.audible_gunfire) && !camo && range < best_radar_d) {
            best_radar_d = range;
            best_radar_pt = feet;
        }
        if (!seen && !incumbent)
            continue;
        if (seen && range < 38.f) {
            const auto &ef = other->unit.aiming_vector;
            float look_at_us = (eye.x - target.x) * ef.i + (eye.y - target.y) * ef.j + (eye.z - target.z) * ef.k;
            if (look_at_us > .5f * range || recently_hit_by(unit, it.index, tick, dt, 1.8f))
                ++threats;
            if (teams)
                record_callout(my_team, b.stats.slot, p->unit_index, feet, velocity,
                               other->object.shield_vitality, tick);
        }
        if (seen && teams && vehicle != NONE && !veh_invincible && (unsigned)my_team < 8) {
            auto evtype = vehicle_get_type(vehicle);
            bool ev_air = evtype == _vehicle_type_alien_fighter || evtype == _vehicle_type_vtol;
            const auto *vo = bot_get_object_datum(vehicle);
            bool ev_heavy = ev_air || (vo && h3bots::heavy_tank(vehicle, *vo));
            team_minds[my_team].record_vehicle_threat(vehicle, feet, ev_heavy, tick, ev_air);
        }
        if (incumbent)
            current = count;
        close_combat |= seen && range < 15.f;
        bool hit_by_us = incumbent && seen && recently_hit_by(*other, player_index, tick, dt, 4.f);
        if (!hit_by_us && incumbent && seen && teams && (unsigned)my_team < 8 && other->object.shield_vitality < .38f) {
            for (const auto &c : squads[my_team].callouts)
                if (c.enemy_unit == p->unit_index && (tick - c.seen_tick) * dt < 2.f)
                    hit_by_us = true;
        }
        const auto *enemy_w = bot_get_object_datum(unit_get_active_primary_weapon(p->unit_index, nullptr));
        const auto *enemy_wdef = enemy_w ? (const weapon_definition *)tag_get(0, enemy_w->definition_index) : nullptr;
        bool dangerous_cqc = enemy_wdef && (enemy_wdef->m_flags.test(_weapon_definition_melee_only) ||
                                            h3bots::weapon_profile(enemy_wdef).kind == h3bots::WeaponKind::shotgun);
        if (mode == _game_engine_juggernaut && player_is_juggernaut(it.index) && range < 8.5f)
            dangerous_cqc = true; // Kite the Juggernaut from mid-range instead of walking into hammer range!
        const auto &mpol = h3bots::mode_policy(mode);
        bool is_enemy_carrier = unit_carrying_objective(*other);
        bool is_special_player = mpol.hunt_special_player &&
                                 ((mode == _game_engine_juggernaut && player_is_juggernaut(it.index)) ||
                                  (mode == _game_engine_vip && player_is_vip(it.index, nullptr)));
        bool exposed_gunner = false;
        if (vehicle != NONE) {
            const auto *es = unit_get_current_seat(p->unit_index);
            exposed_gunner = es && es->test_flag(_unit_seat_gunner_bit) && !es->test_flag(_unit_seat_driver_bit);
        }
        bool heavy_threat = enemy_wdef && (h3bots::weapon_profile(enemy_wdef).blast > 0.f ||
                                           h3bots::weapon_profile(enemy_wdef).kind == h3bots::WeaponKind::laser);
        float prio_scale = h3bots::evaluate_target_priority_scale(
            {is_enemy_carrier, is_special_player, exposed_gunner, heavy_threat, mpol.special_target_scale});
        opponents[count] = {seen ? range * prio_scale : distance(eye, b.last_seen),
                            seen ? other->object.shield_vitality : b.last_shields, seen, hit_by_us, attacking};
        contacts[count++] =
            seen ? Contact{p->unit_index, target, feet, velocity, range, vehicle, 0, false, false, false, dangerous_cqc}
                 : Contact{p->unit_index, {}, {}, {}, 0, NONE, 0};
    }
    if (best_radar_d < 1e9f) {
        b.radar_pos = best_radar_pt;
        b.radar_range = best_radar_d;
        b.radar_tick = tick;
    }
    b.visible_threats = threats;
    int selected = h3bots::choose_opponent(opponents, count, current, (tick - b.focus_since) * dt,
                                           (tick - b.last_seen_tick) * dt, b.difficulty >= 4);
    visible = selected >= 0 && opponents[selected].visible;
    if (visible) {
        b.last_shields = opponents[selected].shields;
        auto &enemy = contacts[selected];
        const auto *vehicle = bot_get_object_datum(enemy.vehicle);
        enemy.tank = vehicle && h3bots::heavy_tank(enemy.vehicle, *vehicle);
        for (int i = 0; i < count; ++i)
            if (opponents[i].visible && distance(contacts[i].feet, contacts[selected].feet) < 5.f)
                ++contacts[selected].cluster;
    }
    return selected >= 0 ? contacts[selected] : Contact{NONE, {}, {}, {}, 0, NONE, 0};
}

struct Ferry {
    long vehicle;
    bot_point destination;
    long pickup_unit;
    bool carrying;
};

bool carrier_destination(const player_datum &carrier, int mode, int team, long vehicle, bot_point here,
                         bot_point &goal) {
    if (mode == _game_engine_oddball) {
        const bool teams = game_engine_has_teams();
        bot_point enemies[16];
        int enemy_count = 0;
        bot_point allies[16];
        int ally_count = 0;
        bot_point carrier_eye = {here.x, here.y, here.z + .58f};
        s_data_iterator it;
        data_iterator_begin(&it, tls_player_data());
        while (auto *p = (player_datum *)data_iterator_next(&it)) {
            if (p == &carrier || p->unit_index == NONE || (p->flags & 2))
                continue;
            const auto *u = (const unit_datum *)bot_get_object_datum(p->unit_index);
            if (!u || u->object.body_vitality <= 0.f)
                continue;
            if (players_are_allies(carrier, *p)) {
                if (vehicle != NONE && u->object.parent_object_index == vehicle)
                    continue;
                if (ally_count < 16)
                    allies[ally_count++] = origin(p->unit_index);
            } else if (enemy_count < 16) {
                // Honest Oddball carrier awareness: only account for enemies we can actually perceive
                // (radar blip <= 25m, audible gunfire <= 20 WU, direct LOS, or fresh team callouts).
                bot_point epos = origin(p->unit_index);
                float d = distance(here, epos);
                float sp2 = u->object.linear_velocity.i * u->object.linear_velocity.i +
                            u->object.linear_velocity.j * u->object.linear_velocity.j;
                bool known = h3bots::radar_blip_visible(d, u->unit.crouch_amount, sp2, u->unit.primary_trigger) ||
                             (u->unit.primary_trigger > .1f && d <= 20.f) ||
                             (d < 36.f && clearance(carrier_eye, {epos.x, epos.y, epos.z + .5f}, carrier.unit_index,
                                                    p->unit_index) >= .99f);
                if (!known && teams && (unsigned)carrier.configuration.host.team_index < 8 && game_time_globals) {
                    int now_t = game_time_globals->time;
                    for (const auto &c : squads[carrier.configuration.host.team_index].callouts)
                        if (c.enemy_unit == p->unit_index && (now_t - c.seen_tick) <= 135) {
                            epos = c.feet;
                            known = true;
                            break;
                        }
                }
                if (known)
                    enemies[enemy_count++] = epos;
            }
        }

        auto eval_spot = [&](bot_point cand, bool is_vantage, float &best_score, bot_point &best_pt) {
            float min_e = enemy_count > 0 ? 1e9f : 20.f;
            float sum_e = 0.f;
            for (int i = 0; i < enemy_count; ++i) {
                float d = distance(cand, enemies[i]);
                if (d < min_e)
                    min_e = d;
                sum_e += d;
            }
            float avg_e = enemy_count > 0 ? sum_e / (float)enemy_count : 20.f;
            float min_a = ally_count > 0 ? 1e9f : 0.f;
            for (int i = 0; i < ally_count; ++i) {
                float d = distance(cand, allies[i]);
                if (d < min_a)
                    min_a = d;
            }
            float score = h3bots::oddball_spot_safety_score(min_e, avg_e, min_a, distance(here, cand), teams, is_vantage);
            if (score > best_score) {
                best_score = score;
                best_pt = cand;
            }
        };

        float best_score = -1e9f;
        bot_point best_pt = here;
        eval_spot(here, false, best_score, best_pt);
        if (teams) {
            for (int i = 0; i < ally_count; ++i)
                eval_spot(allies[i], false, best_score, best_pt);
        }
        int spot_n = bot_nav_spot_count();
        for (int i = 0; i < spot_n; ++i) {
            bot_point sp = {};
            int skind = 0;
            if (bot_nav_spot(i, &sp, &skind))
                eval_spot(sp, skind == bot_spot_vantage, best_score, best_pt);
        }
        for (unsigned c = 0; c < 16; ++c) {
            bot_point rp = {};
            if (bot_nav_roam(c * 5u + 1u, &rp))
                eval_spot(rp, false, best_score, best_pt);
        }
        goal = best_pt;
        return true;
    }
    auto *areas = game_engine_globals->assault_team_areas();
    for (short t = 0; t < 8; ++t) {
        if ((mode == _game_engine_ctf) != (team == t) || !areas[t].exist() ||
            !game_engine_is_team_active(
                game_engine_team_designator_to_team_index((e_multiplayer_team_designator)t)))
            continue;
        real_point3d center;
        areas[t][0].get_center(&center);
        goal = point(center);
        return true;
    }
    return false;
}

bot_point perimeter_offset(bot_point center, int slot, float radius) {
    float angle = slot * 1.92f + .45f;
    bot_point raw = {center.x + radius * cosf(angle), center.y + radius * sinf(angle), center.z};
    bot_point projected = {};
    return bot_nav_project(raw, 0.f, &projected) ? projected : raw;
}

bool ally_on_foot_near(const player_datum &me, bot_point target, float radius);

bool objective(const player_datum &me, const Brain &b, bot_point here, long parent, bot_point &goal,
               long &object, Ferry &ferry) {
    object = NONE;
    ferry = {NONE, {}, NONE, false};
    int mode = tls_game_globals()->options.game_variant.engine_type;
    if (!game_engine_globals || !game_engine_in_round())
        return false;
    int team_index = me.configuration.host.team_index;
    int team = (unsigned)team_index < 8 && mode != _game_engine_oddball
                   ? game_engine_team_index_to_team_designator((e_game_team)team_index)
                   : NONE;
    if (mode == _game_engine_king) {
        auto &areas = game_engine_globals->king().areas;
        c_area *hill = areas.find_selected_area();
        if (!hill && areas.exist())
            hill = areas.begin();
        if (!hill)
            return false;
        real_point3d center;
        hill->get_center(&center);
        bot_point hc = point(center);
        // Team KotH: anchor holds the hill; teammates hold real vantage/tactical spots overlooking the hill.
        if (game_engine_has_teams() && b.role != h3bots::SquadRole::hill_anchor && (unsigned)team_index < 8 &&
            squads[team_index].hill_anchors > 0) {
            bot_point best_v = perimeter_offset(hc, b.stats.slot, 8.5f);
            float best_d = 1e9f;
            int spot_n = bot_nav_spot_count();
            for (int i = 0; i < spot_n; ++i) {
                bot_point sp = {};
                int skind = 0;
                if (!bot_nav_spot(i, &sp, &skind))
                    continue;
                float dh = distance(sp, hc);
                if (dh >= 5.5f && dh <= 15.f) {
                    float d = distance(here, sp) - (skind == bot_spot_vantage ? 3.5f : 0.f);
                    if (d < best_d) {
                        best_d = d;
                        best_v = sp;
                    }
                }
            }
            goal = best_v;
        } else {
            goal = hc;
        }
        return true;
    }
    if (mode == _game_engine_territories) {
        auto &terr = game_engine_globals->territories();
        float best_d = 1e9f;
        bot_point best_p = {};
        auto *tm = team_mind_for(team);
        int want_z = tm ? tm->assigned_zone(b.stats.slot) : -1;
        int z_idx = 0;
        for (long i = 0; i < terr.get_area_count(); ++i) {
            const auto &area = terr[i];
            if (team != NONE && area.team_designator == team && terr.defending_team != team)
                continue;
            real_point3d center;
            const_cast<s_territory_data &>(area).get_center(&center);
            bot_point p = point(center);
            if (want_z >= 0 && z_idx == want_z) {
                best_d = distance(here, p);
                best_p = p;
                break;
            }
            ++z_idx;
            float d = distance(here, p) + ((b.stats.slot + i) % 2 ? 0.f : 3.5f);
            if (d < best_d) {
                best_d = d;
                best_p = p;
            }
        }
        if (best_d < 1e9f) {
            bool ally_capping = game_engine_has_teams() && ally_on_foot_near(me, best_p, 4.0f);
            goal = (!ally_capping || (b.stats.slot & 1)) ? best_p : perimeter_offset(best_p, b.stats.slot, 6.5f);
            return true;
        }
        return false;
    }
    if (mode == _game_engine_infection) {
        long my_pidx = NONE;
        s_data_iterator it;
        data_iterator_begin(&it, tls_player_data());
        while (auto *p = (player_datum *)data_iterator_next(&it)) {
            if (p == &me) {
                my_pidx = it.index;
                break;
            }
        }
        bool zombie = my_pidx != NONE && player_is_zombie(my_pidx);
        float best_d = 1e9f;
        bot_point best_pt = {};
        if (zombie) {
            // Honest Zombie Hunting: detect Survivors via 25m motion tracker (crouching hides!), audible gunfire,
            // direct sightline, or close scent; otherwise sweep vantage/tactical holdout spots across the map!
            bot_point surv_pts[16];
            int sc = 0;
            bot_point z_eye = {here.x, here.y, here.z + .55f};
            data_iterator_begin(&it, tls_player_data());
            while (auto *p = (player_datum *)data_iterator_next(&it)) {
                if (p == &me || p->unit_index == NONE || (p->flags & 2) || !players_are_enemies(me, *p))
                    continue;
                const auto *u = (const unit_datum *)bot_get_object_datum(p->unit_index);
                if (!u || u->object.body_vitality <= 0.f)
                    continue;
                bot_point pt = origin(p->unit_index);
                float d = distance(here, pt);
                float sp2 = u->object.linear_velocity.i * u->object.linear_velocity.i +
                            u->object.linear_velocity.j * u->object.linear_velocity.j;
                bool detected = d < 9.5f ||
                                h3bots::radar_blip_visible(d, u->unit.crouch_amount, sp2, u->unit.primary_trigger) ||
                                (u->unit.primary_trigger > .1f && d < 32.f) ||
                                (d < 44.f && clearance(z_eye, {pt.x, pt.y, pt.z + .5f}, me.unit_index, p->unit_index) >= .99f);
                if (!detected)
                    continue;
                if (sc < 16)
                    surv_pts[sc++] = pt;
                if (d < best_d) {
                    best_d = d;
                    best_pt = pt;
                }
            }
            if (sc > 0) {
                bot_point target_s = best_d < 10.f ? best_pt : surv_pts[b.stats.slot % sc];
                float dx = target_s.x - here.x, dy = target_s.y - here.y;
                float d = sqrtf(dx * dx + dy * dy);
                if (d > 8.f) {
                    float side = ((b.stats.slot % 3) - 1) * 4.5f;
                    bot_point flanked = {target_s.x + (-dy / d) * side, target_s.y + (dx / d) * side, target_s.z};
                    bot_point proj = {};
                    target_s = bot_nav_project(flanked, 0.f, &proj) ? proj : target_s;
                }
                goal = target_s;
                return true;
            }
            // No survivor currently detected on radar/sight/audio: sweep holdout spots systematically!
            int spot_n = bot_nav_spot_count();
            if (spot_n > 0 && game_time_globals) {
                int sweep_idx = ((game_time_globals->time / 120) + b.stats.slot * 3) % spot_n;
                int skind = 0;
                if (bot_nav_spot(sweep_idx, &goal, &skind))
                    return true;
            }
            return false;
        }
        // Survivors use TeamMind's distributed holdout allocator so each bot claims a unique
        // firing post (>= 3.5 WU apart, <= 14 WU mutual crossfire) instead of dogpiling on one pixel.
        if (team_minds[0].holdout_post(b.stats.slot, goal))
            return true;
        // Fallback if no nav spots exist on the map.
        bot_point zombies[16];
        int z_count = 0;
        bot_point survivors[16];
        int s_count = 0;
        data_iterator_begin(&it, tls_player_data());
        while (auto *p = (player_datum *)data_iterator_next(&it)) {
            if (p == &me || p->unit_index == NONE || (p->flags & 2))
                continue;
            const auto *u = bot_get_object_datum(p->unit_index);
            if (!u || u->body_vitality <= 0.f)
                continue;
            if (players_are_enemies(me, *p)) {
                if (z_count < 16)
                    zombies[z_count++] = origin(p->unit_index);
            } else if (s_count < 16) {
                survivors[s_count++] = origin(p->unit_index);
            }
        }
        int spot_n = bot_nav_spot_count();
        float best_score = -1e9f;
        for (int i = 0; i < spot_n; ++i) {
            bot_point sp = {};
            int sp_flags = 0;
            if (!bot_nav_spot(i, &sp, &sp_flags) || !(sp_flags & (1 | 2)))
                continue;
            float min_z = z_count > 0 ? 1e9f : 24.f;
            for (int z = 0; z < z_count; ++z) {
                float dz = distance(sp, zombies[z]);
                if (dz < min_z)
                    min_z = dz;
            }
            float min_s = s_count > 0 ? 1e9f : 10.f;
            for (int s = 0; s < s_count; ++s) {
                float ds = distance(sp, survivors[s]);
                if (ds < min_s)
                    min_s = ds;
            }
            float score = min_z * 1.4f - distance(here, sp) * 0.25f + (min_s < 14.f ? 6.f : 0.f) +
                          ((sp_flags & 2) ? 4.f : 0.f);
            if (score > best_score) {
                best_score = score;
                best_pt = sp;
            }
        }
        if (best_score > -1e8f) {
            goal = best_pt;
            return true;
        }
        return false;
    }
    if (mode == _game_engine_juggernaut) {
        s_data_iterator it;
        data_iterator_begin(&it, tls_player_data());
        while (auto *p = (player_datum *)data_iterator_next(&it)) {
            if (p == &me || p->unit_index == NONE || (p->flags & 2))
                continue;
            if (!player_is_juggernaut(it.index))
                continue;
            const auto *u = bot_get_object_datum(p->unit_index);
            if (u && u->body_vitality > 0.f) {
                goal = origin(p->unit_index);
                return true;
            }
        }
        return false;
    }
    if (mode == _game_engine_vip) {
        bot_point ally_vip = {}, enemy_vip = {}, ally_center = {};
        bool has_ally_vip = false, has_enemy_vip = false, i_am_vip = false;
        int ally_cnt = 0;
        float enemy_d = 1e9f;
        s_data_iterator it;
        data_iterator_begin(&it, tls_player_data());
        while (auto *p = (player_datum *)data_iterator_next(&it)) {
            if (p->unit_index == NONE || (p->flags & 2))
                continue;
            const auto *u = bot_get_object_datum(p->unit_index);
            if (!u || u->body_vitality <= 0.f)
                continue;
            bot_point pt = origin(p->unit_index);
            if (p == &me) {
                i_am_vip = player_is_vip(it.index, nullptr);
                continue;
            }
            if (players_are_allies(me, *p)) {
                ally_center.x += pt.x; ally_center.y += pt.y; ally_center.z += pt.z;
                ++ally_cnt;
                if (player_is_vip(it.index, nullptr)) {
                    ally_vip = pt;
                    has_ally_vip = true;
                }
            } else if (player_is_vip(it.index, nullptr)) {
                float d = distance(here, pt);
                if (d < enemy_d) {
                    enemy_d = d;
                    enemy_vip = pt;
                    has_enemy_vip = true;
                }
            }
        }
        // If THIS bot is the VIP: move to Escort VIP destination zone if active, else stay protected behind allies!
        if (i_am_vip) {
            auto &dz = game_engine_globals->vip().destination_zones;
            c_area *zone = dz.find_selected_area();
            if (!zone && dz.exist())
                zone = dz.begin();
            if (zone) {
                real_point3d center;
                zone->get_center(&center);
                goal = point(center);
                return true;
            }
            if (ally_cnt > 0) {
                goal = {ally_center.x / ally_cnt, ally_center.y / ally_cnt, ally_center.z / ally_cnt};
                return true;
            }
            return false;
        }
        if (has_ally_vip && b.role == h3bots::SquadRole::escort) {
            goal = perimeter_offset(ally_vip, b.stats.slot, 4.5f);
            return true;
        }
        if (has_enemy_vip) {
            goal = enemy_vip;
            return true;
        }
        return false;
    }
    if (mode != _game_engine_ctf && mode != _game_engine_oddball && mode != _game_engine_assault)
        return false;

    // Check if our own flag is away from home (carried by enemy or dropped on the ground).
    bool our_flag_away = false, our_flag_dropped = false;
    bot_point our_flag_pos = {};
    if (mode == _game_engine_ctf && (unsigned)team_index < 8) {
        if (auto *own = game_engine_multiplayer_weapon_get((short)team_index)) {
            if (auto *own_obj = bot_get_object_datum(own->weapon_index)) {
                if (own->carrier_unit_index != NONE && bot_get_object_datum(own->carrier_unit_index)) {
                    our_flag_away = true;
                    our_flag_pos = origin(own->carrier_unit_index);
                } else if (own->carrier_unit_index == NONE && own_obj->parent_object_index == NONE) {
                    our_flag_away = true;
                    our_flag_dropped = true;
                    our_flag_pos = origin(own->weapon_index);
                }
            }
        }
    }

    // First check if THIS bot is already carrying an objective item!
    for (short i = 0; i <= 8; ++i) {
        auto *item = game_engine_multiplayer_weapon_get(i);
        if (item && item->carrier_unit_index == me.unit_index && bot_get_object_datum(item->weapon_index)) {
            ferry.carrying = true;
            if (carrier_destination(me, mode, team, parent, here, goal)) {
                if (parent == NONE && (unsigned)team_index < 8 && squads[team_index].ferry_vehicle != NONE &&
                    bot_get_object_datum(squads[team_index].ferry_vehicle) &&
                    distance(here, origin(squads[team_index].ferry_vehicle)) < 34.f &&
                    distance(here, goal) > 18.f) {
                    ferry.vehicle = squads[team_index].ferry_vehicle;
                    ferry.destination = goal;
                }
                return true;
            }
        }
    }

    // CTF Standoff Breaker & Flag Return: delegated by TeamMind's Squad Director so ONLY the
    // assigned flag_returner stands on our dropped flag (0 if a human is already returning it!),
    // perimeter_guard watches the approach lane, and the rest of the team keeps playing the map!
    if (mode == _game_engine_ctf && our_flag_away && (unsigned)team_index < 8) {
        bool we_have_flag = squads[team_index].carrier_unit != NONE;
        auto *tm_obj = team_mind_for(team_index);
        auto job = tm_obj ? tm_obj->job(b.stats.slot) : h3bots::TeamMind::SquadJob::slayer;
        if (our_flag_dropped) {
            if (job == h3bots::TeamMind::SquadJob::flag_returner) {
                goal = our_flag_pos;
                object = NONE;
                return true;
            }
            if (job == h3bots::TeamMind::SquadJob::perimeter_guard) {
                goal = perimeter_offset(our_flag_pos, b.stats.slot, 10.f);
                object = NONE;
                return true;
            }
        }
        if (!our_flag_dropped &&
            (job == h3bots::TeamMind::SquadJob::interceptor ||
             (we_have_flag && job != h3bots::TeamMind::SquadJob::carrier_escort &&
              job != h3bots::TeamMind::SquadJob::ferry_driver))) {
            goal = our_flag_pos;
            object = NONE;
            return true;
        }
    }

    float best = 1e9f;
    for (short i = 0; i <= 8; ++i) {
        auto *item = game_engine_multiplayer_weapon_get(i);
        auto *o = item ? bot_get_object_datum(item->weapon_index) : nullptr;
        if (!o || item->carrier_unit_index == me.unit_index)
            continue;
        // A home flag is physically attached to its stand. A dropped flag has no parent.
        if (mode == _game_engine_ctf && i == team_index && item->carrier_unit_index == NONE &&
            o->parent_object_index != NONE)
            continue;
        if (mode == _game_engine_assault && (game_engine_globals->bomb_weapon_flags[i] & 4)) {
            c_area *post = nullptr;
            long post_team = assault_find_bomb_placed_post_team_designator(item->weapon_index, &post);
            if (post) {
                real_point3d center;
                post->get_center(&center);
                bot_point bp = point(center);
                if (post_team == team) {
                    // Enemy bomb planted at OUR post: delegate via TeamMind (1-2 disarmers, rest guard perimeter)!
                    auto *tm_a = team_mind_for(team_index);
                    int now_t = game_time_globals ? (int)game_time_globals->time : 0;
                    if (!tm_a || tm_a->claim(h3bots::TeamMind::ClaimKind::objective, item->weapon_index, -2,
                                             b.stats.slot, distance(here, bp), now_t, 45, bp, true, 4.5f)) {
                        goal = bp;
                        object = item->weapon_index;
                    } else {
                        goal = perimeter_offset(bp, b.stats.slot, 8.5f);
                        object = NONE;
                    }
                    return true;
                } else {
                    // OUR bomb planted at ENEMY post: defend the armed bomb until detonation!
                    goal = perimeter_offset(bp, b.stats.slot, 7.5f);
                    object = NONE;
                    return true;
                }
            }
        }
        if (mode == _game_engine_assault && i != 8 && i != team_index &&
            !(game_engine_globals->bomb_weapon_flags[i] & 4) && o->parent_object_index == NONE)
            continue;
        bot_point p =
            origin(item->carrier_unit_index == NONE ? item->weapon_index : item->carrier_unit_index);
        Ferry ride = {NONE, {}, NONE, false};
        auto *carrier = item->carrier_player_index != NONE ? player_get(item->carrier_player_index) : nullptr;
        if (carrier && item->carrier_unit_index != NONE && game_engine_has_teams() &&
            carrier->configuration.host.team_index == team_index) {
            const auto *rider = (const unit_datum *)bot_get_object_datum(item->carrier_unit_index);
            bot_point home = p;
            bool has_home = carrier_destination(*carrier, mode, team, parent, p, home);
            if (rider && rider->unit.parent_seat_index != NONE && has_home) {
                ride.vehicle = rider->object.parent_object_index;
                ride.destination = home;
                if (parent == ride.vehicle) {
                    goal = ride.destination;
                    object = NONE;
                    ferry = ride;
                    return true;
                }
            } else if (parent != NONE && has_home && mode != _game_engine_oddball &&
                       has_free_passenger_seat(parent) &&
                       distance(p, home) > 16.f && distance(here, p) < 75.f) {
                // Friendly Warthog/Mongoose driver races across the map to extract our on-foot Flag Carrier!
                ride.vehicle = parent;
                ride.destination = home;
                ride.pickup_unit = item->carrier_unit_index;
                goal = p;
                object = NONE;
                ferry = ride;
                return true;
            }
            // Escorts screen 5-7m ahead along the carrier's return vector instead of bumping the carrier's back.
            if (has_home && distance(p, home) > 4.f) {
                float dx = home.x - p.x, dy = home.y - p.y;
                float len = sqrtf(dx * dx + dy * dy) + .001f;
                float side = (b.stats.slot & 1) ? 2.8f : -2.8f;
                p.x += (dx / len) * 5.2f - (dy / len) * side;
                p.y += (dy / len) * 5.2f + (dx / len) * side;
            } else {
                p = perimeter_offset(p, b.stats.slot, 4.8f);
            }
        }
        float d = distance(here, p);
        if (mode == _game_engine_ctf && i == team_index)
            d *= .35f; // Prioritize returning/intercepting our own flag over crowding an escort!
        if (d < best) {
            best = d;
            goal = p;
            ferry = ride;
            object = item->carrier_unit_index == NONE ? item->weapon_index : NONE;
        }
    }
    if (best < 1e9f)
        return true;
    // One Flag / One Bomb Defense: no enemy flag/bomb exists to pull -> guard our own home stand/plant site!
    if ((mode == _game_engine_ctf || mode == _game_engine_assault) && (unsigned)team < 8) {
        bot_point home_pt = {};
        if (carrier_destination(me, _game_engine_ctf, team, NONE, here, home_pt)) {
            goal = perimeter_offset(home_pt, b.stats.slot, 7.5f);
            object = NONE;
            return true;
        }
    }
    return false;
}
const weapon_definition *weapon_info(long w) {
    auto *o = bot_get_object_datum(w);
    return o && o->object_type == _object_type_weapon
               ? (const weapon_definition *)tag_get(0, o->definition_index)
               : nullptr;
}
using h3bots::weapon_profile;
using h3bots::WeaponKind;

bool usable_weapon(long id, const weapon_definition *w) {
    if (!w || weapon_get_age(id) >= 1.f)
        return false;
    if (!w->magazines.count())
        return true;
    const auto &mag = ((const weapon_datum *)bot_get_object_datum(id))->magazines[0];
    return mag.rounds_loaded > 0 || mag.rounds_inventory > 0;
}

bool has_anti_tank(const unit_datum &unit) {
    for (long id : unit.unit.weapon_object_indices) {
        auto *w = weapon_info(id);
        if (usable_weapon(id, w) && weapon_profile(w).anti_tank())
            return true;
    }
    return false;
}

int combat_weapon(const unit_datum &unit, const Contact &enemy, const Brain &b, bool followup, int tick) {
    int current = unit.unit.current_weapon_index;
    int best = current;
    float highest = -1e8f;
    const auto *victim = bot_get_object_datum(enemy.unit);
    for (int i = 0; i < 4; ++i) {
        long id = unit.unit.weapon_object_indices[i];
        const auto *w = weapon_info(id);
        if (!usable_weapon(id, w) || w->multiplayer_weapon_type)
            continue;
        auto wp = weapon_profile(w);
        const auto &gun = *(const weapon_datum *)bot_get_object_datum(id);
        bool mounted = enemy.vehicle != NONE && !is_invincible_platform(enemy.vehicle);
        float reach = wp.reach;
        if (!campaign && wp.kind == WeaponKind::plasma_pistol)
            reach = h3bots::mp_emp_range;
        bool dry_mag = w->magazines.count() && gun.magazines[0].rounds_loaded == 0;
        bool hold_bonus = i == current && (campaign || !dry_mag || enemy.range >= 16.f);
        float score = wp.value * 10.f + (hold_bonus ? 14.f : 0.f);
        if (hold_bonus && tick < b.swap_until && b.last_shields > .01f && !followup)
            score += 22.f;
        if (gun.weapon_flags.test(1) || gun.heat > .82f)
            score -= 35.f;
        if (dry_mag && enemy.range < (campaign ? 6.f : 16.f))
            score -= campaign ? 22.f : 85.f;
        const int priority =
            h3bots::weapon_priority(wp.kind, b.last_shields, mounted, enemy.range, followup, reach);
        if (priority == 3 && followup)
            score += 100.f;
        if (wp.kind == WeaponKind::plasma_pistol)
            score += priority == 2 ? 65.f : -40.f;
        if (campaign) {
            if (b.last_shields > .05f && !mounted && !enemy.shield_jackal && wp.kind == WeaponKind::ordinary &&
                enemy.range <= reach)
                score += 44.f;
            if (wp.precision() && (b.last_shields <= .01f || enemy.shield_jackal) && !mounted)
                score += 40.f;
            if (wp.power()) {
                if (enemy.heavy || mounted || enemy.cluster >= 3)
                    score += 42.f;
                else if (victim->maximum_shield_vitality <= 0 && victim->maximum_body_vitality < 120.f)
                    score -= 40.f;
            }
            if (wp.blast && enemy.range < wp.blast + .8f)
                score -= 60.f;
            if (enemy.range > reach)
                score -= 55.f + (enemy.range - reach) * 3.f;
            else if (enemy.range < wp.minimum)
                score -= (wp.minimum - enemy.range) * 5.f;
            else if (wp.kind == WeaponKind::shotgun || (wp.kind == WeaponKind::melee && !enemy.dangerous_melee))
                score += 30.f;
        } else {
            if (hold_bonus)
                score += 12.f;
            float melee_window = i == current ? 5.2f : 4.0f;
            float sg_window = i == current ? 5.0f : 3.8f;
            float eff_reach = wp.kind == WeaponKind::melee ? MAX(reach, melee_window) : reach;
            float eff_min = wp.kind == WeaponKind::explosive ? 2.3f : wp.minimum;
            if (wp.kind == WeaponKind::melee && !mounted && enemy.range <= melee_window)
                score += enemy.range <= 2.5f ? 95.f : 72.f;
            else if (wp.kind == WeaponKind::shotgun && enemy.range <= sg_window)
                score += 68.f;
            else if (wp.kind == WeaponKind::explosive && enemy.range >= 2.3f && enemy.range <= eff_reach)
                score += 54.f + (mounted || enemy.cluster >= 2 ? 24.f : 0.f);
            else if ((wp.kind == WeaponKind::sniper || wp.kind == WeaponKind::laser) &&
                     enemy.range >= (i == current ? 3.4f : 4.4f) && enemy.range <= eff_reach)
                score += 42.f + (mounted && wp.kind == WeaponKind::laser ? 28.f : 0.f);
            else if (wp.kind == WeaponKind::ordinary && b.last_shields > .12f && !mounted && enemy.range < 5.2f)
                score += 34.f;
            else if (wp.kind == WeaponKind::precision && enemy.range <= eff_reach)
                score += enemy.range >= 5.2f ? 32.f : 22.f;
            if (wp.precision() && b.last_shields <= .12f && !mounted)
                score += 52.f;
            if (wp.blast && enemy.range < 2.2f)
                score -= 75.f;
            if (enemy.range > eff_reach)
                score -= 55.f + (enemy.range - eff_reach) * 3.f;
            else if (enemy.range < eff_min)
                score -= (eff_min - enemy.range) * 6.f;
        }
        if (score > highest) {
            highest = score;
            best = i;
        }
    }
    return best;
}

bool heavy_opponent(long id) {
    auto wp = weapon_profile(weapon_info(unit_get_active_primary_weapon(id, nullptr)));
    return wp.blast || wp.kind == WeaponKind::laser || wp.kind == WeaponKind::melee;
}

int pickup_value(const weapon_definition *w) {
    if (!w)
        return 0;
    if (campaign)
        return weapon_profile(w).value;
    // Retail ranged weapons store damage_reporting_type on barrels[0] rather than w->reporting_type.
    int type = h3bots::weapon_reporting_type(w);
    switch (type) {
    case _damage_reporting_type_sniper_rifle:
    case _damage_reporting_type_beam_rifle:
    case _damage_reporting_type_rocket_launcher:
    case _damage_reporting_type_spartan_laser:
    case 18: // Fuel Rod
    case 25: // Energy Sword
    case 26: // Gravity Hammer
        return 5;
    case 13: // Shotgun
    case 22: // Brute Shot
    case _damage_reporting_type_flame_thrower:
    case _damage_reporting_type_mauler:
        return 4;
    case 11: // Battle Rifle
    case 12: // Covenant Carbine
        return 3;
    case _damage_reporting_type_missile_launcher:
        return 4;
    default:
        break;
    }
    if (w->m_flags.test(_weapon_definition_melee_only))
        return 5;
    if (w->barrel_count && w->barrels[0].projectile_count > 3)
        return 4;
    if (h3bots::headshot_projectile(*w))
        return 3;
    if (w->trigger_count && w->triggers[0].behavior == 2 && w->triggers[0].secondary_action == 1)
        return 2; // Plasma Pistol (EMP + noob combo)
    return 1;
}

bool better_pickup(long id, const unit_datum &unit, int current, int tick, const Brain &brain) {
    const auto *item = bot_get_object_datum(id);
    auto *w = weapon_info(id);
    if (tick < brain.pickup_until || !usable_weapon(id, w) || pickup_value(w) <= current)
        return false;
    for (long carried : unit.unit.weapon_object_indices) {
        const auto *other = bot_get_object_datum(carried);
        if (other && other->definition_index == item->definition_index && usable_weapon(carried, w))
            return false;
    }
    return true;
}

int choose_pickup_slot(long id, const unit_datum &unit, int tick, const Brain &brain, int *out_gain,
                       bool *out_needs_prec = nullptr, bool *out_cand_prec = nullptr) {
    const auto *item = bot_get_object_datum(id);
    const auto *w = weapon_info(id);
    if (!item || !usable_weapon(id, w) || w->multiplayer_weapon_type || tick < brain.pickup_until ||
        (id == brain.dropped_weapon && tick < brain.dropped_until))
        return -1;
    if (w->m_flags.test(_weapon_definition_support_weapon) &&
        (brain.role == h3bots::SquadRole::carrier || brain.role == h3bots::SquadRole::wheelman))
        return -1;
    for (int s = 0; s < 2; ++s) {
        long carried = unit.unit.weapon_object_indices[s];
        const auto *other = bot_get_object_datum(carried);
        if (other && other->definition_index == item->definition_index && usable_weapon(carried, w)) {
            // If our held copy is nearly empty (< 1 mag left) and the ground copy has > 2x the ammo, swap for the fresh one!
            const auto *cw = (const weapon_datum *)other;
            const auto *gw = (const weapon_datum *)item;
            if (w->magazines.count()) {
                int my_ammo = cw->magazines[0].rounds_loaded + cw->magazines[0].rounds_inventory;
                int gr_ammo = gw->magazines[0].rounds_loaded + gw->magazines[0].rounds_inventory;
                int one_mag = w->magazines[0].rounds_loaded_maximum;
                if (one_mag > 0 && my_ammo < one_mag && gr_ammo > my_ammo * 2) {
                    if (out_gain)
                        *out_gain = 2;
                    if (out_needs_prec)
                        *out_needs_prec = false;
                    if (out_cand_prec)
                        *out_cand_prec = weapon_profile(w).precision();
                    return s;
                }
            } else if (cw->age > .75f && gw->age < cw->age - .35f) {
                if (out_gain)
                    *out_gain = 2;
                return s;
            }
            return -1;
        }
    }
    int vals[2] = {0, 0};
    bool prec[2] = {false, false};
    for (int s = 0; s < 2; ++s) {
        long cid = unit.unit.weapon_object_indices[s];
        const auto *cw = weapon_info(cid);
        if (usable_weapon(cid, cw) && !cw->multiplayer_weapon_type) {
            vals[s] = pickup_value(cw);
            prec[s] = weapon_profile(cw).precision();
        }
    }
    int cand_val = pickup_value(w);
    bool cand_prec = weapon_profile(w).precision();
    if (out_needs_prec)
        *out_needs_prec = !prec[0] && !prec[1];
    if (out_cand_prec)
        *out_cand_prec = cand_prec;
    int slot = h3bots::loadout_swap_slot(vals, prec, cand_val, cand_prec);
    if (slot >= 0 && out_gain)
        *out_gain = cand_val - vals[slot];
    return slot;
}

// Driver weapons use the gunner bit on the driver seat itself. A separate
// gunner can live on a child vehicle, including the Warthog chaingun.
h3bots::VehicleRole vehicle_role(const unit_seat_source *seats, short count, unit_seat_source &turret) {
    bool driver = false, armed = false;
    turret = {NONE, NONE, nullptr};
    for (short i = 0; i < count; ++i) {
        const auto &seat = seats[i];
        if (seat.definition->test_flag(_unit_seat_boarding_seat_bit))
            continue;
        bool gunner = seat.definition->test_flag(_unit_seat_gunner_bit);
        if (seat.definition->test_flag(_unit_seat_driver_bit)) {
            driver = true;
            armed |= gunner;
        } else if (gunner)
            turret = seat;
    }
    return h3bots::vehicle_role(driver, armed, turret.unit_index != NONE);
}

long nearby_gunner(const player_datum &me, bot_point vehicle) {
    float nearest = 22.f;
    long result = NONE;
    s_data_iterator it;
    data_iterator_begin(&it, tls_player_data());
    while (auto *ally = (player_datum *)data_iterator_next(&it)) {
        if (ally == &me || ally->unit_index == NONE || (ally->flags & 2) || !players_are_allies(me, *ally))
            continue;
        const auto *unit = (const unit_datum *)bot_get_object_datum(ally->unit_index);
        if (!unit || unit->object.body_vitality <= 0 || unit->unit.parent_seat_index != NONE)
            continue;
        float range = distance(vehicle, origin(ally->unit_index));
        if (range < nearest) {
            result = ally->unit_index;
            nearest = range;
        }
    }
    return result;
}

// A Warthog turret can be a child vehicle. Aim navigation at the chosen seat's entry marker.
float best_seat(long vehicle, const player_datum &me, bot_point here, bot_point &goal, bot_point &marker,
                long &object, int &seat_index, int attempt, bool allow_transport, bool &transport,
                int slot = -1, int tick = 0) {
    int mode = tls_game_globals() ? tls_game_globals()->options.game_variant.engine_type : 0;
    long v_usage_top = !campaign ? (long)me.traits.m_movement_traits.m_vehicle_usage : 0;
    if (v_usage_top == 1) // Custom Game trait: Vehicle Usage = None
        return 0;
    if (!campaign && mode == _game_engine_infection) {
        s_data_iterator pit;
        data_iterator_begin(&pit, tls_player_data());
        while (auto *p = (player_datum *)data_iterator_next(&pit)) {
            if (p == &me) {
                if (player_is_zombie(pit.index))
                    return 0;
                break;
            }
        }
    }
    c_multi_unit_passenger_iterator passengers;
    bool teams = campaign || game_engine_has_teams() || mode == _game_engine_infection;
    bool friendly = false;
    passengers.begin(vehicle);
    while (passengers.next()) {
        const auto *rider = (const unit_datum *)bot_get_object_datum(passengers.m_passenger_index);
        if (!rider)
            continue;
        if (campaign) {
            if (!game_team_is_friendly(_game_team_player, rider->unit.team))
                return 0;
            friendly = true;
            continue;
        }
        if (rider->unit.player_index == NONE)
            continue;
        const auto *rider_player = player_get(rider->unit.player_index);
        if (!rider_player || players_are_enemies(me, *rider_player))
            return 0;
        friendly = true;
    }
    const auto *me_unit = (const unit_datum *)bot_get_object_datum(me.unit_index);
    bool carrying = !campaign && me_unit && unit_carrying_objective(*me_unit);
    unit_seat_source seats[64];
    short count = 0;
    unit_get_all_seats_internal(vehicle, seats, &count, 64, false);
    unit_seat_source turret;
    auto role = vehicle_role(seats, count, turret);
    bool crew = role == h3bots::VehicleRole::crew;
    // Chief can join a Marine crew along the encounter route. Dedicated
    // mission transports (such as the extraction Pelican) use scripted goals.
    if (campaign && (!crew || !friendly))
        return 0;
    const auto *unit = (const unit_datum *)bot_get_object_datum(vehicle);
    // Actively approach nearby unoccupied flipped vehicles in team modes when not in combat so bots right them!
    if (!campaign && teams && allow_transport && !carrying && !friendly && unit && unit->object.up.k < .25f &&
        unit->unit.driver_object_index == NONE && distance(here, origin(vehicle)) < 14.f) {
        goal = origin(vehicle);
        marker = goal;
        object = vehicle;
        seat_index = NONE;
        transport = false;
        return 38.f / (1.f + distance(here, goal) * .20f);
    }
    bool friendly_driver = friendly && unit->unit.driver_object_index != NONE;
    if (!campaign && !friendly_driver && unit->object.parent_object_index != NONE) {
        const auto *root_u = (const unit_datum *)bot_get_object_datum(unit->object.parent_object_index);
        if (root_u && root_u->unit.driver_object_index != NONE) {
            const auto *drv = (const unit_datum *)bot_get_object_datum(root_u->unit.driver_object_index);
            const auto *dp = drv && drv->unit.player_index != NONE ? player_get(drv->unit.player_index) : nullptr;
            if (dp && !players_are_enemies(me, *dp))
                friendly_driver = true;
        }
    }
    transport = h3bots::transport_only(role, teams);
    // A Flag/Bomb carrier can board a friendly-driven Mongoose or Warthog passenger seat for extraction!
    if (carrying && !friendly_driver)
        return 0;
    if (!carrying && !allow_transport &&
        ((transport && !friendly_driver) || (crew && !friendly && nearby_gunner(me, origin(vehicle)) == NONE)))
        return 0;
    bool full_crew = crew && friendly_driver && unit_seat_get_occupant(turret.unit_index, turret.seat_index) != NONE;
    bool tank = h3bots::heavy_tank(vehicle, unit->object);
    auto type = vehicle_get_type(vehicle);
    if (!campaign && type == _vehicle_type_turret && !friendly_driver)
        return 0;
    bool aircraft = type == _vehicle_type_alien_fighter || type == _vehicle_type_vtol;
    float best = 0;
    for (int i = 0; i < count; ++i) {
        const auto &seat = seats[i];
        if (seat.definition->test_flag(_unit_seat_boarding_seat_bit))
            continue;
        bool driver = seat.definition->test_flag(_unit_seat_driver_bit);
        bool gunner = seat.definition->test_flag(_unit_seat_gunner_bit);
        if (v_usage_top == 2 && driver) // Custom Game trait: Vehicle Usage = Passenger Only
            continue;
        if (carrying && (driver || gunner))
            continue;
        // In FFA the empty turret cannot provide a driver. In teams leave
        // that seat for the second arrival and give a friendly driver a gunner,
        // UNLESS a Flag/Bomb carrier needs the passenger seat immediately!
        if (!carrying && crew && !driver && (!friendly_driver || (!gunner && !full_crew)))
            continue;
        if (!driver && !gunner && !friendly_driver)
            continue;
        long occupant = unit_seat_get_occupant(seat.unit_index, seat.seat_index);
        bool boarding = false, extra = false;
        long v_usage = (long)me.traits.m_movement_traits.m_vehicle_usage;
        bool carrier_route = !campaign && carrying && distance(here, origin(vehicle)) >= 3.6f &&
                             occupant == NONE && !seat.definition->test_flag(16) && v_usage != 1;
        if (!carrier_route &&
            (!unit_can_enter_seat(me.unit_index, seat.unit_index, seat.seat_index, &occupant, &boarding,
                                  &extra) ||
             occupant != NONE || boarding))
            continue;
        auto *tm = slot >= 0 ? team_mind_for(me.configuration.host.team_index) : nullptr;
        if (tm && !tm->can_claim(h3bots::TeamMind::ClaimKind::vehicle_seat, vehicle, seat.seat_index, slot,
                                 distance(here, origin(vehicle)), tick, origin(vehicle), !friendly_driver, 5.5f))
            continue;
        object_marker markers[4];
        short n = internal_object_get_markers_by_string_id(
            seat.unit_index, seat.definition->entry_marker_name, markers, 4, false);
        for (int m = 0; m < n; ++m) {
            bot_point at = point(markers[m].matrix.position);
            float value = carrying             ? 135.f
                          : driver             ? (aircraft ? 78.f : tank ? 72.f : 60.f)
                          : friendly && gunner ? 68.f
                                               : 22.f;
            if (crew && teams && (driver || gunner))
                value = gunner ? 96.f : 68.f;
            if (tm && !driver && tm->human_driving_vehicle(vehicle))
                value *= tm->human_honking_vehicle(vehicle) ? 2.1f : 1.45f;
            float score = value / (1 + distance(here, at) * (carrying ? .08f : .16f));
            if (score > best) {
                best = score;
                marker = at;
                auto &facing = markers[m].matrix.forward;
                const float angles[] = {0.f, .7f, -.7f, 1.25f, -1.25f, 0.f};
                float angle = angles[attempt % 6];
                float approach = seat.definition->entry_radius * (attempt % 2 ? .72f : .45f);
                if (attempt % 6 == 5)
                    approach = .15f;
                float x = facing.i * cosf(angle) - facing.j * sinf(angle),
                      y = facing.i * sinf(angle) + facing.j * cosf(angle);
                goal = {at.x + x * approach, at.y + y * approach, origin(vehicle).z};
                object = seat.unit_index;
                seat_index = seat.seat_index;
            }
        }
    }
    return best;
}

bool find_boarding_seat(long vehicle, const player_datum &me, bot_point here, bool has_grenade,
                        bot_point &marker, long &object, int &seat_index) {
    if (vehicle == NONE)
        return false;
    unit_seat_source seats[64];
    short count = 0;
    unit_get_all_seats_internal(vehicle, seats, &count, 64, false);
    float best_d = 1e20f;
    bool found = false;
    for (int i = 0; i < count; ++i) {
        const auto &seat = seats[i];
        if (!seat.definition->test_flag(_unit_seat_boarding_seat_bit))
            continue;
        long occupant = NONE;
        bool boarding = false, extra = false;
        if (!unit_can_enter_seat(me.unit_index, seat.unit_index, seat.seat_index, &occupant, &boarding,
                                 &extra) ||
            occupant != NONE)
            continue;
        object_marker markers[4];
        short n = internal_object_get_markers_by_string_id(
            seat.unit_index, seat.definition->entry_marker_name, markers, 4, false);
        for (int m = 0; m < n; ++m) {
            bot_point at = point(markers[m].matrix.position);
            float d = distance(here, at);
            if (has_grenade && !seat.definition->boarding_grenade_marker)
                d += 8.f;
            if (d < best_d) {
                best_d = d;
                marker = at;
                object = seat.unit_index;
                seat_index = seat.seat_index;
                found = true;
            }
        }
    }
    return found;
}

bool ally_closer_to_item(int my_slot, int my_team, long item_id, bot_point item_pos, float my_dist) {
    if (!game_engine_has_teams())
        return false;
    unsigned active_bots = roster | local_bot_mask;
    for (int i = 0; i < 16; ++i) {
        if (i == my_slot || !(active_bots & (1u << i)))
            continue;
        const auto &ally = brains[i];
        if (ally.stats.team != my_team || ally.stats.unit == NONE || ally.interest != item_id)
            continue;
        if (distance(ally.stats.position, item_pos) + 1.2f < my_dist)
            return true;
    }
    return false;
}

long find_upgrade(const player_datum &me, const unit_datum &unit, bot_point here, int current,
                  bool under_fire, bool close_combat, float objective_range, const Ferry &ferry, Brain &brain,
                  int tick, bot_point &goal) {
    long best = NONE;
    float top = 0;
    int best_swap_slot = -1;
    bool carrying = !campaign && unit_carrying_objective(unit);
    c_object_iterator<object_datum> objects;
    objects.begin((1 << _object_type_vehicle) | (1 << _object_type_equipment) | (1 << _object_type_weapon),
                  0);
    while (objects.next()) {
        auto *o = objects.get_datum();
        if (o->parent_object_index != NONE)
            continue;
        bot_point at = point(o->position);
        float d = distance(here, at);
        bool vehicle = o->object_type == _object_type_vehicle;
        float dz = fabsf(at.z - here.z);
        float eff_d = vehicle ? d : (d + (dz > 1.25f ? dz * 6.5f : 0.f));
        if (campaign) {
            if (d > (vehicle ? 6.f : current ? (under_fire ? 1.3f : 2.5f) : 6.f))
                continue;
        }
        if (carrying && !vehicle)
            continue;
        long id = objects.get_index();
        float trip = id == ferry.vehicle ? distance(here, ferry.destination) : objective_range;
        if (campaign && objective_range >= 0 && (!vehicle || trip <= 14.f || d > trip * .4f || d > 12.f))
            continue;
        // In MP objective modes: allow boarding vehicles for long trips/CTF runs AND allow opportunistically
        // grabbing nearby same-floor power weapons/powerups along the route!
        if (!campaign && objective_range >= 0) {
            if (carrying) {
                if (!vehicle || d > 34.f || trip <= 16.f)
                    continue;
            } else if (vehicle) {
                auto *tm_u = team_mind_for(me.configuration.host.team_index);
                bool designated_ferry =
                    (tm_u && tm_u->job(brain.stats.slot) == h3bots::TeamMind::SquadJob::ferry_driver) ||
                    brain.role == h3bots::SquadRole::wheelman;
                bool wheelman_hog = designated_ferry && trip > 22.f && d < 32.f;
                if (!wheelman_hog && (trip <= 18.f || d > trip * .35f || d > 12.f))
                    continue;
            } else {
                auto *tm_p = team_mind_for(me.configuration.host.team_index);
                auto pjob = tm_p ? tm_p->job(brain.stats.slot) : h3bots::TeamMind::SquadJob::slayer;
                bool urgent_duty = pjob == h3bots::TeamMind::SquadJob::carrier_escort ||
                                   pjob == h3bots::TeamMind::SquadJob::flag_returner;
                bool is_power_item =
                    (o->object_type == _object_type_equipment &&
                     equipment_definition_get_type(o->definition_index, 0) == 1) ||
                    (o->object_type == _object_type_weapon && pickup_value(weapon_info(id)) >= 4);
                float max_detour = (!urgent_duty && is_power_item && !under_fire && !close_combat)
                                       ? 6.5f
                                       : (o->object_type == _object_type_equipment ? 3.2f : 2.8f);
                if (urgent_duty || eff_d > max_detour || trip < (is_power_item ? 14.f : 16.f))
                    continue;
            }
        }
        if (campaign && (d > (vehicle ? 36.f : 17.f) || (under_fire && d > (vehicle ? 6.f : 3.f))))
            continue;
        if (!campaign && vehicle &&
            (d > (carrying ? 34.f : 22.f) || ((under_fire || close_combat) && d > (carrying ? 28.f : 6.f))))
            continue;
        if ((is_avoided(brain, id, tick) ||
             (o->parent_object_index != NONE && is_avoided(brain, o->parent_object_index, tick))) &&
            (!carrying || trip <= 16.f))
            continue;
        if (vehicle && (is_vehicle_wedged(id, at, tick) ||
                        (o->parent_object_index != NONE && is_vehicle_wedged(o->parent_object_index, at, tick))))
            continue;
        if (!campaign && !vehicle && d > 2.2f &&
            clearance({here.x, here.y, here.z + .55f}, {at.x, at.y, at.z + .25f}, me.unit_index, id) < .98f)
            eff_d += 6.5f;
        bool transport = false;
        float score = 0;
        int seat = NONE;
        int swap_slot = -1;
        bot_point marker = {};
        if (vehicle) {
            if (o->body_vitality <= 0)
                continue;
            bool allow_trans = h3bots::board_transport(trip, close_combat) ||
                               (carrying && (id == ferry.vehicle || (trip > 16.f && d < 22.f)));
            score = best_seat(id, me, here, at, marker, id, seat, brain.entry_attempt, allow_trans, transport,
                              brain.stats.slot, tick);
            if (!campaign && score > 0 && carrying && transport)
                score *= 2.0f;
            if (!campaign && score > 0 && brain.role == h3bots::SquadRole::wheelman && !transport)
                score *= 1.35f;
        } else if (o->object_type == _object_type_weapon) {
            if (campaign) {
                const auto *definition = weapon_info(id);
                if (!better_pickup(id, unit, current, tick, brain))
                    continue;
                int gain = pickup_value(definition) - current;
                if (gain > 0)
                    score = (gain * 4.f + 2) / (1 + d * .23f);
            } else {
                auto *tm = team_mind_for(me.configuration.host.team_index);
                if (tm && !tm->can_claim(h3bots::TeamMind::ClaimKind::item, id, -1, brain.stats.slot, d, tick, at, true, 5.0f))
                    continue;
                if (ally_closer_to_item(brain.stats.slot, me.configuration.host.team_index, id, at, d))
                    continue;
                int gain = 0;
                bool needs_prec = false, cand_prec = false;
                swap_slot = choose_pickup_slot(id, unit, tick, brain, &gain, &needs_prec, &cand_prec);
                if (swap_slot < 0)
                    continue;
                int cand_val = pickup_value(weapon_info(id));
                score = h3bots::threat_gated_loot_score(gain, cand_val, false, needs_prec, cand_prec, eff_d,
                                                        under_fire, close_combat);
                if (cand_val >= 5 && h3bots::bot_archetype(brain.stats.slot) == h3bots::Archetype::anchor)
                    score *= 1.15f;
            }
        } else if (o->object_type == _object_type_equipment) {
            if (campaign) {
                if (unit.unit.equipment_object_index == NONE && unit_can_pickup_equipment(me.unit_index, id))
                    score = 5.f / (1 + d * .23f);
            } else if (unit_can_pickup_equipment(me.unit_index, id)) {
                if (ally_closer_to_item(brain.stats.slot, me.configuration.host.team_index, id, at, d))
                    continue;
                long eq_type = equipment_definition_get_type(o->definition_index, 0);
                // eq_type == 1 is Overshield / Active Camo (touch powerups, usable even while holding equipment!)
                bool is_powerup = eq_type == 1;
                if (is_powerup || unit.unit.equipment_object_index == NONE) {
                    int eq_val = is_powerup ? 5 : 4;
                    score = h3bots::threat_gated_loot_score(3, eq_val, is_powerup, false, false, eff_d,
                                                            under_fire, close_combat);
                }
            }
        }
        if (score > top) {
            best = id;
            top = score;
            goal = at;
            best_swap_slot = swap_slot;
            brain.approaching_transport = transport;
            brain.desired_seat = seat;
            brain.seat_marker = marker;
        }
    }
    brain.desired_swap_slot = best_swap_slot;
    if (best != NONE) {
        if (auto *tm = team_mind_for(me.configuration.host.team_index)) {
            const auto *bo = bot_get_object_datum(best);
            if (bo && bo->object_type == _object_type_vehicle)
                tm->claim(h3bots::TeamMind::ClaimKind::vehicle_seat, best, brain.desired_seat, brain.stats.slot,
                          distance(here, goal), tick, 75, goal, false, 0.f);
            else if (bo)
                tm->claim(h3bots::TeamMind::ClaimKind::item, best, -1, brain.stats.slot,
                          distance(here, goal), tick, 60, goal, true, 5.0f);
        }
    }
    return best;
}

struct WalkTerrain {
    long unit, ignore;

    bool supported(bot_point at, float drop) const {
        real_point3d start = {at.x, at.y, at.z + .35f};
        real_vector3d down = {0, 0, -.35f - drop};
        collision_result hit;
        return collision_test_vector(k_biped_ground_collision_flags, false, &start, &down, unit, ignore, NONE,
                                     &hit) &&
               hit.plane.n.k > .5f;
    }

    bool walk(bot_point from, bot_point &to) const {
        real_point3d top = {to.x, to.y, from.z + .45f};
        real_vector3d down = {0, 0, -1.25f};
        collision_result hit;
        if (!collision_test_vector(k_biped_ground_collision_flags, false, &top, &down, unit, ignore, NONE,
                                   &hit) ||
            hit.fraction <= .02f || hit.plane.n.k < .65f)
            return false;
        to.z = hit.point.z;
        if (to.z - from.z > .36f || from.z - to.z > .75f)
            return false;
        // Check both shoulders through a doorway as well as headroom on a ramp.
        float dx = to.x - from.x, dy = to.y - from.y;
        float scale = .14f / (sqrtf(dx * dx + dy * dy) + .0001f);
        for (int side = -1; side <= 1; ++side) {
            bot_point a = {from.x - side * dy * scale, from.y + side * dx * scale,
                           from.z + (side ? .3f : .56f)};
            bot_point b = {to.x - side * dy * scale, to.y + side * dx * scale, to.z + (side ? .3f : .56f)};
            if (clearance(a, b, unit, ignore) < .99f)
                return false;
        }
        return true;
    }
};

// Shortcuts must stay supported along their entire length, including each
// intermediate floor sample. A clear eye ray can span a pit or another floor.
bool walk_shortcut(WalkTerrain terrain, bot_point start, bot_point end) {
    float dx = end.x - start.x, dy = end.y - start.y;
    float length = sqrtf(dx * dx + dy * dy);
    if (length > 4.f || length < .01f)
        return false;
    int steps = (int)ceilf(length / .5f);
    for (int i = 0; i < steps; ++i) {
        bot_point next = {start.x + dx / steps, start.y + dy / steps, start.z};
        if (!terrain.walk(start, next))
            return false;
        start = next;
    }
    return fabsf(start.z - end.z) < .32f;
}

void platform_origin_and_axes(long oid, const object_datum &o, bot_point &pos, real_vector3d &fwd,
                              real_vector3d &up) {
    pos = point(o.position);
    fwd = o.forward;
    up = o.up;
    if (o.object_type == _object_type_giant) {
        if (const real_matrix4x3 *m = object_get_node_matrix(oid, 0))
            pos = point(m->position);
    }
}

bot_point platform_world_to_local(long oid, const object_datum &o, bot_point wp) {
    bot_point pos = {};
    real_vector3d fwd = {}, up = {};
    platform_origin_and_axes(oid, o, pos, fwd, up);
    float dx = wp.x - pos.x, dy = wp.y - pos.y, dz = wp.z - pos.z;
    // Left = up x forward (right-handed Halo 3 basis)
    float li = up.j * fwd.k - up.k * fwd.j;
    float lj = up.k * fwd.i - up.i * fwd.k;
    float lk = up.i * fwd.j - up.j * fwd.i;
    return {dx * fwd.i + dy * fwd.j + dz * fwd.k, dx * li + dy * lj + dz * lk, dx * up.i + dy * up.j + dz * up.k};
}

bot_point platform_local_to_world(long oid, const object_datum &o, bot_point lp) {
    bot_point pos = {};
    real_vector3d fwd = {}, up = {};
    platform_origin_and_axes(oid, o, pos, fwd, up);
    float li = up.j * fwd.k - up.k * fwd.j;
    float lj = up.k * fwd.i - up.i * fwd.k;
    float lk = up.i * fwd.j - up.j * fwd.i;
    return {pos.x + lp.x * fwd.i + lp.y * li + lp.z * up.i,
            pos.y + lp.x * fwd.j + lp.y * lj + lp.z * up.j,
            pos.z + lp.x * fwd.k + lp.y * lk + lp.z * up.k};
}

bot_point clamp_to_platform_apron(bot_point lp, bot_point bmin, bot_point bmax) {
    float cx = (bmin.x + bmax.x) * .5f;
    float cy = (bmin.y + bmax.y) * .5f;
    float hx = (bmax.x - bmin.x) * .5f + 1.15f;
    float hy = (bmax.y - bmin.y) * .5f + 1.15f;
    float dx = lp.x - cx, dy = lp.y - cy;
    if (fabsf(dx) < 1e-3f && fabsf(dy) < 1e-3f)
        dx = -1.f;
    // Project onto the perimeter of the ground apron box around the platform.
    float sx = fabsf(dx) > 1e-4f ? hx / fabsf(dx) : 1e9f;
    float sy = fabsf(dy) > 1e-4f ? hy / fabsf(dy) : 1e9f;
    float s = sx < sy ? sx : sy;
    return {cx + dx * s, cy + dy * s, bmin.z + .05f};
}

bool platform_nav_matches_object(int nav_id, const object_datum &o) {
    char name[128] = {};
    if (!bot_nav_object_name(nav_id, name, sizeof(name)))
        return false;
    bool is_scarab_nav = strstr(name, "scarab") != nullptr;
    if (o.object_type == _object_type_giant)
        return is_scarab_nav;
    return !is_scarab_nav;
}

long find_mobile_platform(bot_point world_pt, float margin_xy, float margin_z, int *out_nav_id,
                          bot_point *out_local, bot_point *out_bmin, bot_point *out_bmax) {
    c_object_iterator<object_datum> objects;
    objects.begin((1 << _object_type_vehicle) | (1 << _object_type_giant), 0);
    while (objects.next()) {
        auto *o = objects.get_datum();
        if (!o || o->parent_object_index != NONE)
            continue;
        if (o->object_type == _object_type_vehicle && o->bounding_radius < 3.8f)
            continue;
        if (o->object_type == _object_type_giant && !g_scarab_nav_attempted) {
            g_scarab_nav_attempted = true;
            bot_nav_object_load("scarab");
        }
        int obj_count = bot_nav_object_count();
        if (obj_count <= 0)
            continue;
        long oid = objects.get_index();
        for (int nav_id = 0; nav_id < obj_count; ++nav_id) {
            if (!platform_nav_matches_object(nav_id, *o))
                continue;
            bot_point bmin = {}, bmax = {};
            if (!bot_nav_object_bounds(nav_id, &bmin, &bmax))
                continue;
            float hx = (bmax.x - bmin.x) * .5f, hy = (bmax.y - bmin.y) * .5f, hz = (bmax.z - bmin.z) * .5f;
            float nav_r = sqrtf(hx * hx + hy * hy + hz * hz);
            if (o->object_type == _object_type_vehicle &&
                (o->bounding_radius < nav_r * 0.55f || o->bounding_radius > nav_r * 2.5f))
                continue;
            bot_point lp = platform_world_to_local(oid, *o, world_pt);
            if (lp.x >= bmin.x - margin_xy && lp.x <= bmax.x + margin_xy && lp.y >= bmin.y - margin_xy &&
                lp.y <= bmax.y + margin_xy && lp.z >= bmin.z - margin_z && lp.z <= bmax.z + margin_z) {
                if (out_nav_id)
                    *out_nav_id = nav_id;
                if (out_local)
                    *out_local = lp;
                if (out_bmin)
                    *out_bmin = bmin;
                if (out_bmax)
                    *out_bmax = bmax;
                return oid;
            }
        }
    }
    return NONE;
}

void set_route(Brain &b, bot_point here, bot_point goal, float width, int tick) {
    if (b.geometry_route && b.waypoint < b.count && tick < b.next_scan && distance(goal, b.goal) < .8f)
        return;
    b.goal = goal;
    b.route_platform = NONE;
    b.geometry_route = false;

    // Mobile reference-frame pathfinding (Scarab/Elephant local-space object navmesh):
    // handles on-deck -> on-deck, ground -> on-deck (via ramps), and on-deck -> ground exits in MP & Campaign.
    if (b.stats.vehicle == NONE) {
        int on_nav = -1, goal_nav = -1;
        bot_point lh = {}, lg = {}, obmin = {}, obmax = {}, gbmin = {}, gbmax = {};
        long on_plat = find_mobile_platform(here, .75f, .65f, &on_nav, &lh, &obmin, &obmax);
        long goal_plat = find_mobile_platform(goal, .75f, .65f, &goal_nav, &lg, &gbmin, &gbmax);
        // Seat entry markers (e.g. Elephant driver console) sit at chest/console height above the deck floor;
        // project feet target downward by 0.50 WU so Detour snaps to the standing floor instead of the roof above.
        if (goal_plat != NONE && b.interest != NONE && b.desired_seat != NONE)
            lg.z -= 0.50f;
        auto finish_obj_route = [&](long plat_id, bot_point start_l, int cnt) {
            b.count = cnt;
            b.route_platform = plat_id;
            b.waypoint = (cnt >= 2 && b.route[0].link_kind < 0 && distance(start_l, b.route[0].position) < 1.5f) ? 1 : 0;
            b.link = -1;
        };
        if (on_plat != NONE && on_plat == goal_plat) {
            const auto *po = bot_get_object_datum(on_plat);
            bool is_giant = po && po->object_type == _object_type_giant;
            // For ground-riding Elephants, if physically underneath the belly at ground level (inside hull XY),
            // step out to the exterior apron first so Detour cannot snap straight up through the cockpit floor.
            bot_point start_l = lh;
            bool inside_hull_xy = lh.x > obmin.x + .2f && lh.x < obmax.x - .2f &&
                                  lh.y > obmin.y + .2f && lh.y < obmax.y - .2f;
            if (!is_giant && inside_hull_xy && lh.z < obmin.z + .35f && lg.z > obmin.z + .9f)
                start_l = clamp_to_platform_apron(lh, obmin, obmax);
            int cnt = bot_nav_object_route(on_nav, start_l, lg, b.route, 128);
            if (cnt > 0) {
                finish_obj_route(on_plat, lh, cnt);
                return;
            }
        } else if (on_plat == NONE && goal_plat != NONE) {
            if (const auto *po = bot_get_object_datum(goal_plat)) {
                bot_point lh_raw = platform_world_to_local(goal_plat, *po, here);
                bool in_apron = lh_raw.x >= gbmin.x - 1.5f && lh_raw.x <= gbmax.x + 1.5f &&
                                lh_raw.y >= gbmin.y - 1.5f && lh_raw.y <= gbmax.y + 1.5f;
                bool outside_hull = lh_raw.x <= gbmin.x || lh_raw.x >= gbmax.x ||
                                    lh_raw.y <= gbmin.y || lh_raw.y >= gbmax.y;
                bot_point start_local =
                    po->object_type == _object_type_giant
                        ? lh_raw
                        : ((in_apron && outside_hull) ? bot_point{lh_raw.x, lh_raw.y, gbmin.z + .05f}
                                                      : clamp_to_platform_apron(lh_raw, gbmin, gbmax));
                bot_point pcenter = {};
                real_vector3d pf = {}, pu = {};
                platform_origin_and_axes(goal_plat, *po, pcenter, pf, pu);
                if (distance(here, pcenter) <= po->bounding_radius + 4.5f) {
                    int cnt = bot_nav_object_route(goal_nav, start_local, lg, b.route, 128);
                    if (cnt > 0) {
                        finish_obj_route(goal_plat, lh_raw, cnt);
                        return;
                    }
                } else if (po->object_type == _object_type_vehicle) {
                    // Far away: steer across the map navmesh toward the platform's ramp entry point on the apron.
                    bot_waypoint preview[16];
                    int cnt = bot_nav_object_route(goal_nav, start_local, lg, preview, 16);
                    if (cnt > 0) {
                        bot_point entry_local = preview[0].position;
                        for (int wi = 0; wi < cnt; ++wi) {
                            bot_point wp = preview[wi].position;
                            if (wp.x >= gbmin.x - .2f && wp.x <= gbmax.x + .2f && wp.y >= gbmin.y - .2f &&
                                wp.y <= gbmax.y + .2f)
                                break;
                            entry_local = wp;
                        }
                        goal = platform_local_to_world(goal_plat, *po, entry_local);
                    }
                }
            }
        } else if (on_plat != NONE && goal_plat == NONE) {
            if (const auto *po = bot_get_object_datum(on_plat)) {
                bot_point exit_local = clamp_to_platform_apron(platform_world_to_local(on_plat, *po, goal), obmin, obmax);
                int cnt = bot_nav_object_route(on_nav, lh, exit_local, b.route, 128);
                if (cnt > 0) {
                    finish_obj_route(on_plat, lh, cnt);
                    return;
                }
            }
        }
    }

    b.count = campaign ? campaign_bot_route(b.stats.unit, here, goal, b.route, 128)
                       : bot_nav_route(here, goal, width, b.route, 128);
    // Strict vehicle routing: NEVER downgrade a wide vehicle to a narrower tier or infantry doorway.
    // If the raw goal is indoors/too tight, project onto the nearest exterior staging road of our vehicle's size.
    if (!campaign && b.stats.vehicle != NONE && width > 0.f && b.count == 0) {
        bot_point staged = {};
        if (bot_nav_project(goal, width, &staged))
            b.count = bot_nav_route(here, staged, width, b.route, 128);
        if (b.count < 2) {
            bot_point open_spot = here;
            if (bot_nav_vehicle_roam(random_choice(b), &open_spot)) {
                b.count = bot_nav_route(here, open_spot, width, b.route, 128);
                if (b.count >= 2)
                    b.goal = open_spot;
            }
        }
    }
    if (b.stats.vehicle == NONE && (!b.count || b.still_windows > 0) && tick >= b.next_scan) {
        // Repair the obstructed part of a native route. A direct line to the
        // final goal can lead under the destination on stacked floors.
        bot_point local_goal = goal;
        for (int i = 0; i < b.count; ++i) {
            local_goal = b.route[i].position;
            if (distance(here, local_goal) >= 3.5f || b.route[i].link_kind >= 0)
                break;
        }
        float dx = local_goal.x - here.x, dy = local_goal.y - here.y;
        float range = sqrtf(dx * dx + dy * dy);
        WalkTerrain terrain = {b.stats.unit, b.interest};
        if (range > 1.1f) {
            float step = MIN(range, 1.3f) / range;
            bot_point ahead = {here.x + dx * step, here.y + dy * step, here.z};
            if (b.still_windows || !terrain.walk(here, ahead)) {
                int count = h3bots::geometry_path(here, local_goal, terrain, b.route, 24);
                if (count) {
                    b.count = count;
                    b.geometry_route = true;
                    ++b.geometry_routes;
                }
                b.next_scan = tick + 40 + b.stats.slot * 3;
            }
        }
    }
    b.waypoint = 0;
    b.link = -1;
    // Pre-draw a smooth, wall-cleared driving curve for ground vehicles so they stay centered in lanes
    // and carve sweeping corners instead of hugging infantry wall corners.
    if (!campaign && b.stats.vehicle != NONE && b.count >= 2 && b.route_platform == NONE) {
        const auto *vo = bot_get_object_datum(b.stats.vehicle);
        long vtype = vehicle_get_type(b.stats.vehicle);
        bool is_air = vtype == _vehicle_type_alien_fighter || vtype == _vehicle_type_vtol;
        if (vo && !is_air) {
            float max_shift = h3bots::limit(width * 0.65f, 1.8f);
            float probe_w = h3bots::limit(width * 1.8f, 4.2f);
            if (probe_w < 2.2f)
                probe_w = 2.2f;
            // Pass 1: Push interior waypoints away from adjacent walls/pillars toward the lane center.
            for (int i = 1; i + 1 < b.count; ++i) {
                if (b.route[i].link_kind >= 0 || b.route[i - 1].link_kind >= 0)
                    continue;
                bot_point p = b.route[i].position;
                float tx = b.route[i + 1].position.x - b.route[i - 1].position.x;
                float ty = b.route[i + 1].position.y - b.route[i - 1].position.y;
                float tlen = sqrtf(tx * tx + ty * ty);
                if (tlen < 0.2f)
                    continue;
                float nx = -ty / tlen, ny = tx / tlen;
                bot_point orig = {p.x, p.y, p.z + 0.50f};
                bot_point l_end = {orig.x + nx * probe_w, orig.y + ny * probe_w, orig.z};
                bot_point r_end = {orig.x - nx * probe_w, orig.y - ny * probe_w, orig.z};
                float cl = vehicle_wall_clearance(orig, l_end, b.stats.vehicle, b.stats.unit);
                float cr = vehicle_wall_clearance(orig, r_end, b.stats.vehicle, b.stats.unit);
                if ((cl < 0.72f || cr < 0.72f) && fabsf(cl - cr) > 0.12f) {
                    float shift = h3bots::limit((cl - cr) * (max_shift * 1.15f), max_shift);
                    bot_point nudged = {p.x + nx * shift, p.y + ny * shift, p.z};
                    bot_point n_hi = {nudged.x, nudged.y, nudged.z + 0.50f};
                    bot_point n_lo = {nudged.x, nudged.y, nudged.z - 0.90f};
                    if (vehicle_wall_clearance(orig, n_hi, b.stats.vehicle, b.stats.unit) > 0.95f &&
                        clearance(n_hi, n_lo, b.stats.vehicle, b.stats.unit) < 0.95f)
                        b.route[i].position = nudged;
                }
            }
            // Pass 2: Pre-flight 5-ray segment audit — pre-bend around tree trunks/rocks or park cleanly outside chokes.
            float audit_hw = h3bots::limit(width * 0.40f, 1.25f);
            if (audit_hw < 0.48f)
                audit_hw = 0.48f;
            audit_vehicle_route(b.route, b.count, audit_hw, b.stats.vehicle, b.stats.unit, true);
        }
    }
    if (b.geometry_route || (campaign && b.stats.vehicle == NONE)) {
        WalkTerrain terrain = {b.stats.unit, b.interest};
        for (int i = MIN(b.count - 1, 12); i > 0; --i) {
            if (walk_shortcut(terrain, here, b.route[i].position)) {
                b.waypoint = i;
                break;
            }
        }
    }
}
bot_point steer(Brain &b, bot_point here, int tick, bool &jump) {
    const object_datum *plat = b.route_platform != NONE ? bot_get_object_datum(b.route_platform) : nullptr;
    if (b.route_platform != NONE && !plat) {
        b.route_platform = NONE;
        b.count = 0;
        return b.goal;
    }
    auto wp_world = [&](const bot_point &p) { return plat ? platform_local_to_world(b.route_platform, *plat, p) : p; };
    while (b.waypoint < b.count) {
        auto &w = b.route[b.waypoint];
        bot_point wpos = wp_world(w.position);
        if (b.link >= 0) {
            bot_point landing = wp_world(b.route[b.waypoint + 1].position);
            const float arrive_r = (b.link == 0) ? 1.6f : (b.link == 1 ? 1.25f : .80f);
            if (tick > b.link_tick && distance(here, landing) < arrive_r) {
                ++b.stats.links[b.link];
                if (b.link == 1)
                    b.lift_cooldown = tick + 330;
                b.link = -1;
                b.waypoint += 2;
                continue;
            }
            if (tick - b.link_tick > 100) {
                b.link = -1;
                b.count = 0;
                b.next_plan = tick;
                break;
            }
            // Teleporters (link 0): walk straight into the sender pad `wpos` until Halo 3 teleports us to `landing`!
            if (b.link == 0 && distance(here, landing) > 3.5f)
                return wpos;
            if (b.link == 1 && here.z - wpos.z < .45f && distance(here, wpos) < 1.1f &&
                tick - b.link_tick < 24)
                return wpos;
            if (b.link == 2 && tick - b.link_tick <= 3)
                jump = true;
            return landing;
        }
        float dx = here.x - wpos.x, dy = here.y - wpos.y;
        float radius = (w.link_kind == 0) ? .55f
                       : (w.link_kind == 1 ? .45f
                          : (w.link_kind == 2 ? .22f
                             : (b.stats.vehicle != NONE ? 1.2f : (b.route_platform != NONE ? .20f : .36f))));
        if (dx * dx + dy * dy > radius * radius ||
            fabsf(here.z - wpos.z) > (b.stats.vehicle != NONE ? 2.f : .8f))
            return wpos;
        if (w.link_kind >= 0 && b.waypoint + 1 < b.count) {
            b.link = w.link_kind;
            b.link_tick = tick;
            jump |= b.link == 2;
            return w.link_kind == 0 ? wpos : wp_world(b.route[b.waypoint + 1].position);
        }
        ++b.waypoint;
    }
    return b.goal;
}
bool blast_safe(const player_datum &me, bot_point from, bot_point impact, float radius) {
    if (distance(from, impact) < radius)
        return false;
    if (campaign)
        return campaign_bot_blast_safe(impact, radius);
    if (!tls_game_globals()->options.game_variant.has_teams())
        return true;
    s_data_iterator it;
    data_iterator_begin(&it, tls_player_data());
    while (auto *p = (player_datum *)data_iterator_next(&it))
        if (p->unit_index != NONE && p != &me && p->configuration.host.team == me.configuration.host.team &&
            distance(origin(p->unit_index), impact) < radius)
            return false;
    return true;
}

void apply_interaction(Brain &b, const unit_datum &unit, player_action &a, const weapon_definition *info,
                       bool fresh) {
    bool interact = false;
    if (a.action_context.interaction.type && unit.unit.parent_seat_index == NONE) {
        long id = a.action_context.interaction.object_index;
        auto *o = bot_get_object_datum(id);
        bool hold_off_dropped_obj = !campaign && is_avoided(b, id, (int)game_time_globals->time) &&
                                    b.stats.target != NONE &&
                                    (game_time_globals->time - b.last_seen_tick) <= 12;
        bool selected =
            (!hold_off_dropped_obj && id == b.objective_item) ||
            (id == b.interest && o && o->object_type != _object_type_weapon &&
             (o->object_type != _object_type_vehicle ||
              b.desired_seat == a.action_context.interaction.seat_index));
        bool want_weapon = false;
        if (o && o->object_type == _object_type_weapon) {
            const auto *w = weapon_info(id);
            if (w && w->multiplayer_weapon_type != 0) {
                want_weapon = !hold_off_dropped_obj && ((id == b.objective_item) || !b.stats.objective);
            } else if (campaign) {
                want_weapon = better_pickup(id, unit, usable_weapon(b.stats.weapon, info) ? pickup_value(info) : 0,
                                            game_time_globals->time, b);
            } else {
                int swap_slot = choose_pickup_slot(id, unit, game_time_globals->time, b, nullptr);
                bool safe_slot = unit.unit.weapon_object_indices[1] == NONE ||
                                 unit.unit.current_weapon_index == swap_slot ||
                                 !usable_weapon(b.stats.weapon, info) ||
                                 (w && info && pickup_value(w) > pickup_value(info) &&
                                  !(weapon_profile(info).precision() && !weapon_profile(w).precision() &&
                                    swap_slot != unit.unit.current_weapon_index));
                want_weapon = swap_slot >= 0 && safe_slot;
                b.want_dual_wield_pickup = false;
                if (!want_weapon && !unit_carrying_objective(unit) &&
                    unit.unit.current_weapon_indices[1] == NONE &&
                    h3bots::can_dual_wield_weapon(info) && h3bots::can_dual_wield_weapon(w)) {
                    float er = b.stats.target != NONE ? distance(b.stats.position, b.last_seen) : -1.f;
                    if (h3bots::should_pickup_dual_wield(true, true, false, false, er)) {
                        want_weapon = true;
                        b.want_dual_wield_pickup = true;
                    }
                }
            }
        }
        bool want_equip = o && o->object_type == _object_type_equipment &&
                          (unit.unit.equipment_object_index == NONE ||
                           (!campaign && unit_can_pickup_equipment(b.stats.unit, id)));
        unsigned short itype = a.action_context.interaction.type;
        bool want_hijack = !campaign && !unit_carrying_objective(unit) && itype == 8;
        bool want_flip = !campaign && !unit_carrying_objective(unit) && itype == 10 && b.stats.target == NONE;
        if (o && (selected || want_weapon || want_equip || want_hijack || want_flip))
            interact = true;
        long prompt = interact ? a.action_context.interaction.object_index : NONE;
        if (prompt != b.interact_object || fresh)
            b.interact_ticks = 0;
        b.interact_object = prompt;
        if (interact) {
            // Release between attempts. The engine suppresses this action until it sees a released tick.
            if (b.interact_ticks >= 18)
                b.interact_ticks = -5;
            ++b.interact_ticks;
        }
        if (interact && b.interact_ticks > 0) {
            if (b.want_dual_wield_pickup && o && o->object_type == _object_type_weapon) {
                // Tertiary action button (LB) hold picks up into the left hand for Halo 3 dual-wielding!
                a.action_flags |= (1u << 8);
                if (b.interact_ticks >= 7)
                    a.action_flags |= (1u << 9);
            } else {
                a.action_flags |= 1;
                if (b.interact_ticks >= 7 || (b.desired_seat != NONE && prompt == b.interest) || want_hijack ||
                    want_flip)
                    a.action_flags |= 2;
            }
        }
        return;
    }
    b.interact_object = NONE;
    b.interact_ticks = 0;
}

void aim_at_enemy(Brain &b, const Contact &enemy, const weapon_definition *info, const real_point3d &eye_pos,
                  const h3bots::Skill &profile, bool precision, int barrel, float dt, int slot,
                  float &desired, float &pitch) {
    bot_point eye = point(eye_pos);
    float lead = 0;
    if (info && (unsigned)barrel < (unsigned)info->barrel_count && info->barrels[barrel].projectile_index != NONE) {
        auto *projectile = (projectile_definition *)tag_get(0, info->barrels[barrel].projectile_index);
        if (projectile && projectile->initial_velocity > 1) {
            float max_lead = projectile->initial_velocity < 28.f ? 1.65f : .75f;
            lead = h3bots::limit(enemy.range / projectile->initial_velocity, max_lead);
        }
    }
    const bool mythic = ((unsigned)slot < 16 ? b.difficulty : difficulty) >= 4;
    float x = enemy.target.x - eye.x + enemy.velocity.i * lead,
          y = enemy.target.y - eye.y + enemy.velocity.j * lead;
    float z = enemy.target.z - eye.z +
              (mythic ? h3bots::airborne_gravity_lead_z(enemy.velocity.k, lead, fabsf(enemy.velocity.k) > .35f)
                      : enemy.velocity.k * lead);
    if (info && (unsigned)barrel < (unsigned)info->barrel_count && info->barrels[barrel].projectile_index != NONE) {
        real_point3d predicted = {eye.x + x, eye.y + y, eye.z + z};
        real_vector3d aim;
        if (projectile_aim(info->barrels[barrel].projectile_index, &eye_pos, &predicted, nullptr, nullptr, nullptr,
                           nullptr, false, &aim, nullptr, nullptr, nullptr, nullptr)) {
            x = aim.i;
            y = aim.j;
            z = aim.k;
        }
    }
    float range_sway = precision && enemy.range > 18.f ? (1.f + (enemy.range - 18.f) * .020f) : 1.f;
    float sigma = profile.error * range_sway * (precision ? (mythic ? .24f : .30f) : (mythic ? .34f : .44f));
    h3bots::step_aim_noise(b.aim_noise, b.rng, sigma, dt);
    desired = atan2f(y, x) + b.aim_noise.yaw_offset;
    pitch = atan2f(z, sqrtf(x * x + y * y)) + b.aim_noise.pitch_offset;
}

bool find_cover_point(bot_point here, bot_point threat_eye, long me_unit, long enemy_unit, int my_slot,
                      int my_team, bot_point &cover_out) {
    float away = atan2f(here.y - threat_eye.y, here.x - threat_eye.x);
    WalkTerrain terrain = {me_unit, enemy_unit};
    float best_score = -1e8f;
    bool found = false;
    bot_point ally_pos = here;
    bool has_ally = false;
    if (game_engine_has_teams()) {
        unsigned active_bots = roster | local_bot_mask;
        float nearest = 26.f;
        for (int i = 0; i < 16; ++i) {
            if (i == my_slot || !(active_bots & (1u << i)))
                continue;
            const auto &ally = brains[i].stats;
            if (ally.unit == NONE || ally.team != my_team)
                continue;
            float d = distance(here, ally.position);
            if (d > 2.5f && d < nearest) {
                nearest = d;
                ally_pos = ally.position;
                has_ally = true;
            }
        }
    }
    for (int i = 0; i < 11; ++i) {
        float dir = away + (i % 2 ? 1.f : -1.f) * ((i + 1) / 2) * .48f;
        bot_point test = here;
        int steps_ok = 0;
        for (int step = 0; step < 8; ++step) {
            bot_point next = {test.x + .65f * cosf(dir), test.y + .65f * sinf(dir), test.z};
            if (!terrain.walk(test, next))
                break;
            test = next;
            ++steps_ok;
            if (step >= 3) {
                bot_point chest = {test.x, test.y, test.z + .52f};
                if (clearance(threat_eye, chest, enemy_unit, me_unit) < .90f) {
                    float score = 20.f - step * 1.4f;
                    if (has_ally)
                        score -= distance(test, ally_pos) * .25f;
                    if (score > best_score) {
                        best_score = score;
                        cover_out = test;
                        found = true;
                    }
                    break;
                }
            }
        }
        if (!found && steps_ok >= 4 && i == 0)
            cover_out = test;
    }
    return found;
}

bool find_corner_prenade(const player_datum &me, bot_point eye, bot_point enemy_last, long me_unit,
                         bot_point &aim_out) {
    float r = distance(eye, enemy_last);
    if (r < 3.8f || r > 13.5f || !blast_safe(me, eye, enemy_last, 3.6f))
        return false;
    bot_point lip = {enemy_last.x, enemy_last.y, enemy_last.z + .55f};
    if (clearance(eye, lip, me_unit) > .82f) {
        aim_out = lip;
        return true;
    }
    // Search for a 1-bounce wall/doorframe bank surface near the corner that reflects onto enemy_last!
    float base_yaw = atan2f(enemy_last.y - eye.y, enemy_last.x - eye.x);
    const float offsets[] = {.26f, -.26f, .48f, -.48f, .14f, -.14f};
    for (float off : offsets) {
        float ang = base_yaw + off;
        real_point3d start = world(eye);
        real_vector3d ray = {(r + 1.5f) * cosf(ang), (r + 1.5f) * sinf(ang), enemy_last.z + .65f - eye.z};
        collision_result hit;
        if (collision_test_vector(k_projectiles_collision_test_flags, false, &start, &ray, me_unit, NONE, NONE,
                                  &hit) &&
            hit.fraction > .35f && hit.fraction < .92f) {
            bot_point bank = point(hit.point);
            bot_point enemy_chest = {enemy_last.x, enemy_last.y, enemy_last.z + .45f};
            if (distance(bank, enemy_last) < 3.4f && blast_safe(me, eye, bank, 3.5f) &&
                clearance(bank, enemy_chest, me_unit) > .80f) {
                aim_out = bank;
                return true;
            }
        }
    }
    return false;
}

void update_power_spot_timers(int tick) {
    if (campaign)
        return;
    int spots = bot_nav_spot_count();
    if (spots <= 0)
        return;
    if (spot_scan_tick != NONE && tick >= spot_scan_tick && tick - spot_scan_tick < 15)
        return;
    if (spot_scan_tick != NONE && tick < spot_scan_tick) {
        spot_scanned = false;
        memset(spot_live, 0, sizeof(spot_live));
        memset(spot_respawn_sec, 0, sizeof(spot_respawn_sec));
        for (int &rt : spot_respawn_tick)
            rt = NONE;
    }
    spot_scan_tick = tick;
    int limit = spots < 64 ? spots : 64;
    bool now_live[64] = {};
    short now_sec[64] = {};
    c_object_iterator<object_datum> objects;
    objects.begin((1 << _object_type_weapon) | (1 << _object_type_equipment), 0);
    while (objects.next()) {
        auto *o = objects.get_datum();
        if (o->parent_object_index != NONE)
            continue;
        short rsec = 0;
        if (o->object_type == _object_type_weapon) {
            const auto *w = weapon_info(objects.get_index());
            if (!usable_weapon(objects.get_index(), w) || pickup_value(w) < 5)
                continue;
            int rtype = h3bots::weapon_reporting_type(w);
            rsec = (rtype == _damage_reporting_type_rocket_launcher ||
                    rtype == _damage_reporting_type_spartan_laser)
                       ? 180
                       : 120;
        } else if (equipment_definition_get_type(o->definition_index, 0) == 1) {
            rsec = 120; // Overshield / Active Camo
        } else {
            continue;
        }
        bot_point at = point(o->position);
        for (int i = 0; i < limit; ++i) {
            bot_point sp;
            int skind = 0;
            if (!bot_nav_spot(i, &sp, &skind) || skind != bot_spot_power)
                continue;
            if (fabsf(at.z - sp.z) < 1.3f && distance(at, sp) < 2.8f) {
                now_live[i] = true;
                now_sec[i] = rsec;
            }
        }
    }
    int tps = game_time_globals ? game_time_globals->ticks_per_second : 30;
    for (int i = 0; i < limit; ++i) {
        if (now_live[i]) {
            spot_live[i] = true;
            spot_respawn_sec[i] = now_sec[i];
            spot_respawn_tick[i] = NONE;
        } else {
            if (spot_scanned && spot_live[i]) {
                int rsec = spot_respawn_sec[i] > 0 ? spot_respawn_sec[i] : 120;
                spot_respawn_tick[i] = tick + rsec * tps;
            }
            spot_live[i] = false;
        }
    }
    spot_scanned = true;
}

bool choose_tactical_roam(Brain &b, const unit_datum &unit, const h3bots::WeaponProfile &wp, bot_point here,
                          int tick, float dt, bot_point &goal_out) {
    // 1. Check shared Squad Callouts: collapse on weak/spotted enemies from a pinch/flank angle!
    SquadCallout callout;
    if (game_engine_has_teams() && find_callout(b.stats.team, b.stats.slot, here, tick, dt, callout)) {
        goal_out = callout.feet;
        const auto &spotter = brains[callout.spotter_slot].stats.position;
        float sx = callout.feet.x - spotter.x, sy = callout.feet.y - spotter.y;
        float slen = sqrtf(sx * sx + sy * sy);
        if (slen > 1.5f && distance(here, callout.feet) > 6.f) {
            // Offset +/- 4.2m perpendicular to spotter's lane so teammates pinch from a second angle!
            float side = (b.stats.slot & 1) ? 4.2f : -4.2f;
            bot_point flanked = {goal_out.x + (-sy / slen) * side, goal_out.y + (sx / slen) * side, goal_out.z};
            bot_point proj = {};
            if (bot_nav_project(flanked, 0.f, &proj))
                goal_out = proj;
        }
        return true;
    }
    // 2. Rotate through Navmesh Power-Weapon / Powerup / High-Ground Vantage spots with MLG spawn timing!
    int spots = bot_nav_spot_count();
    if (spots > 0) {
        update_power_spot_timers(tick);
        bool has_prec = false;
        int max_val = 0;
        for (int s = 0; s < 2; ++s) {
            long cid = unit.unit.weapon_object_indices[s];
            const auto *cw = weapon_info(cid);
            if (usable_weapon(cid, cw)) {
                int v = pickup_value(cw);
                if (v > max_val)
                    max_val = v;
                has_prec |= weapon_profile(cw).precision();
            }
        }
        auto arch = brain_archetype(b);
        auto *tm = team_mind_for(b.stats.team);
        int team_bucket = (unsigned)b.stats.team < 8 ? b.stats.team : (b.stats.slot & 7);
        bool wants_vantage = wp.precision() || wp.kind == WeaponKind::laser || arch == h3bots::Archetype::anchor;
        bot_point map_c = {};
        bool has_map_c = get_map_center(map_c);
        int best_idx = -1;
        float best_score = -1.f;
        int limit = spots < 64 ? spots : 64;
        unsigned jitter = random_choice(b);
        for (int i = 0; i < limit; ++i) {
            bot_point sp;
            int skind = 0;
            if (!bot_nav_spot(i, &sp, &skind))
                continue;
            float d = distance(here, sp);
            if (d < 3.5f) {
                spot_claimed_until[team_bucket][i] = tick + 150;
                if (b.claimed_spot == i)
                    b.claimed_spot = -1;
                continue;
            }
            if (tm) {
                if (!tm->can_claim_spot(i, b.stats.slot, d, tick, sp))
                    continue;
            } else if (b.claimed_spot != i && tick < spot_claimed_until[team_bucket][i]) {
                continue;
            }
            float base = 0.f;
            if (skind == bot_spot_power) {
                float rem_sec = -1.f;
                if (spot_scanned) {
                    if (spot_live[i])
                        rem_sec = 0.f;
                    else if (spot_respawn_tick[i] != NONE)
                        rem_sec = tick <= spot_respawn_tick[i] + 180
                                      ? MAX(0.f, (spot_respawn_tick[i] - tick) * dt)
                                      : 45.f;
                    else
                        rem_sec = 45.f;
                }
                base = h3bots::power_spot_score(max_val, spot_live[i], rem_sec);
            } else if (skind == bot_spot_tactical)
                base = !has_prec ? 30.f : (unit.unit.equipment_object_index == NONE ? 18.f : 8.f);
            else if (skind == bot_spot_vantage)
                base = wants_vantage ? 28.f : 11.f;
            // Honest battlefront & map-side awareness (zero wallhack):
            // 1) Gravitate toward recent team X-markers, callouts, spotted armor, and audible gunfire.
            // 2) In team games, push across midfield away from our own team's spawn anchor toward the enemy side.
            float act_bonus = audible_action_attraction(here, sp, tick) * 10.f;
            if (tm)
                act_bonus += tm->action_attraction(sp, tick) * 12.f;
            float front_bonus = 0.f;
            if (tm && has_map_c) {
                float fb = tm->frontline_bias(sp, map_c);
                float push_weight = act_bonus < 1.f ? 16.f : 10.f;
                front_bonus = fb * push_weight;
                if (fb < -0.25f && !(skind == bot_spot_power && spot_live[i]))
                    front_bonus -= 5.f; // don't linger in our own quiet back-spawn
            }
            float noise = 1.f + ((jitter + i * 37u) % 25) * .01f;
            float raw = base + act_bonus + front_bonus;
            if (raw < 2.f)
                raw = 2.f;
            float score = (raw * noise) / (1.f + d * .045f);
            if (b.claimed_spot == i)
                score *= 1.15f; // sticky destination continuity
            if (tm)
                score -= tm->danger_penalty(sp, tick) * 14.f + tm->crowd_penalty(b.stats.slot, sp) * 10.f;
            if (score > best_score) {
                best_score = score;
                best_idx = i;
                goal_out = sp;
            }
        }
        if (best_idx >= 0) {
            b.claimed_spot = best_idx;
            if (tm)
                tm->claim_spot(best_idx, b.stats.slot, distance(here, goal_out), tick, goal_out, 120);
            else
                spot_claimed_until[team_bucket][best_idx] = tick + 120;
            return true;
        }
    }
    return bot_nav_roam_from(here, random_choice(b), &goal_out);
}

// Purposeful multi-stop vehicle battle plan ("I want to go there, and then there" /
// "Tear it up in this Warthog and hunt the battlefront") with pre-verified vehicle clearance
// confirming the vehicle physically fits every leg before committing to drive it.
bool choose_vehicle_battle_goal(Brain &b, long parent, long unit_id, const h3bots::TeamMind *tm_self,
                                h3bots::VehicleArchetype arch, bool crewed, bool flying, float nav_width,
                                float hull_hw, bot_point here, float veh_yaw, int tick, bot_point &goal_out) {
    auto plan_kind = h3bots::choose_vehicle_plan_kind(arch, crewed, flying);
    const float adv_r = flying ? 18.f : (plan_kind == h3bots::VehiclePlanKind::armor_overwatch ? 8.5f : 11.f);
    bool need_build = b.vehicle_tour.stop_count <= 0 || b.vehicle_tour.kind != plan_kind ||
                      (tick - b.vehicle_tour.built_tick) > 1200;
    if (!need_build) {
        h3bots::advance_vehicle_tour(b.vehicle_tour, here, adv_r);
        if (h3bots::current_tour_stop(b.vehicle_tour, goal_out))
            return true;
    }

    // Gather honest battlefront focus (spotted armor, recent team hotzone, or opposite side of map).
    bot_point focus_pos = {};
    bool has_focus = false;
    bot_point map_c = {};
    if (tm_self && tm_self->find_vehicle_threat(here, tick, focus_pos)) {
        has_focus = true;
    } else if (tm_self && tm_self->hottest_action_zone(here, tick, focus_pos)) {
        has_focus = true;
    } else if (tm_self && get_map_center(map_c) && tm_self->has_spawn_anchor(focus_pos)) {
        focus_pos = tm_self->opposing_side_target(map_c);
        has_focus = true;
    }

    bot_point cands[64];
    int n_cands = 0;
    int vspots = bot_nav_vehicle_spot_count();
    for (int i = 0; i < vspots && n_cands < 64; ++i) {
        bot_point sp = {};
        if (bot_nav_vehicle_spot(i, &sp))
            cands[n_cands++] = sp;
    }
    if (flying && n_cands < 6) {
        int tspots = bot_nav_spot_count();
        for (int i = 0; i < tspots && n_cands < 64; ++i) {
            bot_point sp = {};
            int sk = 0;
            if (bot_nav_spot(i, &sp, &sk))
                cands[n_cands++] = sp;
        }
    }
    if (n_cands <= 0)
        return bot_nav_vehicle_roam(random_choice(b), &goal_out);

    auto leg_valid = [&](bot_point from, bot_point to) -> bool {
        if (flying)
            return true;
        bot_waypoint tmp[64];
        int cnt = bot_nav_route(from, to, nav_width, tmp, 64);
        if (cnt < 2)
            return false;
        return audit_vehicle_route(tmp, cnt, hull_hw, parent, unit_id, false);
    };

    if (h3bots::build_vehicle_tour(b.vehicle_tour, plan_kind, here, veh_yaw, cands, n_cands, focus_pos, has_focus,
                                   tick, random_choice(b), leg_valid) &&
        h3bots::current_tour_stop(b.vehicle_tour, goal_out)) {
        return true;
    }
    return bot_nav_vehicle_roam(random_choice(b), &goal_out);
}

int count_vehicle_riders(long vehicle, long ignore_unit, bool *has_side_passenger = nullptr) {
    int riders = 0;
    if (has_side_passenger)
        *has_side_passenger = false;
    c_multi_unit_passenger_iterator it;
    it.begin(vehicle);
    while (it.next()) {
        if (it.m_passenger_index == ignore_unit)
            continue;
        const auto *u = (const unit_datum *)bot_get_object_datum(it.m_passenger_index);
        if (!u || u->object.body_vitality <= 0)
            continue;
        auto *seat = unit_get_current_seat(it.m_passenger_index);
        if (seat && seat->test_flag(_unit_seat_boarding_seat_bit))
            continue;
        ++riders;
        if (has_side_passenger && seat && !seat->test_flag(_unit_seat_driver_bit) &&
            !seat->test_flag(_unit_seat_gunner_bit))
            *has_side_passenger = true;
    }
    return riders;
}

bool ally_on_foot_near(const player_datum &me, bot_point target, float radius) {
    s_data_iterator it;
    data_iterator_begin(&it, tls_player_data());
    while (auto *ally = (player_datum *)data_iterator_next(&it)) {
        if (ally == &me || ally->unit_index == NONE || (ally->flags & 2) || !players_are_allies(me, *ally))
            continue;
        const auto *u = (const unit_datum *)bot_get_object_datum(ally->unit_index);
        if (!u || u->object.body_vitality <= 0 || u->unit.parent_seat_index != NONE)
            continue;
        if (distance(origin(ally->unit_index), target) < radius)
            return true;
    }
    return false;
}

// ============================================================================
// Clean 4-Stage Bot Architecture Helpers
//   Stage 1: RTS Commander order intake (apply_commander_muster_interest)
//   Stage 2: Soldier tactical intent (survival, combat, objective, pickups)
//   Stage 3: Locomotion & steering (Pure-Pursuit, Ground MPC, Air 3D Avoidance)
//   Stage 4: Actuators (Vehicle driving controls, infantry combat & triggers)
// ============================================================================

// Stage 1: Translate an RTS Commander muster order into a committed vehicle/weapon interest.
void apply_commander_muster_interest(Brain &b, const player_datum &me, bot_point here,
                                     const h3bots::TeamMind::CommanderOrder &cmd_order, int tick,
                                     bot_point &pickup) {
    if (cmd_order.kind == h3bots::TeamMind::MissionKind::warthog_flag_run &&
        cmd_order.phase == h3bots::TeamMind::MissionPhase::muster &&
        cmd_order.target_object != NONE && bot_get_object_datum(cmd_order.target_object) &&
        !is_avoided(b, cmd_order.target_object, tick)) {
        best_seat(cmd_order.target_object, me, here, pickup, b.seat_marker, b.interest, b.desired_seat,
                  b.entry_attempt, true, b.approaching_transport, b.stats.slot, tick);
        if (b.interest != NONE) {
            b.interest_goal = pickup;
            b.interest_commit_until = tick + 150;
        }
    } else if (cmd_order.kind == h3bots::TeamMind::MissionKind::vehicle_control &&
               cmd_order.phase == h3bots::TeamMind::MissionPhase::muster &&
               cmd_order.target_object != NONE && bot_get_object_datum(cmd_order.target_object) &&
               !is_avoided(b, cmd_order.target_object, tick)) {
        best_seat(cmd_order.target_object, me, here, pickup, b.seat_marker, b.interest, b.desired_seat,
                  b.entry_attempt, false, b.approaching_transport, b.stats.slot, tick);
        if (b.interest != NONE) {
            b.interest_goal = pickup;
            b.interest_commit_until = tick + 150;
        }
    } else if (cmd_order.kind == h3bots::TeamMind::MissionKind::anti_vehicle_hunt &&
               cmd_order.phase == h3bots::TeamMind::MissionPhase::muster &&
               cmd_order.secondary_object != NONE && !is_avoided(b, cmd_order.secondary_object, tick)) {
        const auto *io = bot_get_object_datum(cmd_order.secondary_object);
        if (io && io->parent_object_index == NONE) {
            b.interest = cmd_order.secondary_object;
            b.desired_seat = NONE;
            pickup = point(io->position);
            b.interest_goal = pickup;
            b.interest_commit_until = tick + 150;
        }
    } else if (cmd_order.kind == h3bots::TeamMind::MissionKind::power_weapon_secure &&
               cmd_order.phase == h3bots::TeamMind::MissionPhase::muster &&
               cmd_order.target_object != NONE && !is_avoided(b, cmd_order.target_object, tick)) {
        const auto *io = bot_get_object_datum(cmd_order.target_object);
        if (io && io->parent_object_index == NONE) {
            b.interest = cmd_order.target_object;
            b.desired_seat = NONE;
            pickup = point(io->position);
            b.interest_goal = pickup;
            b.interest_commit_until = tick + 120;
        }
    }
}

// Stage 3A: Layer-2 Pure-Pursuit racing-line follower for ground vehicles.
void compute_vehicle_pure_pursuit(Brain &b, long parent, long unit_index, bool crew_driver, bot_point here,
                                  bot_point &step, float &turn_ahead) {
    const auto *vo = bot_get_object_datum(parent);
    bot_point vpos = vo ? point(vo->position) : here;
    float vspeed = vo ? sqrtf(vo->linear_velocity.i * vo->linear_velocity.i +
                              vo->linear_velocity.j * vo->linear_velocity.j)
                      : 0.f;
    bool is_tank = vo && h3bots::heavy_tank(parent, *vo);
    const auto vk = h3bots::vehicle_kinematics(b.stats.vehicle_type, is_tank, b.vehicle_has_gunner_seat);
    while (b.waypoint + 1 < b.count && b.route[b.waypoint].link_kind < 0) {
        bot_point wp = b.route[b.waypoint].position;
        bot_point nxt = b.route[b.waypoint + 1].position;
        float sx = nxt.x - wp.x, sy = nxt.y - wp.y;
        float slen2 = sx * sx + sy * sy;
        float dx = vpos.x - wp.x, dy = vpos.y - wp.y;
        bool close_enough = (dx * dx + dy * dy) < (3.4f * 3.4f);
        bool past_segment = slen2 > 0.25f && (dx * sx + dy * sy) >= slen2;
        if (close_enough || past_segment)
            ++b.waypoint;
        else
            break;
    }
    bool agile_light = vk.nav_corridor_width < 1.60f;
    float lookahead = agile_light ? (5.8f + vspeed * 0.65f) : (8.5f + vspeed * 1.05f);
    float max_la = agile_light ? 12.5f : 18.5f;
    if (lookahead > max_la)
        lookahead = max_la;
    bot_point v_eye = {vpos.x, vpos.y, vpos.z + 0.45f};
    bot_point prev_p = vpos;
    float accum = 0.f;
    bool found_la = false;
    int la_wi = b.waypoint;
    for (int wi = b.waypoint; wi < b.count; ++wi) {
        if (b.route[wi].link_kind >= 0)
            break;
        bot_point cur_p = b.route[wi].position;
        float seg = distance(prev_p, cur_p);
        bot_point cand = cur_p;
        bool reached_la = false;
        if (accum + seg >= lookahead && seg > 0.1f) {
            float t = (lookahead - accum) / seg;
            if (t < 0.f)
                t = 0.f;
            if (t > 1.f)
                t = 1.f;
            cand = {prev_p.x + (cur_p.x - prev_p.x) * t, prev_p.y + (cur_p.y - prev_p.y) * t,
                    prev_p.z + (cur_p.z - prev_p.z) * t};
            reached_la = true;
        }
        // Visibility guard: NEVER cut a corner through a rock, boulder, or wall!
        // Check raw clearance beyond 4.5 WU so sloped boulders (like Sandtrap's Banshee rock) always stop
        // corner-cutting without collapsing short lookahead on gentle Valhalla hills.
        if (wi > b.waypoint && distance(vpos, cand) > 3.5f) {
            bot_point c_eye = {cand.x, cand.y, cand.z + 0.45f};
            if (clearance(v_eye, c_eye, parent, unit_index) < 0.96f)
                break;
        }
        step = cand;
        la_wi = wi;
        if (reached_la) {
            found_la = true;
            break;
        }
        accum += seg;
        prev_p = cur_p;
    }
    if (found_la && la_wi + 1 < b.count) {
        bot_point far_p = b.route[la_wi + 1].position;
        for (int wi = la_wi + 1; wi < b.count; ++wi) {
            if (b.route[wi].link_kind >= 0)
                break;
            far_p = b.route[wi].position;
            if (distance(step, far_p) >= 6.0f)
                break;
        }
        if (distance(step, far_p) > 1.5f) {
            float h1 = atan2f(step.y - vpos.y, step.x - vpos.x);
            float h2 = atan2f(far_p.y - step.y, far_p.x - step.x);
            turn_ahead = fabsf(h3bots::angle(h2 - h1));
        }
    }
}

struct GroundDrivePlan {
    float nose_clear;
    float vspeed;
    float veh_yaw;
    bool mpc_active;
    h3bots::VehicleDriverOutput mpc_out;
};

// Stage 3B: Layer-3 Ground Vehicle Locomotion (Predictive MPC for wheeled/Ghost, hysteretic avoidance for tanks).
GroundDrivePlan compute_ground_vehicle_steering(Brain &b, const player_datum &me, long parent, bot_point here,
                                                bot_point step, float turn_ahead, bool crew_driver,
                                                bool aiming_at_enemy, const h3bots::VehicleCombatProfile &vc,
                                                int tick, float &heading, float &desired) {
    GroundDrivePlan plan = {1.f, 0.f, heading, false, {}};
    const auto *veh_obj = bot_get_object_datum(parent);
    bot_point vcenter = veh_obj ? point(veh_obj->position) : here;
    float vx = veh_obj ? veh_obj->linear_velocity.i : 0.f;
    float vy = veh_obj ? veh_obj->linear_velocity.j : 0.f;
    float vspeed = sqrtf(vx * vx + vy * vy);
    plan.vspeed = vspeed;
    float br = veh_obj ? veh_obj->bounding_radius : 1.5f;
    float raw_slope = veh_obj ? veh_obj->forward.k : 0.f;
    float veh_yaw = veh_obj ? atan2f(veh_obj->forward.j, veh_obj->forward.i) : heading;
    plan.veh_yaw = veh_yaw;

    const auto &s = b.stats;
    bool is_tank = veh_obj && h3bots::heavy_tank(parent, *veh_obj);
    const auto vk = h3bots::vehicle_kinematics(s.vehicle_type, is_tank, b.vehicle_has_gunner_seat);
    bool is_ghost = s.vehicle_type == _vehicle_type_alien_scout && !b.vehicle_has_gunner_seat &&
                    vc.archetype == h3bots::VehicleArchetype::ghost;
    bool use_wheeled_mpc = !campaign &&
                           (s.vehicle_type == _vehicle_type_human_jeep || s.vehicle_type == _vehicle_type_chopper ||
                            (s.vehicle_type == _vehicle_type_alien_scout && (b.vehicle_has_gunner_seat || is_ghost))) &&
                           br < 3.8f && tick >= b.reverse_until && tick >= b.escape_until;
    if (use_wheeled_mpc) {
        h3bots::VehicleDriverInput din = {};
        din.pos = vcenter;
        din.vx = vx;
        din.vy = vy;
        din.veh_yaw = veh_yaw;
        din.raw_slope = raw_slope;
        din.bounding_radius = br;
        din.corridor_half_width = vk.hull_half_width;
        din.target = step;
        din.target_heading = heading;
        din.turn_ahead = turn_ahead;
        din.prev_steer = b.drive_steer;
        din.max_yaw_rate = vk.max_yaw_rate;
        din.grip = vk.grip;
        din.target_speed = vk.cruise_speed;
        din.obstacle_count = 0;
        din.recklessness = b.vehicle_tour.reckless ? 0.85f : 0.25f;
        {
            c_object_iterator<object_datum> vobs;
            vobs.begin(1 << _object_type_vehicle, 0);
            while (vobs.next() && din.obstacle_count < 8) {
                long oid = vobs.get_index();
                if (oid == parent)
                    continue;
                const auto *vo = vobs.get_datum();
                if (!vo || vo->parent_object_index != NONE || vo->bounding_radius >= 3.8f)
                    continue;
                float dx = vo->position.x - vcenter.x, dy = vo->position.y - vcenter.y;
                if (dx * dx + dy * dy > 16.f * 16.f)
                    continue;
                auto &ob = din.obstacles[din.obstacle_count++];
                ob.x = vo->position.x;
                ob.y = vo->position.y;
                ob.vx = vo->linear_velocity.i;
                ob.vy = vo->linear_velocity.j;
                ob.radius = vo->bounding_radius * 0.70f + 0.25f;
            }
        }
        auto chord_clear = [&](bot_point pa, bot_point &pb, float seg_yaw, float hw) {
            // Conform each rollout step to real 3D terrain. Distinguish fun Halo hill-crest
            // ramp jumps (solid drivable landing surface below) from genuine cliffs/voids!
            real_point3d gstart = {pb.x, pb.y, pa.z + 0.55f};
            real_vector3d gdown = {0.f, 0.f, -2.55f};
            collision_result ghit;
            bool hit_ground =
                collision_test_vector(k_biped_ground_collision_flags, false, &gstart, &gdown, parent,
                                      me.unit_index, NONE, &ghit) &&
                ghit.plane.n.k >= 0.58f;
            float crest_scale = 1.f;
            if (hit_ground) {
                pb.z = ghit.point.z + 0.45f;
            } else if (vspeed > 4.0f) {
                // Fast hill crest / dune jump check: look deeper for a drivable landing surface!
                real_vector3d deep_down = {0.f, 0.f, -6.2f};
                collision_result lhit;
                if (collision_test_vector(k_biped_ground_collision_flags, false, &gstart, &deep_down, parent,
                                          me.unit_index, NONE, &lhit) &&
                    lhit.plane.n.k >= 0.56f) {
                    pb.z = pa.z - 0.12f;
                    crest_scale = 0.96f;
                } else {
                    return 0.20f; // Real cliff/void!
                }
            } else {
                return 0.20f;
            }
            return vehicle_swept_clearance(pa, pb, seg_yaw, hw, parent, me.unit_index) * crest_scale;
        };
        plan.mpc_out = h3bots::plan_vehicle_arc(din, chord_clear);
        b.drive_steer = plan.mpc_out.steer;
        plan.mpc_active = true;
        plan.nose_clear = plan.mpc_out.best_hit_time / 1.60f;
        if (plan.mpc_out.need_reverse) {
            b.reverse_until = tick + 44;
            b.reverse_steer = plan.mpc_out.reverse_steer;
            b.drive_steer = 0.f;
            desired = veh_yaw - (float)b.reverse_steer * 0.95f;
            heading = desired;
            plan.mpc_active = false;
        } else {
            heading = plan.mpc_out.desired_yaw;
            if (!aiming_at_enemy || (vk.nose_aimed_guns && plan.mpc_out.best_hit_time < 0.55f))
                desired = plan.mpc_out.desired_yaw;
        }
        return plan;
    }

    // Fallback hysteretic avoidance for heavy tanks (Wraith/Scorpion), Elephants, and active reverse arcs.
    float look = h3bots::limit(5.0f + vspeed * 0.50f, 10.5f);
    float half_w = h3bots::limit(br * 0.65f, 2.25f);
    if (half_w < 0.55f)
        half_w = 0.55f;
    float slope_z = raw_slope + 0.05f;
    if (slope_z < -0.15f)
        slope_z = -0.15f;
    if (slope_z > 0.35f)
        slope_z = 0.35f;
    float low_slope = raw_slope + 0.02f;
    if (low_slope < -0.15f)
        low_slope = -0.15f;
    if (low_slope > 0.30f)
        low_slope = 0.30f;
    float low_dist = h3bots::limit(br + 1.8f, look);
    bot_point bumper = {vcenter.x, vcenter.y, vcenter.z + 0.35f};
    bot_point chassis = {vcenter.x, vcenter.y, vcenter.z + 0.18f};
    auto lane_clear = [&](float ang, float dist) {
        float ca = cosf(ang), sa = sinf(ang);
        float dz = dist * slope_z;
        float lx = -sa * half_w, ly = ca * half_w;
        bot_point c_end = {bumper.x + dist * ca, bumper.y + dist * sa, bumper.z + dz};
        float c0 = vehicle_wall_clearance(bumper, c_end, parent, me.unit_index);
        bot_point l_start = {bumper.x + lx, bumper.y + ly, bumper.z};
        bot_point l_end = {l_start.x + dist * ca, l_start.y + dist * sa, bumper.z + dz};
        bot_point r_start = {bumper.x - lx, bumper.y - ly, bumper.z};
        bot_point r_end = {r_start.x + dist * ca, r_start.y + dist * sa, bumper.z + dz};
        float c1 = vehicle_wall_clearance(l_start, l_end, parent, me.unit_index);
        float c2 = vehicle_wall_clearance(r_start, r_end, parent, me.unit_index);
        float best_c = c0 < c1 ? (c0 < c2 ? c0 : c2) : (c1 < c2 ? c1 : c2);
        float ld = dist < low_dist ? dist : low_dist;
        bot_point low_end = {chassis.x + ld * ca, chassis.y + ld * sa, chassis.z + ld * low_slope};
        float c_low = vehicle_wall_clearance(chassis, low_end, parent, me.unit_index);
        if (c_low < 0.65f) {
            float scaled = c_low * (ld / dist);
            if (scaled < best_c)
                best_c = scaled;
        }
        return best_c;
    };
    float nose_look = h3bots::limit(br + 2.6f + vspeed * 0.35f, 9.5f);
    float front_clear = lane_clear(heading, look);
    float nose_clear = lane_clear(veh_yaw, nose_look);
    plan.nose_clear = nose_clear;
    float target_avoid_off = 0.f;
    if (front_clear < .72f || nose_clear < .58f) {
        float base_ang = (nose_clear < front_clear - 0.12f) ? veh_yaw : heading;
        float best_score = (nose_clear < front_clear - 0.12f) ? nose_clear : front_clear;
        float best_off = 0.f;
        float left_open = 0.f, right_open = 0.f;
        const float probe_angles[] = {.36f, -.36f, .72f, -.72f, 1.12f, -1.12f};
        for (float delta : probe_angles) {
            float angle = base_ang + delta;
            float open = lane_clear(angle, look);
            if (delta > 0.f)
                left_open += open;
            else
                right_open += open;
            float side_bonus =
                (tick < b.drive_avoid_until && ((delta > 0.f && b.drive_avoid_side > 0) ||
                                                (delta < 0.f && b.drive_avoid_side < 0)))
                    ? 0.16f
                    : 0.f;
            float score = open + side_bonus - fabsf(delta) * 0.06f;
            if (score > best_score + 0.04f) {
                best_score = score;
                best_off = h3bots::angle(angle - heading);
            }
        }
        if (fabsf(best_off) > 0.08f) {
            target_avoid_off = h3bots::limit(best_off, 1.18f);
            b.drive_avoid_side = target_avoid_off > 0.f ? 1 : -1;
            b.drive_avoid_until = tick + 36;
        }
        if ((best_score < .28f || (nose_clear < .22f && vspeed < 1.8f)) && tick >= b.reverse_until) {
            float rl = lane_clear(veh_yaw + 2.35f, 5.5f);
            float rr = lane_clear(veh_yaw - 2.35f, 5.5f);
            b.reverse_until = tick + (s.vehicle_type == _vehicle_type_alien_scout ? 30 : 48);
            b.reverse_steer = (fabsf(rl - rr) > 0.08f) ? (rl >= rr ? 1 : -1) : (left_open >= right_open ? 1 : -1);
        }
    }
    float slew = fabsf(target_avoid_off) > fabsf(b.drive_avoid_offset) ? 0.14f : 0.07f;
    float diff = target_avoid_off - b.drive_avoid_offset;
    if (diff > slew)
        b.drive_avoid_offset += slew;
    else if (diff < -slew)
        b.drive_avoid_offset -= slew;
    else
        b.drive_avoid_offset = target_avoid_off;
    heading = h3bots::angle(heading + b.drive_avoid_offset);
    if (!aiming_at_enemy)
        desired = heading;
    if (tick < b.reverse_until || tick < b.escape_until) {
        b.drive_avoid_offset = 0.f;
        b.drive_steer = 0.f;
        desired = veh_yaw - (float)b.reverse_steer * 0.95f;
        heading = desired;
    }
    return plan;
}

// Stage 3C: Layer-3 3D Flying Vehicle Obstacle Avoidance & Air-Ace Pull-Ups (Banshee & Hornet).
float compute_flying_vehicle_avoidance(const Brain &b, const player_datum &me, long parent, bot_point here,
                                       bool fight, float enemy_range, player_action &a,
                                       float &desired, float &pitch, bool &jump) {
    const auto *veh_obj = bot_get_object_datum(parent);
    const bool is_vtol = b.stats.vehicle_type == _vehicle_type_vtol;
    bot_point center = veh_obj ? point(veh_obj->bounding_center) : bot_point{here.x, here.y, here.z + 1.0f};
    float vx = veh_obj ? veh_obj->linear_velocity.i : 0.f;
    float vy = veh_obj ? veh_obj->linear_velocity.j : 0.f;
    float vz = veh_obj ? veh_obj->linear_velocity.k : 0.f;
    float speed = sqrtf(vx * vx + vy * vy + vz * vz);
    float fly_yaw = speed > 2.5f ? atan2f(vy, vx) : b.yaw;
    float look = is_vtol ? h3bots::limit(7.5f + speed * 0.9f, 14.5f) : h3bots::limit(10.0f + speed * 1.15f, 18.5f);
    float wing = is_vtol ? 1.75f : 1.55f;

    auto ray3d = [&](float yaw_off, float pitch_ang, float dist, float lateral_off) {
        float ay = fly_yaw + yaw_off;
        float cp = cosf(pitch_ang), sp = sinf(pitch_ang);
        float ca = cosf(ay), sa = sinf(ay);
        bot_point orig = {center.x - sa * lateral_off, center.y + ca * lateral_off, center.z};
        bot_point dst = {orig.x + dist * cp * ca, orig.y + dist * cp * sa, orig.z + dist * sp};
        return clearance(orig, dst, parent, me.unit_index);
    };

    float cruise_h = is_vtol ? 7.5f : 6.5f;
    bot_point below = {center.x, center.y, center.z - cruise_h};
    bot_point above = {center.x, center.y, center.z + 5.0f};
    float ground_clear = clearance(center, below, parent, me.unit_index);
    float fwd_ground = ray3d(0.f, -0.45f, cruise_h * 1.4f, 0.f);
    float ceil_clear = clearance(center, above, parent, me.unit_index);

    float c_mid = ray3d(0.f, 0.f, look, 0.f);
    float c_lw = ray3d(0.f, 0.f, look * 0.92f, wing);
    float c_rw = ray3d(0.f, 0.f, look * 0.92f, -wing);
    float front_min = c_mid < c_lw ? (c_mid < c_rw ? c_mid : c_rw) : (c_lw < c_rw ? c_lw : c_rw);

    float c_up = ray3d(0.f, 0.48f, look * 0.90f, 0.f);
    float c_up_l = ray3d(0.30f, 0.42f, look * 0.85f, 0.f);
    float c_up_r = ray3d(-0.30f, 0.42f, look * 0.85f, 0.f);
    float up_clear = c_up < c_up_l ? (c_up < c_up_r ? c_up : c_up_r) : (c_up_l < c_up_r ? c_up_l : c_up_r);

    float left_clear = 0.5f * (ray3d(0.42f, 0.08f, look, 0.f) + ray3d(0.88f, 0.12f, look * 0.85f, 0.f));
    float right_clear = 0.5f * (ray3d(-0.42f, 0.08f, look, 0.f) + ray3d(-0.88f, 0.12f, look * 0.85f, 0.f));

    if (!is_vtol && fight && enemy_range < 11.0f) {
        float break_dir = left_clear >= right_clear ? 1.05f : -1.05f;
        desired = fly_yaw + break_dir;
        pitch = ceil_clear > 0.5f ? 0.55f : 0.15f;
    }

    if (is_vtol) {
        if (ground_clear < 0.78f && ceil_clear > 0.50f) {
            a.extra_short |= 1;
            jump = true;
        } else if (ground_clear > 0.99f && ceil_clear < 0.65f) {
            a.extra_short = 2;
        }
    }

    float low_clear = ground_clear < fwd_ground ? ground_clear : fwd_ground;
    if (low_clear < 0.72f) {
        float climb_pitch = 0.32f + (0.72f - low_clear) * 0.55f;
        if (pitch < climb_pitch)
            pitch = climb_pitch;
        a.extra_short |= 1;
        jump = true;
    }

    if (front_min < 0.88f) {
        float urgency = 1.0f - front_min;
        if (up_clear > 0.88f && ceil_clear > 0.60f && front_min > 0.35f) {
            float over_pitch = 0.44f + urgency * 0.32f;
            if (pitch < over_pitch)
                pitch = over_pitch;
            if (is_vtol) {
                a.extra_short |= 1;
                jump = true;
            }
            desired = fly_yaw + (left_clear >= right_clear ? 0.28f : -0.28f);
        } else {
            float side_sign = left_clear >= right_clear ? 1.0f : -1.0f;
            float turn_mag = 0.65f + urgency * 1.15f;
            desired = fly_yaw + side_sign * turn_mag;
            if (ceil_clear > 0.55f && low_clear < 0.85f) {
                float bank_pitch = 0.26f + urgency * 0.30f;
                if (pitch < bank_pitch)
                    pitch = bank_pitch;
                if (is_vtol) {
                    a.extra_short |= 1;
                    jump = true;
                }
            }
        }
    }

    if (!is_vtol && fight && enemy_range < 14.f && ceil_clear > 0.55f && front_min >= 0.65f) {
        if (pitch < 0.36f)
            pitch = 0.36f;
        desired = fly_yaw + ((b.stats.slot & 1) ? 0.68f : -0.68f);
    }

    if (ceil_clear < 0.50f) {
        if (pitch > -0.22f)
            pitch = -0.22f;
        a.extra_short = 2;
        jump = false;
    }
    return ground_clear;
}

// Stage 4A: Vehicle Driving Actuators (throttle, steering, boost-ram, evades, circle-strafe, artillery).
void apply_vehicle_driving_controls(Brain &b, const h3bots::TeamMind *tm_self, long parent, bot_point here,
                                    bot_point eye, bool flying, bool crew_driver, bool fight,
                                    const bot_contact &enemy, bool enemy_is_platform,
                                    const h3bots::VehicleCombatProfile &vc, const GroundDrivePlan &gdp,
                                    float fly_ground_clear, float target_yaw, float relative, int tick,
                                    player_action &a) {
    bool waiting_human = false;
    if (tm_self && !flying && (crew_driver || has_free_passenger_seat(parent)) &&
        tm_self->human_approaching_vehicle(here)) {
        if (!b.human_wait_since)
            b.human_wait_since = tick;
        if (tick - b.human_wait_since < 120)
            waiting_human = true;
    } else {
        b.human_wait_since = 0;
    }
    const auto *veh_o = bot_get_object_datum(parent);
    float veh_hp = veh_o ? veh_o->body_vitality : 1.f;
    bool veh_taking_fire = veh_o && (veh_o->shield_damage + veh_o->body_damage > .04f || veh_o->body_vitality < .65f);
    bool driving_platform = veh_o && veh_o->bounding_radius >= 3.8f;
    bool enemy_light_veh = enemy.vehicle != NONE && !enemy.tank && !enemy_is_platform;

    if (waiting_human) {
        a.move.x = 0.f;
        a.move.y = 0.f;
        if (b.stats.vehicle_type == _vehicle_type_human_jeep && ((tick - b.human_wait_since) % 45) < 4)
            a.secondary = 1.f;
    } else if (!flying && (tick < b.reverse_until || tick < b.escape_until)) {
        a.move.x = -1.f;
        a.move.y = (float)b.reverse_steer * .75f;
    } else if (flying && h3bots::should_banshee_evade(vc.archetype, veh_taking_fire, veh_hp, tick,
                                                      b.banshee_trick_tick)) {
        a.flags |= (1u << 1);
        a.move.x = 0.85f;
        a.move.y = (b.stats.slot & 1) ? 1.f : -1.f;
        b.banshee_trick_tick = tick;
    } else if (flying && h3bots::should_hornet_circle_strafe(vc.archetype, fight, enemy.range) && !b.stats.objective) {
        a.move.x = enemy.range > 25.f ? 0.50f : (enemy.range < 14.f ? -0.45f : 0.12f);
        a.move.y = b.strafe_dir * 0.85f;
    } else if (!flying && fight && h3bots::should_tank_reverse(vc, enemy.range)) {
        a.move.x = -.90f;
        a.move.y = b.strafe_dir * .45f;
        if (h3bots::should_wraith_boost_escape(vc.archetype, fight, enemy.range, veh_hp)) {
            a.secondary = 1.f;
            a.flags |= (1u << 11) | (1u << 19);
        }
    } else if (!flying && fight && vc.use_ballistic_arc && enemy.range >= vc.engage_min &&
               enemy.range <= vc.engage_max && !b.stats.objective &&
               ((tick - b.last_fired) < 90 || clearance(eye, enemy.target, parent, enemy.unit) > 0.70f)) {
        a.move.x = enemy.range > vc.engage_ideal + 4.f ? .45f : .12f;
        a.move.y = b.strafe_dir * .55f;
    } else if (driving_platform) {
        float turn_err = fabsf(h3bots::angle(b.yaw + relative - gdp.veh_yaw));
        a.move.x = cosf(relative) > -0.10f ? (turn_err > 1.25f ? 0.55f : 0.95f) : -0.55f;
        a.move.y = h3bots::limit(sinf(relative) * 0.85f, 0.85f);
    } else if (gdp.mpc_active) {
        bool is_tank = veh_o && h3bots::heavy_tank(parent, *veh_o);
        const auto vk = h3bots::vehicle_kinematics(b.stats.vehicle_type, is_tank, b.vehicle_has_gunner_seat);
        float aim_err = fabsf(h3bots::angle(target_yaw - b.yaw));
        bool want_boost =
            h3bots::should_vehicle_boost(vc, fight, enemy.vehicle == NONE, enemy.range, aim_err, veh_hp < .40f,
                                         enemy_light_veh) &&
            gdp.mpc_out.best_hit_time >= 0.70f &&
            (!fight || clearance(eye, enemy.feet, parent, enemy.unit) > .90f);
        if (fight && !b.stats.objective && vk.nose_aimed_guns) {
            auto blended = h3bots::blend_nose_aimed_combat(gdp.mpc_out, target_yaw, enemy.range, vc.engage_ideal,
                                                           vk.hover_strafer, (float)b.strafe_dir, want_boost);
            a.move.x = blended.throttle;
            a.move.y = blended.move_y;
        } else {
            a.move.x = gdp.mpc_out.throttle;
            a.move.y = gdp.mpc_out.move_y;
        }
        if (want_boost) {
            a.move.x = 1.f;
            a.secondary = 1.f;
            a.flags |= (1u << 11) | (1u << 19);
        }
    } else {
        bool hover_strafe = !flying && b.stats.vehicle_type == _vehicle_type_alien_scout;
        float aim_err = fabsf(h3bots::angle(target_yaw - b.yaw));
        bool want_boost =
            !flying &&
            h3bots::should_vehicle_boost(vc, fight, enemy.vehicle == NONE, enemy.range, aim_err, veh_hp < .40f,
                                         enemy_light_veh) &&
            (!fight || clearance(eye, enemy.feet, parent, enemy.unit) > .90f);
        if (!flying && !want_boost && !b.stats.objective &&
            h3bots::should_ghost_circle_strafe(vc.archetype, fight, enemy.range)) {
            a.move.x = enemy.range > 15.f ? 0.45f : (enemy.range < 9.5f ? -0.50f : 0.12f);
            a.move.y = b.strafe_dir * 0.88f;
        } else {
            float turn_sharpness = fabsf(sinf(relative));
            a.move.x = (!flying && cosf(relative) < .25f) ? .45f : (1.0f - .28f * turn_sharpness);
            a.move.y = hover_strafe ? h3bots::limit(relative == 0 ? 0 : sinf(relative) * 1.45f, 1.f)
                                    : h3bots::limit(relative == 0 ? 0 : sinf(relative) * 0.65f, 0.65f);
        }
        if (want_boost) {
            a.move.x = 1.f;
            a.secondary = 1.f;
            a.flags |= (1u << 11) | (1u << 19);
        }
        if (flying && h3bots::should_banshee_boost_climb(vc.archetype, fight, enemy.range, fly_ground_clear,
                                                         tick < b.secondary_until)) {
            a.move.x = 1.f;
            a.secondary = 1.f;
            a.flags |= (1u << 11) | (1u << 19);
        }
    }
}

void think(Brain &b, long player_index, player_datum &me, unit_datum &unit, player_action &a) {
    auto &s = b.stats;
    const int difficulty = b.difficulty;
    auto profile = h3bots::skill(difficulty);
    int tick = game_time_globals->time;
    float dt = game_time_globals->tick_length;
    update_squad_tactics(tick);
    s.role = (int)b.role;
    bot_point here = origin(me.unit_index);
    long parent = unit.unit.parent_seat_index != NONE ? unit.object.parent_object_index : NONE;
    bool fresh = s.unit != me.unit_index || distance(here, s.position) > 5.f;
    bool driving = false, flying = false;
    bool seat_changed = s.vehicle != parent || (parent != NONE && s.seat != unit.unit.parent_seat_index);
    if (parent != NONE) {
        auto type = vehicle_get_type(parent);
        s.vehicle_type = type;
        flying = type == _vehicle_type_alien_fighter || type == _vehicle_type_vtol;
        auto *seat = unit_get_current_seat(me.unit_index);
        driving = seat && seat->test_flag(_unit_seat_driver_bit) && type != _vehicle_type_turret;
        if (s.vehicle != parent)
            ++s.boards;
    } else
        s.vehicle_type = NONE;
    bool left_transport = seat_changed && b.riding_transport;
    if (seat_changed || fresh) {
        b.turret = {NONE, NONE, nullptr};
        b.riding_transport = false;
        b.vehicle_has_gunner_seat = false;
        b.drive_avoid_offset = 0.f;
        b.drive_steer = 0.f;
        b.drive_avoid_side = 0;
        b.drive_avoid_until = 0;
        b.invite_since = NONE;
        b.ferry_wait_since = NONE;
        if (parent != NONE) {
            unit_seat_source seats[64];
            short count = 0;
            unit_get_all_seats_internal(parent, seats, &count, 64, false);
            unit_seat_source turret;
            auto role = vehicle_role(seats, count, turret);
            b.vehicle_has_gunner_seat = (role == h3bots::VehicleRole::crew);
            b.riding_transport = h3bots::transport_only(role, game_engine_has_teams());
            if (driving && role == h3bots::VehicleRole::crew && (campaign || game_engine_has_teams()))
                b.turret = turret;
        }
    }
    bool crew_driver = driving && b.turret.definition;
    bool crewed = crew_driver && bot_get_object_datum(b.turret.unit_index) &&
                  unit_seat_get_occupant(b.turret.unit_index, b.turret.seat_index) != NONE;
    if (parent != NONE && (fresh || seat_changed))
        b.vehicle_entered_tick = tick;
    if (fresh) {
        b.zoom = NONE;
        b.interest_commit_until = 0;
        b.next_scan = b.zoom_until = b.zoom_hold = b.swap_until = b.next_precision = b.pickup_until = tick;
        b.geometry_route = b.cooling = b.taking_cover = b.has_real_cover = b.cover_entered_low = false;
        b.pre_nade_active = b.was_melee_tap = b.was_equip_tap = b.was_jump_tap = b.was_flag_passenger = false;
        b.approaching_transport = false;
        b.desired_swap_slot = -1;
        b.dropped_weapon = NONE;
        b.dropped_until = 0;
        b.last_equipment = unit.unit.equipment_object_index;
        b.last_camo_touch = me.invisibility_time;
        b.prev_my_shields = unit.object.shield_vitality;
        b.strafe_until = tick + 15 + (s.slot % 9);
        b.strafe_dir = (s.slot & 1) ? 1 : -1;
        b.gandhi_until = b.reverse_until = b.pre_nade_cooldown = 0;
        b.glance_until = 0;
        b.next_glance = tick + 30 + (s.slot % 17) * 3;
        b.next_hop = tick + 90 + (s.slot % 11) * 9;
        b.glance_yaw = b.glance_pitch = 0.f;
        b.aim_noise = {};
        b.intent.clear();
        b.damage_cue_yaw = b.damage_cue_pitch = 0.f;
        b.damage_cue_until = 0;
        b.low_shield_ticks = 0;
        b.burst_hold_until = b.burst_gap_until = 0;
        b.dismount_ticks = b.dismount_latch_until = 0;
        b.claimed_spot = -1;
        b.want_dual_wield_pickup = false;
        h3bots::reset_vehicle_tour(b.vehicle_tour);
        b.vehicle_grit_seed = random_choice(b);
        b.yaw = parent == NONE ? atan2f(unit.object.forward.j, unit.object.forward.i)
                               : atan2f(unit.unit.aiming_vector.j, unit.unit.aiming_vector.i);
        b.pitch = asinf(h3bots::limit(unit.unit.aiming_vector.k, 1.f));
        b.yaw_rate = b.pitch_rate = 0;
        b.next_plan = tick;
        b.link = -1;
        b.check_tick = tick + 36;
        b.check_position = here;
        b.still_windows = 0;
        b.interest = NONE;
        b.count = 0;
        s.target = NONE;
        b.last_visible_enemy = NONE;
        b.last_seen_tick = 0;
        b.visible_threats = 0;
        if (campaign) {
            b.escape_until = b.grenade_tick = 0;
            clear_avoids(b);
            b.interact_object = NONE;
        }
        b.close_until = tick;
        b.throw_until = b.noob_combo_until = b.charge_release_until = b.crouch_until = 0;
        b.combo_target = NONE;
        b.next_dip = tick + s.slot % 15;
    } else {
        float travel = distance(here, s.position);
        if (travel < 5) {
            s.distance += travel;
            if (driving && parent == s.vehicle)
                (flying ? s.flown : s.driven) += travel;
        }
    }
    if (seat_changed && (parent != NONE || left_transport)) {
        b.approaching_transport = false;
        b.dismount_ticks = b.dismount_latch_until = 0;
        b.next_plan = tick;
        b.count = 0;
        b.link = -1;
        b.escape_until = 0;
        b.still_windows = 0;
        h3bots::reset_vehicle_tour(b.vehicle_tour);
        b.vehicle_grit_seed = random_choice(b);
        b.vehicle_tour.reckless = ((b.vehicle_grit_seed >> 8) % 100u) < 42u;
    }
    s.unit = me.unit_index;
    s.vehicle = parent;
    s.seat = unit.unit.parent_seat_index;
    s.position = here;
    s.team = me.configuration.host.team;
    real_point3d eye_pos;
    if (campaign && parent == NONE)
        unit_get_camera_position(me.unit_index, &eye_pos);
    else
        unit_get_head_position(me.unit_index, &eye_pos);
    bot_point eye = point(eye_pos);
    long weapon = parent != NONE ? unit_get_active_primary_weapon(parent, nullptr) : NONE;
    if (weapon == NONE)
        weapon = unit_get_active_primary_weapon(me.unit_index, nullptr);
    auto *weapon_datum_ptr = (weapon_datum *)bot_get_object_datum(weapon);
    auto *info = weapon_info(weapon);
    auto wp = weapon_profile(info);
    auto kind = wp.kind;
    auto *seat = parent == NONE ? nullptr : unit_get_current_seat(me.unit_index);
    bool boarding = seat && seat->test_flag(_unit_seat_boarding_seat_bit);
    bool anti_tank = campaign && ((wp.anti_tank() && usable_weapon(weapon, info)) || has_anti_tank(unit));
    bool fight = false, close_contact = false;
    bot_point spacing = {};
    auto enemy =
        campaign ? campaign_bot_enemy(unit, me.unit_index, eye, s.target, wp, anti_tank, spacing)
                 : see_enemy(player_index, me, unit, eye, b, tick, dt, kind, wp.precision(), fight, close_contact);
    if (campaign && enemy.unit != NONE) {
        fight = true;
        close_contact = enemy.range < 15.f;
        b.last_shields = bot_get_object_datum(enemy.unit)->shield_vitality;
    }
    if (!campaign && enemy.tank)
        anti_tank = has_anti_tank(unit);
    if (close_contact)
        b.close_until = tick + (int)ceilf(.75f / dt);
    bool close_combat = tick < b.close_until;
    if (fight && s.target != enemy.unit) {
        b.focus_since = tick;
        const bool already_hunting = tick < b.damage_cue_until || (b.radar_tick > 0 && (tick - b.radar_tick) <= 12);
        const float react_s = already_hunting ? (difficulty >= 3 ? 0.f : profile.reaction * .5f) : profile.reaction;
        b.react_tick = (difficulty >= 4 || react_s <= 0.f) ? tick : tick + (int)ceilf(react_s / dt);
    }
    s.target = enemy.unit;
    if (fight) {
        b.pre_nade_active = false;
        // Count changing opponents in an ongoing fight, including brief breaks in LOS.
        if (enemy.unit != b.last_visible_enemy && (tick - b.last_seen_tick) * dt <= h3bots::sight_grace) {
            const auto *old = bot_get_object_datum(b.last_visible_enemy);
            if (old && old->body_vitality > 0)
                ++s.target_switches;
        }
        if (b.last_visible_enemy != enemy.unit) {
            b.target_velocity = enemy.velocity;
            b.last_aim = enemy.target;
        } else {
            const float vel_alpha = difficulty >= 3 ? .65f : .45f;
            b.target_velocity.i += vel_alpha * (enemy.velocity.i - b.target_velocity.i);
            b.target_velocity.j += vel_alpha * (enemy.velocity.j - b.target_velocity.j);
            b.target_velocity.k += vel_alpha * (enemy.velocity.k - b.target_velocity.k);
        }
        b.last_visible_enemy = enemy.unit;
        b.last_seen = enemy.feet;
        b.last_seen.x += enemy.velocity.i * .35f;
        b.last_seen.y += enemy.velocity.j * .35f;
        b.last_seen_tick = tick;
    }
    if (weapon_datum_ptr) {
        if (!fresh && s.weapon != weapon) {
            b.swap_until = tick + (int)ceilf(1.3f / dt);
            b.zoom = NONE;
            b.cooling = false;
        }
        if (!fresh && s.weapon == weapon && b.last_fired != weapon_datum_ptr->game_time_last_fired)
            ++s.shots;
        if (!fresh && !seat_changed && parent == NONE && s.weapon != NONE && s.weapon != weapon) {
            ++s.swaps;
            if (fight && b.last_shields > .05f &&
                (kind == WeaponKind::plasma_pistol || kind == WeaponKind::ordinary))
                ++b.strip_swaps;
            if (fight && wp.precision() &&
                (b.last_shields <= .01f || (b.combo_target == enemy.unit && tick < b.noob_combo_until)))
                ++b.pop_swaps;
        }
        b.last_fired = weapon_datum_ptr->game_time_last_fired;
    }
    if (!fresh) {
        for (long old : b.inventory) {
            if (old == NONE)
                continue;
            bool kept = false;
            for (long cur : unit.unit.weapon_object_indices)
                kept |= (cur == old);
            if (!kept) {
                b.dropped_weapon = old;
                b.dropped_until = tick + (int)ceilf(8.f / dt);
            }
        }
        for (long id : unit.unit.weapon_object_indices) {
            if (id == NONE)
                continue;
            bool carried = false;
            for (long old : b.inventory)
                carried |= old == id;
            if (!carried) {
                const auto *pw = weapon_info(id);
                if (!pw || !pw->multiplayer_weapon_type) {
                    ++s.pickups;
                    if (pickup_value(pw) >= 4)
                        ++s.power_pickups;
                }
                b.pickup_until = tick + (int)ceilf((campaign ? 6.f : .75f) / dt);
                if (id == b.interest) {
                    b.interest = NONE;
                    b.next_plan = tick;
                }
            }
        }
        if (!campaign) {
            if (unit.unit.equipment_object_index != NONE && unit.unit.equipment_object_index != b.last_equipment) {
                ++s.pickups;
                ++s.powerup_pickups;
                if (unit.unit.equipment_object_index == b.interest)
                    b.interest = NONE;
            }
            if (unit.object.shield_vitality > 1.25f && b.prev_my_shields <= 1.15f) {
                ++s.pickups;
                ++s.powerup_pickups;
                b.interest = NONE;
            }
            if (me.invisibility_time > b.last_camo_touch && me.invisibility_time > 0) {
                ++s.pickups;
                ++s.powerup_pickups;
                b.interest = NONE;
            }
            bool now_flag_passenger = parent != NONE && !driving && unit_carrying_objective(unit);
            if (now_flag_passenger && !b.was_flag_passenger)
                ++s.flag_runs;
            b.was_flag_passenger = now_flag_passenger;
        }
    }
    memcpy(b.inventory, unit.unit.weapon_object_indices, sizeof(b.inventory));
    b.last_equipment = unit.unit.equipment_object_index;
    b.last_camo_touch = me.invisibility_time;
    b.prev_my_shields = unit.object.shield_vitality;

    bool melee_active = action_executing(me.unit_index, _action_melee_player);
    if (melee_active && (fresh || !b.melee_active))
        ++s.melees;
    b.melee_active = melee_active;
    s.weapon = weapon;
    int grenades = 0;
    for (int i = 0; i < 4; ++i)
        grenades += unit.unit.grenade_counts[i];
    if (!fresh && grenades < b.last_grenades)
        s.grenades += b.last_grenades - grenades;
    b.last_grenades = grenades;

    int trigger = info && info->trigger_count ? weapon_datum_ptr->triggers[0].state : 0;
    bool laser_charging = kind == WeaponKind::laser && (trigger == 1 || trigger == 2);
    bool followup = tick < b.noob_combo_until && b.combo_target == enemy.unit;
    bool carrying = !campaign ? unit_carrying_objective(unit) : (info && info->multiplayer_weapon_type != 0);
    int wanted = unit.unit.current_weapon_index;
    if (fight && parent == NONE && info && !carrying && !info->multiplayer_weapon_type && !laser_charging) {
        wanted = combat_weapon(unit, enemy, b, followup, tick);
    } else if (!campaign && !fight && parent == NONE && b.interest != NONE && b.desired_seat == NONE &&
               !laser_charging && !carrying && (!info || !info->multiplayer_weapon_type)) {
        // Pre-select the weaker loadout slot before stepping over a desired weapon swap!
        const auto *io = bot_get_object_datum(b.interest);
        if (io && io->object_type == _object_type_weapon && unit.unit.weapon_object_indices[1] != NONE &&
            distance(here, origin(b.interest)) < 3.4f) {
            int swap_slot = choose_pickup_slot(b.interest, unit, tick, b, nullptr);
            if (swap_slot >= 0)
                wanted = swap_slot;
        }
    } else if (!campaign && !fight && (tick - b.last_seen_tick) * dt > 1.3f && parent == NONE &&
               b.interest == NONE && b.desired_seat == NONE && !laser_charging && !carrying &&
               (!info || !info->multiplayer_weapon_type) &&
               (!weapon_datum_ptr || !info || !info->magazines.count() ||
                weapon_datum_ptr->magazines[0].rounds_loaded > 0)) {
        // Out-of-combat Loadout Maintenance: top off an empty stowed weapon after an emergency mid-fight Y-swap!
        for (int ws = 0; ws < 2; ++ws) {
            if (ws == unit.unit.current_weapon_index)
                continue;
            long wid = unit.unit.weapon_object_indices[ws];
            const auto *wd = (const weapon_datum *)bot_get_object_datum(wid);
            const auto *wi = weapon_info(wid);
            if (wd && wi && !wi->multiplayer_weapon_type && wi->magazines.count() &&
                wd->magazines[0].rounds_loaded == 0 && wd->magazines[0].rounds_inventory > 0) {
                wanted = ws;
                break;
            }
        }
    }
    bool switching = wanted != unit.unit.current_weapon_index;
    bool no_shields = !campaign && (me.traits.m_shield_vitality_traits.m_shield_multiplier == 1 ||
                                    unit.object.maximum_shield_vitality <= .01f);
    float eff_shields = h3bots::effective_vitality(unit.object.shield_vitality, unit.object.body_vitality, no_shields);
    bool enemy_is_platform = !campaign && fight && enemy.vehicle != NONE && is_invincible_platform(enemy.vehicle);
    bool enemy_killable_vehicle = enemy.vehicle != NONE && !enemy_is_platform;
    long shot_vehicle = enemy_is_platform ? NONE : enemy.vehicle;
    bool overcharge = fight && !switching && !followup && parent == NONE && !no_shields &&
                      kind == WeaponKind::plasma_pistol &&
                      h3bots::emp_target(b.last_shields, enemy_killable_vehicle, enemy.range) &&
                      (!campaign || enemy.range <= wp.reach);
    bool charging = overcharge || laser_charging;
    auto *tm_self = team_mind_for(s.team);
    if (unit.object.shield_vitality < .15f)
        ++b.low_shield_ticks;
    else
        b.low_shield_ticks = 0;
    if (tm_self && fight && enemy_killable_vehicle) {
        auto evtype = vehicle_get_type(enemy.vehicle);
        bool ev_air = evtype == _vehicle_type_alien_fighter || evtype == _vehicle_type_vtol;
        tm_self->record_vehicle_threat(enemy.vehicle, enemy.feet, enemy.tank || enemy.heavy || ev_air, tick, ev_air);
    }
    if (tm_self && !campaign && parent != NONE && !driving && fight) {
        long rveh = parent;
        if (const auto *rv = bot_get_object_datum(parent); rv && rv->parent_object_index != NONE)
            rveh = rv->parent_object_index;
        tm_self->record_gunner_target(rveh, enemy.feet, tick);
    }
    float throw_range = distance(eye, b.last_seen);
    bool throw_ready =
        parent == NONE && fight && !enemy_is_platform && !switching && !followup && grenades > 0 && tick >= b.grenade_tick &&
        throw_range > (campaign ? 2.2f : 3.5f) && throw_range < (campaign ? 8.5f : 13.5f) &&
        (b.last_seen.z - eye.z) < 1.8f &&
        h3bots::grenade_target(b.last_shields, enemy_killable_vehicle,
                               enemy.heavy || enemy.shield_jackal || heavy_opponent(enemy.unit),
                               enemy.cluster, charging) &&
        blast_safe(me, eye, b.last_seen, 3.5f) &&
        (!tm_self || !tm_self->friendly_in_blast(s.slot, b.last_seen, 3.8f));

    // Corner Bounce Pre-Nade: finish weak opponents who just ducked around a doorway/pillar!
    if (!campaign && !fight && !throw_ready && tick >= b.throw_until && parent == NONE && !switching &&
        !charging && unit.unit.grenade_counts[0] > 0 && tick >= b.grenade_tick && tick >= b.pre_nade_cooldown &&
        b.last_visible_enemy != NONE && b.last_shields < .68f) {
        float unseen_sec = (tick - b.last_seen_tick) * dt;
        const auto *hidden_victim = bot_get_object_datum(b.last_visible_enemy);
        if (unseen_sec >= .12f && unseen_sec <= 1.45f && hidden_victim && hidden_victim->body_vitality > 0 &&
            find_corner_prenade(me, eye, b.last_seen, me.unit_index, b.pre_nade_aim)) {
            b.pre_nade_active = true;
            throw_ready = true;
        }
    }
    bool backtrack_nade =
        !campaign && parent == NONE && fight && !switching && !followup && tick >= b.grenade_tick &&
        h3bots::should_backtrack_grenade(eff_shields < .45f,
                                         unit.object.shield_damage + unit.object.body_damage >= .08f,
                                         eff_shields, unit.unit.grenade_counts[0], throw_range) &&
        blast_safe(me, eye, b.last_seen, 3.5f) &&
        (!tm_self || !tm_self->friendly_in_blast(s.slot, b.last_seen, 3.8f));
    if (backtrack_nade)
        throw_ready = true;
    if (tick >= b.throw_until && !throw_ready)
        b.pre_nade_active = false;

    bool behind_enemy = false;
    if (!campaign && fight && enemy.vehicle == NONE) {
        const auto *eu = (const unit_datum *)bot_get_object_datum(enemy.unit);
        if (eu) {
            float dot = unit.unit.aiming_vector.i * eu->object.forward.i +
                        unit.unit.aiming_vector.j * eu->object.forward.j;
            behind_enemy = dot > .58f;
        }
    }
    bool melee_weapon = info && info->m_flags.test(_weapon_definition_melee_only);
    bool finisher =
        fight && (!enemy.dangerous_melee || carrying || melee_weapon) && enemy.vehicle == NONE &&
        parent == NONE && enemy.range < 2.4f &&
        (bot_get_object_datum(enemy.unit)->shield_vitality < (campaign ? .35f : .45f) ||
         (!campaign && (behind_enemy || carrying)) || melee_weapon);

    bool jump = false;
    bool plan = tick >= b.next_plan && b.link < 0;
    if (!plan && !campaign && driving && b.link < 0 && b.vehicle_tour.stop_count > 0) {
        const float tour_adv_r =
            flying ? 18.f : (b.vehicle_tour.kind == h3bots::VehiclePlanKind::armor_overwatch ? 8.5f : 11.f);
        if (h3bots::advance_vehicle_tour(b.vehicle_tour, here, tour_adv_r))
            plan = true; // Seamlessly flow onto the next pre-verified tour leg without braking!
    }
    bot_point destination = {};
    Ferry ferry = {NONE, {}, NONE, false};
    float trip = -1.f;
    if (plan || (!campaign && (parent != NONE || carrying)) || b.riding_transport || b.approaching_transport ||
        driving || b.taking_cover) {
        s.objective = campaign ? campaign_bot_goal(me.unit_index, here, destination, b.objective_item)
                               : objective(me, b, here, parent, destination, b.objective_item, ferry);
        if (s.objective)
            trip = distance(here, destination);
    }
    const int eng_mode = !campaign ? tls_game_globals()->options.game_variant.engine_type : 0;
    const bool is_oddball = eng_mode == _game_engine_oddball;
    if (carrying && !b.was_carrying)
        b.flag_pickup_tick = tick;
    b.was_carrying = carrying;
    bool arming_bomb = !campaign && h3bots::should_hold_bomb_arming(eng_mode == _game_engine_assault, carrying, trip);
    if (!campaign && carrying && !switching && !arming_bomb) {
        bool taking_fire = unit.object.shield_damage + unit.object.body_damage >= .12f ||
                           unit.object.shield_stun_ticks > 0;
        bool escort_near = game_engine_has_teams() && ally_on_foot_near(me, here, 9.5f);
        bool fresh_pickup = (tick - b.flag_pickup_tick) < 45 && eff_shields >= .45f;
        if (!fresh_pickup &&
            h3bots::should_carrier_drop_to_fight(carrying, parent != NONE, fight, taking_fire,
                                                 eff_shields, enemy.range, trip, escort_near,
                                                 is_oddball, game_engine_has_teams())) {
            int gun_slot = combat_weapon(unit, enemy, b, followup, tick);
            if ((unsigned)gun_slot < 4 && gun_slot != unit.unit.current_weapon_index &&
                unit.unit.weapon_object_indices[gun_slot] != NONE) {
                wanted = gun_slot;
                switching = true;
                add_avoid(b, weapon, tick + 120);
            }
        } else if (eng_mode == _game_engine_ctf && tick >= b.juggle_tick &&
                   h3bots::should_flag_juggle(carrying, parent != NONE, difficulty, fight, trip,
                                              tick - b.flag_pickup_tick)) {
            int gun_slot = combat_weapon(unit, enemy, b, followup, tick);
            if ((unsigned)gun_slot < 4 && gun_slot != unit.unit.current_weapon_index &&
                unit.unit.weapon_object_indices[gun_slot] != NONE) {
                wanted = gun_slot;
                switching = true;
                b.juggle_tick = tick + 60;
                add_avoid(b, weapon, tick + 6);
            }
        }
    }

    if (campaign) {
        if (fight && parent == NONE)
            b.taking_cover = unit.object.shield_vitality < (b.taking_cover ? .72f : .22f);
        else
            b.taking_cover = false;
    } else if (parent == NONE) {
        bool urgent_cap = (carrying && !is_oddball && s.objective && trip >= 0.f && trip < 6.5f) || arming_bomb;
        bool i_am_vip = eng_mode == _game_engine_vip && player_is_vip(player_index, nullptr);
        bool i_am_jugg = eng_mode == _game_engine_juggernaut && player_is_juggernaut(player_index);
        bool was_cover = b.taking_cover;
        b.taking_cover = h3bots::should_take_cover(
            b.taking_cover, eff_shields, fight ? b.last_shields : 1.f,
            fight ? b.visible_threats : 0, finisher, urgent_cap);
        if (i_am_jugg && eff_shields > .30f)
            b.taking_cover = false;
        if (!b.taking_cover && h3bots::should_vip_retreat(i_am_vip, eff_shields, fight))
            b.taking_cover = true;
        if (!b.taking_cover && fight && !urgent_cap && !i_am_jugg &&
            h3bots::should_backoff_outnumbered(b.visible_threats, eff_shields,
                                               ally_on_foot_near(me, here, 10.f)))
            b.taking_cover = true;
        if (b.taking_cover && was_cover && (tick - b.cover_since) * dt > 5.5f)
            b.taking_cover = false;
        if (b.taking_cover && !was_cover) {
            b.cover_since = tick;
            b.has_real_cover = false;
            if (!fresh) {
                ++s.cover_retreats;
                b.cover_entered_low = true;
            }
            plan = b.link < 0;
        }
        if (b.cover_entered_low && unit.object.shield_vitality >= .86f) {
            ++s.cover_survivals;
            b.cover_entered_low = false;
        }
    } else {
        b.taking_cover = b.has_real_cover = false;
    }

    bool carrier_pushing_flag = !campaign && carrying && eng_mode == _game_engine_ctf &&
                                (trip < 0.f || trip > 16.f);
    bool returning_flag_close = !campaign && eng_mode == _game_engine_ctf && tm_self &&
                                tm_self->job(s.slot) == h3bots::TeamMind::SquadJob::flag_returner &&
                                trip >= 0.f && trip < 5.5f && eff_shields > .25f;
    bool directive_active = (unsigned)s.slot < 16 && g_directives[s.slot].kind != 0 && !g_directives[s.slot].done;
    bot_point directive_target_w = {};
    if (directive_active) {
        auto &dir = g_directives[s.slot];
        if (dir.kind == 1) {
            directive_target_w = dir.target;
            if (dir.object != NONE) {
                if (const auto *po = bot_get_object_datum(dir.object))
                    directive_target_w = platform_local_to_world(dir.object, *po, dir.target);
            }
            float dx = here.x - directive_target_w.x, dy = here.y - directive_target_w.y;
            float dz = fabsf(here.z - directive_target_w.z);
            if (parent == NONE && sqrtf(dx * dx + dy * dy) <= dir.arrive_radius && dz <= 1.25f) {
                dir.phase = 1;
                dir.done = true;
                directive_active = false;
                plan = true;
            }
        } else if (dir.kind == 2) {
            if (dir.phase == 0 && parent == dir.object && driving) {
                dir.phase = 1;
                b.interest = NONE;
                b.desired_seat = NONE;
                plan = true;
            } else if (dir.phase == 1) {
                if (parent != dir.object || !driving) {
                    dir.phase = 0;
                    plan = true;
                } else if (const auto *vo = bot_get_object_datum(dir.object)) {
                    float dx = vo->position.x - dir.target.x, dy = vo->position.y - dir.target.y;
                    if (sqrtf(dx * dx + dy * dy) <= dir.arrive_radius) {
                        dir.phase = 2;
                        plan = true;
                    }
                }
            } else if (dir.phase == 2 && parent == NONE) {
                dir.phase = 3;
                dir.done = true;
                directive_active = false;
                plan = true;
            }
        }
    }
    bool retreat = !directive_active && !finisher && parent == NONE && !carrier_pushing_flag && !returning_flag_close &&
                   ((campaign && fight && (b.taking_cover || unit.object.shield_vitality <= .08f ||
                                           (enemy.tank && !anti_tank && enemy.range >= 8.f))) ||
                    (!campaign && ((b.taking_cover && (fight || b.has_real_cover)) ||
                                   (fight && ((unit.object.shield_vitality <= .08f && b.last_shields >= .45f &&
                                               enemy.range >= 8.5f) ||
                                              (enemy.tank && !anti_tank && enemy.range >= 8.f))))));

    long recruit = NONE;
    bool inviting = false;
    float invite_age = 0;
    bool was_inviting = b.invitee != NONE;
    b.invitee = NONE;
    const auto *vehicle_obj = parent != NONE ? bot_get_object_datum(parent) : nullptr;
    bool vehicle_under_fire =
        parent != NONE && (unit.object.shield_damage + unit.object.body_damage >= .25f ||
                           vehicle_obj->shield_damage + vehicle_obj->body_damage >= .15f);
    if (crew_driver && !crewed) {
        recruit = nearby_gunner(me, here);
        if (recruit == NONE)
            b.invite_since = NONE;
        else if (b.invite_since == NONE)
            b.invite_since = tick;
        invite_age = (tick - b.invite_since) * dt;
        bool urgent = vehicle_under_fire || ferry.vehicle == parent || ferry.carrying ||
                      b.still_windows > 0 || tick < b.reverse_until;
        inviting = h3bots::inviting_gunner(invite_age, crewed, recruit != NONE, urgent);
        if (inviting)
            b.invitee = recruit;
    } else
        b.invite_since = NONE;

    // RTS Commander order for this bot (persistent multi-bot play).
    const auto cmd_order = (!campaign && tm_self) ? tm_self->order(s.slot) : h3bots::TeamMind::CommanderOrder{};
    bool cmd_muster_wait =
        !campaign && driving && !flying && cmd_order.kind == h3bots::TeamMind::MissionKind::warthog_flag_run &&
        cmd_order.role == h3bots::TeamMind::MissionRole::driver &&
        cmd_order.phase == h3bots::TeamMind::MissionPhase::muster && cmd_order.target_object == parent &&
        (tick - b.vehicle_entered_tick) < 150 && !vehicle_under_fire && b.still_windows == 0 && tick >= b.reverse_until;
    bool ferry_waiting_carrier = false;
    float ferry_wait_age = 0.f;
    if (!campaign && driving && !flying && ferry.pickup_unit != NONE && bot_get_object_datum(ferry.pickup_unit)) {
        float cd = distance(here, origin(ferry.pickup_unit));
        if (cd < 12.5f) {
            if (b.ferry_wait_since == NONE)
                b.ferry_wait_since = tick;
            ferry_wait_age = (tick - b.ferry_wait_since) * dt;
            if (ferry_wait_age < 6.5f && !vehicle_under_fire) {
                ferry_waiting_carrier = true;
                b.invitee = ferry.pickup_unit;
            }
        } else {
            b.ferry_wait_since = NONE;
        }
    } else {
        b.ferry_wait_since = NONE;
    }

    plan = !inviting && (plan || was_inviting);
    if (b.approaching_transport) {
        float remaining = ferry.vehicle != NONE && b.interest == ferry.vehicle
                              ? distance(here, ferry.destination)
                              : trip;
        bool valid_ferry_board = carrying && ferry.vehicle != NONE && b.interest == ferry.vehicle && !close_combat;
        if (!valid_ferry_board && !h3bots::board_transport(remaining, close_combat)) {
            b.interest = NONE;
            b.approaching_transport = false;
            plan = true;
        }
    }
    bool under_fire_now = unit.object.shield_damage + unit.object.body_damage >= .12f ||
                          (fight && enemy.range < 18.f) ||
                          (unit.object.shield_stun_ticks > 0 && unit.object.shield_vitality < .75f);
    bool active_close_duel = close_combat || (s.target != NONE && (tick - b.last_seen_tick) * dt < 2.5f &&
                                              distance(here, b.last_seen) < 16.f);
    if (b.interest != NONE && !bot_get_object_datum(b.interest)) {
        b.interest = NONE;
        b.desired_seat = NONE;
        b.approaching_transport = false;
        b.loot_near_ticks = 0;
        plan = b.link < 0;
    }
    if (!campaign && b.interest != NONE && b.desired_seat == NONE && parent == NONE) {
        bot_point ip = origin(b.interest);
        float d3 = distance(here, ip);
        float ix = here.x - ip.x, iy = here.y - ip.y;
        float xy = sqrtf(ix * ix + iy * iy);
        if ((under_fire_now || active_close_duel) && d3 > 2.4f) {
            // Threat gate: drop tunnel-vision on distant loot immediately when attacked or in a close duel!
            b.interest = NONE;
            b.loot_near_ticks = 0;
            plan = b.link < 0;
        } else if (xy < 1.6f && b.interact_object != b.interest) {
            if (++b.loot_near_ticks > 40) {
                add_avoid(b, b.interest, tick + 600);
                b.interest = NONE;
                b.loot_near_ticks = 0;
                plan = b.link < 0;
            }
        } else {
            b.loot_near_ticks = 0;
        }
    }
    if (plan) {
        bool has_objective = s.objective;
        bot_point goal = has_objective ? destination : b.goal;
        bot_point pickup = goal;
        // Preserve committed focus (human determination) instead of wiping and re-deciding every 0.6s!
        long prev_interest = b.interest;
        int prev_seat = b.desired_seat;
        bot_point prev_goal = b.interest_goal;
        bool prev_trans = b.approaching_transport;
        // A horn is an offer from a particular driver (including a Warthog/Mongoose waiting for a Flag Carrier!).
        b.approaching_transport = false;
        b.interest = NONE;
        if (!campaign && parent == NONE && !retreat && !finisher && game_engine_has_teams()) {
            unsigned active_bots = roster | local_bot_mask;
            for (int i = 0; i < 16; ++i) {
                if (!(active_bots & (1u << i)))
                    continue;
                const auto &ally = brains[i];
                if (ally.invitee == me.unit_index && ally.stats.team == s.team &&
                    bot_get_object_datum(ally.stats.vehicle) && distance(here, ally.stats.position) < 22.f) {
                    best_seat(ally.stats.vehicle, me, here, pickup, b.seat_marker, b.interest,
                              b.desired_seat, b.entry_attempt, carrying, b.approaching_transport);
                    if (b.interest != NONE) {
                        b.interest_goal = pickup;
                        b.interest_commit_until = tick + 150;
                        break;
                    }
                }
            }
        }
        if (!campaign && b.interest == NONE && prev_interest != NONE && tick < b.interest_commit_until &&
            parent == NONE && !retreat && !finisher && !is_avoided(b, prev_interest, tick)) {
            const auto *po = bot_get_object_datum(prev_interest);
            bool still_valid = po != nullptr && po->body_vitality > 0.f;
            if (still_valid && prev_seat != NONE) {
                long root_p = po->parent_object_index != NONE ? po->parent_object_index : prev_interest;
                float max_veh_commit =
                    (cmd_order.kind == h3bots::TeamMind::MissionKind::vehicle_control &&
                     cmd_order.phase == h3bots::TeamMind::MissionPhase::muster &&
                     root_p == cmd_order.target_object)
                        ? 70.f
                        : 36.f;
                still_valid = !is_avoided(b, root_p, tick) && !is_vehicle_wedged(root_p, point(po->position), tick) &&
                              unit_seat_get_occupant(prev_interest, prev_seat) == NONE &&
                              distance(here, point(po->position)) < max_veh_commit &&
                              (!active_close_duel || carrying);
                if (still_valid) {
                    pickup = prev_goal;
                    b.interest = prev_interest;
                    b.desired_seat = prev_seat;
                    b.approaching_transport = prev_trans;
                }
            } else if (still_valid && prev_seat == NONE && !under_fire_now && !active_close_duel &&
                       po->parent_object_index == NONE &&
                       distance(here, point(po->position)) <
                           ((cmd_order.kind == h3bots::TeamMind::MissionKind::anti_vehicle_hunt &&
                             cmd_order.phase == h3bots::TeamMind::MissionPhase::muster &&
                             prev_interest == cmd_order.secondary_object)
                                ? 90.f
                                : 14.f)) {
                pickup = point(po->position);
                b.interest = prev_interest;
                b.desired_seat = NONE;
            }
        }
        // === STAGE 1: RTS COMMANDER ORDER INTAKE ===
        if (!campaign && b.interest == NONE && parent == NONE && !retreat && !finisher &&
            cmd_order.kind != h3bots::TeamMind::MissionKind::none) {
            apply_commander_muster_interest(b, me, here, cmd_order, tick, pickup);
        }
        long near_enemy_el = NONE;
        bot_point near_enemy_el_rear = {};
        bool assault_nearby_elephant =
            !campaign && parent == NONE && !carrying && !retreat && !directive_active &&
            find_nearby_enemy_elephant(me, here, 28.f, near_enemy_el, near_enemy_el_rear);
        if (!campaign && b.interest == NONE && parent == NONE && !retreat && !assault_nearby_elephant &&
            (!has_objective || (carrying ? ferry.vehicle != NONE : (trip > 9.f || ferry.vehicle != NONE)))) {
            b.interest = find_upgrade(me, unit, here, pickup_value(info), under_fire_now, active_close_duel,
                                      has_objective ? trip : -1.f, ferry, b, tick, pickup);
            if (b.interest != NONE) {
                b.interest_goal = pickup;
                b.interest_commit_until = tick + (b.desired_seat != NONE ? 150 : 90);
            }
        }
        if (campaign && parent == NONE && b.objective_item == NONE && !campaign_bot_evacuating()) {
            int current = usable_weapon(weapon, info) ? pickup_value(info) : 0;
            b.interest = find_upgrade(me, unit, here, current, fight, close_combat, -1.f, ferry, b, tick, pickup);
        }
        if (enemy.tank && !anti_tank && fight && enemy.range < 8.f && parent == NONE && !carrying &&
            (!campaign || b.objective_item == NONE) && !retreat &&
            find_boarding_seat(enemy.vehicle, me, here, grenades > 0, b.seat_marker, b.interest,
                               b.desired_seat)) {
            b.approaching_transport = false;
            pickup = b.seat_marker;
        }
        if (retreat && campaign && has_objective) {
            float dx = goal.x - here.x, dy = goal.y - here.y;
            float len = sqrtf(dx * dx + dy * dy);
            if (len > .5f) {
                bot_point ahead = {eye.x + dx / len * 2, eye.y + dy / len * 2, eye.z};
                if (clearance(enemy.target, ahead, enemy.unit, me.unit_index) < .98f)
                    retreat = false;
            }
        }
        if (retreat) {
            b.interest = NONE;
            b.approaching_transport = false;
            if (campaign) {
                float heading = atan2f(here.y - enemy.feet.y, here.x - enemy.feet.x);
                for (int i = 0; i < 7; ++i) {
                    float dir = heading + (i % 2 ? 1 : -1) * ((i + 1) / 2) * .54f;
                    WalkTerrain terrain = {me.unit_index, enemy.unit};
                    bot_point test = here;
                    bool ground = true;
                    for (int j = 0; j < 6 && ground; ++j) {
                        bot_point next = {test.x + .65f * cosf(dir), test.y + .65f * sinf(dir), test.z};
                        ground = terrain.walk(test, next);
                        test = next;
                    }
                    if (!ground)
                        continue;
                    bot_point chest = {test.x, test.y, test.z + .5f};
                    if (i == 0 || clearance(enemy.target, chest, enemy.unit, me.unit_index) < .98f) {
                        goal = test;
                        if (i)
                            break;
                    }
                }
            } else {
                bot_point threat = fight ? enemy.target : b.last_aim;
                bot_point shelter = {};
                if (tm_self && tm_self->find_friendly_shelter(here, 14.f, tick, shelter)) {
                    b.has_real_cover = true;
                    b.cover_goal = shelter;
                    goal = shelter;
                } else if (!fight && b.has_real_cover && distance(here, b.cover_goal) < 1.2f) {
                    goal = b.cover_goal;
                } else if (find_cover_point(here, threat, me.unit_index, fight ? enemy.unit : b.last_visible_enemy,
                                            s.slot, s.team, b.cover_goal)) {
                    b.has_real_cover = true;
                    goal = b.cover_goal;
                } else {
                    b.has_real_cover = false;
                    float away = atan2f(here.y - threat.y, here.x - threat.x);
                    goal = {here.x + 3.5f * cosf(away), here.y + 3.5f * sinf(away), here.z};
                }
            }
        } else if (b.interest != NONE) {
            goal = pickup;
            // Campaign-style hull perimeter walk-around when approaching a vehicle seat on the far side.
            if (parent == NONE && b.desired_seat != NONE) {
                const auto *vo = bot_get_object_datum(b.interest);
                if (vo && vo->parent_object_index != NONE)
                    vo = bot_get_object_datum(vo->parent_object_index);
                if (vo && vo->object_type == _object_type_vehicle && vo->bounding_radius < 3.8f) {
                    bot_point detour = {};
                    float hull_r = vo->bounding_radius * .65f + .35f;
                    if (h3bots::vehicle_hull_detour(here, pickup, point(vo->position), hull_r, detour))
                        goal = detour;
                }
            }
        } else if (!campaign && driving && !flying && !ferry.carrying &&
                   cmd_order.kind == h3bots::TeamMind::MissionKind::warthog_flag_run &&
                   cmd_order.phase == h3bots::TeamMind::MissionPhase::execute) {
            // RTS Commander Play: WarthogFlagRun driver stays 100% locked onto the Commander's target
            // (enemy flag/Elephant) — gunner handles enemies along the highway!
            goal = cmd_order.target_pos;
            // Split-flank pincer routing: alternating drivers take the opposite highway flank (e.g. West vs East
            // on Sandtrap) so all Warthogs don't conga-line into the same choke point!
            float to_dest = distance(here, goal);
            if ((s.slot & 2) && to_dest > 34.f) {
                float dx = goal.x - here.x, dy = goal.y - here.y;
                float ang = atan2f(dy, dx);
                float side = (s.team == 0) ? -1.f : 1.f;
                goal = {here.x + dx * 0.5f - sinf(ang) * 26.f * side,
                        here.y + dy * 0.5f + cosf(ang) * 26.f * side, goal.z};
            }
        } else if (!campaign && game_engine_has_teams() && driving && !flying && has_objective && !carrying &&
                   !ferry.carrying && trip > 36.f && (s.slot & 2) &&
                   !(bot_get_object_datum(parent) && bot_get_object_datum(parent)->bounding_radius >= 3.8f)) {
            // Non-commander alternating vehicle drivers also take the opposite wide highway flank!
            float dx = destination.x - here.x, dy = destination.y - here.y;
            float ang = atan2f(dy, dx);
            float side = (s.team == 0) ? -1.f : 1.f;
            goal = {here.x + dx * 0.5f - sinf(ang) * 26.f * side,
                    here.y + dy * 0.5f + cosf(ang) * 26.f * side, destination.z};
        } else if (crewed && !has_objective && !ferry.carrying && ferry.vehicle != parent &&
                   !(bot_get_object_datum(parent) && bot_get_object_datum(parent)->bounding_radius >= 3.8f)) {
            const auto *vo = bot_get_object_datum(parent);
            bool is_tank_v = vo && h3bots::heavy_tank(parent, *vo);
            const auto vk_v = h3bots::vehicle_kinematics(s.vehicle_type, is_tank_v, b.vehicle_has_gunner_seat);
            float vyaw = vo ? atan2f(vo->forward.j, vo->forward.i) : b.yaw;
            auto varch = h3bots::classify_vehicle(s.vehicle_type, h3bots::weapon_reporting_type(info), is_tank_v);
            bot_point gfocus = enemy.feet;
            bool have_pass_target = fight || (tm_self && tm_self->gunner_target_for_vehicle(parent, tick, gfocus));
            if (have_pass_target) {
                // High-speed Warthog/Prowler strafing pass: lock pass direction for 3.5s so the driver
                // commits smoothly through the broadside run instead of whipsawing & spinning out!
                float bearing = atan2f(gfocus.y - here.y, gfocus.x - here.x);
                float tx = -sinf(bearing), ty = cosf(bearing); // +left tangent around enemy
                float pass_sign = b.vehicle_tour.pass_sign >= 0.f ? 1.f : -1.f;
                if (tick >= b.vehicle_tour.pass_lock_until) {
                    if (vo) {
                        float dot_fwd = vo->forward.i * tx + vo->forward.j * ty;
                        if (fabsf(dot_fwd) > 0.15f)
                            pass_sign = dot_fwd >= 0.f ? 1.f : -1.f;
                        else
                            pass_sign = ((s.slot + (tick / 300)) & 1) ? 1.f : -1.f;
                    }
                    b.vehicle_tour.pass_sign = pass_sign;
                    b.vehicle_tour.pass_lock_until = tick + 105;
                }
                float standoff = (fight && (enemy.tank || enemy.heavy)) ? 20.f : 16.f;
                float lead = 24.f;
                bot_point target_eye = fight ? enemy.target : bot_point{gfocus.x, gfocus.y, gfocus.z + 0.55f};
                bool found_pass = false;
                for (int lane = 0; lane < 2; ++lane) {
                    float sx = tx * pass_sign, sy = ty * pass_sign;
                    bot_point cand_g = {gfocus.x - standoff * cosf(bearing) + lead * sx,
                                        gfocus.y - standoff * sinf(bearing) + lead * sy, gfocus.z};
                    bot_point proj = {};
                    bot_point pass_g = bot_nav_project(cand_g, vk_v.nav_corridor_width, &proj) ? proj : cand_g;
                    bot_point muzzle = {pass_g.x, pass_g.y, pass_g.z + 0.65f};
                    bot_waypoint tmp_r[48];
                    if (clearance(muzzle, target_eye, parent, fight ? enemy.unit : NONE) > .90f &&
                        bot_nav_route(here, pass_g, vk_v.nav_corridor_width, tmp_r, 48) >= 2) {
                        goal = pass_g;
                        b.vehicle_tour.pass_sign = pass_sign;
                        found_pass = true;
                        break;
                    }
                    pass_sign = -pass_sign;
                }
                if (!found_pass) {
                    choose_vehicle_battle_goal(b, parent, me.unit_index, tm_self, varch, true, false,
                                               vk_v.nav_corridor_width, vk_v.hull_half_width, here, vyaw, tick, goal);
                }
            } else {
                // Warthog Rampage Circuit: follow our pre-verified multi-stop battlefront highway loop!
                choose_vehicle_battle_goal(b, parent, me.unit_index, tm_self, varch, true, false,
                                           vk_v.nav_corridor_width, vk_v.hull_half_width, here, vyaw, tick, goal);
            }
        } else if (!campaign && driving && !fight && !has_objective && !ferry.carrying &&
                   cmd_order.kind == h3bots::TeamMind::MissionKind::vehicle_control &&
                   cmd_order.phase == h3bots::TeamMind::MissionPhase::execute &&
                   parent == cmd_order.target_object &&
                   distance(here, cmd_order.target_pos) > (flying ? 18.f : 12.f)) {
            // RTS Commander Play: Air/Heavy Armor pilot/driver pushes toward spotted threats, battlefront, or enemy side!
            goal = cmd_order.target_pos;
        } else if (!campaign && parent == NONE && !carrying && !retreat &&
                   cmd_order.kind == h3bots::TeamMind::MissionKind::elephant_assault &&
                   cmd_order.target_object != NONE) {
            // RTS Commander Play: 2 raiders board the enemy Elephant up the back ramp to kill the driver!
            goal = cmd_order.target_pos;
        } else if (!campaign && parent == NONE && !carrying && !retreat &&
                   cmd_order.kind == h3bots::TeamMind::MissionKind::anti_vehicle_hunt &&
                   cmd_order.phase == h3bots::TeamMind::MissionPhase::execute) {
            // RTS Commander Play: Anti-vehicle hunter pursues the enemy Banshee/Wraith/Warthog!
            goal = cmd_order.target_pos;
        } else if (!campaign && fight && parent == NONE && !carrying && !retreat && enemy_is_platform &&
                   (!has_objective || enemy.range < 22.f)) {
            // Enemy is driving an invincible Elephant: hold or advance to the upper bridge behind the open rear cockpit.
            const auto *vo = bot_get_object_datum(enemy.vehicle);
            if (h3bots::clear_shot(eye, enemy.target, me.unit_index, enemy.unit, NONE, parent) && enemy.range < 6.5f) {
                goal = here;
            } else {
                goal = vo ? bot_point{enemy.feet.x - vo->forward.i * 1.6f, enemy.feet.y - vo->forward.j * 1.6f,
                                      vo->position.z + 1.85f}
                          : enemy.feet;
            }
        } else if (!campaign && !fight && !has_objective && parent == NONE && !carrying && !retreat &&
                   !directive_active) {
            long near_el = near_enemy_el;
            bot_point rear_cockpit = near_enemy_el_rear;
            if (assault_nearby_elephant || find_nearby_enemy_elephant(me, here, 38.f, near_el, rear_cockpit)) {
                // Enemy is driving a nearby invincible Elephant (shielded from front/sides):
                // board up the rear ramp and flank behind the open rear cockpit!
                goal = rear_cockpit;
            } else if (s.target != NONE) {
                bool hold_back = (kind == WeaponKind::sniper ||
                                  (unit.object.shield_vitality < .40f && b.last_shields > .35f));
                goal = hold_back ? here : b.last_seen;
            } else if (anti_tank && tm_self && tm_self->find_vehicle_threat(here, tick, goal)) {
            } else {
                bool callout_redirect = false;
                if (b.interest == NONE && game_engine_has_teams()) {
                    SquadCallout fresh_call;
                    if (find_callout(s.team, s.slot, here, tick, dt, fresh_call) &&
                        distance(here, fresh_call.feet) < 30.f && distance(goal, fresh_call.feet) > 10.f)
                        callout_redirect = true;
                }
                if (fresh || b.waypoint >= b.count || distance(here, goal) < 1.2f ||
                    b.escape_until > tick || callout_redirect) {
                    choose_tactical_roam(b, unit, wp, here, tick, dt, goal);
                }
            }
        } else if (!has_objective && fight) {
            if (!campaign && (kind == WeaponKind::sniper || kind == WeaponKind::laser)) {
                // Sniper & Spartan Laser hold high-ground / standoff lanes instead of W-keying into melee!
                if (enemy.range < 11.f) {
                    float away = atan2f(here.y - enemy.feet.y, here.x - enemy.feet.x);
                    goal = {here.x + 4.f * cosf(away), here.y + 4.f * sinf(away), here.z};
                } else {
                    goal = here;
                }
            } else if (!campaign && (wp.precision() || wp.blast) && enemy.range >= 8.5f && enemy.range <= 19.f &&
                       here.z >= enemy.feet.z - .4f) {
                // BR / Carbine / Rocket mid-range duel: hold our power angle and strafe rather than sprinting into open fire!
                float bearing = atan2f(enemy.feet.y - here.y, enemy.feet.x - here.x);
                float side = b.strafe_dir * 2.4f;
                goal = {here.x - side * sinf(bearing), here.y + side * cosf(bearing), here.z};
            } else {
                goal = enemy.feet;
                if (enemy.range > 6.5f) {
                    // Advance at a diagonal cover-to-cover offset rather than straight down the enemy's barrel!
                    float bearing = atan2f(enemy.feet.y - here.y, enemy.feet.x - here.x);
                    float side = ((s.slot + tick / 60) & 1) ? 3.0f : -3.0f;
                    goal.x -= side * sinf(bearing);
                    goal.y += side * cosf(bearing);
                }
            }
        } else if (!has_objective && s.target != NONE) {
            // Do not blindly chase around a corner with a Sniper or when out-shielded, but DO push weak 1-shots!
            bool hold_back = !campaign && (kind == WeaponKind::sniper ||
                                           (unit.object.shield_vitality < .40f && b.last_shields > .35f));
            goal = hold_back ? here : b.last_seen;
        } else if (!has_objective && !fight && anti_tank && parent == NONE && tm_self &&
                   tm_self->find_vehicle_threat(here, tick, goal)) {
            // Anti-vehicle specialist rotates to hunt spotted enemy armor/aircraft!
        } else {
            bool callout_redirect = false;
            if (!campaign && !has_objective && !fight && parent == NONE && b.interest == NONE &&
                game_engine_has_teams()) {
                SquadCallout fresh_call;
                if (find_callout(s.team, s.slot, here, tick, dt, fresh_call) &&
                    distance(here, fresh_call.feet) < 30.f && distance(goal, fresh_call.feet) > 10.f)
                    callout_redirect = true;
            }
            if (!has_objective && (fresh || b.waypoint >= b.count || distance(here, goal) < 1.2f ||
                                   b.escape_until > tick || callout_redirect ||
                                   (driving && b.vehicle_tour.stop_count > 0 && tick >= b.vehicle_tour.route_lock_until))) {
                if (driving) {
                    const auto *vo = bot_get_object_datum(parent);
                    bool is_tank_v = vo && h3bots::heavy_tank(parent, *vo);
                    const auto vk_v = h3bots::vehicle_kinematics(s.vehicle_type, is_tank_v, b.vehicle_has_gunner_seat);
                    float vyaw = vo ? atan2f(vo->forward.j, vo->forward.i) : b.yaw;
                    auto varch = h3bots::classify_vehicle(s.vehicle_type, h3bots::weapon_reporting_type(info), is_tank_v);
                    choose_vehicle_battle_goal(b, parent, me.unit_index, tm_self, varch, crewed, flying,
                                               vk_v.nav_corridor_width, vk_v.hull_half_width, here, vyaw, tick, goal);
                } else if (campaign) {
                    bot_nav_roam(random_choice(b), &goal);
                } else {
                    choose_tactical_roam(b, unit, wp, here, tick, dt, goal);
                }
            }
        }
        // CTF Base Standoff: if carrying enemy flag near home base while our own flag is away,
        // hold cover near base rather than standing exposed on top of the empty flag stand.
        if (tm_self && has_objective && s.objective && carrying && eng_mode == _game_engine_ctf &&
            (unsigned)s.team < 8 &&
            h3bots::should_hide_flag_standoff(carrying, squads[s.team].enemy_carrier_unit != NONE, trip)) {
            goal = perimeter_offset(destination, s.slot, 6.0f);
        }
        // Single dropped-objective grabber: if another closer teammate (or human) already owns picking up
        // the dropped flag/bomb/skull, hold perimeter cover on rifles instead of hot-potato dogpiling!
        if (tm_self && has_objective && s.objective && b.objective_item != NONE && !carrying &&
            parent == NONE && b.interest == NONE && trip >= 0.f && trip < 22.f) {
            const auto *obj_d = bot_get_object_datum(b.objective_item);
            if (obj_d && obj_d->parent_object_index == NONE &&
                !tm_self->claim(h3bots::TeamMind::ClaimKind::objective, b.objective_item, -2, s.slot,
                                trip, tick, 45, destination, true, 4.5f)) {
                goal = perimeter_offset(destination, s.slot, 7.5f);
            }
        }
        bot_point launch, landing;
        bool use_lift = (b.interest == NONE || distance(here, pickup) > 4.f) && parent == NONE &&
                        !has_objective && !retreat && tick >= b.lift_cooldown &&
                        (!fight || enemy.range > 5) && (s.slot % 4 == 0 || (tick / 360 + s.slot) % 7 == 0) &&
                        bot_nav_lift(here, 4.2f, &launch, &landing) &&
                        (!tm_self || tm_self->claim_launch_pad(s.slot, launch, tick));
        float nav_width = 0.f;
        if (driving && !flying) {
            const auto *vo = bot_get_object_datum(parent);
            if (vo && vo->bounding_radius >= 3.8f) {
                nav_width = 3.2f;
            } else {
                bool is_tank = vo && h3bots::heavy_tank(parent, *vo);
                nav_width = h3bots::vehicle_kinematics(s.vehicle_type, is_tank, b.vehicle_has_gunner_seat).nav_corridor_width;
            }
        }
        if (directive_active) {
            use_lift = false;
            auto &dir = g_directives[s.slot];
            if (dir.kind == 1) {
                // High-level goto directive: resolve live target (world or platform-local) and navigate via real solver.
                b.interest = NONE;
                b.desired_seat = NONE;
                b.approaching_transport = false;
                goal = directive_target_w;
            } else if (dir.kind == 2) {
                // High-level pilot directive: board vehicle driver seat -> drive to destination -> dismount.
                if (dir.phase == 0) {
                    if (const auto *vo = bot_get_object_datum(dir.object)) {
                        unit_seat_source seats[64];
                        short scount = 0;
                        unit_get_all_seats_internal(dir.object, seats, &scount, 64, false);
                        long drv_seat = NONE;
                        bot_point entry_pt = point(vo->position);
                        for (int si = 0; si < scount; ++si) {
                            if (seats[si].definition && seats[si].definition->test_flag(_unit_seat_driver_bit)) {
                                drv_seat = seats[si].seat_index;
                                object_marker markers[4];
                                short mn = internal_object_get_markers_by_string_id(
                                    seats[si].unit_index, seats[si].definition->entry_marker_name, markers, 4, false);
                                if (mn > 0)
                                    entry_pt = point(markers[0].matrix.position);
                                break;
                            }
                        }
                        b.interest = dir.object;
                        b.desired_seat = drv_seat;
                        b.seat_marker = entry_pt;
                        b.approaching_transport = false;
                        pickup = entry_pt;
                        goal = entry_pt;
                    }
                } else if (dir.phase == 1) {
                    b.interest = NONE;
                    b.desired_seat = NONE;
                    goal = dir.target;
                } else if (dir.phase == 2) {
                    b.interest = NONE;
                    b.desired_seat = NONE;
                    goal = here;
                }
            }
        }
        bool goal_on_platform = find_mobile_platform(goal, .45f, .65f, nullptr, nullptr, nullptr, nullptr) != NONE;
        if (!campaign && !use_lift && b.interest == NONE && !has_objective && !retreat && !directive_active &&
            !goal_on_platform) {
            bot_point projected = {};
            if (bot_nav_project(goal, nav_width, &projected))
                goal = projected;
        }
        set_route(b, here, use_lift ? launch : goal, nav_width, tick);
        if (directive_active && g_directives[s.slot].kind == 1 && g_directives[s.slot].object != NONE) {
            b.next_plan = tick + 12;
        } else if (driving && !flying && b.still_windows == 0 && b.count >= 2) {
            // Commit to our pre-verified vehicle route (~4s) instead of thrashing every 1.5s.
            b.next_plan = tick + (directive_active ? 45 : 115) + (int)(random_choice(b) % 25);
            b.vehicle_tour.route_lock_until = b.next_plan;
        } else if (driving && flying && b.still_windows == 0) {
            b.next_plan = tick + 75 + (int)(random_choice(b) % 20);
        } else {
            b.next_plan = tick + 16 + (int)(random_choice(b) % 8);
        }
        if (use_lift && !b.geometry_route && b.count > 0 && b.count < 128) {
            b.interest = NONE;
            b.approaching_transport = false;
            b.route[b.count - 1] = {launch, 1};
            b.route[b.count++] = {landing, -1};
            b.goal = landing;
            b.next_plan = tick + 180;
        }
    }

    // CTF Vehicle Flag Stand Staging: Driver stages outside enemy base while runner/passenger pulls the flag!
    bool has_side_passenger = false;
    int vehicle_riders = parent != NONE && !campaign ? count_vehicle_riders(parent, me.unit_index, &has_side_passenger) : 0;
    int mp_mode = !campaign && tls_game_globals() ? (int)tls_game_globals()->options.game_variant.engine_type : -1;
    bool wants_staging =
        !campaign && game_engine_has_teams() && (mp_mode == _game_engine_ctf || mp_mode == _game_engine_assault) &&
        driving && !flying && s.objective && b.objective_item != NONE && trip >= 0.f && trip < 18.5f &&
        (vehicle_riders > 0 || ally_on_foot_near(me, destination, 24.f));
    if (wants_staging) {
        if (!b.staging_since)
            b.staging_since = tick;
    } else {
        b.staging_since = 0;
    }
    bool driver_staging_flag = wants_staging && (tick - b.staging_since) < 360;
    bool recharging_in_cover =
        !campaign && b.taking_cover && !fight && parent == NONE && b.has_real_cover && distance(here, b.cover_goal) < 1.1f;

    bool holding_post = false;
    if (!campaign && !fight && !driving && parent == NONE && distance(here, b.goal) < 2.5f) {
        auto my_job = tm_self ? tm_self->job(s.slot) : h3bots::TeamMind::SquadJob::slayer;
        holding_post = my_job == h3bots::TeamMind::SquadJob::flag_returner ||
                       my_job == h3bots::TeamMind::SquadJob::perimeter_guard ||
                       my_job == h3bots::TeamMind::SquadJob::hill_anchor ||
                       eng_mode == _game_engine_infection ||
                       eng_mode == _game_engine_territories;
    }
    bool holding_artillery =
        !campaign && driving && !flying && fight && (tick - b.last_fired) < 90 &&
        (s.vehicle_type == _vehicle_type_human_tank ||
         (s.vehicle_type == _vehicle_type_alien_scout && bot_get_object_datum(parent) &&
          h3bots::heavy_tank(parent, *bot_get_object_datum(parent))));
    bool holding_platform_shot =
        !campaign && parent == NONE && fight && enemy_is_platform &&
        h3bots::clear_shot(eye, enemy.target, me.unit_index, enemy.unit, NONE, parent);
    bool hold_stuck = inviting || ferry_waiting_carrier || driver_staging_flag || recharging_in_cover || holding_post ||
                      cmd_muster_wait || holding_artillery || holding_platform_shot;
    bool reversing_now = driving && !flying && tick < b.reverse_until;
    bool anchor_stuck = false;
    if (hold_stuck || b.anchor_tick == 0 || (parent == NONE && fight)) {
        b.anchor_pos = here;
        b.anchor_tick = tick;
        b.anchor_stuck_streak = 0;
    } else if (tick - b.anchor_tick >= 150 && !reversing_now) {
        float anchor_min = (driving && !flying) ? 3.8f : 2.4f;
        if (distance(here, b.anchor_pos) < anchor_min && distance(here, b.goal) > 1.5f) {
            anchor_stuck = true;
            ++b.anchor_stuck_streak;
            b.check_tick = tick;
        } else {
            b.anchor_stuck_streak = 0;
        }
        b.anchor_pos = here;
        b.anchor_tick = tick;
    }

    if (hold_stuck) {
        b.check_tick = tick + 36;
        b.check_position = here;
        b.escape_until = 0;
        b.still_windows = 0;
        b.anchor_stuck_streak = 0;
    } else if (tick >= b.check_tick) {
        bool stationary = (!reversing_now && distance(here, b.check_position) < .25f) || anchor_stuck;
        if (anchor_stuck)
            b.still_windows = b.anchor_stuck_streak >= 3 ? 6 : (b.still_windows + 2);
        else if (stationary)
            ++b.still_windows;
        else if (!reversing_now && b.anchor_stuck_streak == 0)
            b.still_windows = 0;
        if (stationary && (distance(here, b.goal) > 1.f || b.still_windows >= 3)) {
            if (b.interest != NONE && b.still_windows >= 2) {
                add_avoid(b, b.interest, tick + 600);
                b.interest = NONE;
                b.desired_seat = NONE;
            }
            ++s.recoveries;

            b.escape_until = tick + 24;
            b.next_plan = tick;
            if (b.link == 1)
                b.lift_cooldown = tick + 90;
            b.link = -1;
            // Only jump over an obstacle if it's actually waist-high and clear at head height (never hop
            // repeatedly into a 10-foot wall, rock pillar, or Elephant hull!).
            if (parent == NONE) {
                float fwd_ang = b.yaw;
                bot_point waist_a = {here.x, here.y, here.z + 0.22f};
                bot_point waist_b = {here.x + 0.85f * cosf(fwd_ang), here.y + 0.85f * sinf(fwd_ang), here.z + 0.22f};
                bot_point head_a = {here.x, here.y, here.z + 0.68f};
                bot_point head_b = {here.x + 1.05f * cosf(fwd_ang), here.y + 1.05f * sinf(fwd_ang), here.z + 0.68f};
                bool jumpable_step = clearance(waist_a, waist_b, me.unit_index) < 0.85f &&
                                     clearance(head_a, head_b, me.unit_index) > 0.95f;
                jump = jumpable_step;
            }
            if (driving && !flying) {
                const auto *vo = bot_get_object_datum(parent);
                float vyaw = vo ? atan2f(vo->forward.j, vo->forward.i) : b.yaw;
                bot_point bp = {here.x, here.y, here.z + 0.50f};
                float rl = vehicle_wall_clearance(
                    bp, {bp.x + 6.5f * cosf(vyaw + 2.35f), bp.y + 6.5f * sinf(vyaw + 2.35f), bp.z},
                    parent, me.unit_index);
                float rr = vehicle_wall_clearance(
                    bp, {bp.x + 6.5f * cosf(vyaw - 2.35f), bp.y + 6.5f * sinf(vyaw - 2.35f), bp.z},
                    parent, me.unit_index);
                int rev_ticks = s.vehicle_type == _vehicle_type_alien_scout
                                    ? (b.still_windows >= 2 ? 52 : 38)
                                    : (b.still_windows >= 3 ? 84 : (b.still_windows >= 2 ? 72 : 54));
                b.reverse_until = tick + rev_ticks;
                if (b.still_windows >= 2 && b.reverse_steer != 0)
                    b.reverse_steer = -b.reverse_steer;
                else
                    b.reverse_steer = (fabsf(rl - rr) > 0.08f) ? (rl >= rr ? 1 : -1) : ((s.recoveries & 1) ? 1 : -1);
            } else if (parent == NONE && b.still_windows >= 1) {
                // Immediately pick the clearest floor-supported side detour around walls/pillars/Elephants
                // (never escape out into empty air over Guardian/Construct cliff railings!).
                WalkTerrain esc_floor = {me.unit_index, NONE};
                float best = -1.f;
                float fallback_best = -1.f;
                float fallback_heading = h3bots::angle(b.yaw + 3.14159265f);
                float offset = b.yaw + ((s.recoveries & 1) ? 1.15f : -1.15f);
                for (int i = 0; i < 8; ++i) {
                    float angle = offset + i * .785398f;
                    float ca = cosf(angle), sa = sinf(angle);
                    bot_point near_pt = {here.x + 0.85f * ca, here.y + 0.85f * sa, here.z};
                    bot_point far_pt = {here.x + 1.65f * ca, here.y + 1.65f * sa, here.z};
                    bool near_ok = esc_floor.supported(near_pt, 3.0f);
                    bool far_ok = near_ok && esc_floor.supported(far_pt, 4.0f);
                    bot_point end = {eye.x + 3.0f * ca, eye.y + 3.0f * sa, eye.z};
                    float clear = clearance(eye, end, me.unit_index);
                    if (far_ok && clear > best) {
                        best = clear;
                        b.escape_heading = angle;
                    } else if (near_ok && clear > fallback_best) {
                        fallback_best = clear;
                        fallback_heading = angle;
                    }
                }
                if (best < 0.f)
                    b.escape_heading = fallback_heading;
                b.escape_until = tick + (b.still_windows >= 2 ? 36 : 24);
                if (b.still_windows >= 3 && !fight) {
                    bot_point fresh_goal = here;
                    if (bot_nav_roam_from(here, random_choice(b), &fresh_goal))
                        b.goal = fresh_goal;
                }
            }
        }
        b.check_tick = tick + 36;
        b.check_position = here;
    }
    if (!campaign && parent == NONE && !fresh) {
        if (!b.launch_tick && tick % 6 == s.slot % 6 &&
            bot_nav_lift(here, 1.75f, &b.launch_from, &b.launch_exit))
            b.launch_tick = tick;
        if (b.launch_tick) {
            float x = here.x - b.launch_from.x, y = here.y - b.launch_from.y;
            float dx = b.launch_exit.x - b.launch_from.x, dy = b.launch_exit.y - b.launch_from.y;
            if (here.z - b.launch_from.z > 1.5f && x * dx + y * dy > 1.f &&
                unit.object.linear_velocity.k > 1.f) {
                ++s.launches;
                b.launch_tick = 0;
            } else if (tick - b.launch_tick > 60)
                b.launch_tick = 0;
        }
    } else
        b.launch_tick = 0;
    if (b.interest != b.approach_object || parent != NONE || fresh) {
        b.approach_object = b.interest;
        b.entry_since = tick;
        b.entry_attempt = 0;
    } else if (b.interest != NONE && b.desired_seat == NONE &&
               tick - b.entry_since > (campaign ? 2 : 5) * game_time_globals->ticks_per_second) {
        // Unreachable or obstructed item: blacklist for 20s and resume tactical plan.
        add_avoid(b, b.interest, tick + 600);
        b.interest = NONE;
        b.next_plan = tick;
    } else if (b.desired_seat != NONE && b.interest != NONE &&
               tick - b.entry_since > 8 * game_time_globals->ticks_per_second) {
        // Unreachable vehicle seat (e.g. elevated deck or blocked doorway): blacklist and move on.
        add_avoid(b, b.interest, tick + 600);
        b.interest = NONE;
        b.desired_seat = NONE;
        b.next_plan = tick;
    } else if (b.desired_seat != NONE && b.interest != NONE && distance(here, b.seat_marker) < 2.4f &&
               tick - b.entry_since > 30) {
        ++b.entry_attempt;
        if (b.entry_attempt >= 6) {
            add_avoid(b, b.interest, tick + 600);
            b.interest = NONE;
            b.desired_seat = NONE;
        }
        b.entry_since = tick;
        b.next_plan = tick;
    }
    // === STAGE 3A: PURE-PURSUIT RACING LINE ===
    auto step = inviting ? origin(recruit)
                         : (ferry_waiting_carrier ? origin(ferry.pickup_unit) : steer(b, here, tick, jump));
    float drive_turn_ahead = 0.f;
    if (driving && !flying && !inviting && !ferry_waiting_carrier && b.waypoint < b.count)
        compute_vehicle_pure_pursuit(b, parent, me.unit_index, crew_driver, here, step, drive_turn_ahead);
    // Opportunistic splatter veer: if an exposed enemy on foot is just off our planned path ahead
    // on a clear drivable lane, swerve briefly to run them over without abandoning the whole route!
    // (Skip when riding an unarmed solo transport so ambush dismounts still trigger cleanly.)
    if (!campaign && driving && !flying && fight && enemy.vehicle == NONE && !b.riding_transport && !inviting &&
        !ferry_waiting_carrier && !driver_staging_flag && enemy.range >= 3.2f && enemy.range <= 16.5f) {
        const auto *svo = bot_get_object_datum(parent);
        bool fast_splatter_veh = svo && svo->bounding_radius < 3.8f && !h3bots::heavy_tank(parent, *svo) &&
                                 s.vehicle_type != _vehicle_type_turret;
        if (fast_splatter_veh) {
            float vyaw = atan2f(svo->forward.j, svo->forward.i);
            float vspeed = sqrtf(svo->linear_velocity.i * svo->linear_velocity.i +
                                 svo->linear_velocity.j * svo->linear_velocity.j);
            float e_yaw = atan2f(enemy.feet.y - here.y, enemy.feet.x - here.x);
            float max_veer = b.vehicle_tour.reckless ? 0.72f : 0.48f;
            if (vspeed > 3.2f && fabsf(h3bots::angle(e_yaw - vyaw)) <= max_veer) {
                float t_lead = enemy.range / (vspeed > 4.f ? vspeed : 4.f);
                if (t_lead > 0.65f)
                    t_lead = 0.65f;
                bot_point pred = {enemy.feet.x + enemy.velocity.i * t_lead,
                                  enemy.feet.y + enemy.velocity.j * t_lead, enemy.feet.z};
                const auto vk_sp = h3bots::vehicle_kinematics(s.vehicle_type, false, b.vehicle_has_gunner_seat);
                if (vehicle_swept_clearance({here.x, here.y, here.z + 0.45f}, {pred.x, pred.y, pred.z + 0.45f},
                                            e_yaw, vk_sp.hull_half_width, parent, me.unit_index) >= 0.92f) {
                    step = pred;
                    drive_turn_ahead = 0.f;
                }
            }
        }
    }
    float heading = atan2f(step.y - here.y, step.x - here.x);
    if (campaign && parent == NONE && b.link < 0) {
        // Native sector paths can end at the base of a reachable dock or stair.
        // Jump toward a supported upper surface when it is within a running step.
        auto ledge = b.goal;
        if (distance(here, ledge) > 1.8f)
            ledge = step;
        float rise = ledge.z - here.z;
        WalkTerrain terrain = {me.unit_index, b.interest};
        if (rise > .42f && rise < 1.15f && distance(here, ledge) < 1.8f && terrain.supported(ledge, .18f) &&
            terrain.supported(here, .2f)) {
            bot_point head = here, above = here;
            head.z += .65f;
            above.z += .65f + rise;
            if (clearance(head, above, me.unit_index) > .99f) {
                heading = atan2f(ledge.y - here.y, ledge.x - here.x);
                jump = true;
            }
        }
    }
    float desired = heading, pitch = 0;
    bool strongsiding =
        !campaign && parent == NONE && !throw_ready && tick >= b.throw_until &&
        h3bots::should_strongside(b.taking_cover && b.has_real_cover && distance(here, b.cover_goal) > .7f,
                                  unit.object.shield_vitality, fight, enemy.range);
    const auto veh_arch =
        parent != NONE ? h3bots::classify_vehicle(s.vehicle_type, h3bots::weapon_reporting_type(info),
                                                  bot_get_object_datum(parent) &&
                                                      h3bots::heavy_tank(parent, *bot_get_object_datum(parent)))
                       : h3bots::VehicleArchetype::none;
    const auto vc = h3bots::vehicle_combat_profile(veh_arch);
    bool in_weapon_range =
        (parent != NONE && enemy.range <= vc.engage_max) || enemy.range <= wp.reach ||
        (!campaign && kind == WeaponKind::plasma_pistol && enemy.range < h3bots::mp_emp_range);
    bool aiming_at_enemy =
        fight && !strongsiding && (in_weapon_range || finisher || !s.objective) && !boarding && !crew_driver &&
        !(driving && b.riding_transport) && (!driving || flying || enemy.range <= vc.engage_max);
    float target_yaw = heading, target_pitch = 0;
    if (strongsiding) {
        // MLG Strongsiding: face away along our cover sprint and pitch head straight down to tuck head hitbox!
        desired = heading;
        pitch = -1.22f;
    } else if (aiming_at_enemy) {
        if (parent == NONE)
            unit_get_camera_position(me.unit_index, &eye_pos);
        if (overcharge && enemy_killable_vehicle)
            enemy.target = point(bot_get_object_datum(enemy.vehicle)->bounding_center);
        if (!campaign && wp.blast && enemy.vehicle == NONE) {
            bot_point ground = enemy.feet;
            ground.z += .08f;
            if (h3bots::clear_shot(eye, ground, me.unit_index, enemy.unit, NONE))
                enemy.target = ground;
        }
        enemy.velocity = b.target_velocity;
        b.last_aim = enemy.target;
        int barrel = overcharge ? info->triggers[0].barrel_index : 0;
        aim_at_enemy(b, enemy, info, eye_pos, profile, wp.precision() || kind == WeaponKind::laser, barrel,
                     dt, s.slot, target_yaw, target_pitch);
        desired = target_yaw;
        pitch = target_pitch;
    } else if (!campaign && !fight && !driving && tick < b.damage_cue_until) {
        // Shot from outside FOV: whip camera toward Halo 3's directional red damage indicator!
        desired = b.damage_cue_yaw;
        pitch = h3bots::limit(b.damage_cue_pitch, .75f);
    } else if (!fight && !driving && b.last_visible_enemy != NONE &&
               (recharging_in_cover || (tick - b.last_seen_tick) * dt < (difficulty >= 4 ? 2.0f : 1.35f))) {
        // Pre-aim the corner while recharging shields to bait & ambush over-aggressive chasers!
        float x = b.last_aim.x - eye.x, y = b.last_aim.y - eye.y;
        desired = atan2f(y, x);
        pitch = atan2f(b.last_aim.z - eye.z, sqrtf(x * x + y * y));
    } else if (!campaign && !fight && !driving && parent == NONE && b.interest == NONE && b.link < 0 &&
               b.radar_tick > 0 && (tick - b.radar_tick) <= 10 &&
               b.radar_range < (difficulty >= 3 ? 9.5f : 7.8f)) {
        // Pre-aim incoming 25m motion-tracker red dots before they round the doorway!
        float x = b.radar_pos.x - eye.x, y = b.radar_pos.y - eye.y;
        desired = atan2f(y, x);
        pitch = atan2f(b.radar_pos.z + .52f - eye.z, sqrtf(x * x + y * y));
    } else if (!campaign && !fight && !driving && parent == NONE && tm_self &&
               distance(here, b.goal) < 2.5f) {
        auto my_job = tm_self->job(s.slot);
        bool holding_post = my_job == h3bots::TeamMind::SquadJob::flag_returner ||
                            my_job == h3bots::TeamMind::SquadJob::perimeter_guard ||
                            my_job == h3bots::TeamMind::SquadJob::hill_anchor ||
                            eng_mode == _game_engine_infection;
        if (holding_post) {
            desired = tm_self->watch_sector_yaw(s.slot, b.goal);
            pitch = 0.f;
        }
    }
    if (b.interest == enemy.vehicle && enemy.tank && b.desired_seat != NONE)
        throw_ready = false;
    if (throw_ready || tick < b.throw_until) {
        bot_point nade_pt = b.pre_nade_active ? b.pre_nade_aim : b.last_seen;
        nade_pt.z += b.pre_nade_active ? 0.20f : 0.35f;
        int gtype = (fight && enemy_killable_vehicle)
                        ? h3bots::select_anti_vehicle_grenade(unit.unit.desired_grenade_index,
                                                              unit.unit.grenade_counts)
                        : h3bots::select_grenade(unit.unit.desired_grenade_index, unit.unit.grenade_counts);
        if (!campaign && !b.pre_nade_active) {
            if (fight) {
                float lead_t = h3bots::limit(throw_range / 12.5f, .55f);
                nade_pt.x += b.target_velocity.i * lead_t;
                nade_pt.y += b.target_velocity.j * lead_t;
            }
            if (gtype == 0 && enemy.vehicle == NONE && throw_range >= 5.2f && throw_range <= 11.5f) {
                // MLG Floor-Bounce "Nade-Shot": bounce Frag 66% of the way to feet so post-bounce fuse pops shields!
                bot_point bounce = {eye.x + (nade_pt.x - eye.x) * .66f, eye.y + (nade_pt.y - eye.y) * .66f,
                                    b.last_seen.z + .08f};
                if (clearance(eye, bounce, me.unit_index, enemy.unit) > .90f)
                    nade_pt = bounce;
            }
        }
        // Halo 3 Spartan grenade throw speed ~12.5 WU/s (38 m/s) under world gravity ~3.55 WU/s^2.
        const float nade_v0 = (gtype == 2) ? 13.5f : 12.5f;
        const float nade_g = 3.55f;
        float x = nade_pt.x - eye.x, y = nade_pt.y - eye.y;
        float nyaw = atan2f(y, x);
        float npitch = 0.f, flight_t = 0.f;
        if (h3bots::solve_ballistic_arc(eye, nade_pt, nade_v0, nade_g, false, npitch, &flight_t)) {
            if (throw_ready && tick >= b.throw_until && flight_t > 0.14f) {
                // Verify throw clears nearby doorway lintels, window frames, and ceilings in the first half of arc.
                bot_point p_mid = h3bots::sample_ballistic_point(eye, nyaw, npitch, nade_v0, nade_g, flight_t * 0.45f);
                long ign_target = fight ? (shot_vehicle != NONE ? shot_vehicle : enemy.unit) : NONE;
                if (clearance(eye, p_mid, me.unit_index, ign_target) < 0.94f) {
                    throw_ready = false;
                }
            }
            if (throw_ready || tick < b.throw_until) {
                desired = nyaw;
                pitch = h3bots::limit(npitch, 1.35f);
            }
        } else if (tick >= b.throw_until) {
            throw_ready = false;
        }
    }
    if (bot_get_object_datum(b.interest) && parent == NONE && distance(here, b.goal) < 2.f &&
        b.desired_seat != NONE && !throw_ready && tick >= b.throw_until) {
        real_point3d camera;
        unit_get_camera_position(me.unit_index, &camera);
        bot_point m = b.seat_marker;
        float x = m.x - camera.x, y = m.y - camera.y;
        desired = atan2f(y, x);
        pitch = atan2f(m.z - camera.z, sqrtf(x * x + y * y));
    }
    // === STAGE 3B: GROUND VEHICLE LOCOMOTION (MPC + TANK AVOIDANCE) ===
    GroundDrivePlan gdp = {1.f, 0.f, heading, false, {}};
    if (driving && !flying)
        gdp = compute_ground_vehicle_steering(b, me, parent, here, step, drive_turn_ahead, crew_driver,
                                              aiming_at_enemy, vc, tick, heading, desired);
    // Look down at desired weapon/equipment pickups in BOTH Campaign and MP so Halo 3's prompt cone activates
    // (never override an active grenade windup!).
    bool pickup_is_touch_powerup = false;
    if (!campaign && b.interest != NONE && b.desired_seat == NONE) {
        if (const auto *io = bot_get_object_datum(b.interest);
            io && io->object_type == _object_type_equipment &&
            equipment_definition_get_type(io->definition_index, 0) == 1)
            pickup_is_touch_powerup = true;
    }
    if (b.desired_seat == NONE && b.interest != NONE && !pickup_is_touch_powerup && parent == NONE &&
        !throw_ready && tick >= b.throw_until &&
        (!fight || enemy.range > (campaign ? 3.f : 6.5f)) && bot_get_object_datum(b.interest) &&
        distance(here, origin(b.interest)) < (campaign ? 1.4f : 1.85f)) {
        real_point3d cam;
        unit_get_camera_position(me.unit_index, &cam);
        bot_point item = origin(b.interest);
        float dx = item.x - cam.x, dy = item.y - cam.y;
        desired = atan2f(dy, dx);
        pitch = atan2f(item.z - cam.z, sqrtf(dx * dx + dy * dy));
    }
    if (s.objective && b.interest == NONE && b.objective_item != NONE &&
        bot_get_object_datum(b.objective_item) && distance(here, b.goal) < 2.f) {
        bot_point item =
            campaign && bot_get_object_datum(b.objective_item)->object_type == _object_type_vehicle
                ? b.goal
                : origin(b.objective_item);
        desired = atan2f(item.y - eye.y, item.x - eye.x);
        pitch = atan2f(item.z + .15f - eye.z,
                       sqrtf((item.y - eye.y) * (item.y - eye.y) + (item.x - eye.x) * (item.x - eye.x)));
    }
    // === STAGE 3C: FLYING VEHICLE 3D AVOIDANCE ===
    float fly_ground_clear = 1.f;
    if (flying && driving)
        fly_ground_clear = compute_flying_vehicle_avoidance(b, me, parent, here, fight, enemy.range, a, desired, pitch, jump);
    bot_point narrow_step;
    bool narrow = campaign && parent == NONE && campaign_bot_narrow_approach(narrow_step);
    if (narrow) {
        heading = atan2f(narrow_step.y - here.y, narrow_step.x - here.x);
        desired = heading;
        pitch = 0.f;
    }
    // Film-derived human movement personas (0=Mint Blitz angle-checker/erratic strafer,
    // 1=Krillin Frenzy diagonal/crouch-tapper, 2=Balanced human):
    const int human_style = s.slot % 3;
    const bool free_roam_look = !campaign && !fight && !driving && !directive_active && parent == NONE && !strongsiding &&
                                !recharging_in_cover && b.interest == NONE && b.objective_item == NONE &&
                                b.link < 0 && !throw_ready && tick >= b.throw_until &&
                                (b.last_visible_enemy == NONE || (tick - b.last_seen_tick) * dt >= 2.0f) &&
                                !(b.radar_tick > 0 && (tick - b.radar_tick) <= 6 && b.radar_range < 8.2f);
    if (free_roam_look) {
        if (tick >= b.glance_until && tick >= b.next_glance) {
            const unsigned r = random_choice(b);
            const float sign = (r & 1u) ? 1.f : -1.f;
            const float mag = human_style == 0 ? (.48f + ((r >> 1) % 78) * .01f)   // Mint: 28..72 deg angle checks
                              : human_style == 1 ? (.42f + ((r >> 1) % 62) * .01f) // Krillin: 24..60 deg diagonal scan
                                                 : (.32f + ((r >> 1) % 52) * .01f);
            b.glance_yaw = sign * mag;
            b.glance_pitch = (((int)((r >> 8) % 21)) - 8) * .01f; // slight high-ground/floor check (-0.08..+0.12)
            b.glance_until = tick + 8 + (int)((r >> 13) % 12);    // hold glance 0.27..0.63s
            b.next_glance = b.glance_until + (human_style == 0 ? 22 : 30) + (int)((r >> 17) % 42);
        }
        if (tick < b.glance_until) {
            desired = h3bots::angle(heading + b.glance_yaw);
            pitch = h3bots::limit(pitch + b.glance_pitch, .45f);
        }
    } else {
        b.glance_until = 0;
    }
    // Smooth human steering camera when driving ground vehicles (avoid twitchy 12 rad/s wheel snaps).
    bool urgent_turn = (driving && !flying && !aiming_at_enemy)
                           ? (gdp.nose_clear < 0.42f || tick < b.reverse_until)
                           : (driving || aiming_at_enemy || strongsiding || tick < b.damage_cue_until || difficulty >= 4);
    h3bots::turn(desired, dt, profile, b.yaw, b.yaw_rate, urgent_turn);
    h3bots::turn(pitch, dt, profile, b.pitch, b.pitch_rate, urgent_turn);
    a.facing.yaw = h3bots::wire_yaw(b.yaw);
    a.facing.pitch = h3bots::limit(b.pitch, 1.49f);
    if (seat && aiming_at_enemy) {
        real_vector3d x = {1, 0, 0}, y = {0, 1, 0}, z = {0, 0, 1};
        if (unit_adjust_first_person_camera(me.unit_index, &x)) {
            // Retail rotates seat-local facing into world space on input.
            unit_adjust_first_person_camera(me.unit_index, &y);
            unit_adjust_first_person_camera(me.unit_index, &z);
            real_vector3d direction;
            vector3d_from_euler_angles2d(&direction, &a.facing);
            real_vector3d local = {dot_product3d(&direction, &x), dot_product3d(&direction, &y),
                                   dot_product3d(&direction, &z)};
            euler_angles2d_from_vector3d(&a.facing, &local);
            a.facing.yaw = h3bots::wire_yaw(a.facing.yaw);
            a.facing.pitch = h3bots::limit(a.facing.pitch, 1.49f);
        }
    }

    // Film-calibrated erratic human strafe rhythm + Gandhi-hops + traversal hops!
    if (!campaign && tick >= b.strafe_until) {
        const unsigned r = random_choice(b);
        b.strafe_dir = (r % 6 == 0) ? b.strafe_dir : -b.strafe_dir;
        if (human_style == 0) {
            // Mint Blitz: asymmetric rapid strafe reversals (~28-30 flips/min), mixing 0.17s micro-jukes & 0.50s pulls
            b.strafe_until = tick + ((r & 3u) == 0 ? (11 + (int)((r >> 2) % 9)) : (5 + (int)((r >> 2) % 8)));
        } else if (human_style == 1) {
            // Krillin Frenzy: high-tempo diagonal strafe (~20-24 flips/min)
            b.strafe_until = tick + 8 + (int)((r >> 2) % 14);
        } else {
            b.strafe_until = tick + 10 + (int)((r >> 2) % 18);
        }
        const int gandhi_mod = human_style == 1 ? 5 : 9;
        if (fight && parent == NONE && b.link < 0 && b.interest == NONE && !retreat &&
            enemy.range > 7.5f && enemy.range < 18.f && (random_choice(b) % gandhi_mod == 0)) {
            jump = true;
            b.gandhi_until = tick + 16;
        }
    }
    // Natural human traversal hops (8.5-12.3/min across open lanes & corners; never hop into a lift/man-cannon!)
    bool near_lift_wp =
        b.link >= 0 || (b.waypoint < b.count && b.route[b.waypoint].link_kind == 1 &&
                        distance(here, b.route[b.waypoint].position) < 4.5f);
    if (free_roam_look && !near_lift_wp && tick >= b.next_hop) {
        jump = true;
        if (human_style == 1)
            b.gandhi_until = tick + 11; // Krillin signature mid-air crouch hop
        const int base_hop = human_style == 0 ? 175 : 125; // Mint ~8.5/min, Krillin/Balanced ~12/min
        b.next_hop = tick + base_hop + (int)(random_choice(b) % 75);
    }

    float relative = heading - b.yaw;
    a.move.x = cosf(relative);
    a.move.y = sinf(relative);
    float splatter_closing = 0.f;
    float splatter_dodge_heading = 0.f;
    if (!campaign && fight && enemy.vehicle != NONE && parent == NONE && b.link < 0) {
        float rx = here.x - enemy.feet.x, ry = here.y - enemy.feet.y;
        float rlen = sqrtf(rx * rx + ry * ry);
        if (rlen > .1f) {
            splatter_closing = (enemy.velocity.i * rx + enemy.velocity.j * ry) / rlen;
            float px = -enemy.velocity.j, py = enemy.velocity.i;
            if (px * rx + py * ry < 0.f) {
                px = -px;
                py = -py;
            }
            splatter_dodge_heading = atan2f(py, px);
        }
    }
    bool boarding_enemy_plat = enemy_is_platform && parent == NONE && b.route_platform != enemy.vehicle;
    // === STAGE 4A: VEHICLE DRIVING ACTUATORS ===
    if (driving) {
        apply_vehicle_driving_controls(b, tm_self, parent, here, eye, flying, crew_driver, fight, enemy,
                                       enemy_is_platform, vc, gdp, fly_ground_clear, target_yaw, relative, tick, a);
    } else if (holding_platform_shot && enemy.range < 6.5f && b.link < 0) {
        // Hold steady footing on the Elephant's upper bridge behind the open cockpit to finish the driver!
        a.move.x = 0.f;
        a.move.y = 0.f;
    } else if (recharging_in_cover) {
        // Hold still behind cover and crouch off the enemy's motion tracker while shields recharge!
        a.move.x = 0;
        a.move.y = 0;
        a.flags |= 1;
    } else if (!campaign && !enemy_is_platform &&
               h3bots::should_dodge_splatter(fight && enemy.vehicle != NONE, enemy.range, splatter_closing) &&
               parent == NONE && b.link < 0) {
        // Matador Anti-Splatter Dodge: sidestep perpendicular to the charging vehicle's bumper + jump for hijack!
        a.move.x = cosf(splatter_dodge_heading - b.yaw);
        a.move.y = sinf(splatter_dodge_heading - b.yaw);
        jump |= enemy.range < 3.8f;
    } else if (enemy.dangerous_melee && !melee_weapon && enemy.range < 6.5f && b.interest == NONE &&
               b.link < 0 && parent == NONE && !retreat) {
        // Kite Sword / Hammer / Shotgun rushers backward while strafing!
        a.move.x = -.95f;
        a.move.y = b.strafe_dir * .52f;
        jump |= enemy.range < 2.6f;
    } else if (fight && !directive_active && !s.objective && !retreat && !finisher && !boarding_enemy_plat &&
               !enemy_is_platform &&
               enemy.range < (campaign ? MIN(9.f, wp.ideal + 2.f) : MAX(14.f, wp.ideal + 4.f)) &&
               b.link < 0 && b.interest == NONE && parent == NONE &&
               (campaign || enemy.range < wp.minimum ||
                h3bots::clear_shot(point(eye_pos), enemy.target, me.unit_index, enemy.unit, shot_vehicle, parent))) {
        if (campaign) {
            a.move.x = enemy.range < wp.minimum ? -.65f : .3f;
            a.move.y = ((tick / (45 + s.slot % 16) + s.slot) & 1) ? .75f : -.75f;
        } else if (kind == WeaponKind::melee) {
            a.move.x = 1.f;
            a.move.y = b.strafe_dir * .32f;
        } else if (kind == WeaponKind::shotgun) {
            a.move.x = enemy.range > 1.8f ? .92f : .15f;
            a.move.y = b.strafe_dir * .65f;
        } else {
            a.move.x = enemy.range < wp.minimum ? -.72f : (enemy.range > wp.ideal + 2.f ? .45f : .08f);
            a.move.y = b.strafe_dir * .88f;
            if (h3bots::should_duel_crouch_dip(difficulty, fight, wp.precision(), enemy.range, tick, s.slot))
                a.flags |= 1;
        }
    } else if (!campaign && strongsiding) {
        // Juke laterally while Strongsiding into cover so trailing bullets miss!
        a.move.x = .92f;
        a.move.y = b.strafe_dir * .38f;
    }
    if (!campaign && parent == NONE && b.link < 0 && !recharging_in_cover) {
        // 1. Walk around any parked vehicle directly blocking our foot path (not just when boarding).
        if (b.interest == NONE) {
            bot_point look_pt = {here.x + cosf(heading) * 4.0f, here.y + sinf(heading) * 4.0f, here.z};
            c_object_iterator<object_datum> vobs;
            vobs.begin(1 << _object_type_vehicle, 0);
            while (vobs.next()) {
                const auto *vo = vobs.get_datum();
                if (!vo || vo->parent_object_index != NONE || vo->bounding_radius >= 3.8f)
                    continue;
                if (distance(here, point(vo->position)) > vo->bounding_radius + 4.5f)
                    continue;
                bot_point detour = {};
                if (h3bots::vehicle_hull_detour(here, look_pt, point(vo->position),
                                                vo->bounding_radius * .65f + .35f, detour)) {
                    float dh = atan2f(detour.y - here.y, detour.x - here.x);
                    a.move.x = cosf(dh - b.yaw);
                    a.move.y = sinf(dh - b.yaw);
                    break;
                }
            }
        }
        // 2. Doorway teammate pass-around ("excuse me"): step slightly right if an ally blocks directly ahead.
        if (tm_self && tm_self->teammate_blocking_ahead(s.slot, here, heading))
            a.move.y = h3bots::limit(a.move.y - .55f, 1.f);
        // 3. Halo 3 crouch-jump tuck: tuck legs after takeoff through apex on jump links for clean ledge clearance.
        if (b.link == 2) {
            const int lt = tick - b.link_tick;
            if (lt >= 4 && lt <= 18 && unit.object.linear_velocity.k > -.45f)
                a.flags |= 1;
            else if (lt < 4)
                a.flags &= ~1u;
        } else if (unit.object.linear_velocity.k > .35f && (b.still_windows > 0 || tick < b.escape_until)) {
            a.flags |= 1;
        }
    }
    if (fight && parent == NONE && b.link < 0 && b.interest == NONE && b.objective_item == NONE && !jump) {
        if (!campaign && game_engine_has_teams()) {
            unsigned active_bots = roster | local_bot_mask;
            for (int i = 0; i < 16; ++i) {
                const auto &ally = brains[i].stats;
                if (!(active_bots & (1u << i)) || ally.unit == NONE || i == s.slot || ally.team != s.team)
                    continue;
                float range = distance(here, ally.position);
                if (range > .1f && range < 2.6f) {
                    spacing.x += (here.x - ally.position.x) / range;
                    spacing.y += (here.y - ally.position.y) / range;
                }
            }
        }
        // Keep a formation through close fights without leaving the path to
        // a switch, a boarding marker or a jump link.
        a.move.x += .35f * (spacing.x * cosf(b.yaw) + spacing.y * sinf(b.yaw));
        a.move.y += .35f * (spacing.y * cosf(b.yaw) - spacing.x * sinf(b.yaw));
        float speed = sqrtf(a.move.x * a.move.x + a.move.y * a.move.y);
        if (speed > 1.f) {
            a.move.x /= speed;
            a.move.y /= speed;
        }
    }
    // Settle the reticle for an exposed head instead of dragging a burst across it.
    if (!s.objective && parent == NONE && b.link < 0 && b.interest == NONE && !retreat && fight &&
        wp.precision() && b.last_shields <= .02f && enemy.range > 3.f && enemy.range <= wp.reach) {
        a.move.x *= .35f;
        a.move.y *= .20f;
    }
    if (b.interest != NONE && b.desired_seat != NONE && parent == NONE) {
        float x = b.goal.x - here.x, y = b.goal.y - here.y;
        if (x * x + y * y < .25f) {
            a.move.x = 0;
            a.move.y = 0;
        }
    }
    // Fix the sprint-past pickup bug: enter prompt cleanly and halt once prompt is active
    // until the 7-tick action_flags |= 2 swap completes!
    if (!campaign && b.interest != NONE && b.desired_seat == NONE && !pickup_is_touch_powerup &&
        parent == NONE && !retreat && (!fight || enemy.range > 6.5f) && bot_get_object_datum(b.interest)) {
        bot_point ip = origin(b.interest);
        float ix = here.x - ip.x, iy = here.y - ip.y;
        float xy_d = sqrtf(ix * ix + iy * iy);
        float dz = fabsf(here.z - ip.z);
        if ((b.interact_object == b.interest && b.interact_ticks > 0) || (xy_d < .32f && dz < .55f)) {
            a.move.x = 0;
            a.move.y = 0;
            jump = false;
        } else if (xy_d < .65f && dz < .65f) {
            a.move.x *= .65f;
            a.move.y *= .65f;
        }
    }
    if (s.objective && distance(here, b.goal) < .4f && !retreat) {
        a.move.x = 0;
        a.move.y = 0;
    }
    if (finisher && b.link < 0 &&
        (!s.objective || carrying || (distance(here, step) > .4f && cosf(heading - b.yaw) > .7f))) {
        a.move.x = 1.f;
        a.move.y = 0;
    }
    if (tick < b.escape_until && !driving && (!b.geometry_route || b.still_windows >= 2)) {
        a.move.x = cosf(b.escape_heading - b.yaw);
        a.move.y = sinf(b.escape_heading - b.yaw);
        if (campaign && b.still_windows >= 2 && b.escape_until - tick < 12)
            a.flags |= 1;
    }
    if (parent == NONE && b.link < 0 && b.route_platform == NONE && (a.move.x != 0.f || a.move.y != 0.f)) {
        // Universal ledge/void safety guard (both Campaign & MP) applied AFTER strafing, spacing,
        // kiting, finisher, and stuck-escape so bots never walk, strafe, or hop off Guardian/Construct
        // cliffs or railings into bottomless voids.
        WalkTerrain floor = {me.unit_index, NONE};
        float movement = b.yaw + atan2f(a.move.y, a.move.x);
        float cm = cosf(movement), sm = sinf(movement);
        bot_point near_pt = {here.x + .75f * cm, here.y + .75f * sm, here.z};
        bot_point far_pt = {here.x + 1.45f * cm, here.y + 1.45f * sm, here.z};
        bot_point chest = {here.x, here.y, here.z + .50f};
        bot_point lookahead = {near_pt.x, near_pt.y, near_pt.z + .50f};
        // Stricter drop threshold when strafing/backpedaling in combat; deeper drop check for void cliffs.
        const bool lateral_or_back = fight && (a.move.x < .15f || fabsf(a.move.y) > .25f);
        const float near_drop = campaign ? 4.0f : (lateral_or_back ? 3.2f : 5.0f);
        const float far_drop = campaign ? 4.5f : (lateral_or_back ? 3.8f : 5.8f);
        const bool wall_blocking = clearance(chest, lookahead, me.unit_index) <= .96f;
        const bool near_safe = floor.supported(near_pt, near_drop);
        const bool far_safe = near_safe && floor.supported(far_pt, far_drop);
        if (!wall_blocking && (!near_safe || !far_safe)) {
            a.move = {};
            jump = false;
            b.strafe_dir = -b.strafe_dir;
            if (!near_safe)
                b.next_plan = tick;
            const float sides[] = {.65f, -.65f, 1.25f, -1.25f, 1.90f, -1.90f, 2.55f, -2.55f, 3.14159265f};
            for (float side : sides) {
                float angle = movement + side;
                float ca = cosf(angle), sa = sinf(angle);
                bot_point e1 = {here.x + .75f * ca, here.y + .75f * sa, here.z};
                bot_point e2 = {here.x + 1.45f * ca, here.y + 1.45f * sa, here.z};
                if (floor.supported(e1, 2.2f) && floor.supported(e2, 3.5f)) {
                    a.move.x = .78f * cosf(angle - b.yaw);
                    a.move.y = .78f * sinf(angle - b.yaw);
                    break;
                }
            }
        } else if (jump && !campaign) {
            // Never trigger an optional combat/traversal hop if the ballistic landing ahead goes off a ledge!
            bot_point hop_far = {here.x + 2.25f * cm, here.y + 2.25f * sm, here.z};
            if (!floor.supported(hop_far, 4.5f))
                jump = false;
        }
    }
    if (narrow) {
        // A combat strafe or random recovery turn can run off one shoulder
        // of a shelf. Face along it and keep the normal jump for a raised lip.
        a.move.x = cosf(heading - b.yaw);
        a.move.y = sinf(heading - b.yaw);
        jump = b.still_windows && tick % 24 == 0;
    }
    if (inviting || ferry_waiting_carrier || driver_staging_flag || cmd_muster_wait) {
        if ((driver_staging_flag || cmd_muster_wait) && !inviting && !ferry_waiting_carrier) {
            a.move.x = trip > 8.5f && cosf(relative) > .4f ? .55f : 0.f;
        } else {
            float stop_dist = ferry_waiting_carrier ? 3.8f : 9.f;
            a.move.x = distance(here, step) > stop_dist && cosf(relative) > .5f ? .32f : 0.f;
        }
        if (a.move.x == 0.f)
            a.move.y = 0.f;
        // The analog pulse is recorded in films. Leave weapon fire released.
        float horn_t = inviting ? invite_age : (ferry_waiting_carrier ? ferry_wait_age : (tick % 90) * dt);
        if ((inviting || ferry_waiting_carrier) && h3bots::honk(horn_t))
            a.primary = 1;
    }
    bool dual_wielding = parent == NONE && unit.unit.current_weapon_indices[0] != NONE &&
                         unit.unit.current_weapon_indices[1] != NONE;
    a.unit_valid = 1;
    a.unit_flags = unit.unit.unit_input_flags;
    a.weapons = unit.unit.desired_weapon_set;
    if (switching && (unsigned)wanted < 4) {
        a.weapons.weapon_indices[0] = (signed char)wanted;
        a.weapons.weapon_indices[1] = NONE;
        dual_wielding = false;
    } else if (!campaign && h3bots::should_drop_dual_wield(dual_wielding, fight ? enemy.range : 0.f,
                                                           throw_ready || tick < b.throw_until)) {
        a.weapons.weapon_indices[1] = NONE;
        dual_wielding = false;
    }
    int preferred_grenade = b.pre_nade_active ? 0
                            : (!campaign && fight && enemy_killable_vehicle)
                                ? h3bots::select_anti_vehicle_grenade(unit.unit.desired_grenade_index,
                                                                      unit.unit.grenade_counts)
                                : unit.unit.desired_grenade_index;
    a.grenade = (signed char)h3bots::select_grenade(preferred_grenade, unit.unit.grenade_counts);
    if (fight && (!campaign || !s.objective || retreat) && parent == NONE && b.link < 0 &&
        b.interest == NONE && !jump && !strongsiding) {
        if (enemy.range > 7.f && enemy.range < 32.f && tick >= b.next_dip) {
            b.crouch_until = tick + (int)ceilf(.25f / dt);
            const float dip_delay =
                difficulty >= 4 ? (.65f + (random_choice(b) % 55) * .01f) : (1.1f + (random_choice(b) % 85) * .01f);
            b.next_dip = tick + (int)ceilf(dip_delay / dt);
        }
        bool cover_sprint = !campaign &&
                            h3bots::should_uncrouch_for_cover_run(retreat, distance(here, b.cover_goal),
                                                                  b.low_shield_ticks);
        if (!cover_sprint && h3bots::duel_crouch(unit.object.shield_vitality, enemy.range, tick < b.crouch_until))
            a.flags |= 1;
    }
    // Gandhi-hop: rapid mid-air crouch tap during BR jumps to bounce head/legs hitbox!
    if (!campaign && parent == NONE && tick < b.gandhi_until && ((tick >> 1) & 1))
        a.flags |= 1;
    // Rocket / Fuel-Rod Jump-Shot: jump right as we line up a blast shot at ground targets (4.5..17 WU)
    // to fire downward into their feet for guaranteed splash damage!
    if (!campaign && parent == NONE && fight && wp.blast && enemy.vehicle == NONE && !retreat &&
        enemy.range > 4.5f && enemy.range < 17.f && b.link < 0 && !jump && (tick % 36) < 6 &&
        h3bots::clear_shot(eye, enemy.feet, me.unit_index, enemy.unit, NONE)) {
        WalkTerrain rj_floor = {me.unit_index, NONE};
        float rj_move = (a.move.x != 0.f || a.move.y != 0.f) ? (b.yaw + atan2f(a.move.y, a.move.x)) : b.yaw;
        bot_point rj_land = {here.x + 2.0f * cosf(rj_move), here.y + 2.0f * sinf(rj_move), here.z};
        if (rj_floor.supported(rj_land, 4.0f))
            jump = true;
    }
    // MLG Radar-Crouch Ambush: drop off enemy 25m radar around tight corners with Shotgun/Sword/Hammer!
    if (!campaign && !fight && !s.objective && parent == NONE && b.interest == NONE && b.link < 0 && !jump &&
        (kind == WeaponKind::shotgun || kind == WeaponKind::melee) && b.radar_tick > 0 &&
        (tick - b.radar_tick) <= 6 && b.radar_range < 7.2f) {
        a.flags |= 1;
        if (b.radar_range < 4.5f) {
            a.move.x *= 0.25f;
            a.move.y *= 0.25f;
        }
    }

    player_find_action_context(player_index, &a.action_context);
    apply_interaction(b, unit, a, info, fresh);
    if (jump && !b.was_jump_tap)
        a.flags |= 1u << 1;
    b.was_jump_tap = jump;

    // Smart Equipment Play: distinguish defensive (Bubble Shield / Regenerator / Grav Lift) from
    // offensive thrown equipment (Power Drain / Trip Mine / Flare)!
    bool want_equipment = false;
    bool deployed_defensive_field = false;
    if (parent == NONE && unit.unit.equipment_object_index != NONE) {
        if (campaign) {
            want_equipment = retreat;
        } else if (const auto *eq_obj = bot_get_object_datum(unit.unit.equipment_object_index)) {
            const auto *eq_def = (const s_equipment_definition *)tag_get(0, eq_obj->definition_index);
            bool thrown_offensive = false;
            if (eq_def && eq_def->equipment_types[2].count > 0 && eq_def->equipment_types[2].address) {
                const auto *spawner = (const s_equipment_spawner_definition *)eq_def->equipment_types[2].address;
                thrown_offensive = spawner->spawn_velocity > 2.5f;
            }
            if (thrown_offensive) {
                want_equipment = fight && aiming_at_enemy && enemy.range > 4.2f && enemy.range < 13.f &&
                                 (!enemy_is_platform ||
                                  h3bots::clear_shot(eye, enemy.target, me.unit_index, enemy.unit, NONE, parent)) &&
                                 (enemy_killable_vehicle || enemy.cluster >= 2 || b.last_shields > .45f);
            } else {
                bool hill_defense = b.role == h3bots::SquadRole::hill_anchor && s.objective &&
                                    distance(here, destination) < 3.5f && under_fire_now;
                want_equipment = (retreat && fight) || hill_defense ||
                                 (fight && enemy.dangerous_melee && enemy.range < 4.5f &&
                                  unit.object.shield_vitality < .55f);
                deployed_defensive_field = want_equipment;
            }
        }
    }
    if (want_equipment && !b.was_equip_tap) {
        a.flags |= 1u << 4;
        if (deployed_defensive_field && tm_self)
            tm_self->record_friendly_field(unit.unit.equipment_object_index, here, true, tick + 420);
    }
    b.was_equip_tap = want_equipment;

    bool aligned = fabsf(h3bots::angle(desired - b.yaw)) < .105f && fabsf(pitch - b.pitch) < .10f;
    float tolerance = kind == WeaponKind::sniper ? (!campaign && enemy.range < 4.5f ? .135f : .082f)
                      : kind == WeaponKind::melee  ? .34f
                      : kind == WeaponKind::shotgun ? .24f
                                                    : .105f;
    bool on_target =
        fabsf(h3bots::angle(target_yaw - b.yaw)) < tolerance && fabsf(target_pitch - b.pitch) < tolerance;
    // Vehicle & mounted turret barrel alignment check: wait for heavy cannons/turrets (Scorpion, Wraith,
    // Warthog gunner) to physically slew their aiming vector onto the target before pulling the trigger!
    if (!campaign && on_target && parent != NONE && !flying) {
        long aiming_u = unit_get_aiming_unit_index(me.unit_index);
        if (const auto *au = (const unit_datum *)bot_get_object_datum(aiming_u)) {
            float dx = enemy.target.x - eye_pos.x, dy = enemy.target.y - eye_pos.y, dz = enemy.target.z - eye_pos.z;
            float dlen = sqrtf(dx * dx + dy * dy + dz * dz);
            if (dlen > 0.5f) {
                const auto &av = au->unit.aiming_vector;
                float cos_barrel = (av.i * dx + av.j * dy + av.k * dz) / dlen;
                float min_cos = vc.use_ballistic_arc ? 0.88f : 0.90f;
                if (cos_barrel < min_cos)
                    on_target = false;
            }
        }
    }
    bool shooting_lane =
        aiming_at_enemy && in_weapon_range &&
        (!enemy_is_platform || elephant_driver_exposed(point(eye_pos), enemy.vehicle, enemy.target)) &&
        (!tm_self || !tm_self->field_blocks_shot(point(eye_pos), enemy.target, tick)) &&
        h3bots::clear_shot(point(eye_pos), enemy.target, me.unit_index, enemy.unit, shot_vehicle, parent);
    float red_range = h3bots::red_reticle_range(info, unit.unit.zoom_level);
    float hip_rrr = h3bots::red_reticle_range(info, NONE);
    float max_zoom_rrr = info && info->zoom_level_count
                             ? h3bots::red_reticle_range(info, (short)(info->zoom_level_count - 1))
                             : hip_rrr;
    // Authentic Halo 3 Engine Aim Assist (`aim_assist_compute` + `aim_assist_get_target_position`):
    // Populates the exact `head`/`body`/vehicle `model_target`, `primary_autoaim_level`, and `lead_vector`
    // (`flags |= 4`) identically to `aim_assist_compute_control` so BR headshots magnetize to the head
    // (instead of being yanked into the torso by `model_target = -1`) and vehicles receive real magnetism!
    if (!campaign && aiming_at_enemy && enemy.unit != NONE) {
        long aiming_unit_index = unit_get_aiming_unit_index(me.unit_index);
        long source_object_index =
            aiming_unit_index != NONE
                ? object_accepted_local_physics_object_get(object_get_ultimate_parent(aiming_unit_index))
                : NONE;
        c_flags<e_aim_assist_flags, unsigned char, 2> aa_flags;
        aa_flags.set(_aim_assist_multiplayer_bit, true);
        aim_assist_parameters aa_params;
        if (unit_get_aim_assist_parameters(aiming_unit_index, aa_flags, unit.unit.zoom_level, &aa_params)) {
            real_euler_angles2d world_look = {h3bots::wire_yaw(b.yaw), h3bots::limit(b.pitch, 1.49f)};
            real_vector3d aim_vec;
            vector3d_from_euler_angles2d(&aim_vec, &world_look);
            real_point3d cam_pos = eye_pos;
            if (parent == NONE)
                unit_get_camera_position(me.unit_index, &cam_pos);
            real_vector3d cam_to_param = {aa_params.position.x - cam_pos.x, aa_params.position.y - cam_pos.y,
                                          aa_params.position.z - cam_pos.z};
            float start_d = (cam_to_param.i * aim_vec.i + cam_to_param.j * aim_vec.j + cam_to_param.k * aim_vec.k) * 0.9f;
            if (start_d < 0.f)
                start_d = 0.f;
            real_point3d aim_pt = {cam_pos.x + aim_vec.i * start_d, cam_pos.y + aim_vec.j * start_d,
                                   cam_pos.z + aim_vec.k * start_d};
            long ignore_obj = unit_ignore_object_index_get(me.unit_index);
            s_aim_assist_target aa_target;
            if (aim_assist_compute(&aa_params, &aim_pt, &aim_vec, source_object_index,
                                   (e_game_team)ignore_obj, me.configuration.host.team_index, &aa_target) &&
                !aa_target.friendly &&
                (aa_target.primary_score > 0.f || aa_target.secondary_score > 0.f) &&
                aa_target.object_index != NONE) {
                a.aim_assist.target_object_index = aa_target.object_index;
                a.aim_assist.model_target = aa_target.model_target;
                a.aim_assist.primary_autoaim_level =
                    aa_target.primary_score > 1.f ? 1.f : (aa_target.primary_score < 0.f ? 0.f : aa_target.primary_score);
                a.aim_assist.secondary_autoaim_level =
                    aa_target.secondary_score > 1.f ? 1.f : (aa_target.secondary_score < 0.f ? 0.f : aa_target.secondary_score);
                a.aim_assist.flags = 0;
                if (const auto *tobj = bot_get_object_datum(aa_target.object_index);
                    tobj && ((1 << tobj->object_type) & 0x1003) != 0) {
                    const auto *tu = (const unit_datum *)tobj;
                    a.aim_assist.target_player_index = tu->unit.player_index;
                }
                real_point3d tgt_pos;
                aim_assist_get_target_position(aa_target.object_index, aa_target.model_target, &tgt_pos);
                real_vector3d nrm = {aim_pt.x - tgt_pos.x, aim_pt.y - tgt_pos.y, aim_pt.z - tgt_pos.z};
                if (normalize3d(&nrm) > 0.f) {
                    float denom = aim_vec.i * nrm.i + aim_vec.j * nrm.j + aim_vec.k * nrm.k;
                    if (fabsf(denom) > 1e-4f) {
                        float t_int = ((tgt_pos.x - aim_pt.x) * nrm.i + (tgt_pos.y - aim_pt.y) * nrm.j +
                                       (tgt_pos.z - aim_pt.z) * nrm.k) /
                                      denom;
                        real_vector3d lv = {aim_pt.x + aim_vec.i * t_int - tgt_pos.x,
                                            aim_pt.y + aim_vec.j * t_int - tgt_pos.y,
                                            aim_pt.z + aim_vec.k * t_int - tgt_pos.z};
                        if (lv.i * lv.i + lv.j * lv.j + lv.k * lv.k <= 225.f) {
                            a.aim_assist.lead_vector = lv;
                            a.aim_assist.flags |= 4;
                        }
                    }
                }
            }
        }
    }
    // In MP, descope only occurs on the tick damage lands (shield_stun_ticks stays >0 for 4.0s!).
    bool damaged = campaign ? (unit.object.shield_stun_ticks > 0 || unit.object.body_stun_ticks > 0)
                            : (unit.object.shield_damage + unit.object.body_damage > .01f);
    bool scope = parent == NONE && info && info->zoom_level_count && wp.zoom > 0 && !throw_ready &&
                 tick >= b.throw_until && !retreat && !switching && !damaged;
    float zoom_enter = hip_rrr > .5f && kind != WeaponKind::sniper ? hip_rrr * .90f : (wp.zoom + 1.5f);
    float zoom_exit = hip_rrr > .5f && kind != WeaponKind::sniper ? hip_rrr * .70f : (wp.zoom - 2.5f);
    if (b.zoom != NONE) {
        if (!scope || unit.unit.zoom_level == NONE || ((tick - b.last_seen_tick) * dt >= .8f) ||
            (fight && tick >= b.zoom_hold && enemy.range < zoom_exit)) {
            b.zoom = NONE;
            b.zoom_until = tick + (int)ceilf((campaign ? 1.6f : .28f) / dt);
        }
    } else if (scope && shooting_lane && on_target && tick >= b.zoom_until &&
               enemy.range >= zoom_enter && (kind == WeaponKind::sniper || enemy.range <= max_zoom_rrr + 2.f)) {
        b.zoom = info->zoom_level_count > 1 && enemy.range >= 22.f ? 1 : 0;
        b.zoom_hold = tick + (int)ceilf(1.2f / dt);
    }
    a.zoom = b.zoom;
    if (weapon_datum_ptr && info && info->overheated_threshold > 0 && !info->magazines.count())
        b.cooling = weapon_datum_ptr->weapon_flags.test(1) ||
                    weapon_datum_ptr->heat > (b.cooling                    ? .42f
                                              : kind == WeaponKind::sniper ? .65f
                                                                           : .8f);
    else
        b.cooling = false;
    bool sustain_charge = charging && (trigger == 1 || trigger == 2);
    bool laser_feather = !campaign && kind == WeaponKind::laser && (trigger == 1 || trigger == 2) &&
                         s.target != NONE && (tick - b.last_seen_tick) * dt < .75f;
    // Strict Red Reticle Range (RRR) gating: do not fire tracking/standard/unzoomed precision weapons
    // outside Halo 3's active red-reticle range (zoom in first for BR/Carbine/Sniper).
    bool rrr_ok = campaign || parent != NONE || !h3bots::weapon_requires_rrr(kind, info, unit.unit.zoom_level) ||
                  enemy.range <= red_range;
    if ((shooting_lane || laser_feather) && rrr_ok && !switching && !carrying && tick >= b.react_tick &&
        (on_target || sustain_charge || laser_feather) && !throw_ready && tick >= b.throw_until &&
        !(parent == NONE && b.desired_seat != NONE && b.interest != NONE && distance(here, b.goal) < 2.f)) {
        float reach = driving && s.vehicle_type == _vehicle_type_human_tank ? 3.5f
                      : (!campaign && !driving && wp.blast > 0.f)           ? MIN(wp.blast, 2.2f)
                                                                            : wp.blast;
        bot_point ahead = {eye.x + reach * cosf(b.yaw) * cosf(b.pitch),
                           eye.y + reach * sinf(b.yaw) * cosf(b.pitch), eye.z + reach * sinf(b.pitch)};
        long ignore_blast = parent != NONE ? parent : (shot_vehicle != NONE ? shot_vehicle : enemy.unit);
        bool safe = !reach || (blast_safe(me, eye, enemy.target, reach) &&
                               (!tm_self || !tm_self->friendly_in_blast(s.slot, enemy.target, reach)) &&
                               clearance(eye, ahead, me.unit_index, campaign ? parent : ignore_blast) >
                                   (campaign ? .99f : .90f));
        if (safe && tm_self && (kind == WeaponKind::laser || kind == WeaponKind::sniper || wp.blast > 0.f) &&
            tm_self->friendly_in_line_of_fire(s.slot, eye, enemy.target)) {
            safe = false;
            if (parent == NONE)
                a.move.y = b.strafe_dir * .75f;
        }
        bool press = parent != NONE || enemy.range < 9.5f || (tick + s.slot) % 18 < 14;
        if (!campaign && parent == NONE && kind != WeaponKind::plasma_pistol && kind != WeaponKind::laser &&
            kind != WeaponKind::melee) {
            int rtype = info ? h3bots::weapon_reporting_type(info) : 0;
            int hold_t = 4, gap_t = 0;
            h3bots::weapon_trigger_cadence(kind, rtype, enemy.range, red_range, hold_t, gap_t, difficulty);
            const bool semi_auto =
                info && info->trigger_count &&
                (info->triggers[0].behavior == 1 || info->triggers[0].behavior == 4 || info->triggers[0].behavior == 5);
            const bool trigger_ready = !semi_auto || !weapon_datum_ptr || (weapon_datum_ptr->triggers[0].flags & 1) != 0;
            if (kind == WeaponKind::ordinary && gap_t > 0) {
                // Controlled automatic bursts near the edge of RRR on lower difficulties.
                if (tick < b.burst_hold_until) {
                    press = true;
                } else if (tick < b.burst_gap_until) {
                    press = false;
                } else if (!b.cooling) {
                    b.burst_hold_until = tick + hold_t;
                    b.burst_gap_until = b.burst_hold_until + gap_t;
                    press = true;
                } else {
                    press = false;
                }
            } else {
                // Sync precision/shotgun/sniper/BR fire directly to game_time_last_fired & semi-auto release bit
                // so bots fire crisply on the weapon's true Halo 3 rhythm with zero phase-slip aliasing.
                const int since_shot =
                    weapon_datum_ptr && weapon_datum_ptr->game_time_last_fired > 0
                        ? (tick - weapon_datum_ptr->game_time_last_fired)
                        : 999;
                press = trigger_ready && (gap_t <= 0 || since_shot >= gap_t);
            }
        } else if (wp.precision()) {
            press = tick >= b.next_precision;
            if (press && !b.cooling) {
                const float cadence =
                    difficulty >= 4 ? (kind == WeaponKind::sniper ? .55f : .10f)
                                    : (kind == WeaponKind::sniper ? .68f : .14f);
                b.next_precision = tick + (int)ceilf(cadence / dt);
            }
        } else if (info && info->trigger_count) {
            int behavior = info->triggers[0].behavior;
            if (behavior == 1 || behavior == 4 || behavior == 5)
                press = (weapon_datum_ptr->triggers[0].flags & 1) != 0;
        }
        if (kind == WeaponKind::plasma_pistol && parent == NONE) {
            press = tick >= b.charge_release_until &&
                    (overcharge || (on_target && (tick + s.slot) % 4 < 2));
            if (press && overcharge && trigger == 2 && on_target) {
                press = false;
                b.charge_release_until = tick + 3;
                b.combo_target = enemy.unit;
                b.noob_combo_until = tick + (int)ceilf(1.5f / dt);
            }
        } else if (kind == WeaponKind::laser)
            press = true;
        else if (kind == WeaponKind::melee) {
            const bool semi_auto =
                info && info->trigger_count &&
                (info->triggers[0].behavior == 1 || info->triggers[0].behavior == 4 || info->triggers[0].behavior == 5);
            const bool trig_ready = !semi_auto || !weapon_datum_ptr || (weapon_datum_ptr->triggers[0].flags & 1) != 0;
            press = !me.melee_recovery_ticks && trig_ready && ((tick & 3) < 3) &&
                    (enemy.range < 3.05f || a.action_context.melee_target_unit == enemy.unit);
        }

        // Banshee Bomb / Hornet Missiles: start a clean multi-tick secondary volley when lined up!
        if (driving && vc.has_secondary_bomb && tick >= b.grenade_tick &&
            enemy.range >= vc.secondary_min && enemy.range <= vc.secondary_max &&
            blast_safe(me, eye, enemy.target, 4.5f)) {
            b.secondary_until = tick + vc.secondary_hold_ticks;
            b.grenade_tick = tick + vc.secondary_cooldown;
        }
        bool firing_secondary_bomb = driving && vc.has_secondary_bomb && tick < b.secondary_until;
        if (firing_secondary_bomb) {
            // Pause primary trigger during the bomb/missile release window so Banshee Bomb launches cleanly.
            a.secondary = 1.f;
            a.flags |= (1u << 11) | (1u << 14) | (1u << 19) | (1u << 23);
        } else if (safe && press && (!b.cooling || sustain_charge || laser_feather)) {
            if (enemy.shield_jackal)
                ++b.weakspot_inputs;
            a.primary = 1;
            a.flags |= (1u << 18) | (1u << 6);
            if (!campaign && dual_wielding) {
                a.secondary = 1.f;
                a.flags |= (1u << 19) | (1u << 9);
            }
        }
    }
    int active_rtype = info ? h3bots::weapon_reporting_type(info) : 0;
    // Never press B-button melee with Gravity Hammer (reporting_type 26) or a charged Energy Sword:
    // RT primary swing unleashes the full Hammer shockwave slam / Sword lunge instead of a weak pommel hit!
    bool is_gravity_hammer = active_rtype == 26;
    bool suppress_b_melee = !carrying && (is_gravity_hammer || (kind == WeaponKind::melee && usable_weapon(weapon, info)));
    bool bladed_gun = active_rtype == 22 || active_rtype == _damage_reporting_type_mauler || active_rtype == 7;
    bool out_of_ammo = !carrying && !melee_weapon &&
                       (!usable_weapon(weapon, info) ||
                        (weapon_datum_ptr && info && info->magazines.count() &&
                         weapon_datum_ptr->magazines[0].rounds_loaded == 0 && !switching));
    float live_enemy_shields = fight && enemy.unit != NONE && bot_get_object_datum(enemy.unit)
                                   ? bot_get_object_datum(enemy.unit)->shield_vitality
                                   : b.last_shields;
    bool melee_reach = campaign
                           ? (enemy.range < 1.75f ||
                              (finisher && (a.action_context.melee_target_unit == enemy.unit || enemy.range < 2.1f)))
                           : h3bots::should_melee_lunge(enemy.range,
                                                        a.action_context.melee_target_unit == enemy.unit,
                                                        live_enemy_shields, behind_enemy, carrying, bladed_gun,
                                                        out_of_ammo, a.primary > .5f);
    bool want_melee =
        !suppress_b_melee && (aiming_at_enemy || (fight && carrying)) &&
        (!enemy.dangerous_melee || carrying || melee_weapon) && parent == NONE && !charging && !throw_ready &&
        tick >= b.throw_until && tick >= b.react_tick && fabsf(h3bots::angle(target_yaw - b.yaw)) < .38f &&
        !melee_active && !me.melee_recovery_ticks && melee_reach;
    if (want_melee && !b.was_melee_tap) {
        // Halo 3 submits a full _action_melee_player swing from edge-triggered player action bit 5.
        a.flags |= 1u << 5;
        ++s.melee_inputs;
    }
    b.was_melee_tap = want_melee;

    if (throw_ready && aligned && tick >= b.react_tick) {
        bot_point apex = {eye.x + 1.5f * cosf(b.yaw), eye.y + 1.5f * sinf(b.yaw),
                          eye.z + 1.5f * sinf(b.pitch)};
        if (clearance(eye, apex, me.unit_index) > .98f) {
            b.throw_until = tick + 6;
            b.grenade_tick = tick + 96;
            if (b.pre_nade_active) {
                ++s.pre_nades;
                b.pre_nade_cooldown = tick + 150;
            }
        }
    }
    if (tick < b.throw_until) {
        a.primary = 0;
        a.flags &= ~((1u << 18) | (1u << 6));
        a.secondary = 1;
        a.flags |= 1u << 28;
    }
    if (boarding) {
        a.move = {};
        if (!mover_is_in_entering_state(me.unit_index) && tick % 40 < 6) {
            if (a.grenade != NONE && seat->boarding_grenade_marker) {
                a.secondary = 1;
                a.flags |= (1u << 28) | (1u << 11) | (1u << 14) | (1u << 19) | (1u << 23);
            } else
                a.flags |= (1u << 5) | (1u << 31);
        }
    }
    // Edge-pulsed primary tactical reload (action_flags bit 0 leading edge -> FLAG(29) reload right weapon)
    // when safe and no interaction prompt is active!
    if (!switching && !a.action_flags && !a.action_context.interaction.type && parent == NONE &&
        weapon_datum_ptr && info && info->magazines.count()) {
        auto &mag = weapon_datum_ptr->magazines[0];
        if (mag.rounds_inventory > 0 && mag.state == 0 &&
            (!mag.rounds_loaded ||
             (!fight && mag.rounds_loaded * 5 < info->magazines[0].rounds_loaded_maximum * 3))) {
            if (campaign)
                a.action_flags |= 1u << 4;
            else if ((tick & 7) < 2)
                a.action_flags |= 1u;
        }
    }
    if (!switching && parent == NONE && !carrying && !usable_weapon(weapon, info)) {
        long spare = unit_get_current_backpack_weapon(me.unit_index);
        if (usable_weapon(spare, weapon_info(spare)))
            for (int i = 0; i < 4; ++i)
                if (unit.unit.weapon_object_indices[i] == spare)
                    a.weapons.weapon_indices[0] = (signed char)i;
    }
    bool runner_dismount = false;
    bool carrier_cap_dismount = false;
    if (!campaign && parent != NONE && !driving && !boarding) {
        if (ferry.carrying && s.objective && trip >= 0.f && trip < 9.5f) {
            // Flag Carrier passenger arrived outside friendly base ramp: hop out to score the capture!
            carrier_cap_dismount = true;
        } else if (s.objective && b.objective_item != NONE && trip >= 0.f && trip < 13.5f) {
            // Arrived outside enemy flag/bomb stand: passenger (or gunner if no 3rd rider) hops out to pull flag!
            bool is_gunner = seat && seat->test_flag(_unit_seat_gunner_bit);
            if (!is_gunner || (!has_side_passenger && !ally_on_foot_near(me, destination, 14.f)))
                runner_dismount = true;
        }
    }
    bool parked_outside = driving && !flying && !is_oddball && b.count > 0 &&
                          distance(here, b.route[b.count - 1].position) < 3.0f &&
                          distance(b.route[b.count - 1].position, destination) > 2.5f &&
                          distance(here, destination) < 16.f;
    bool at_objective = s.objective && b.objective_item != NONE && !driver_staging_flag &&
                        (parked_outside || (crew_driver ? trip < 2.2f : distance(here, b.goal) < 2.2f));
    bool gunner_bail = false;
    long root_parent = parent;
    if (parent != NONE) {
        const auto *rv = bot_get_object_datum(parent);
        if (rv && rv->parent_object_index != NONE)
            root_parent = rv->parent_object_index;
    }
    if (!campaign && parent != NONE && !driving && !boarding) {
        const auto *root_u = (const unit_datum *)bot_get_object_datum(root_parent);
        bool root_no_driver = !root_u || root_u->unit.driver_object_index == NONE;
        bool root_wedged = is_vehicle_wedged(root_parent, here, tick) || b.still_windows >= 3;
        bool is_gunner = (seat && seat->test_flag(_unit_seat_gunner_bit)) || s.vehicle_type == _vehicle_type_turret;
        bool stranded = root_no_driver && (!is_gunner || !fight || b.still_windows >= 3);
        if ((stranded || (root_wedged && !fight)) && (tick - b.vehicle_entered_tick) >= 90) {
            if (!b.gunner_no_driver_since)
                b.gunner_no_driver_since = tick;
            int bail_wait = ally_on_foot_near(me, here, 14.f) ? 150 : 120;
            if (tick - b.gunner_no_driver_since >= bail_wait)
                gunner_bail = true;
        } else {
            b.gunner_no_driver_since = 0;
        }
    } else {
        b.gunner_no_driver_since = 0;
    }
    int abandon_threshold = (driving && !flying) ? 6 : 4;
    bool abandon_vehicle = (parent != NONE && b.still_windows >= abandon_threshold && !driver_staging_flag &&
                            !ferry_waiting_carrier && (driving || !fight)) || gunner_bail;
    if (abandon_vehicle)
        mark_vehicle_wedged(root_parent, here, tick + 3600);
    // An unanswered invitation is not a reason to drive an empty turret around, but in team games
    // don't jump out of a moving car in the middle of the desert just because an enemy is 13m away!
    const auto *v_cur = parent != NONE ? bot_get_object_datum(parent) : nullptr;
    float cur_vspeed = v_cur ? sqrtf(v_cur->linear_velocity.i * v_cur->linear_velocity.i +
                                     v_cur->linear_velocity.j * v_cur->linear_velocity.j)
                             : 0.f;
    bool close_ambush = game_engine_has_teams()
                            ? (close_combat && cur_vspeed < 2.2f &&
                               (vehicle_under_fire || (fight && enemy.range < 7.5f)))
                            : close_combat;
    bool committed_ride = !campaign && game_engine_has_teams() &&
                          (tick - b.vehicle_entered_tick) < 120 && (trip < 0.f || trip > 7.f);
    bool empty_crew = crew_driver && !crewed && !inviting && !driver_staging_flag && !ferry_waiting_carrier &&
                      !ferry.carrying && ferry.vehicle != parent && !committed_ride &&
                      h3bots::leave_transport(trip, close_ambush);
    bool end_trip = b.riding_transport && !ferry_waiting_carrier && !committed_ride &&
                    (driving ? !driver_staging_flag && h3bots::leave_transport(trip, close_ambush)
                             : !ferry.carrying && h3bots::leave_transport(trip, close_ambush));
    if (end_trip || empty_crew || at_objective || runner_dismount || carrier_cap_dismount || abandon_vehicle) {
        if (tick >= b.dismount_latch_until)
            b.dismount_latch_until = tick + 38;
        add_avoid(b, root_parent, tick + (runner_dismount ? 90 : 450));
    }
    bool latched_exit = parent != NONE && !boarding && tick < b.dismount_latch_until;
    bool boarding_done = false;
    if (boarding && parent != NONE) {
        const auto *veh_u = (const unit_datum *)bot_get_object_datum(parent);
        if (!veh_u || veh_u->object.body_vitality <= .15f) {
            boarding_done = true;
        } else if (veh_u->unit.driver_object_index == NONE) {
            boarding_done = true;
        } else {
            const auto *drv = (const unit_datum *)bot_get_object_datum(veh_u->unit.driver_object_index);
            if (!drv || drv->object.body_vitality <= 0.f) {
                boarding_done = true;
            } else if (!campaign && drv->unit.player_index != NONE) {
                const auto *dp = player_get(drv->unit.player_index);
                if (!dp || !players_are_enemies(me, *dp))
                    boarding_done = true;
            }
        }
        if (boarding_done) {
            add_avoid(b, parent, tick + 150);
            a.action_flags |= 3;
            a.flags |= 1u << 1;
        }
    }
    bool armed_vehicle_seat =
        flying || !driving || crewed || veh_arch == h3bots::VehicleArchetype::scorpion ||
        veh_arch == h3bots::VehicleArchetype::wraith || veh_arch == h3bots::VehicleArchetype::ghost ||
        veh_arch == h3bots::VehicleArchetype::chopper || veh_arch == h3bots::VehicleArchetype::turret;
    bool bail_doomed =
        parent != NONE &&
        h3bots::should_bail_doomed_vehicle(veh_arch, bot_get_object_datum(parent)->body_vitality, fight,
                                           fight ? b.last_shields : 1.f, enemy.range, flying, fly_ground_clear,
                                           armed_vehicle_seat, b.vehicle_grit_seed);
    bool bail_boarded = parent != NONE && unit_seat_is_being_boarded(parent, s.seat) &&
                        ((b.vehicle_grit_seed % 100u) < 60u || bot_get_object_datum(parent)->body_vitality < .25f);
    bool directive_wants_exit = (unsigned)s.slot < 16 && g_directives[s.slot].kind == 2 &&
                                g_directives[s.slot].phase == 2 && !g_directives[s.slot].done;
    bool directive_hold_seat = (unsigned)s.slot < 16 && g_directives[s.slot].kind == 2 &&
                               g_directives[s.slot].phase == 1 && !g_directives[s.slot].done &&
                               parent == g_directives[s.slot].object;
    bool want_vehicle_exit =
        (!campaign || !campaign_bot_evacuating()) && parent != NONE && !boarding &&
        (directive_wants_exit ||
         (!directive_hold_seat &&
          (latched_exit || end_trip || empty_crew || at_objective || runner_dismount || carrier_cap_dismount ||
           abandon_vehicle || bail_doomed || bail_boarded)));
    if (want_vehicle_exit) {
        if (b.dismount_ticks >= 14)
            b.dismount_ticks = -2;
        ++b.dismount_ticks;
        if (b.dismount_ticks > 0)
            a.action_flags |= 3;
        if (driving && !flying) {
            a.move.x = -0.6f;
            a.move.y = 0.f;
        }
    } else {
        b.dismount_ticks = 0;
    }
    s.interest = b.interest;
    s.prompt = a.action_context.interaction.object_index;
    s.prompt_type = a.action_context.interaction.type;
    s.prompt_seat = a.action_context.interaction.seat_index;
    s.want_seat = b.desired_seat;
    s.active_link = b.link;
    csstrnzcpy(s.state,
               flying                                 ? "flight"
               : inviting || ferry_waiting_carrier    ? "inviting"
               : driving                              ? "driving"
               : parent != NONE                       ? "passenger"
               : retreat                              ? "cover"
               : fight                                ? "combat"
               : b.link >= 0                          ? "traversal"
               : b.interest != NONE                   ? "pickup"
                                                      : "navigate",
               sizeof(s.state));
}
long horn_sample(long weapon_tag) {
    if (weapon_tag == NONE)
        return NONE;
    auto *horn = (const weapon_definition *)tag_get(0, weapon_tag);
    if (horn->barrel_count != 1 || horn->barrels[0].projectile_index != NONE)
        return NONE;
    const auto &attachments = ((const s_object_definition *)horn)->attachments;
    for (long i = 0; i < attachments.count; ++i) {
        const auto &attachment = ((const s_object_attachment_definition *)attachments.address)[i];
        const auto &ref = attachment.type;
        if (attachment.primary_scale != _string_id_primary_firing || ref.group_tag != 'lsnd' || ref.index == NONE)
            continue;
        auto *loop = (const looping_sound_definition *)tag_get(0, ref.index);
        if (loop->tracks.count) {
            auto *track = (const looping_sound_track_definition *)loop->tracks.address;
            if (track->loop.index != NONE)
                return track->loop.index;
        }
    }
    return NONE;
}

long crew_horn_sound(long vehicle) {
    if (!bot_get_object_datum(vehicle))
        return NONE;
    const auto *horn = bot_get_object_datum(unit_get_active_primary_weapon(vehicle, nullptr));
    if (horn)
        return horn_sample(horn->definition_index);
    // A retail Prowler has no horn. Borrow a loaded jeep's horn sound without
    // giving the vehicle a weapon or depending on the map's debug tag names.
    tag_iterator vehicles = {};
    vehicles.group_tag = 'vehi';
    for (long id = tag_iterator_next(&vehicles); id != NONE; id = tag_iterator_next(&vehicles)) {
        auto *jeep = (const vehicle_definition *)tag_get(0, id);
        if (jeep->jeep_count && jeep->initial_weapons.count == 1) {
            long sound = horn_sample(((const s_tag_reference *)jeep->initial_weapons.address)->index);
            if (sound != NONE)
                return sound;
        }
    }
    return NONE;
}
} // namespace

// Sound the invitation where the recorded player input is consumed, including
// during seat-entry animations that suppress the driver's weapon trigger.
void bot_driver_horn(long player_index, long unit_index) {
    const auto *player = player_get(player_index);
    const auto *unit = (const unit_datum *)bot_get_object_datum(unit_index);
    int slot = datum_index_to_absolute_index(player_index);
    bool is_bot = bot_identifier(player->player_identifier) ||
                  ((unsigned)slot < 16 && (local_bot_mask & (1u << slot)));
    if (!unit || unit->unit.parent_seat_index == NONE || !is_bot || !game_engine_has_teams())
        return;
    long parent = unit->object.parent_object_index;
    auto *seat = unit_get_current_seat(unit_index);
    if (!seat || !seat->is_driver_seat() || seat->test_flag(_unit_seat_gunner_bit))
        return;
    unit_seat_source seats[64], turret;
    short count = 0;
    unit_get_all_seats_internal(parent, seats, &count, 64, false);
    auto role = vehicle_role(seats, count, turret);
    bool crew_invite = role == h3bots::VehicleRole::crew &&
                       unit_seat_get_occupant(turret.unit_index, turret.seat_index) == NONE;
    bool ferry_invite = (unsigned)slot < 16 &&
                        (role == h3bots::VehicleRole::crew || role == h3bots::VehicleRole::transport) &&
                        brains[slot].ferry_wait_since > 0;
    if (!crew_invite && !ferry_invite)
        return;
    long sound = crew_horn_sound(parent);
    if (sound != NONE)
        object_impulse_sound_new(parent, sound, NONE, global_origin3d, global_forward3d, 1.f);
}
bool bot_identifier(const s_player_identifier &id) {
    return id.data[6] == 0 && id.data[7] >= 1 && id.data[7] <= 15 && !memcmp(id.data, bot_id, sizeof(bot_id));
}

void bot_add_initial_participants(game_machine_options &machines, game_player_options *players,
                                  bool team_game) {
    // If live lobby virtual bot peers already populated the session, don't double-add.
    for (int i = 0; i < 16; ++i) {
        if (players[i].valid && bot_identifier(players[i].player_identifier))
            return;
    }
    if (bot_lobby_populate_initial_participants(machines, players, team_game))
        return;
    int count = requested_count();
    if (count)
        add_slots(machines, players, count, team_game);
}

bool bot_has_player(long slot, const s_player_identifier &id) {
    return (unsigned long)slot < 16 && (roster & (1u << slot)) && !memcmp(&roster_ids[slot], &id, sizeof(id));
}

bool bot_has_machine(const s_machine_identifier &id) {
    for (int i = 0; roster && i < 16; ++i)
        if ((roster & (1u << i)) && !memcmp(&roster_machines[i], &id, sizeof(id)))
            return true;
    return false;
}

extern "C" bool simulation_get_machine_bandwidth_events(const s_machine_identifier *);
extern "C" bool bot_machine_is_active(const s_machine_identifier *id) {
    return bot_has_machine(*id) || simulation_get_machine_bandwidth_events(id);
}

void bot_append_machines(simulation_machine_update *update) {
    for (int i = 0; roster && i < 16; ++i) {
        if (!(roster & (1u << i)))
            continue;
        int free_slot = NONE;
        for (int m = 0; m < 16; ++m) {
            if (!(update->machine_valid_mask & (1u << m)))
                free_slot = m;
            else if (!memcmp(&update->machine_identifiers[m], &roster_machines[i],
                             sizeof(s_machine_identifier))) {
                free_slot = NONE;
                break;
            }
        }
        if (free_slot != NONE) {
            update->machine_valid_mask |= 1u << free_slot;
            update->machine_identifiers[free_slot] = roster_machines[i];
        }
    }
}

void bot_initialize_for_new_map(const game_options *options) {
    if (roster || local_bot_enabled || nav_status[0])
        bot_nav_close();
    roster = 0;
    local_bot_mask = 0;
    for (int i = 0; i < 4; ++i)
        local_bot_tick[i] = NONE;
    memset(squads, 0, sizeof(squads));
    for (auto &sq : squads) {
        sq.carrier_unit = sq.enemy_carrier_unit = sq.ferry_vehicle = sq.ferry_driver_unit = NONE;
        for (auto &c : sq.callouts)
            c.enemy_unit = NONE;
    }
    squad_update_tick = NONE;
    memset(map_sounds, 0, sizeof(map_sounds));
    map_sound_cursor = 0;
    map_spot_center_valid = false;
    map_spot_center = {};
    for (int t = 0; t < 8; ++t)
        team_minds[t].reset();
    memset(wedged_vehicles, 0, sizeof(wedged_vehicles));
    memset(spot_claimed_until, 0, sizeof(spot_claimed_until));
    spot_scanned = false;
    spot_scan_tick = NONE;
    memset(spot_live, 0, sizeof(spot_live));
    memset(spot_respawn_sec, 0, sizeof(spot_respawn_sec));
    for (int &rt : spot_respawn_tick)
        rt = NONE;
    nav_status[0] = 0;
    memset(g_directives, 0, sizeof(g_directives));
    g_scarab_nav_attempted = false;
    const char *lb = getenv("HALO3_LOCAL_BOT");
    const char *ah = getenv("HALO3_AUTO_HOPPER");
    bool auto_hopper = ah && strtol(ah, nullptr, 10) > 0;
    local_bot_enabled = ((lb && !strcmp(lb, "1")) || auto_hopper) && options->game_mode == 2 && !options->game_playback;
    campaign = campaign_bot_begin(options);
    if (campaign) {
        brains[0] = {};
        auto &b = brains[0];
        b.rng = options->random_seed;
        b.stats.unit = b.stats.weapon = b.stats.vehicle = b.stats.target = b.desired_seat = b.interest = NONE;
        b.difficulty = 2;
        b.archetype = -1;
        difficulty = 2;
        campaign_tick = NONE;
        campaign_sample = campaign_deaths = campaign_reloads = campaign_pickups = 0;
        campaign_alive = false;
    }
    const int count = bot_lobby_get_count() ? bot_lobby_get_count() : requested_count();
    bool can_add_roster = options->game_mode == 2 && !options->game_playback;
    bool encoded_bots = false;
    if (can_add_roster) {
        for (const auto &p : options->players)
            encoded_bots |= bot_player(p);
    }
    bool standalone = options->game_simulation == _game_simulation_local && options->game_network_type == 0;
    bool has_roster_bots = can_add_roster && (encoded_bots || (count && standalone && !options->matchmade_game));
    if (!has_roster_bots && !local_bot_enabled) {
        game_initialize_for_new_map(options);
        return;
    }
    // All map systems read the assembled roster, including film recording.
    game_options launch = *options;
    if (has_roster_bots && !encoded_bots)
        add_slots(launch.machine_options, launch.players, count, launch.game_variant.has_teams());
    memset(brains, 0, sizeof(brains));
    difficulty = launch.matchmade_game ? bot_matchmaking_get_default_difficulty() : bot_lobby_get_default_difficulty();
    char diffs_log[96] = {};
    int diffs_pos = 0;
    for (int i = 0; i < 16; ++i) {
        Brain &b = brains[i];
        b.rng = launch.random_seed ^ (0x9e3779b9u * (i + 1));
        b.stats.slot = i;
        b.difficulty = difficulty;
        b.archetype = -1;
        b.invitee = NONE;
        b.route_platform = NONE;
        b.desired_seat = b.interest = NONE;
        b.stats.unit = b.stats.vehicle = b.stats.weapon = b.stats.target = NONE;
        if (has_roster_bots && bot_player(launch.players[i])) {
            roster |= 1u << i;
            roster_ids[i] = launch.players[i].player_identifier;
            roster_machines[i] = launch.players[i].machine_identifier;
            b.difficulty = launch.matchmade_game
                               ? bot_matchmaking_get_difficulty_for_player(launch.players[i].player_identifier)
                               : bot_lobby_get_difficulty_for_player(launch.players[i].player_identifier);
            b.archetype = bot_lobby_get_archetype_for_player(launch.players[i].player_identifier);
            if (diffs_pos + 3 < (int)sizeof(diffs_log)) {
                if (diffs_pos > 0)
                    diffs_log[diffs_pos++] = ',';
                diffs_log[diffs_pos++] = (char)('0' + (b.difficulty >= 0 && b.difficulty <= 4 ? b.difficulty : 3));
                diffs_log[diffs_pos] = 0;
            }
            int idx = (int)launch.players[i].player_identifier.data[7] - 1;
            if (idx < 0 || idx >= 15)
                idx = i % 15;
            csstrnzcpy(b.stats.name, names[idx], 16);
        } else if (local_bot_enabled) {
            csstrnzcpy(b.stats.name, "LocalBot", 16);
        }
    }
    bool need_nav = local_bot_enabled || (roster != 0);
    if (need_nav)
        bot_nav_open(launch.scenario_path, nav_status, sizeof(nav_status));
    bot_log("[bots] roster=%04x local=%d diff=%d diffs=%s nav=%s", roster, local_bot_enabled ? 1 : 0, difficulty,
            diffs_log[0] ? diffs_log : "-", nav_status);
    game_initialize_for_new_map(&launch);
}

struct s_game_input_state;
struct s_player_control_input;
extern "C" unsigned char player_control_is_input_inhibited(long, e_controller_index, s_game_input_state *,
                                                           s_player_control_input *);

bool campaign_bot_build_action(long user, long player, player_action *action) {
    if (!campaign && user == 0 && game_in_progress() && game_time_globals && tls_game_globals() &&
        tls_game_globals()->options.game_mode == 1 && !tls_game_globals()->options.game_playback &&
        g_directives[0].kind != 0 && !g_directives[0].done) {
        auto &me = *player_get(player);
        auto *u = (unit_datum *)bot_get_object_datum(me.unit_index);
        if (!u || u->object.body_vitality <= 0 || cinematic_in_progress())
            return false;
        int tick = game_time_globals->time;
        if (tick != local_bot_tick[0]) {
            if (tick < local_bot_tick[0])
                brains[0].stats.unit = NONE;
            local_bot_tick[0] = tick;
            brains[0].stats.slot = 0;
            if (brains[0].difficulty <= 0)
                brains[0].difficulty = 2;
            player_action_clear(&local_bot_action[0]);
            bool prev_campaign = campaign;
            campaign = true;
            think(brains[0], player, me, *u, local_bot_action[0]);
            campaign = prev_campaign;
        }
        *action = local_bot_action[0];
        if (player_control_globals) {
            auto &ctrl = player_control_globals->users[0].action;
            ctrl.flags = action->flags;
            ctrl.action_flags = action->action_flags;
            ctrl.look = action->facing;
            ctrl.move = action->move;
            ctrl.primary = action->primary;
            ctrl.secondary = action->secondary;
            ctrl.weapons = action->weapons;
            ctrl.grenade = action->grenade;
            ctrl.zoom = action->zoom;
            ctrl.action_context = action->action_context;
            ctrl.aim_assist = action->aim_assist;
            ctrl.byte = action->byte;
            ctrl.extra = action->extra;
            ctrl.extra_short = action->extra_short;
        }
        return true;
    }
    if (local_bot_enabled && !campaign && (unsigned long)user < 4 && game_in_progress() && game_time_globals &&
        tls_game_globals() && tls_game_globals()->options.game_mode == 2 &&
        !tls_game_globals()->options.game_playback) {
        if (!nav_status[0])
            bot_nav_open(tls_game_globals()->options.scenario_path, nav_status, sizeof(nav_status));
        int slot = datum_index_to_absolute_index(player);
        if ((unsigned)slot >= 16 || (roster & (1u << slot)))
            return false;
        local_bot_mask |= 1u << slot;
        auto &me = *player_get(player);
        auto &b = brains[slot];
        if (me.configuration.host.name[0]) {
            int j = 0;
            for (; j < 15 && me.configuration.host.name[j]; ++j)
                b.stats.name[j] = (char)(me.configuration.host.name[j] & 0x7f);
            b.stats.name[j] = 0;
        }
        if (game_engine_globals) {
            if (auto *stats = game_engine_get_statborg()) {
                b.stats.score = stats->get_player_stat(player, _statborg_entry_score);
                b.stats.kills = stats->get_player_stat(player, _statborg_entry_kills);
                b.stats.deaths = stats->get_player_stat(player, _statborg_entry_deaths);
            }
        }
        auto *u = (unit_datum *)bot_get_object_datum(me.unit_index);
        bool alive = u && u->object.body_vitality > 0;
        auto controller = (e_controller_index)player_mapping_globals->player_input_controller_mapping[slot];
        if (!alive || cinematic_in_progress() ||
            player_control_is_input_inhibited(user, controller, nullptr, nullptr)) {
            b.invitee = NONE;
            b.stats.active_link = NONE;
            b.stats.unit = b.stats.vehicle = b.stats.target = NONE;
            csstrnzcpy(b.stats.state, "respawn", sizeof(b.stats.state));
            local_bot_tick[user] = NONE;
            if (player_control_globals)
                player_control_globals->users[user].action.zoom = -1;
            return false;
        }
        int tick = game_time_globals->time;
        if (tick != local_bot_tick[user]) {
            if (tick < local_bot_tick[user])
                b.stats.unit = NONE;
            local_bot_tick[user] = tick;
            player_action_clear(&local_bot_action[user]);
            think(b, player, me, *u, local_bot_action[user]);
        }
        *action = local_bot_action[user];
        if (player_control_globals) {
            auto &ctrl = player_control_globals->users[user].action;
            ctrl.flags = action->flags;
            ctrl.action_flags = action->action_flags;
            ctrl.look = action->facing;
            ctrl.move = action->move;
            ctrl.primary = action->primary;
            ctrl.secondary = action->secondary;
            ctrl.weapons = action->weapons;
            ctrl.grenade = action->grenade;
            ctrl.zoom = action->zoom;
            ctrl.action_context = action->action_context;
            ctrl.aim_assist = action->aim_assist;
            ctrl.byte = action->byte;
            ctrl.extra = action->extra;
            ctrl.extra_short = action->extra_short;
        }
        return true;
    }
    if (!campaign || user != 0 || !game_in_progress() || !game_time_globals)
        return false;
    auto &me = *player_get(player);
    auto *u = (unit_datum *)bot_get_object_datum(me.unit_index);
    int tick = game_time_globals->time;
    bool alive = u && u->object.body_vitality > 0;
    if (campaign_bot_observe(me.unit_index))
        brains[0].next_plan = tick;
    if (!alive && campaign_alive)
        ++campaign_deaths;
    bool spawn = alive && !campaign_alive;
    campaign_alive = alive;
    if (!alive || cinematic_in_progress() ||
        player_control_is_input_inhibited(
            user,
            (e_controller_index)player_mapping_globals
                ->player_input_controller_mapping[datum_index_to_absolute_index(player)],
            nullptr, nullptr)) {
        brains[0].stats.unit = NONE;
        campaign_tick = NONE;
        return false;
    }
    if (tick != campaign_tick) {
        if (tick < campaign_tick || spawn) {
            brains[0].stats.unit = NONE;
            campaign_sample = tick;
        }
        campaign_tick = tick;
        player_action_clear(&campaign_action);
        auto &b = brains[0];
        bool fresh = b.stats.unit != me.unit_index;
        long previous_weapon = b.stats.weapon;
        think(b, player, me, *u, campaign_action);
        auto *gun = (weapon_datum *)bot_get_object_datum(b.stats.weapon);
        if (gun) {
            int loaded = gun->magazines[0].rounds_loaded;
            if (!fresh && previous_weapon == b.stats.weapon && loaded > campaign_rounds)
                ++campaign_reloads;
            campaign_rounds = loaded;
        }
        for (auto id : u->unit.weapon_object_indices) {
            bool added = id != NONE;
            for (auto old : campaign_inventory)
                added &= id != old;
            if (added && !fresh)
                ++campaign_pickups;
        }
        memcpy(campaign_inventory, u->unit.weapon_object_indices, sizeof(campaign_inventory));
        if (tick >= campaign_sample) {
            bot_log("[campaign] tick=%d goal=%s pos=%.2f,%.2f,%.2f dest=%.2f,%.2f,%.2f step=%d/%d mode=%s "
                    "prompt=%d item=%x seat=%d kills=%d deaths=%d reloads=%d grenades=%d melees=%d "
                    "pickups=%d shots=%d recoveries=%d",
                    tick, campaign_bot_landmark(), b.stats.position.x, b.stats.position.y, b.stats.position.z,
                    b.goal.x, b.goal.y, b.goal.z, b.waypoint, b.count, b.stats.state, b.stats.prompt_type,
                    b.objective_item, b.stats.seat, campaign_bot_kills(), campaign_deaths, campaign_reloads,
                    b.stats.grenades, b.stats.melees, campaign_pickups, b.stats.shots, b.stats.recoveries);
            campaign_sample = tick + 30;
        }
    }
    *action = campaign_action;
    return true;
}

void campaign_bot_log_totals() {
    const auto &brain = brains[0];
    const auto &stats = brain.stats;
    bot_log("[campaign] geometry_routes=%d jackal_notch_inputs=%d strip_swaps=%d pop_swaps=%d",
            brain.geometry_routes, brain.weakspot_inputs, brain.strip_swaps, brain.pop_swaps);
    bot_log("[campaign] totals kills=%d deaths=%d reloads=%d grenades=%d melees=%d pickups=%d shots=%d "
            "swaps=%d boards=%d recoveries=%d",
            campaign_bot_kills(), campaign_deaths, campaign_reloads, stats.grenades, stats.melees,
            campaign_pickups, stats.shots, stats.swaps, stats.boards, stats.recoveries);
}

void bot_build_actions(c_simulation_world *w, simulation_update *update) {
    if (!roster || w->is_playback() || !w->is_authority() || !tls_player_data())
        return;
    if (!nav_status[0])
        bot_nav_open(tls_game_globals()->options.scenario_path, nav_status, sizeof(nav_status));
    s_data_iterator it;
    data_iterator_begin(&it, tls_player_data());
    while (auto *p = (player_datum *)data_iterator_next(&it)) {
        int slot = (unsigned short)it.index;
        if ((local_bot_mask & (1u << slot)) || !(roster & (1u << slot)) ||
            !bot_has_player(slot, p->player_identifier))
            continue;
        auto &b = brains[slot];
        if (game_engine_globals) {
            auto *stats = game_engine_get_statborg();
            if (stats) {
                b.stats.score = stats->get_player_stat(it.index, _statborg_entry_score);
                b.stats.kills = stats->get_player_stat(it.index, _statborg_entry_kills);
                b.stats.deaths = stats->get_player_stat(it.index, _statborg_entry_deaths);
            }
        }
        auto *u = (unit_datum *)bot_get_object_datum(p->unit_index);
        if (!u) {
            b.invitee = NONE;
            b.stats.active_link = NONE;
            b.stats.unit = b.stats.vehicle = b.stats.target = NONE;
            csstrnzcpy(b.stats.state, "respawn", 20);
            continue;
        }
        auto &a = update->actions[slot];
        player_action_clear(&a);
        think(b, it.index, *p, *u, a);
        update->player_valid_mask |= 1u << slot;
    }
}

void bot_build_client_actions(c_simulation_world *w) {
    if (!roster || !w || w->is_playback() || w->is_authority() || !tls_player_data())
        return;
    if (!nav_status[0])
        bot_nav_open(tls_game_globals()->options.scenario_path, nav_status, sizeof(nav_status));
    s_data_iterator it;
    data_iterator_begin(&it, tls_player_data());
    while (auto *p = (player_datum *)data_iterator_next(&it)) {
        int slot = (unsigned short)it.index;
        if ((local_bot_mask & (1u << slot)) || !(roster & (1u << slot)) ||
            !bot_has_player(slot, p->player_identifier))
            continue;
        auto *u = (unit_datum *)bot_get_object_datum(p->unit_index);
        if (!u)
            continue;
        player_action a;
        player_action_clear(&a);
        think(brains[slot], it.index, *p, *u, a);
        w->m_players[slot].handle_local_input(&a, 0);
    }
}

extern "C" int PORT_MS_ABI bot_read_telemetry(bot_telemetry *out, char *nav, int nav_size) {
    csstrnzcpy(nav, nav_status, nav_size);
    int count = 0;
    if (!(roster | local_bot_mask) || !game_in_progress() || !tls_player_data())
        return 0;
    s_data_iterator it;
    data_iterator_begin(&it, tls_player_data());
    while (auto *p = (player_datum *)data_iterator_next(&it)) {
        int slot = (unsigned short)it.index;
        bool is_local_bot = (unsigned)slot < 16 && (local_bot_mask & (1u << slot));
        if ((!bot_has_player(slot, p->player_identifier) && !is_local_bot) || (p->flags & 2))
            continue;
        auto &s = out[count++];
        s = brains[slot].stats;
        if (!is_local_bot && g_simulation_globals.world && !g_simulation_globals.world->is_authority()) {
            s.unit = p->unit_index;
            auto *u = (unit_datum *)bot_get_object_datum(s.unit);
            s.position = u ? origin(s.unit) : bot_point{};
            s.seat = u ? u->unit.parent_seat_index : NONE;
            s.vehicle = s.seat != NONE ? u->object.parent_object_index : NONE;
            s.vehicle_type = s.vehicle != NONE ? vehicle_get_type(s.vehicle) : NONE;
            s.weapon = u ? unit_get_active_primary_weapon(s.unit, nullptr) : NONE;
            s.team = p->configuration.host.team_index;
            csstrnzcpy(s.state, u ? "replicated" : "respawn", sizeof(s.state));
            if (auto *stats = game_engine_globals ? game_engine_get_statborg() : nullptr) {
                s.score = stats->get_player_stat(it.index, _statborg_entry_score);
                s.kills = stats->get_player_stat(it.index, _statborg_entry_kills);
                s.deaths = stats->get_player_stat(it.index, _statborg_entry_deaths);
            }
        }
    }
    return count;
}

void bot_set_directive_goto(int slot, float x, float y, float z, long platform_object) {
    if ((unsigned)slot >= 16)
        return;
    auto &d = g_directives[slot];
    d.kind = 1;
    d.phase = 0;
    d.object = platform_object;
    d.target = {x, y, z};
    d.arrive_radius = 1.6f;
    d.done = false;
    brains[slot].next_plan = 0;
    brains[slot].count = 0;
    brains[slot].link = -1;
}

void bot_set_directive_pilot(int slot, long vehicle_object, float dest_x, float dest_y, float dest_z,
                             float arrive_radius) {
    if ((unsigned)slot >= 16)
        return;
    auto &d = g_directives[slot];
    d.kind = 2;
    d.phase = 0;
    d.object = vehicle_object;
    d.target = {dest_x, dest_y, dest_z};
    d.arrive_radius = arrive_radius > 1.f ? arrive_radius : 8.f;
    d.done = false;
    brains[slot].next_plan = 0;
    brains[slot].count = 0;
    brains[slot].link = -1;
}

void bot_clear_directive(int slot) {
    if ((unsigned)slot >= 16)
        return;
    g_directives[slot] = {};
    g_directives[slot].object = NONE;
}

bool bot_directive_is_done(int slot) {
    return (unsigned)slot < 16 && g_directives[slot].kind != 0 && g_directives[slot].done;
}

int bot_directive_phase(int slot) {
    return (unsigned)slot < 16 ? g_directives[slot].phase : -1;
}

bool bot_platform_local_to_world(long platform_object, float lx, float ly, float lz, float *wx, float *wy, float *wz) {
    const auto *o = bot_get_object_datum(platform_object);
    if (!o)
        return false;
    bot_point w = platform_local_to_world(platform_object, *o, {lx, ly, lz});
    if (wx)
        *wx = w.x;
    if (wy)
        *wy = w.y;
    if (wz)
        *wz = w.z;
    return true;
}

bool bot_platform_world_to_local(long platform_object, float wx, float wy, float wz, float *lx, float *ly, float *lz) {
    const auto *o = bot_get_object_datum(platform_object);
    if (!o)
        return false;
    bot_point l = platform_world_to_local(platform_object, *o, {wx, wy, wz});
    if (lx)
        *lx = l.x;
    if (ly)
        *ly = l.y;
    if (lz)
        *lz = l.z;
    return true;
}
#endif

