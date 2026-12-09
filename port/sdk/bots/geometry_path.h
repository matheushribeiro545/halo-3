#pragma once
#include "navigation.h"
#include <math.h>

namespace h3bots {
// One floor height per cell, acquired from its predecessor. Edges conform
// to ramps and steps. Bound the search so a missing route cannot stall a tick.
template <class Terrain>
int geometry_path(bot_point start, bot_point goal, Terrain &terrain, bot_waypoint *out, int capacity) {
    constexpr int radius = 11, width = radius * 2 + 1, cells = width * width;
    constexpr float spacing = .65f;
    struct Node {
        float cost, estimate, z;
        short parent;
        unsigned char state;
    };
    Node nodes[cells] = {};
    auto point = [&](int index) -> bot_point {
        return {start.x + (index % width - radius) * spacing, start.y + (index / width - radius) * spacing,
                nodes[index].z};
    };
    auto remaining = [&](bot_point p) {
        float dx = p.x - goal.x, dy = p.y - goal.y, dz = p.z - goal.z;
        return sqrtf(dx * dx + dy * dy + dz * dz);
    };

    const int first = cells / 2;
    nodes[first] = {0.f, remaining(start), start.z, -1, 1};
    int closest = first;
    float closest_distance = remaining(start);
    for (int expanded = 0; expanded < 130; ++expanded) {
        int current = -1;
        for (int i = 0; i < cells; ++i)
            if (nodes[i].state == 1 && (current < 0 || nodes[i].estimate < nodes[current].estimate))
                current = i;
        if (current < 0)
            break;
        nodes[current].state = 2;
        bot_point from = point(current);
        float distance = remaining(from);
        if (distance < closest_distance) {
            closest = current;
            closest_distance = distance;
            if (distance < spacing)
                break;
        }
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy)
                    continue;
                int x = current % width + dx, y = current / width + dy;
                if (x < 0 || x >= width || y < 0 || y >= width)
                    continue;
                int next = y * width + x;
                Node &node = nodes[next];
                if (node.state == 2)
                    continue;
                bot_point to = {from.x + dx * spacing, from.y + dy * spacing, from.z};
                if (!terrain.walk(from, to))
                    continue;
                float dz = to.z - from.z;
                float cost = nodes[current].cost + sqrtf((dx * dx + dy * dy) * spacing * spacing + dz * dz);
                if (!node.state || cost < node.cost)
                    node = {cost, cost + remaining(to), to.z, (short)current, 1};
            }
        }
    }
    short reverse[130];
    int length = 0;
    for (int i = closest; i != first; i = nodes[i].parent)
        reverse[length++] = (short)i;
    int count = 0;
    while (length && count < capacity)
        out[count++] = {point(reverse[--length]), -1};
    return count;
}

// Campaign-AI style dynamic vehicle hull perimeter detour: if the straight line from `here` to
// a seat entry point `goal` passes through the vehicle's hull circle `(center, radius)`,
// produce an intermediate tangent waypoint around the shorter side of the vehicle perimeter.
inline bool vehicle_hull_detour(bot_point here, bot_point goal, bot_point center, float radius,
                                bot_point &detour) {
    if (radius <= 0.2f)
        return false;
    float sx = goal.x - here.x, sy = goal.y - here.y;
    float s2 = sx * sx + sy * sy;
    if (s2 < 0.25f)
        return false;
    float t = ((center.x - here.x) * sx + (center.y - here.y) * sy) / s2;
    if (t <= 0.05f || t >= 0.95f)
        return false;
    float cx = here.x + sx * t - center.x;
    float cy = here.y + sy * t - center.y;
    if (cx * cx + cy * cy >= (radius * 0.92f) * (radius * 0.92f))
        return false;
    float a_here = atan2f(here.y - center.y, here.x - center.x);
    float a_goal = atan2f(goal.y - center.y, goal.x - center.x);
    float delta = a_goal - a_here;
    while (delta > 3.14159265f)
        delta -= 6.2831853f;
    while (delta < -3.14159265f)
        delta += 6.2831853f;
    float dir = delta >= 0.f ? 1.f : -1.f;
    float step = fabsf(delta) < 0.95f ? delta : dir * 0.95f;
    float ang = a_here + step;
    float r_out = radius + 0.45f;
    detour = {center.x + r_out * cosf(ang), center.y + r_out * sinf(ang), here.z};
    return true;
}
}
