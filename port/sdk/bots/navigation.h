#pragma once
#include "../runtime/port_abi.h"

struct bot_point {
    float x, y, z;
};
struct bot_waypoint {
    bot_point position;
    int link_kind;
};

#if defined(_WIN32) && !defined(__ELF__) && !defined(__APPLE__) && !defined(HALO3_MACHO)
#ifdef H3NAV_BUILD
#define BOT_NAV_API __declspec(dllexport)
#else
#define BOT_NAV_API __declspec(dllimport)
#endif
#else
#define BOT_NAV_API __attribute__((visibility("default")))
#endif
enum bot_spot_kind {
    bot_spot_power = 0,
    bot_spot_tactical = 1,
    bot_spot_vantage = 2,
};

extern "C" {
BOT_NAV_API void PORT_MS_ABI bot_nav_close();
BOT_NAV_API bool PORT_MS_ABI bot_nav_loaded();
BOT_NAV_API bool PORT_MS_ABI bot_nav_open(const char *scenario, char *message, int capacity);
BOT_NAV_API int PORT_MS_ABI bot_nav_route(bot_point start, bot_point goal, float width, bot_waypoint *out,
                                          int capacity);
BOT_NAV_API bool PORT_MS_ABI bot_nav_lift(bot_point from, float range, bot_point *start, bot_point *goal);
BOT_NAV_API bool PORT_MS_ABI bot_nav_roam(unsigned choice, bot_point *point);
BOT_NAV_API bool PORT_MS_ABI bot_nav_roam_from(bot_point from, unsigned choice, bot_point *point);
BOT_NAV_API bool PORT_MS_ABI bot_nav_vehicle_roam(unsigned choice, bot_point *point);
BOT_NAV_API int PORT_MS_ABI bot_nav_vehicle_spot_count();
BOT_NAV_API bool PORT_MS_ABI bot_nav_vehicle_spot(int index, bot_point *point);
BOT_NAV_API bool PORT_MS_ABI bot_nav_project(bot_point target, float width, bot_point *out);
BOT_NAV_API int PORT_MS_ABI bot_nav_object_count();
BOT_NAV_API int PORT_MS_ABI bot_nav_object_load(const char *basename);
BOT_NAV_API bool PORT_MS_ABI bot_nav_object_name(int id, char *out, int capacity);
BOT_NAV_API bool PORT_MS_ABI bot_nav_object_bounds(int id, bot_point *bmin, bot_point *bmax);
BOT_NAV_API int PORT_MS_ABI bot_nav_object_route(int id, bot_point local_start, bot_point local_goal,
                                                 bot_waypoint *out, int capacity);
BOT_NAV_API int PORT_MS_ABI bot_nav_spot_count();
BOT_NAV_API bool PORT_MS_ABI bot_nav_spot(int index, bot_point *point, int *kind);
BOT_NAV_API bool PORT_MS_ABI bot_queue_gate_open();
BOT_NAV_API int PORT_MS_ABI bot_queue_gate_mode();
BOT_NAV_API int PORT_MS_ABI bot_queue_gate_hopper();
BOT_NAV_API bool PORT_MS_ABI bot_is_known_bot_xuid(unsigned long long xuid);
BOT_NAV_API void PORT_MS_ABI bot_write_status(const char *state, int hopper, int life_cycle, int peers);
}

