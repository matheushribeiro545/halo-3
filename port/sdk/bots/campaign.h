#pragma once
#include "navigation.h"
#include "math/real_math_types.h"

struct unit_datum;
struct game_options;

namespace h3bots {
struct WeaponProfile;
}

struct bot_contact {
    long unit;
    bot_point target, feet;
    real_vector3d velocity;
    float range;
    long vehicle;
    int cluster;
    bool shield_jackal, tank, heavy, dangerous_melee;
};

bool campaign_bot_begin(const game_options *);
bool campaign_bot_goal(long unit, bot_point here, bot_point &goal, long &interaction);
int campaign_bot_route(long unit, bot_point here, bot_point goal, bot_waypoint *out, int capacity);
bot_contact campaign_bot_enemy(const unit_datum &, long unit, bot_point eye, long previous,
                               const h3bots::WeaponProfile &, bool has_anti_tank, bot_point &spacing);
bool campaign_bot_blast_safe(bot_point impact, float radius);
bool campaign_bot_observe(long unit);
const char *campaign_bot_landmark();
int campaign_bot_kills();
void campaign_bot_log_totals();
bool campaign_bot_evacuating();
bool campaign_bot_narrow_approach(bot_point &next);
