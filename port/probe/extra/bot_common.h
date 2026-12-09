#ifndef PORT_PROBE_EXTRA_BOT_COMMON_H
#define PORT_PROBE_EXTRA_BOT_COMMON_H

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cseries/cseries.h"
#include "cutscene/cinematics.h"
#include "game/game.h"
#include "game/game_globals_storage.h"
#include "game/game_options.h"
#include "game/game_state_accessors.h"
#include "game/game_time.h"
#include "game/game_time_types.h"
#include "game/player_data.h"
#include "game/player_mapping_inline.h"
#include "game/player_types.h"
#include "interface/c_controller.h"
#include "interface/c_player_profile.h"
#include "interface/controller_types.h"
#include "interface/gui_location_manager.h"
#include "interface/user_interface_networking.h"
#include "interface/user_interface_session.h"
#include "memory/data_types.h"
#include "memory/tls_globals.h"
#include "objects/object_datum.h"
#include "objects/object_header_access.h"
#include "objects/object_header_data.h"
#include "objects/object_name_list.h"
#include "objects/objects.h"
#include "scenario/scenario.h"
#include "scenario/scenario_access.h"
#include "scenario/scenario_definitions.h"
#include "scenario/scenario_object_name_types.h"
#include "scenario/scenario_tag.h"
#include "simulation/simulation.h"
#include "units/units.h"

#include "runtime/port_runtime.h"

#define bot_log(...) \
    do { \
        char _bot_buf[512]; \
        csnzprintf(_bot_buf, (unsigned int)(sizeof(_bot_buf) - 2), __VA_ARGS__); \
        size_t _bot_n = strlen(_bot_buf); \
        if (_bot_n >= sizeof(_bot_buf) - 2) _bot_n = sizeof(_bot_buf) - 2; \
        _bot_buf[_bot_n++] = '\n'; \
        _bot_buf[_bot_n] = '\0'; \
        port_write_error(_bot_buf); \
    } while (0)

static inline object_datum *bot_get_object_datum(long object_index)
{
    if (object_index == -1 || !object_header_data || !object_header_data->data)
        return 0;
    long abs_idx = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);
    if (abs_idx < 0 || abs_idx >= object_header_data->maximum_count)
        return 0;
    const s_object_header *hdr = &((const s_object_header *)object_header_data->data)[abs_idx];
    if (hdr->identifier == 0 || hdr->identifier != (short)((unsigned long)object_index >> 16))
        return 0;
    return hdr->datum;
}

static inline bool bot_str_contains_icase(const char *haystack, const char *needle)
{
    if (!haystack || !needle || !*needle)
        return false;
    for (const char *h = haystack; *h; ++h) {
        const char *a = h;
        const char *b = needle;
        while (*a && *b) {
            char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
            char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
            if (ca != cb)
                break;
            ++a;
            ++b;
        }
        if (!*b)
            return true;
    }
    return false;
}

static inline long bot_find_named_object(const char *substr, char *matched_name, size_t matched_cap, bool log_all)
{
    scenario *scnr = global_scenario_get();
    if (!scnr || !g_object_name_list)
        return -1;
    long count = scnr->object_names.count;
    const s_scenario_object_name *names = (const s_scenario_object_name *)scnr->object_names.address;
    if (!names || count <= 0)
        return -1;
    long found = -1;
    for (long i = 0; i < count; ++i) {
        if (!bot_str_contains_icase(names[i].name, substr))
            continue;
        long obj = g_object_name_list[i];
        object_datum *datum = bot_get_object_datum(obj);
        if (log_all) {
            if (datum) {
                bot_log("[bot] named object[%ld]='%s' idx=0x%08lx pos=(%.2f, %.2f, %.2f) parent=0x%08lx",
                    i, names[i].name, (unsigned long)obj,
                    datum->position.x, datum->position.y, datum->position.z,
                    (unsigned long)datum->parent_object_index);
            } else {
                bot_log("[bot] named object[%ld]='%s' idx=0x%08lx (not spawned)", i, names[i].name, (unsigned long)obj);
            }
        }
        if (found == -1 && datum != 0) {
            found = obj;
            if (matched_name && matched_cap > 0) {
                size_t len = strlen(names[i].name);
                if (len >= matched_cap)
                    len = matched_cap - 1;
                memcpy(matched_name, names[i].name, len);
                matched_name[len] = '\0';
            }
            if (!log_all)
                break;
        }
    }
    return found;
}

#endif // PORT_PROBE_EXTRA_BOT_COMMON_H
