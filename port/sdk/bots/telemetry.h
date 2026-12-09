#pragma once
#include "navigation.h"

struct bot_telemetry {
    int slot, unit, team, target, vehicle, vehicle_type, seat, weapon, kills, deaths, score, objective;
    int target_switches, shots, melee_inputs, melees, active_link, interest, prompt, prompt_type, prompt_seat,
        want_seat, grenades, swaps, boards, launches, recoveries, links[4];
    float distance, driven, flown;
    bot_point position;
    char name[16], state[20];
    int pickups, power_pickups, powerup_pickups, cover_retreats, cover_survivals, pre_nades, callouts,
        flag_runs, role;
};
extern "C" int PORT_MS_ABI bot_read_telemetry(bot_telemetry *out, char *nav, int nav_size);
