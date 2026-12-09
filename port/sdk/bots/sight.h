#pragma once
#include "navigation.h"
#include "physics/collision_types.h"
#include "physics/collision_vector_query.h"

namespace h3bots {
// Projectile collision includes intervening scenery and characters. A hit on
// the intended unit (or its vehicle) is a valid shot, even at the near hull.
inline bool clear_shot(bot_point eye, bot_point aim, long self, long unit, long vehicle,
                       long carrier = NONE) {
    real_point3d start = {eye.x, eye.y, eye.z};
    real_vector3d ray = {aim.x - eye.x, aim.y - eye.y, aim.z - eye.z};
    collision_result hit;
    return !collision_test_vector(k_projectiles_collision_test_flags, true, &start, &ray, self, carrier, NONE,
                                  &hit) ||
           hit.object_index == unit || (vehicle != NONE && hit.object_index == vehicle) ||
           hit.fraction >= .9999f;
}
}
