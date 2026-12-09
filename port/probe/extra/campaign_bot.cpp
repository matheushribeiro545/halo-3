// Sierra 117. All mission observations are read-only. The shared bot emits player_action.
#if defined(HALO3_64BIT)
#include "bot_common.h"
#include "../../sdk/bots/campaign.h"
#include "../../sdk/bots/combat.h"
#include "../../sdk/bots/sight.h"
#include "models/model_damage_info.h"
#include "objects/damage.h"
#include "motor/action_system.h"
#include "units/vehicles.h"
#include "../../sdk/bots/session.h"
#include "ai/actor_data.h"
#include "ai/actor_datum.h"
#include "ai/actor_iterator.h"
#include "ai/actors.h"
#include "ai/ai_reference_frame.h"
#include "ai/path.h"
#include "ai/path_state_types.h"
#include "ai/prop_ref_data.h"
#include "ai/prop_ref_datum.h"
#include "ai/sector_geometry.h"
#include "ai/sector.h"
#include "devices/device_datum.h"
#include "objects/object_placement.h"
#include "units/unit_seat_flags.h"
#include "game/game_allegiance.h"
#include "game/game_save_globals.h"
#include "game/game_simulation_types.h"
#include "interface/chud/chud_user_data_types.h"
#include "math/matrix_math.h"
#include "cseries/crt_xdk.h"
#include "objects/object_iterator.h"
#include "physics/collision_vector_query.h"
#include "physics/collision_types.h"
#include "scenario/scenario_trigger_volume.h"
#include "scenario/scenario_trigger_volumes.h"
#include "scenario/scenario_cutscene_flag.h"
#include "units/unit_types.h"
#include "units/unit_seat_source.h"
#include "units/unit_seat.h"

namespace {
// Ordered retail encounter volumes. Alternatives within an encounter are resolved
// to one walkable branch. Crossing a volume only advances our own route cursor.
struct Landmark {
    const char *name;
    long string_id;
};
const Landmark trail[] = {
    {"tv_cc_01", 0x611},
    {"tv_cc_02", 0x612},
    {"tv_cc_03", 0x613},
    {"tv_cc_04", 0x614},
    {"tv_cc_05", 0x615},
    {"tv_cc_06", 0x616},
    {"tv_cc_07", 0x617},
    {"tv_cc_08", 0x618},
    {"tv_cc_09", 0x619},
    {"tv_cc_10", 0x61a},
    {"tv_cc_11", 0x61b},
    {"tv_enc_jungle_walk", 0x61c},
    {"tv_jw_01", 0x620},
    {"tv_jw_02", 0x621},
    {"tv_jw_03", 0x622},
    {"tv_jw_04", 0x623},
    {"tv_jw_05", 0x624},
    {"tv_jw_06a", 0x625},
    {"tv_jw_07", 0x626},
    {"tv_jw_08", 0x627},
    {"tv_jw_09", 0x628},
    {"tv_jw_10", 0x629},
    {"tv_jw_11", 0x62a},
    {"tv_jw_12", 0x62b},
    {"tv_ta_01", 0x673},
    {"tv_ta_02", 0x674},
    {"tv_ta_03", 0x675},
    {"tv_ta_04", 0x676},
    {"tv_ta_05", 0x677},
    {"tv_ta_06", 0x678},
    {"tv_enc_grunt_camp", 0x62c},
    {"tv_gc_ini_01", 0x671},
    {"tv_gc_ini_03", 0x679},
    {"tv_gc_01", 0x62d},
    {"tv_gc_03", 0x62f},
    {"tv_gc_05", 0x631},
    {"tv_gc_06c", 0x634},
    {"tv_gc_07a", 0x635},
    {"tv_enc_path_a", 0x636},
    {"tv_pa_01", 0x637},
    {"tv_pa_02", 0x638},
    {"tv_pa_03", 0x639},
    {"tv_pa_04", 0x63a},
    {"tv_pa_05", 0x63b},
    {"tv_pa_06", 0x63c},
    {"tv_pa_07", 0x63d},
    {"tv_pa_08", 0x63e},
    {"tv_pa_09", 0x63f},
    {"tv_enc_substation", 0x640},
    {"tv_ss_01", 0x641},
    {"tv_ss_02", 0x642},
    {"tv_ss_03", 0x643},
    {"tv_ss_04", 0x644},
    {"tv_ss_05", 0x645},
    {"tv_ss_06", 0x646},
    {"tv_ss_07", 0x647},
    {"tv_ss_08", 0x648},
    {"tv_ss_09", 0x649},
    {"tv_ss_10", 0x64a},
    {"tv_enc_path_b", 0x64e},
    {"tv_pb_01", 0x64f},
    {"tv_pb_02", 0x67b},
    {"tv_pb_03", 0x67c},
    {"tv_pb_04", 0x67d},
    {"tv_pb_05", 0x67e},
    {"tv_pb_06", 0x67f},
    {"tv_enc_brute_ambush", 0x650},
    {"tv_pb_07", 0x696},
    {"tv_ba_01", 0x651},
    {"tv_ba_01_02", 0x652},
    {"tv_ba_02_03_04_05", 0x654},
    {"tv_ba_03_04_05a", 0x655},
    {"tv_tb_01", 0x680},
    {"tv_enc_dam", 0x659},
    {"tv_tb_02", 0x681},
    {"tv_tb_03", 0x682},
    {"tv_tb_04", 0x683},
    {"tv_dam_01", 0x65a},
    {"tv_dam_02", 0x65b},
    {"tv_dam_03", 0x65c},
    {"tv_dam_04", 0x65d},
    {"tv_dam_05", 0x65f},
    {"tv_dam_06", 0x661},
    {"tv_dam_07", 0x663},
    {"tv_dam_08", 0x664},
};
struct Mission {
    bool active, won, released;
    float best_range;
    int progress_tick;
    bot_point progress_position;
    int stage, reached[NUMBEROF(trail)], volumes[NUMBEROF(trail)];
    int released_tick, kills, switches, last_tick, checkpoint, zone, bsp, entered, choice;
    int replayed_ticks;
    unsigned long active_mask;
    unsigned long started;
    long ally, ally_target;
    bot_point ally_position, approach;
    bool following_approach, on_prison_shelf;
} m;
float separation(bot_point a, bot_point b) {
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return sqrtf(x * x + y * y + z * z);
}
bot_point pos(const real_point3d &p) { return {p.x, p.y, p.z}; }
bot_point feet(long id) {
    real_point3d p;
    object_get_origin(id, &p);
    return pos(p);
}
const char *landmark() { return m.stage < NUMBEROF(trail) ? trail[m.stage].name : "extraction"; }
int volume_index() {
    int &index = m.volumes[m.stage];
    if (index == NONE) {
        auto *v = (scenario_trigger_volume *)global_scenario->trigger_volumes.address;
        for (int i = 0; i < global_scenario->trigger_volumes.count; i++)
            if (v[i].name == trail[m.stage].string_id) {
                index = i;
                break;
            }
    }
    return index;
}
bool in_volume(int index, bot_point p) {
    real_point3d w = {p.x, p.y, p.z + .35f};
    return scenario_trigger_volume_test_point(index, &w);
}
bot_point volume_goal(int index, int choice) {
    auto &v = ((scenario_trigger_volume *)global_scenario->trigger_volumes.address)[index];
    real_matrix4x3 matrix;
    trigger_volume_get_matrix(&v, &matrix);
    static const float offsets[][2] = {{.5f, .5f},  {.3f, .3f},  {.7f, .7f},  {.3f, .7f}, {.7f, .3f},
                                       {.5f, .85f}, {.85f, .5f}, {.15f, .5f}, {.5f, .15f}};
    auto &xy = offsets[choice % NUMBEROF(offsets)];
    real_point3d local = {xy[0] * v.extents.x, xy[1] * v.extents.y, .45f * v.extents.z}, p;
    matrix4x3_transform_point(&matrix, &local, &p);
    return pos(p);
}
// Local approaches distinguish the upper and lower floors of overlapping
// encounter volumes. Coordinates are feet on the retail walkable surfaces.
// Select by current position so knockback and checkpoint reverts can rejoin.
bool approach_goal(long landmark, bot_point here, bot_point &goal) {
    static const bot_point cliff[] = {{-39.5f, 53.2f, 3.6f}, {-42, 53.4f, 3.75f}, {-45.4f, 55.6f, 4.15f},
                                      {-47.5f, 56.8f, 4.4f}, {-49, 59, 4.35f},    {-50.6f, 60.45f, 3.53f}};
    static const bot_point dock[] = {{-25.8f, 19.9f, -.16f}, {-23.6f, 21.1f, .3f},   {-22.7f, 22.2f, 1.50f},
                                     {-22.8f, 20.7f, 1.50f}, {-21.5f, 19.3f, 1.41f}, {-21.4f, 17.2f, 1.5f},
                                     {-19.8f, 15.9f, 1.5f}};
    static const bot_point dam_trail[] = {{46, 51.6f, -4.4f},     {47.6f, 50.4f, -4.86f},
                                          {49.4f, 49, -5.1f},     {51.1f, 47.1f, -5.86f},
                                          {52.3f, 44.9f, -6.14f}, {50.2f, 41.7f, -6.16f}};
    // The lower corridor and the bridge stairs overlap in XY. Enter the
    // staircase from the prison end before turning onto the upper deck.
    static const bot_point stairs[] = {
        {85.8f, 36.5f, -12.01f}, {86.4f, 34.5f, -12.01f}, {87.2f, 32.f, -11.38f}, {87.32f, 27.7f, -11.38f},
        {89.1f, 26.6f, -11.15f}, {88.3f, 23.4f, -10.26f}, {85.5f, 21.8f, -10.26f}};
    static const bot_point shelf[] = {{81.08f, 41.f, -15.2f}, {81.08f, 35.6f, -15.2f},
                                      {81.08f, 30.7f, -12.7f}, {81.08f, 29.1f, -12.7f},
                                      {82.15f, 29.1f, -11.6f}, {84.3f, 29.1f, -12.f}};
    const bot_point *path = nullptr;
    int count = 0;
    switch (landmark) {
    case 0x635:
    case 0x636:
    case 0x637:
        path = cliff;
        count = NUMBEROF(cliff);
        break;
    case 0x648:
        path = dock;
        count = NUMBEROF(dock);
        break;
    case 0x705:
        path = m.on_prison_shelf ? shelf : stairs;
        count = m.on_prison_shelf ? NUMBEROF(shelf) : NUMBEROF(stairs);
        break;
    case 0x65a:
        path = dam_trail;
        count = NUMBEROF(dam_trail);
        break;
    default:
        return false;
    }
    float best = 1e6f;
    int nearest = 1;
    for (int i = 1; i < count; ++i) {
        auto a = path[i - 1], b = path[i];
        float x = b.x - a.x, y = b.y - a.y, z = b.z - a.z;
        float len = x * x + y * y + z * z;
        float t = PIN(((here.x - a.x) * x + (here.y - a.y) * y + (here.z - a.z) * z) / len, 0.f, 1.f);
        bot_point projected = {a.x + t * x, a.y + t * y, a.z + t * z};
        float d = separation(here, projected);
        if (d > best)
            continue;
        best = d;
        nearest = i;
        goal = projected;
    }
    float remaining = 1.8f;
    for (int i = nearest; i < count; ++i) {
        float length = separation(goal, path[i]);
        if (length > remaining) {
            float t = remaining / length;
            goal = {goal.x + t * (path[i].x - goal.x), goal.y + t * (path[i].y - goal.y),
                    goal.z + t * (path[i].z - goal.z)};
            break;
        }
        remaining -= length;
        goal = path[i];
    }
    return separation(here, path[count - 1]) > .8f;
}
bool ground(bot_point p, c_ai_point3d &out, c_sector_ref &sector, bool wide) {
    static const float offsets[][2] = {{0, 0},    {.65f, 0}, {0, .65f},  {-.65f, 0}, {0, -.65f},
                                       {1.6f, 0}, {0, 1.6f}, {-1.6f, 0}, {0, -1.6f}};
    for (int pass = 0; pass < (wide ? 3 : 1); ++pass)
        for (auto &d : offsets) {
            real_point3d w = {p.x + d[0], p.y + d[1], p.z + (pass == 1 ? -3.f : pass == 2 ? 3.f : 0.f)};
            collision_result hit;
            sector = pathfinding_find_ground_sector(&w, global_up3d, &out, &hit, .7f);
            if (sector.valid())
                return true;
        }
    // Collision rays can land on foliage, scenery or an unmeshed lip. Project
    // to the nearest walkable sector edge in the *resident* BSPs in that case.
    float best = wide ? 9.f : 2.25f;
    bool found = false;
    for (short bsp = 0; bsp < global_scenario->structure_bsps.count; ++bsp) {
        auto *data = pathfinding_data_get(bsp);
        if (!data)
            continue;
        auto *edges = (sector_link *)data->links.address;
        auto *sectors = (pathfinding_sector *)data->sectors.address;
        auto *vertices = data->vertices.begin();
        for (int i = 0; i < data->links.count; ++i) {
            auto &edge = edges[i];
            int side = edge.left_sector;
            if (side == 0xffff || !(sectors[side].flags & 1))
                side = edge.right_sector;
            if (side == 0xffff || !(sectors[side].flags & 1))
                continue;
            auto &a = vertices[edge.start_vertex], &b = vertices[edge.end_vertex];
            float x = b.x - a.x, y = b.y - a.y, z = b.z - a.z;
            float length = x * x + y * y + z * z;
            if (length < .001f)
                continue;
            float t = ((p.x - a.x) * x + (p.y - a.y) * y + (p.z - a.z) * z) / length;
            t = PIN(t, .05f, .95f);
            real_point3d q = {a.x + t * x, a.y + t * y, a.z + t * z};
            float dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
            float cost = dx * dx + dy * dy + 2 * dz * dz;
            if (cost >= best)
                continue;
            best = cost;
            found = true;
            sector.set(bsp, (unsigned short)side);
            out.set(&q, NONE, bsp);
        }
    }
    return found;
}
bool hud_goal(bot_point &goal) {
    auto *hud = chud_persistent_user_data();
    if (!hud)
        return false;
    auto &nav = hud[0].m_navpoint_manager;
    if (!nav.campaign_navpoints_enabled || nav.scripted_navpoint_count <= 0)
        return false;
    int i = nav.scripted_navpoint_cutscene_flag_indices[nav.scripted_navpoint_count - 1];
    if ((unsigned)i >= global_scenario->cutscene_flags.count())
        return false;
    goal = pos(global_scenario->cutscene_flags[i].position);
    return true;
}
} // namespace

bool campaign_bot_begin(const game_options *o) {
    if (m.active)
        bot_log("[campaign] map_change to=%d wall_ms=%u", (int)o->map_id, GetTickCount() - m.started);
    m = {};
    const char *v = getenv("HALO3_CAMPAIGN_BOT");
    m.active = v && !strcmp(v, "1") && o->game_mode == 1 && (int)o->map_id == 3010 &&
               o->game_simulation == _game_simulation_local && !o->game_playback;
    if (m.active) {
        memset(m.volumes, -1, sizeof(m.volumes));
        m.zone = m.bsp = m.checkpoint = m.last_tick = m.entered = NONE;
        m.ally = m.ally_target = NONE;
        m.active_mask = ~0u;
        m.best_range = 1e8f;
        m.started = GetTickCount();
        bot_log("[campaign] start map=%d difficulty=%d insertion=%d", (int)o->map_id, o->campaign_difficulty,
                o->campaign_insertion_point);
    }
    return m.active;
}

void campaign_bot_record_kill(long victim, long killer) {
    if (!m.active || killer == NONE || killer != player_mapping_globals->player_user_mapping[0])
        return;
    auto *u = (unit_datum *)bot_get_object_datum(victim);
    if (u &&
        (u->object.object_type == _object_type_biped || u->object.object_type == _object_type_vehicle ||
         u->object.object_type == _object_type_giant) &&
        game_team_is_enemy(_game_team_player, u->unit.team))
        ++m.kills;
}

namespace {
bool invulnerable(const object_datum &object) {
    // damage_set_object_list_flag sets bit 8 for object_cannot_take_damage.
    return (object.damage_flags & 0x100) || object.m_damage_flags.test(_object_damage_vitality_pinned_bit);
}

bool jackal_shield_raised(long id, const unit_datum &unit, const weapon_definition *weapon) {
    // The buckler is an absorbing model damage section. Jackals have no
    // personal energy shield. Rifle variants and flinching Jackals expose the head.
    if (!weapon || !weapon->m_flags.test(_weapon_definition_can_be_dual_wielded) ||
        action_executing(id, _action_ping) || action_executing(id, _action_hard_ping) ||
        action_executing(id, _action_soft_ping))
        return false;
    const auto *model = object_get_damage_info(id);
    const auto &block = unit.object.damage_sections;
    if (!model || !block.size)
        return false;
    const auto *state = (const s_damage_object_section_state *)((const char *)&unit + block.offset);
    const auto *sections = (const s_damage_section *)model->sections.address;
    for (int i = 0; i < model->sections.count && i < int(block.size / sizeof(*state)); ++i)
        if (sections[i].flags & 1)
            return state[i].damage < 255;
    return false;
}
}

bot_contact campaign_bot_enemy(const unit_datum &chief, long unit, bot_point eye, long previous,
                               const h3bots::WeaponProfile &weapon, bool has_anti_tank, bot_point &spacing) {
    bot_contact best = {NONE, {}, {}, {}, 0, NONE, 0};
    float best_score = 1e8f;
    bot_point nearby[256]; // retail active actor pool
    int count = 0;
    long ally_target = m.ally_target;
    m.ally = m.ally_target = NONE;
    if (!actor_data)
        return best;
    bot_point next_volume = eye;
    if (m.stage < NUMBEROF(trail) && volume_index() != NONE)
        next_volume = volume_goal(volume_index(), 0);
    actor_iterator it;
    it.begin(actor_data);
    it.active_only = true;
    float ally_score = 1000;
    while (auto *actor = actor_iterator_next(&it)) {
        long id = actor->unit_index;
        auto *o = bot_get_object_datum(id);
        if (!o || o->body_vitality <= 0 || actor->deleted)
            continue;
        auto at = feet(id);
        auto range = separation(eye, at);
        if (!game_team_is_enemy(chief.unit.team, (e_game_team)actor->team)) {
            if (!game_team_is_friendly(chief.unit.team, (e_game_team)actor->team))
                continue;
            if (o->object_type == _object_type_biped && range > .1f && range < 2.4f) {
                spacing.x += (eye.x - at.x) / range;
                spacing.y += (eye.y - at.y) / range;
            }
            float score = separation(at, next_volume) + range * .2f;
            if (range < 30 && score < ally_score) {
                ally_score = score;
                m.ally = id;
                m.ally_position = at;
                auto *ref = (prop_ref_datum *)datum_try_and_get(prop_ref_data, actor->target_prop_index);
                m.ally_target = ref ? ref->object_index : NONE;
            }
            continue;
        }
        if (range > 45.f || invulnerable(*o) || !((1u << o->object_type) & _object_mask_unit))
            continue;
        const auto &enemy = *(const unit_datum *)o;
        long vehicle = o->object_type == _object_type_vehicle ? id : NONE;
        if (enemy.unit.parent_seat_index != NONE)
            vehicle = object_get_ultimate_parent(id);
        bool tank = false;
        if (vehicle != NONE) {
            const auto *v = bot_get_object_datum(vehicle);
            if (!v || v->object_type != _object_type_vehicle || invulnerable(*v))
                continue;
            auto type = vehicle_get_type(vehicle);
            bool air = type == _vehicle_type_vtol || type == _vehicle_type_alien_fighter ||
                       type == _vehicle_type_guardian;
            if (air && (v->bounding_radius > 2.2f || (range > 25.f && at.z > eye.z + 5.f)))
                continue;
            tank = h3bots::heavy_tank(vehicle, *v);
        }

        real_point3d head = o->bounding_center;
        if (o->object_type == _object_type_biped)
            unit_get_head_position(id, &head);
        bot_point chest = pos(o->bounding_center);
        const auto *gun = bot_get_object_datum(unit_get_active_primary_weapon(id, nullptr));
        const auto *def = gun ? (const weapon_definition *)tag_get(0, gun->definition_index) : nullptr;
        const auto threat = h3bots::weapon_profile(def);
        bool heavy = vehicle != NONE ||
                     (threat.anti_tank() && threat.kind != h3bots::WeaponKind::plasma_pistol) ||
                     threat.kind == h3bots::WeaponKind::melee || o->maximum_body_vitality >= 180.f;
        bool dangerous = threat.kind == h3bots::WeaponKind::melee || actor->type == 3; // Hunter
        bool shield_jackal = !weapon.blast && actor->type == 1 && jackal_shield_raised(id, enemy, def);
        bot_point target = weapon.precision() && o->shield_vitality <= .01f ? pos(head) : chest;
        if (weapon.blast && vehicle == NONE) {
            target = at;
            target.z += .08f;
        } else if (shield_jackal) {
            float x = eye.x - chest.x, y = eye.y - chest.y;
            const auto &forward = o->forward;
            if (forward.i * x + forward.j * y > .25f * sqrtf(x * x + y * y)) {
                target = chest;
                target.x += forward.j * .14f;
                target.y -= forward.i * .14f;
            } else
                shield_jackal = false;
        }
        if (!h3bots::clear_shot(eye, target, unit, id, vehicle)) {
            target = chest;
            shield_jackal = false;
            if (!h3bots::clear_shot(eye, chest, unit, id, vehicle))
                continue;
        }
        if (count < NUMBEROF(nearby))
            nearby[count++] = at;

        float score = range;
        if (dangerous && range < 10.f)
            score *= .42f;
        else if (threat.kind == h3bots::WeaponKind::sniper)
            score *= .48f;
        else if (heavy)
            score *= .58f;
        if (enemy.unit.primary_trigger > .1f)
            score *= .68f;
        if (o->maximum_shield_vitality > 0 && o->shield_vitality <= .01f)
            score *= .58f;
        if (weapon.power() && heavy)
            score *= .45f;
        if (tank && !has_anti_tank)
            score += 45.f;
        if (id == previous)
            score *= .78f;
        if (id == ally_target)
            score *= .85f;
        if (range > weapon.reach)
            score += 120.f + (range - weapon.reach) * 4.f;
        if (score < best_score) {
            best_score = score;
            best = {id,   target, at,       o->linear_velocity, range, vehicle, 0, shield_jackal,
                    tank, heavy,  dangerous};
        }
    }
    for (int i = 0; i < count; ++i)
        if (best.unit != NONE && separation(nearby[i], best.feet) < 2.2f)
            ++best.cluster;
    return best;
}

bool campaign_bot_blast_safe(bot_point impact, float radius) {
    if (!actor_data)
        return true;
    actor_iterator it;
    it.begin(actor_data);
    it.active_only = true;
    while (auto *a = actor_iterator_next(&it))
        if (a->unit_index != NONE && !game_team_is_enemy(_game_team_player, (e_game_team)a->team) &&
            separation(feet(a->unit_index), impact) < radius)
            return false;
    return true;
}

int campaign_bot_route(long unit, bot_point here, bot_point goal, bot_waypoint *out, int capacity) {
    if (m.following_approach && fabsf(here.z - goal.z) < 1.15f && separation(m.approach, goal) < .01f &&
        separation(here, goal) < 3.25f)
        return 0;
    path_input input = {};
    c_ai_point3d end;
    c_sector_ref sector;
    if (!ground(here, input.start, input.start_sector_ref, false) || !ground(goal, end, sector, true))
        return 0;
    input.unit_index = unit;
    input.destination_object_index = NONE;
    input.start_set = true;
    input.radius = .2f;
    input.hint_cost = 1;
    special_movement movement = {};
    // The native path search only traverses resident structure BSPs.
    movement.hint_types = (1 << 0) | (1 << 1) | (1 << 5) | (1 << 6) | (1 << 9);
    movement.jump_heights = 3;
    static path_state state;
    path_state_new(&input, &state, nullptr, nullptr, &movement, nullptr);
    state.goal.set(&end, &sector, 1.f);
    state.has_goal = true;
    if (!path_state_find(&state))
        return 0;
    int node = path_node_from_hash_table(&state, sector);
    if (node < 0)
        node = state.best_node_index;
    if (node < 0)
        return 0;
    int chain[NUMBEROF(state.node_list)], count = 0;
    bool complete = state.node_list[node].sector_ref == sector;
    while (node >= 0 && state.node_list[node].parent_node_index >= 0 && count < NUMBEROF(chain)) {
        chain[count++] = node;
        node = state.node_list[node].parent_node_index;
    }
    int n = 0;
    for (int i = count - 1; i >= 0 && n < capacity; --i) {
        auto &step = state.node_list[chain[i]];
        real_point3d p;
        ai_point_get_position(&step.point, &p);
        out[n++] = {pos(p), -1};
    }
    if (complete && n < capacity) {
        real_point3d p;
        ai_point_get_position(&end, &p);
        out[n++] = {pos(p), -1};
    }
    return n;
}

bool campaign_bot_goal(long unit, bot_point here, bot_point &goal, long &interaction) {
    interaction = NONE;
    m.following_approach = false;
    if (m.stage < NUMBEROF(trail)) {
        int volume = volume_index();
        if (volume != NONE) {
            // Recover even when jumping, sliding along a wall, or circling a
            // point on the wrong floor. Horizontal progress survives replans.
            auto center = volume_goal(volume, 0);
            float dx = here.x - center.x, dy = here.y - center.y;
            float range = sqrtf(dx * dx + dy * dy);
            int tick = game_time_globals->time;
            if (range < m.best_range - .45f || separation(here, m.progress_position) > 3.f) {
                m.best_range = range;
                m.progress_position = here;
                m.progress_tick = tick;
            }
            if (tick - m.progress_tick > 2 * game_time_globals->ticks_per_second) {
                ++m.choice;
                m.progress_tick = tick;
            }
            if (approach_goal(trail[m.stage].string_id, here, m.approach)) {
                m.following_approach = true;
                goal = m.approach;
                return true;
            }
            goal = volume_goal(volume, m.choice);
            if (trail[m.stage].string_id == 0x634)
                goal = {-40.f, 53.2f, 3.6f};
            bot_point hud;
            if (hud_goal(hud) && in_volume(volume, hud))
                goal = hud;
            else if (m.choice == 0 && m.ally != NONE && in_volume(volume, m.ally_position))
                goal = m.ally_position;
            return true;
        }
    }
    const long control = m.released ? NONE : bot_find_named_object("dc_cov_dam_generator", nullptr, 0, false);
    auto *device = (device_datum *)bot_get_object_datum(control);
    if (device && !m.released) {
        interaction = control;
        goal = feet(control);
        goal.x += device->forward.i * .6f;
        goal.y += device->forward.j * .6f;
        goal.z -= .5f;
        return true;
    }
    // Defend the covered end of the prison stairs while the evac squad
    // moves out. The retail mission streams the extraction zone when Hocus
    // is cleared to approach. The bridge is exposed to both Phantoms.
    // Blast knockback can leave Chief below the west wall, on a shelf
    // narrower than a scan cell. Follow its incline to the low end of the
    // wall before stepping back into the courtyard.
    if (m.released && here.x > 80.4f && here.x < 81.4f && here.y > 27.5f && here.y < 44.f &&
        here.z < -12.55f && here.z > -16.f)
        m.on_prison_shelf = true;
    if (m.on_prison_shelf) {
        if (here.x < 84.f && here.x > 80.3f && here.y > 26.f && here.y < 45.f && here.z > -16.4f &&
            approach_goal(0x705, here, m.approach)) {
            m.following_approach = true;
            goal = m.approach;
            return true;
        }
        m.on_prison_shelf = false;
    }
    const bot_point shelter = {85.7f, 36.4f, -12.f};
    if (m.released && global_zone_set_index == 10) {
        goal = shelter;
        return true;
    }
    // The extraction flag marks the bridge. A landed Pelican exposes genuine
    // passenger entry markers there. Walk to one and let the Action prompt board.
    goal = here;
    const auto &flags = global_scenario->cutscene_flags;
    for (int i = 0; i < flags.count(); ++i)
        if (flags[i].name == 0x705) {
            goal = pos(flags[i].position);
            break;
        }
    c_object_iterator<object_datum> vehicles;
    vehicles.begin(1 << _object_type_vehicle, 0);
    const bot_point landing = goal;
    bool pelican_arrived = false;
    float best = 100;
    while (vehicles.next()) {
        long id = vehicles.get_index();
        if ((unsigned short)vehicles.get_datum()->definition_index != 2705 ||
            separation(feet(id), landing) > 12.f)
            continue;
        unit_seat_source seats[64];
        short count = 0;
        unit_get_all_seats_internal(id, seats, &count, 64, false);
        for (int i = 0; i < count; ++i) {
            const auto &seat = seats[i];
            if (seat.definition->test_flag(_unit_seat_driver_bit) ||
                seat.definition->test_flag(_unit_seat_gunner_bit))
                continue;
            object_marker markers[4];
            int n = internal_object_get_markers_by_string_id(
                seat.unit_index, seat.definition->entry_marker_name, markers, 4, false);
            for (int j = 0; j < n; ++j) {
                bot_point at = pos(markers[j].matrix.position);
                // Seat legality includes Chief's LOS. Observe the descending
                // ramp independently so the prison wall cannot hide its arrival.
                if (separation(at, landing) > 5.f || fabsf(at.z - landing.z) > 3.f)
                    continue;
                pelican_arrived = true;
                long occupant = NONE;
                bool boarding = false, extra = false;
                if (!unit_can_enter_seat(unit, seat.unit_index, seat.seat_index, &occupant, &boarding, &extra) ||
                    occupant != NONE || boarding)
                    continue;
                float d = separation(here, at);
                if (d < best) {
                    best = d;
                    goal = at;
                    interaction = seat.unit_index;
                }
            }
        }
    }
    // The zone streams before the Pelican flies in. Stay behind the
    // prison wall until there is actually a ride at the bridge.
    if (m.released && !pelican_arrived) {
        goal = shelter;
        return true;
    }
    if (m.released && (here.z < -10.6f || (here.x > 87.f && here.y > 23.f)) &&
        approach_goal(0x705, here, m.approach)) {
        interaction = NONE;
        m.following_approach = true;
        goal = m.approach;
        return true;
    }
    return true;
}

bool campaign_bot_observe(long unit) {
    int tick = game_time_globals->time;
    auto wall = GetTickCount() - m.started;
    if (tick < m.last_tick) {
        while (m.stage > 0 && m.reached[m.stage - 1] >= tick)
            --m.stage;
        m.replayed_ticks += m.last_tick - tick;
        m.on_prison_shelf = false;
        m.best_range = 1e8f;
        m.entered = NONE;
        m.choice = 0;
        m.progress_tick = tick;
        if (tick <= m.released_tick)
            m.released = false;
        bot_log("[campaign] revert tick=%d stage=%s wall_ms=%u", tick, landmark(), wall);
    }
    m.last_tick = tick;
    if (m.zone != global_zone_set_index || m.active_mask != g_active_structure_bsp_mask) {
        m.active_mask = g_active_structure_bsp_mask;
        m.zone = global_zone_set_index;
        bot_log("[campaign] zone=%d mask=%04x tick=%d wall_ms=%u", m.zone, g_active_structure_bsp_mask, tick,
                wall);
    }
    if (g_game_save_globals && m.checkpoint != g_game_save_globals->last_save_time) {
        m.checkpoint = g_game_save_globals->last_save_time;
        bot_log("[campaign] checkpoint=%d tick=%d wall_ms=%u", m.checkpoint, tick, wall);
    }
    auto *o = bot_get_object_datum(unit);
    if (!o)
        return false;
    int bsp = o->location.cluster_reference.bsp_index;
    if (bsp != m.bsp) {
        m.bsp = bsp;
        bot_log("[campaign] bsp=%d tick=%d wall_ms=%u", bsp, tick, wall);
    }
    if (m.stage < NUMBEROF(trail) && volume_index() != NONE && !cinematic_in_progress() &&
        scenario_trigger_volume_test_point(volume_index(), &o->bounding_center)) {
        if (m.entered == NONE)
            m.entered = tick;
        if (tick - m.entered >= 6) {
            bot_log("[campaign] reached=%s tick=%d wall_ms=%u", landmark(), tick, wall);
            m.reached[m.stage++] = tick;
            m.entered = NONE;
            m.best_range = 1e8f;
            m.choice = 0;
            return true;
        }
    } else
        m.entered = NONE;
    return false;
}
void campaign_bot_record_win() {
    if (!m.active || m.won)
        return;
    m.won = true;
    campaign_bot_log_totals();
    int tick = game_time_globals->time;
    bot_log("[campaign] game_won map=3010 tick=%d elapsed_ticks=%d wall_ms=%u", tick, tick + m.replayed_ticks,
            GetTickCount() - m.started);
}
void campaign_bot_record_switch(long object) {
    if (!m.active || object != bot_find_named_object("dc_cov_dam_generator", nullptr, 0, false))
        return;
    m.released = true;
    m.released_tick = game_time_globals->time;
    ++m.switches;
    bot_log("[campaign] switch=dc_cov_dam_generator count=%d tick=%d wall_ms=%u", m.switches, m.released_tick,
            GetTickCount() - m.started);
}
bool campaign_bot_narrow_approach(bot_point &next) {
    if (!m.on_prison_shelf || !m.following_approach)
        return false;
    next = m.approach;
    return true;
}
const char *campaign_bot_landmark() { return landmark(); }
bool campaign_bot_evacuating() { return m.released; }
int campaign_bot_kills() { return m.kills; }
#endif
