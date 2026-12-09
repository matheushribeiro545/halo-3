#pragma once
#include "behavior.h"
#include "ai/weapon_datum_types.h"
#include "items/weapon_definitions.h"
#include "items/projectile_definitions.h"
#include "units/vehicles.h"
#include "units/vehicle_types.h"
#include "objects/damage_effect_definitions.h"
#include "objects/damage_reporting_types.h"
#include "tag_files/tag_groups.h"

namespace h3bots {
inline bool heavy_tank(long vehicle, const object_datum &v) {
    if (v.object_type != _object_type_vehicle || v.bounding_radius >= 3.8f)
        return false;
    auto type = vehicle_get_type(vehicle);
    return type == _vehicle_type_human_tank ||
           (type == _vehicle_type_alien_scout && v.bounding_radius > 1.6f);
}

struct WeaponProfile {
    WeaponKind kind;
    float minimum, ideal, reach, zoom, blast;
    int value;
    bool precision() const { return kind == WeaponKind::precision || kind == WeaponKind::sniper; }
    bool power() const { return value == 5; }
    bool anti_tank() const {
        return kind == WeaponKind::explosive || kind == WeaponKind::laser ||
               kind == WeaponKind::plasma_pistol;
    }
};

inline bool headshot_projectile(const weapon_definition &weapon) {
    if (!weapon.barrel_count || weapon.barrels[0].projectile_index == NONE)
        return false;
    auto *round = (const projectile_definition *)tag_get(0, weapon.barrels[0].projectile_index);
    const long damage[] = {round->collision_damage.index, round->impact_damage.index};
    for (long id : damage)
        if (id != NONE && (((const s_damage_effect_definition *)tag_get(0, id))->damage.flags & (1u << 1)))
            return true;
    return false;
}

inline int weapon_reporting_type(const weapon_definition *w) {
    if (!w)
        return 0;
    int barrel_type = w->barrel_count ? w->barrels[0].damage_reporting_type : 0;
    return barrel_type ? barrel_type : w->reporting_type;
}

inline float active_zoom_magnification(const weapon_definition *w, short zoom_level) {
    if (!w || !w->zoom_level_count || zoom_level < 0)
        return 1.f;
    float zmin = w->zoom_magnification_minimum > 1.f ? w->zoom_magnification_minimum : 1.f;
    float zmax = w->zoom_magnification_maximum >= zmin ? w->zoom_magnification_maximum : zmin;
    if (w->zoom_level_count <= 1 || zoom_level == 0)
        return zmin;
    if (zoom_level >= w->zoom_level_count - 1)
        return zmax;
    float t = (float)zoom_level / (float)(w->zoom_level_count - 1);
    return zmin + (zmax - zmin) * t;
}

// Halo 3 Red Reticle Range (RRR) scales with the weapon's active zoom level.
inline float red_reticle_range(const weapon_definition *w, short zoom_level) {
    if (!w)
        return 0.f;
    if (w->m_flags.test(_weapon_definition_melee_only))
        return 3.2f;
    if (w->autoaim_range <= .5f)
        return 0.f;
    return w->autoaim_range * active_zoom_magnification(w, zoom_level);
}

// Weapons that rely on Halo 3's Red Reticle Range (tracking/aim-assist) before a human would open fire.
// Exempt: explosives/artillery (Rocket, Wraith mortar, Scorpion, Fuel Rod, Brute Shot), Spartan Laser,
// and scoped Sniper/Beam Rifle.
inline bool weapon_requires_rrr(WeaponKind kind, const weapon_definition *w, short zoom_level) {
    if (!w || w->autoaim_range <= .5f)
        return false;
    if (kind == WeaponKind::explosive || kind == WeaponKind::laser || kind == WeaponKind::melee)
        return false;
    if (kind == WeaponKind::sniper && zoom_level >= 0)
        return false;
    return true;
}

inline WeaponProfile weapon_profile(const weapon_definition *w) {
    if (!w)
        return {WeaponKind::ordinary, 0, 1, 0, 0, 0, 0};
    // Retail tag distances and projectile speeds already use Blam world units.
    float red = w->autoaim_range > .5f ? w->autoaim_range : 8.f;
    float zoom = w->zoom_level_count ? MIN(2.5f, MAX(1.f, w->zoom_magnification_maximum)) : 1.f;
    // Retail reporting IDs without named entries in Halo 3's public enum.
    constexpr int battle_rifle = 11, carbine = 12, shotgun = 13, fuel_rod = 18, brute_shot = 22;
    int type = weapon_reporting_type(w);
    int trigger = w->trigger_count ? w->triggers[0].behavior : -1;
    if (w->m_flags.test(_weapon_definition_melee_only))
        return {WeaponKind::melee, 0, 1, 3.2f, 0, 0, 4};
    if (type == _damage_reporting_type_spartan_laser || trigger == 3 || trigger == 7)
        return {WeaponKind::laser, 4, 14, 52.f, 10, 0, 5};
    if (trigger == 2 && w->triggers[0].secondary_action == 1)
        return {WeaponKind::plasma_pistol, 1.5f, 4, MIN(red, 7.5f), 0, 0, 2};
    if (type == _damage_reporting_type_flame_thrower)
        return {WeaponKind::flame, 1, 2.5f, 4, 0, 0, 2};
    if (type == _damage_reporting_type_sniper_rifle || type == _damage_reporting_type_beam_rifle)
        return {WeaponKind::sniper, 5, 16, 58.f, 10, 0, 5};
    if (type == _damage_reporting_type_wraith || type == _damage_reporting_type_scorpion)
        return {WeaponKind::explosive, 8.f, 26.f, 54.f, 0, 3.6f, 5};
    if (type == _damage_reporting_type_rocket_launcher || type == _damage_reporting_type_missile_launcher ||
        type == fuel_rod || type == brute_shot)
        return {WeaponKind::explosive,     3.5f, 10,
                MIN(red * 1.25f, 26),      12,   type == brute_shot ? 2.2f : 3.2f,
                type == brute_shot ? 4 : 5};
    if (type == shotgun || type == _damage_reporting_type_mauler ||
        (w->barrel_count && w->barrels[0].projectile_count > 3))
        return {WeaponKind::shotgun, .8f, 2.2f, MIN(red * 1.15f, 4.5f), 0, 0, 4};
    if (headshot_projectile(*w))
        return {WeaponKind::precision,
                3,
                9.5f,
                MIN(red * zoom, 32.f),
                red * .75f,
                0,
                type == battle_rifle || type == carbine ? 4 : 3};
    if (w->m_flags.test(_weapon_definition_support_weapon))
        return {WeaponKind::ordinary, 3.5f, 10, MIN(red * 1.25f, 26), 0, 0, 3};
    return {WeaponKind::ordinary, 1.8f, red * .65f, red, 0, 0, 2};
}

inline bool can_dual_wield_weapon(const weapon_definition *w) {
    return w && w->m_flags.test(_weapon_definition_can_be_dual_wielded);
}

inline bool weapon_projectile_physics(const weapon_definition *w, float &out_speed, float &out_gravity) {
    out_speed = 0.f;
    out_gravity = 0.f;
    if (!w || !w->barrel_count || w->barrels[0].projectile_index == NONE)
        return false;
    const auto *proj = (const projectile_definition *)tag_get(0, w->barrels[0].projectile_index);
    if (!proj)
        return false;
    float spd = proj->multiplayer_velocity > 0.f ? proj->multiplayer_velocity : proj->initial_velocity;
    // Tag velocities on Halo 3 projectiles are stored per-tick (30 Hz) or WU/s depending on field;
    // normalize into WU/s when small per-tick values are encountered.
    if (spd > 0.f && spd < 8.0f)
        spd *= 30.f;
    out_speed = spd;
    out_gravity = proj->air_gravity_scale * 3.55f;
    return out_speed > 0.1f;
}
}
