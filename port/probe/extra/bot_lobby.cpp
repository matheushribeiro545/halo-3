// Native Halo 3 Lobby-Specific Bots Manager:
// - Custom Games: Native Game Options -> General Settings -> Bots submenus + Active Roster quick edits
// - Matchmaking: Zero bots in lobby; host give-up timer (~90s) backfills empty group slots with Legendary bots
// - Campaign / Forge / Theater: Zero bots (virtual peers stripped immediately when leaving Custom Games)
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../sdk/bots/hopper_bots.h"
#include "../../sdk/bots/session.h"
#include "bot_common.h"
#include "cseries/cseries_unicode.h"
#include "game/game_options.h"
#include "game/game_variant.h"
#include "game/game_variant_parameter_types.h"
#include "game/hopper_configuration.h"
#include "game/multiplayer_game_hopper.h"
#include "game/player_configuration.h"
#include "game/player_identifier_types.h"
#include "interface/chud/chud_messaging.h"
#include "interface/gui_game_mode_types.h"
#include "interface/gui_screens/game_options/gui_screen_game_options.h"
#include "interface/gui_screens/player_select/gui_player_select_screen_widget.h"
#include "interface/multiplayer_variant_settings_interface_definition.h"
#include "interface/session_game_mode_types.h"
#include "interface/text_value_pair_types.h"
#include "interface/user_interface_session.h"
#include "interface/user_interface_sound.h"
#include "networking/logic/life_cycle/life_cycle_globals_types.h"
#include "networking/logic/life_cycle/life_cycle_manager.h"
#include "networking/logic/network_life_cycle.h"
#include "networking/logic/network_session_interface.h"
#include "networking/session/network_session.h"
#include "networking/session/network_session_membership.h"
#include "networking/transport/transport_security.h"
#include "tag_files/tag_groups.h"

#define snprintf csnzprintf
extern "C" unsigned long PORT_MS_ABI GetTickCount(void);
extern "C" bool network_life_cycle_try_and_get_squad_session(c_network_session **session);
extern const c_game_variant *user_interface_game_settings_get_game_variant();

namespace {

constexpr int k_max_bots = 15;
constexpr int k_legendary_difficulty = 3;
constexpr long k_default_mm_give_up_seconds = 90; // 1.5 minutes

// Player Select action IDs (Custom Games Active Roster)
constexpr long k_bot_action_difficulty = 0x7b01;
constexpr long k_bot_action_team = 0x7b02;
constexpr long k_bot_action_remove = 0x7b04;

// Synthetic Game Options category & parameter IDs (outside Halo 3's 0..216 category / 0..620 parameter ranges)
constexpr long k_bot_opt_cat_root = 0x1000;
constexpr long k_bot_opt_cat_individual = 0x1001;

constexpr long k_bot_opt_param_count = 0x1000;
constexpr long k_bot_opt_param_difficulty = 0x1001;
constexpr long k_bot_opt_param_team_mode = 0x1002;
constexpr long k_bot_opt_param_individual_base = 0x1010; // 0x1010..0x101e (15 slots)

constexpr long k_bot_opt_ds_count = 0x7b10;
constexpr long k_bot_opt_ds_difficulty = 0x7b11;
constexpr long k_bot_opt_ds_team_mode = 0x7b12;
constexpr long k_bot_opt_ds_individual_base = 0x7b20; // 0x7b20..0x7b2e

const unsigned char k_bot_id_prefix[6] = {'H', '3', 'B', 'O', 'T', 1};

const char *const k_diff_names[5] = {
    "Easy", "Normal", "Heroic", "Legendary", "Mythic"
};
const char *const k_diff_upper[5] = {
    "EASY", "NORMAL", "HEROIC", "LEGENDARY", "MYTHIC"
};
const char *const k_diff_descs[5] = {
    "Slower reactions and forgiving aim. Ideal for warming up or casual custom games.",
    "Balanced fundamentals, grenades, and objective play for everyday matches.",
    "The way Halo is meant to be played. Sharp aim, coordinated pushes, and power-weapon timing.",
    "Relentless competitive strafing, callout pinches, vehicle ferries, and map control.",
    "Frame-tight 4-shot BR discipline, airborne lead, and maximum pressure.",
};
const int k_diff_trueskill[5] = {5, 18, 32, 42, 50};

const char *const k_team_mode_names[3] = {
    "Auto-Balance", "Humans vs. Bots", "Manual"
};
const char *const k_team_mode_descs[3] = {
    "Automatically balances bots evenly across teams as players join or leave.",
    "Places all bots on the opposing team against human players.",
    "Keep your custom per-bot team assignments from the Active Roster.",
};

const char *const k_team_names[8] = {
    "Red", "Blue", "Green", "Orange", "Purple", "Gold", "Brown", "Pink"
};

struct BotSlotConfig {
    bool active;
    int id;         // 1..15 (stable identity in player_identifier.data[7] and xuid)
    int difficulty; // 0..4 (Easy, Normal, Heroic, Legendary, Mythic)
    int team;       // 0..7
    bool custom_difficulty;
    wchar_t name[16];
};

struct BotLobbyState {
    bool initialized;
    int count;
    int default_difficulty;
    int team_mode; // 0 = Auto-Balance, 1 = Humans vs Bots, 2 = Manual
    BotSlotConfig slots[k_max_bots];
    long last_sync_update_number;
    int last_sync_mode;
    bool last_sync_teams;
    bool last_sync_was_host;
    long last_connection_id;
    const c_network_session *last_sync_session;
    bool dirty;
};

struct BotMatchmakingState {
    unsigned long search_start_ms;
    bool timer_running;
    bool backfill_active;
    int default_difficulty;
    int difficulties[k_max_bots];
    int hopper_id;
    char hopper_name[32];
    wchar_t names[k_max_bots][16];
};

BotLobbyState g_lobby = {};
BotMatchmakingState g_mm = {};
h3bots::HopperBotTable g_hopper_bots = {};

const c_hopper_configuration *get_active_hopper_configuration() {
    return *(const c_hopper_configuration *const *)&g_multiplayer_game_hopper_globals;
}

h3bots::HopperBotRule resolve_mm_rule(const c_hopper_configuration *hopper) {
    if (!hopper)
        hopper = get_active_hopper_configuration();
    if (!hopper)
        return h3bots::resolve_hopper_bot_rule(g_hopper_bots, -1, nullptr);
    return h3bots::resolve_hopper_bot_rule(g_hopper_bots, (int)hopper->get_hopper_identifier(), hopper->get_name());
}

int get_mm_difficulty_for_bot_id(int bot_id) {
    if (g_mm.backfill_active) {
        if (bot_id >= 1 && bot_id <= k_max_bots) {
            int d = g_mm.difficulties[bot_id - 1];
            return (d >= 0 && d < 5) ? d : k_legendary_difficulty;
        }
        return (g_mm.default_difficulty >= 0 && g_mm.default_difficulty < 5) ? g_mm.default_difficulty : k_legendary_difficulty;
    }
    const c_hopper_configuration *hopper = get_active_hopper_configuration();
    h3bots::HopperBotRule rule = resolve_mm_rule(hopper);
    if (bot_id >= 1 && bot_id <= k_max_bots) {
        int tmp[k_max_bots];
        unsigned int seed = hopper ? ((unsigned int)hopper->get_hopper_identifier() * 2654435761u + 1u) : 0x4833424fu;
        h3bots::assign_bot_difficulties(rule, k_max_bots, seed, tmp);
        return tmp[bot_id - 1];
    }
    return h3bots::dominant_rule_difficulty(rule);
}

void format_mm_mix_summary(const int *diffs, int count, char *out, size_t cap) {
    int hist[5] = {};
    for (int i = 0; i < count; ++i) {
        int d = diffs[i];
        if (d < 0 || d >= 5)
            d = k_legendary_difficulty;
        ++hist[d];
    }
    out[0] = 0;
    size_t pos = 0;
    for (int d = 4; d >= 0; --d) {
        if (hist[d] <= 0)
            continue;
        if (pos + 1 >= cap)
            break;
        snprintf(out + pos, cap - pos, "%s%d %s", pos ? ", " : "", hist[d], k_diff_names[d]);
        pos = strlen(out);
    }
    if (!out[0])
        snprintf(out, cap, "%s", k_diff_names[k_legendary_difficulty]);
}

int parse_env_difficulty() {
    const char *level = getenv("HALO3_BOT_DIFFICULTY");
    if (!level || !*level)
        return 2; // Heroic default for Custom Games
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

long parse_mm_give_up_seconds(const c_hopper_configuration *hopper) {
    h3bots::HopperBotRule rule = resolve_mm_rule(hopper);
    if (!rule.enabled)
        return 0;
    if (const char *env = getenv("HALO3_MM_BOT_BACKFILL_SECONDS")) {
        if (*env) {
            char *end = nullptr;
            long v = strtol(env, &end, 10);
            if (!end || !*end)
                return v; // <= 0 disables backfill
        }
    }
    if (rule.give_up_seconds > 0)
        return rule.give_up_seconds;
    long limit = k_default_mm_give_up_seconds;
    if (hopper) {
        long hopper_give_up = hopper->get_gather_give_up_seconds();
        if (hopper_give_up > 0 && hopper_give_up < limit)
            limit = hopper_give_up;
    }
    return limit;
}

void ensure_initialized() {
    if (g_lobby.initialized)
        return;
    g_lobby.initialized = true;
    g_lobby.default_difficulty = parse_env_difficulty();
    g_lobby.team_mode = 0;
    g_lobby.last_sync_update_number = -1;
    g_lobby.last_sync_mode = -1;
    g_lobby.last_sync_was_host = false;
    g_lobby.last_connection_id = -1;
    g_lobby.last_sync_session = nullptr;
    g_lobby.dirty = true;
    for (int i = 0; i < k_max_bots; ++i) {
        g_lobby.slots[i].active = false;
        g_lobby.slots[i].id = i + 1;
        g_lobby.slots[i].difficulty = g_lobby.default_difficulty;
        g_lobby.slots[i].team = i & 1;
        g_lobby.slots[i].custom_difficulty = false;
        g_lobby.slots[i].name[0] = 0;
    }
    if (const char *lb = getenv("HALO3_LOBBY_BOTS")) {
        char *end = nullptr;
        long n = strtol(lb, &end, 10);
        if ((!end || !*end) && n >= 1 && n <= k_max_bots) {
            g_lobby.count = (int)n;
            for (int i = 0; i < g_lobby.count; ++i)
                g_lobby.slots[i].active = true;
        }
    }
}

void set_wstr(wchar_t *dst, long max_chars, const char *src) {
    if (!dst || max_chars <= 0)
        return;
    long i = 0;
    for (; src && src[i] && i + 1 < max_chars; ++i)
        dst[i] = (wchar_t)(unsigned char)src[i];
    dst[i] = 0;
}

void make_bot_identifier(int id, s_player_identifier *out) {
    memset(out, 0, sizeof(*out));
    memcpy(out->data, k_bot_id_prefix, sizeof(k_bot_id_prefix));
    out->data[6] = 0;
    out->data[7] = (unsigned char)id;
}

unsigned __int64 make_bot_xuid(int id) {
    return 0x4833424f54000000ULL + (unsigned __int64)id;
}

void make_bot_peer_address(int peer_tag, s_transport_secure_address *out) {
    memset(out, 0, sizeof(*out));
    out->identifier[0] = 0x02;
    out->identifier[1] = 'B';
    out->identifier[2] = 'O';
    out->identifier[3] = 'T';
    out->identifier[4] = 0;
    out->identifier[5] = (unsigned char)(peer_tag & 0xff);
}

static bool is_remapped_wchar(wchar_t c) {
    return (c >= L'0' && c <= L'9') ||
           (c >= L'a' && c <= L'z') ||
           (c >= L'A' && c <= L'Z') ||
           c == L'(' || c == L')' || c == L' ';
}

static void sanitize_remapped_name(wchar_t out[16], const wchar_t *src, int fallback_id) {
    wchar_t clean[16] = {};
    int w = 0;
    for (int i = 0; src && i < 15 && src[i] && w < 15; ++i) {
        wchar_t c = src[i];
        if (is_remapped_wchar(c)) {
            clean[w++] = c;
        } else if (c == L'-' || c == L'_' || c == L'.') {
            if (w > 0 && clean[w - 1] != L' ')
                clean[w++] = L' ';
        }
    }
    while (w > 0 && clean[w - 1] == L' ')
        clean[--w] = 0;
    if (w == 0) {
        char fallback[16] = {};
        snprintf(fallback, sizeof(fallback), "Bot %d", fallback_id);
        set_wstr(clean, 16, fallback);
    }
    memcpy(out, clean, sizeof(clean));
}

void assign_unique_bot_name(wchar_t out_name[16], int bot_id, const c_network_session_membership *membership,
                            const wchar_t *const *extra_used, int extra_used_count) {
    const wchar_t *used[32] = {};
    int u = 0;
    for (int i = 0; i < extra_used_count && u < 32; ++i) {
        if (extra_used[i] && extra_used[i][0])
            used[u++] = extra_used[i];
    }
    if (membership) {
        for (long p = membership->get_first_player(); p != -1 && u < 32; p = membership->get_next_player(p)) {
            const s_network_session_player *pl = membership->get_player(p);
            if (pl && pl->configuration.host.name[0])
                used[u++] = pl->configuration.host.name;
        }
    }
    wchar_t generated[16] = {};
    if (network_get_unique_player_name(generated, 16, u > 16 ? 16 : u, used) && generated[0]) {
        sanitize_remapped_name(out_name, generated, bot_id);
        return;
    }
    char fallback[16] = {};
    snprintf(fallback, sizeof(fallback), "Bot %d", bot_id);
    set_wstr(out_name, 16, fallback);
}

void assign_custom_bot_name(BotSlotConfig &slot) {
    const wchar_t *used[16] = {};
    int u = 0;
    for (int i = 0; i < k_max_bots && u < 16; ++i) {
        if (&g_lobby.slots[i] != &slot && g_lobby.slots[i].active && g_lobby.slots[i].name[0])
            used[u++] = g_lobby.slots[i].name;
    }
    c_network_session *squad = nullptr;
    const c_network_session_membership *m = nullptr;
    if (network_life_cycle_try_and_get_squad_session(&squad) && squad && squad->established())
        m = &squad->m_session_membership;
    assign_unique_bot_name(slot.name, slot.id, m, used, u);
}

void fill_bot_configuration_raw(int bot_id, const wchar_t *bot_name, int team, bool team_game, bool is_matchmaking,
                                const s_network_session_player *template_host_player,
                                s_player_configuration_from_client *client,
                                s_player_configuration_from_host *host) {
    int number = bot_id - 1;
    if (number < 0 || number >= k_max_bots)
        number = 0;
    memset(client, 0, sizeof(*client));
    memset(host, 0, sizeof(*host));
    client->bot = true;
    client->online = true;
    client->silver = !is_matchmaking;
    client->guest = !is_matchmaking;
    client->is_content_creator = true;
    client->xuid = make_bot_xuid(bot_id);
    client->desired_team_index = (signed char)team;
    if (bot_name && bot_name[0]) {
        wchar_t safe_name[16] = {};
        sanitize_remapped_name(safe_name, bot_name, bot_id);
        memcpy(client->name, safe_name, sizeof(client->name));
        memcpy(host->name, safe_name, sizeof(host->name));
    }
    host->user_team_index = team;
    host->team_index = team_game ? team : bot_id;

    if (is_matchmaking) {
        if (template_host_player) {
            client->hopper_access_flags = template_host_player->configuration.client.hopper_access_flags;
            client->gamer_region = template_host_player->configuration.client.gamer_region;
            client->gamer_zone = template_host_player->configuration.client.gamer_zone;
            client->global_statistics = template_host_player->configuration.client.global_statistics;
            client->displayed_statistics = template_host_player->configuration.client.displayed_statistics;
            client->hopper_statistics = template_host_player->configuration.client.hopper_statistics;
            host->calculated_statistics = template_host_player->configuration.host.calculated_statistics;
            host->global_rank = template_host_player->configuration.host.global_rank;
            host->hopper_skill = template_host_player->configuration.host.hopper_skill;
            host->hopper_skill_display = template_host_player->configuration.host.hopper_skill_display;
        }
        client->repeated_play_coefficient = 100;
        client->global_statistics.valid = true;
        client->hopper_statistics.valid = true;
        client->hopper_statistics.games_completed = client->hopper_statistics.games_played;
        host->global_stats_valid = true;
        host->hopper_stats_valid = true;
        if (host->global_rank <= 0)
            host->global_rank = 1;
        if (host->hopper_skill <= 0)
            host->hopper_skill = 1;
        if (host->hopper_skill_display <= 0)
            host->hopper_skill_display = host->hopper_skill;
    }

    auto &a = client->appearance;
    a.model_choice = (unsigned char)(number % 2);
    a.primary_color = (unsigned char)((number * 3 + 2) % 30);
    a.secondary_color = (unsigned char)((number + 9) % 30);
    a.tertiary_color = (unsigned char)((number * 5 + 1) % 30);
    a.service_tag[0] = L'B';
    a.service_tag[1] = (wchar_t)(L'0' + (bot_id / 10));
    a.service_tag[2] = (wchar_t)(L'0' + (bot_id % 10));
    a.service_tag[3] = 0;
    a.foreground_emblem = (unsigned char)(number + 1);
    a.background_emblem = (unsigned char)(number % 8);
    a.emblem_primary_color = a.primary_color;
    a.emblem_secondary_color = a.secondary_color;
    a.emblem_background_color = a.tertiary_color;
}

void fill_bot_configuration(BotSlotConfig &slot, int team, bool team_game,
                            s_player_configuration_from_client *client,
                            s_player_configuration_from_host *host) {
    if (!slot.name[0])
        assign_custom_bot_name(slot);
    fill_bot_configuration_raw(slot.id, slot.name, team, team_game, false, nullptr, client, host);
}

int count_active_bots() {
    ensure_initialized();
    int n = 0;
    for (int i = 0; i < k_max_bots; ++i)
        if (g_lobby.slots[i].active)
            ++n;
    return n;
}

int count_session_humans(const c_network_session_membership *membership) {
    int humans = 0;
    for (long p = membership->get_first_player(); p != -1; p = membership->get_next_player(p)) {
        const s_network_session_player *pl = membership->get_player(p);
        if (pl && !bot_identifier(pl->identifier))
            ++humans;
    }
    return humans;
}

bool custom_games_team_mode_available() {
    const c_game_variant *v = user_interface_game_settings_get_game_variant();
    return v && v->has_teams();
}

int max_allowed_bots() {
    c_network_session *squad = nullptr;
    int humans = 1;
    int session_max = 16;
    if (network_life_cycle_try_and_get_squad_session(&squad) && squad && squad->established()) {
        humans = count_session_humans(&squad->m_session_membership);
        if (humans < 1)
            humans = 1;
        long smax = network_squad_session_get_maximum_player_count();
        if (smax >= 1 && smax <= 16)
            session_max = (int)smax;
    }
    int cap = session_max - humans;
    if (cap < 0)
        cap = 0;
    if (cap > k_max_bots)
        cap = k_max_bots;
    return cap;
}

void set_bot_count(int wanted) {
    ensure_initialized();
    int cap = max_allowed_bots();
    if (wanted < 0)
        wanted = 0;
    if (wanted > cap)
        wanted = cap;
    int cur = count_active_bots();
    if (wanted > cur) {
        for (int i = 0; i < k_max_bots && cur < wanted; ++i) {
            if (!g_lobby.slots[i].active) {
                g_lobby.slots[i].active = true;
                g_lobby.slots[i].difficulty = g_lobby.default_difficulty;
                g_lobby.slots[i].custom_difficulty = false;
                assign_custom_bot_name(g_lobby.slots[i]);
                ++cur;
            }
        }
    } else if (wanted < cur) {
        for (int i = k_max_bots - 1; i >= 0 && cur > wanted; --i) {
            if (g_lobby.slots[i].active) {
                g_lobby.slots[i].active = false;
                g_lobby.slots[i].name[0] = 0;
                --cur;
            }
        }
    }
    g_lobby.count = cur;
    g_lobby.dirty = true;
    bot_lobby_sync_session();
}

void set_default_difficulty(int diff) {
    ensure_initialized();
    if (diff < 0)
        diff = 0;
    if (diff > 4)
        diff = 4;
    g_lobby.default_difficulty = diff;
    for (int i = 0; i < k_max_bots; ++i) {
        if (!g_lobby.slots[i].custom_difficulty)
            g_lobby.slots[i].difficulty = diff;
    }
    g_lobby.dirty = true;
    bot_lobby_sync_session();
}

void set_team_mode(int mode) {
    ensure_initialized();
    if (mode < 0 || mode > 2)
        mode = 0;
    g_lobby.team_mode = mode;
    g_lobby.dirty = true;
    bot_lobby_sync_session();
}

BotSlotConfig *find_slot_by_identifier(const s_player_identifier &id) {
    ensure_initialized();
    if (!bot_identifier(id))
        return nullptr;
    int bot_num = (int)id.data[7];
    if (bot_num >= 1 && bot_num <= k_max_bots)
        return &g_lobby.slots[bot_num - 1];
    return nullptr;
}

int get_active_bot_slot_by_ordinal(int ordinal) {
    ensure_initialized();
    int seen = 0;
    for (int i = 0; i < k_max_bots; ++i) {
        if (g_lobby.slots[i].active) {
            if (seen == ordinal)
                return i;
            ++seen;
        }
    }
    return -1;
}

enum e_bot_root_row_kind {
    _bot_row_count = 0,
    _bot_row_difficulty = 1,
    _bot_row_team_mode = 2,
    _bot_row_individual = 3,
    _bot_row_none = -1,
};

bool variant_has_teams(const c_game_variant *variant) {
    if (variant)
        return variant->has_teams();
    return custom_games_team_mode_available();
}

e_bot_root_row_kind root_row_kind_at(long index, const c_game_variant *variant) {
    bool teams = variant_has_teams(variant);
    if (index == 0)
        return _bot_row_count;
    if (index == 1)
        return _bot_row_difficulty;
    if (teams) {
        if (index == 2)
            return _bot_row_team_mode;
        if (index == 3)
            return _bot_row_individual;
    } else {
        if (index == 2)
            return _bot_row_individual;
    }
    return _bot_row_none;
}

} // namespace

// ============================================================================
// Public Bot Identity & Lobby Session Synchronization
// ============================================================================
bool bot_is_virtual_machine(const s_machine_identifier &id) {
    return id.data[0] == 0x02 && id.data[1] == 'B' && id.data[2] == 'O' && id.data[3] == 'T';
}

bool bot_is_virtual_peer(const s_transport_secure_address &addr) {
    return addr.identifier[0] == 0x02 && addr.identifier[1] == 'B' &&
           addr.identifier[2] == 'O' && addr.identifier[3] == 'T';
}

bool bot_is_bot_xuid(unsigned __int64 xuid) {
    return (xuid & 0xffffffffff000000ULL) == 0x4833424f54000000ULL;
}

bool bot_session_has_virtual_bots(const c_network_session *session) {
    if (!session || !session->established())
        return false;
    const c_network_session_membership *m = session->get_session_membership();
    if (!m || !m->has_membership())
        return false;
    for (long p = m->get_first_peer(); p != -1; p = m->get_next_peer(p)) {
        const s_network_session_peer *peer = m->get_peer(p);
        if (peer && bot_is_virtual_peer(peer->secure_address))
            return true;
    }
    return false;
}

long bot_session_real_peer_count(const c_network_session *session) {
    if (!session || !session->established())
        return 0;
    const c_network_session_membership *m = session->get_session_membership();
    if (!m || !m->has_membership())
        return 0;
    long count = 0;
    for (long p = m->get_first_peer(); p != -1; p = m->get_next_peer(p)) {
        const s_network_session_peer *peer = m->get_peer(p);
        if (peer && !bot_is_virtual_peer(peer->secure_address))
            ++count;
    }
    return count;
}

void bot_lobby_reset_local_config() {
    ensure_initialized();
    for (int i = 0; i < k_max_bots; ++i) {
        g_lobby.slots[i].active = false;
        g_lobby.slots[i].custom_difficulty = false;
        g_lobby.slots[i].difficulty = g_lobby.default_difficulty;
        g_lobby.slots[i].name[0] = 0;
    }
    g_lobby.count = 0;
    g_lobby.last_sync_update_number = -1;
    g_lobby.last_sync_was_host = false;
    g_lobby.last_connection_id = -1;
    g_lobby.last_sync_session = nullptr;
    g_lobby.dirty = true;
    g_mm.backfill_active = false;
    g_mm.timer_running = false;
    g_mm.search_start_ms = 0;
    g_mm.default_difficulty = k_legendary_difficulty;
    g_mm.hopper_id = -1;
    g_mm.hopper_name[0] = 0;
    for (int i = 0; i < k_max_bots; ++i)
        g_mm.difficulties[i] = k_legendary_difficulty;
}

void bot_lobby_clear_all() {
    bot_lobby_reset_local_config();
    c_network_session *squad = nullptr;
    if (!network_life_cycle_try_and_get_squad_session(&squad) || !squad || !squad->established() || !squad->is_host())
        return;
    c_network_session_membership *membership = &squad->m_session_membership;
    bool changed = false;
    for (long p = membership->get_first_peer(); p != -1;) {
        long next_p = membership->get_next_peer(p);
        const s_network_session_peer *vp = membership->get_peer(p);
        if (vp && bot_is_virtual_peer(vp->secure_address)) {
            membership->remove_peer(p);
            changed = true;
        }
        p = next_p;
    }
    if (changed)
        membership->increment_update();
    g_lobby.dirty = false;
    g_lobby.last_sync_update_number = membership->m_current_membership.update_number;
}

bool bot_lobby_make_room_for_humans(c_network_session *session, long needed_peers, long needed_players) {
    ensure_initialized();
    if (!session || !session->established() || !session->is_host())
        return false;
    if (session->m_session_type != _network_session_type_squad)
        return false;
    if (user_interface_get_session_game_mode() != _session_game_mode_pregame)
        return false;

    c_network_session_membership *membership = &session->m_session_membership;
    long max_peers = 16;
    const c_network_session_parameters *settings = session->get_session_parameters();
    if (settings && settings->m_parameters.session_size.get_allowed())
        max_peers = settings->m_parameters.session_size.m_data.maximum_peer_count;
    long max_players = network_squad_session_get_maximum_player_count();
    if (max_players <= 0 || max_players > 16)
        max_players = 16;

    long over_players = (membership->m_current_membership.player_count + needed_players) - max_players;
    long over_peers = (membership->m_current_membership.peer_count + needed_peers) - max_peers;
    if (over_players <= 0 && over_peers <= 0)
        return false;

    bool changed = false;
    // First remove individual bot players from highest slot down until player slots fit.
    for (int i = k_max_bots - 1; i >= 0 && over_players > 0; --i) {
        if (!g_lobby.slots[i].active)
            continue;
        s_player_identifier pid;
        make_bot_identifier(g_lobby.slots[i].id, &pid);
        long p_idx = membership->get_player_from_identifier(&pid);
        if (p_idx != -1) {
            long vp_idx = membership->get_player(p_idx)->peer_index;
            membership->remove_player(p_idx);
            changed = true;
            --over_players;
            if (vp_idx != -1 && membership->is_peer_valid(vp_idx)) {
                const s_network_session_peer *vp = membership->get_peer(vp_idx);
                if (vp && bot_is_virtual_peer(vp->secure_address) && vp->player_count == 0) {
                    membership->remove_peer(vp_idx);
                    --over_peers;
                }
            }
        }
        g_lobby.slots[i].active = false;
        g_lobby.slots[i].name[0] = 0;
    }

    // If peer slots are still over limit (e.g. many small human peers), remove virtual bot peers as needed.
    for (long p = 15; p >= 0 && over_peers > 0; --p) {
        if (!membership->is_peer_valid(p))
            continue;
        const s_network_session_peer *vp = membership->get_peer(p);
        if (!vp || !bot_is_virtual_peer(vp->secure_address))
            continue;
        // Mark any slots hosted on this virtual peer inactive before removing the peer.
        for (int u = 0; u < 4; ++u) {
            long pidx = vp->user_player_indices[u];
            if (pidx != -1 && membership->is_player_valid(pidx)) {
                const s_network_session_player *pl = membership->get_player(pidx);
                if (pl && bot_identifier(pl->identifier)) {
                    int slot_idx = (int)pl->identifier.data[7] - 1;
                    if (slot_idx >= 0 && slot_idx < k_max_bots) {
                        g_lobby.slots[slot_idx].active = false;
                        g_lobby.slots[slot_idx].name[0] = 0;
                    }
                }
            }
        }
        membership->remove_peer(p);
        --over_peers;
        changed = true;
    }

    if (changed) {
        g_lobby.count = count_active_bots();
        membership->increment_update();
        g_lobby.dirty = false;
        g_lobby.last_sync_update_number = membership->m_current_membership.update_number;
        bot_log("[lobby-bots] evicted bots to admit joining human(s) (remaining_bots=%d peers=%ld players=%ld)",
                g_lobby.count, membership->m_current_membership.peer_count, membership->m_current_membership.player_count);
    }
    return changed;
}

int bot_lobby_get_count() {
    ensure_initialized();
    if (network_life_cycle_squad_session_get_ui_game_mode() != _gui_game_mode_multiplayer)
        return 0;
    return count_active_bots();
}

int bot_matchmaking_get_default_difficulty() {
    ensure_initialized();
    if (g_mm.backfill_active)
        return (g_mm.default_difficulty >= 0 && g_mm.default_difficulty < 5) ? g_mm.default_difficulty : k_legendary_difficulty;
    return h3bots::dominant_rule_difficulty(resolve_mm_rule(nullptr));
}

int bot_matchmaking_get_difficulty_for_player(const s_player_identifier &id) {
    ensure_initialized();
    int bot_id = bot_identifier(id) ? (int)id.data[7] : 0;
    return get_mm_difficulty_for_bot_id(bot_id);
}

int bot_lobby_get_default_difficulty() {
    ensure_initialized();
    if (g_mm.backfill_active || network_life_cycle_squad_session_get_ui_game_mode() == _gui_game_mode_matchmaking)
        return bot_matchmaking_get_default_difficulty();
    return g_lobby.default_difficulty;
}

int bot_lobby_get_difficulty_for_player(const s_player_identifier &id) {
    ensure_initialized();
    if (g_mm.backfill_active || network_life_cycle_squad_session_get_ui_game_mode() == _gui_game_mode_matchmaking)
        return bot_matchmaking_get_difficulty_for_player(id);
    if (BotSlotConfig *slot = find_slot_by_identifier(id))
        return slot->difficulty;
    return g_lobby.default_difficulty;
}

int bot_lobby_get_archetype_for_player(const s_player_identifier &) {
    // Team Mind (Commander) always chooses roles automatically.
    return -1;
}

int bot_lobby_get_synthetic_skill_for_xuid(unsigned __int64 xuid) {
    ensure_initialized();
    if (g_mm.backfill_active || network_life_cycle_squad_session_get_ui_game_mode() == _gui_game_mode_matchmaking) {
        int bot_id = bot_is_bot_xuid(xuid) ? (int)(xuid & 0xff) : 0;
        return k_diff_trueskill[get_mm_difficulty_for_bot_id(bot_id)];
    }
    if (bot_is_bot_xuid(xuid)) {
        int id = (int)(xuid & 0xff);
        if (id >= 1 && id <= k_max_bots)
            return k_diff_trueskill[g_lobby.slots[id - 1].difficulty];
    }
    return k_diff_trueskill[g_lobby.default_difficulty];
}

void bot_lobby_sync_session() {
    ensure_initialized();
    static e_life_cycle_state s_prev_lc = _life_cycle_state_none;
    e_life_cycle_state lc = g_network_life_cycle_globals.initialized
                                ? g_network_life_cycle_globals.manager.get_current_state()
                                : _life_cycle_state_none;
    // Returning to pregame from matchmaking/in-game clears Matchmaking backfill state so bots never follow the player.
    if (lc == _life_cycle_state_pre_game && s_prev_lc != _life_cycle_state_pre_game &&
        s_prev_lc != _life_cycle_state_none) {
        bot_matchmaking_clear_backfill();
    }
    s_prev_lc = lc;

    // Never mutate session membership while leaving, joining, or actively matchmaking/in-match.
    if (lc == _life_cycle_state_leaving || lc == _life_cycle_state_joining ||
        (lc >= _life_cycle_state_matchmaking_start && lc <= _life_cycle_state_post_match))
        return;

    c_network_session *squad = nullptr;
    if (!network_life_cycle_try_and_get_squad_session(&squad) || !squad || !squad->established() ||
        squad->leaving_session() || squad->is_peer_joining_this_session())
        return;

    if (!squad->is_host()) {
        g_lobby.last_sync_was_host = false;
        return;
    }

    c_network_session_membership *membership = &squad->m_session_membership;
    long local_peer_index = membership->m_local_peer_index;
    if (local_peer_index < 0 || local_peer_index >= 16)
        return;

    e_gui_game_mode mode = network_life_cycle_squad_session_get_ui_game_mode();
    if (mode != _gui_game_mode_matchmaking && g_mm.backfill_active)
        bot_matchmaking_clear_backfill();
    const c_game_variant *variant = user_interface_game_settings_get_game_variant();
    bool team_game = (mode == _gui_game_mode_multiplayer) && variant && variant->has_teams();
    // Strictly Custom Games only: Campaign, Matchmaking pregame, Forge, and Theater have ZERO lobby bots.
    bool bots_allowed_in_mode = (mode == _gui_game_mode_multiplayer);

    // If host just migrated onto this machine in Custom Games, adopt any surviving bots in the session
    // instead of wiping them with our empty client-side config!
    if (!g_lobby.last_sync_was_host && bots_allowed_in_mode && count_active_bots() == 0 &&
        bot_session_has_virtual_bots(squad)) {
        int adopted = 0;
        for (long p = membership->get_first_player(); p != -1; p = membership->get_next_player(p)) {
            const s_network_session_player *pl = membership->get_player(p);
            if (!pl || !bot_identifier(pl->identifier))
                continue;
            int slot_idx = (int)pl->identifier.data[7] - 1;
            if (slot_idx < 0 || slot_idx >= k_max_bots)
                continue;
            BotSlotConfig &slot = g_lobby.slots[slot_idx];
            slot.active = true;
            slot.difficulty = g_lobby.default_difficulty;
            slot.custom_difficulty = false;
            slot.team = (unsigned)pl->configuration.host.user_team_index < 8
                            ? pl->configuration.host.user_team_index
                            : (slot_idx & 1);
            memcpy(slot.name, pl->configuration.host.name, sizeof(slot.name));
            slot.name[15] = 0;
            ++adopted;
        }
        if (adopted > 0) {
            g_lobby.count = adopted;
            g_lobby.dirty = true;
            bot_log("[lobby-bots] adopted %d bots after host migration", adopted);
        }
    }
    bool session_changed = (g_lobby.last_sync_session != squad ||
                            g_lobby.last_connection_id != squad->m_connection_identifier);
    g_lobby.last_sync_was_host = true;
    g_lobby.last_connection_id = squad->m_connection_identifier;
    g_lobby.last_sync_session = squad;

    if (!g_lobby.dirty && !session_changed &&
        g_lobby.last_sync_update_number == membership->m_current_membership.update_number &&
        g_lobby.last_sync_mode == (int)mode &&
        g_lobby.last_sync_teams == team_game) {
        return;
    }

    int cap = bots_allowed_in_mode ? max_allowed_bots() : 0;

    int active_indices[k_max_bots];
    int active_count = 0;
    for (int i = 0; i < k_max_bots && active_count < cap; ++i) {
        if (g_lobby.slots[i].active)
            active_indices[active_count++] = i;
    }

    int team_counts[2] = {0, 0};
    int primary_human_team = 0;
    bool found_human = false;
    for (long p = membership->get_first_player(); p != -1; p = membership->get_next_player(p)) {
        const s_network_session_player *pl = membership->get_player(p);
        if (pl && !bot_identifier(pl->identifier)) {
            int t = pl->configuration.host.user_team_index;
            if (!found_human && (unsigned)t < 8) {
                primary_human_team = t;
                found_human = true;
            }
            if ((unsigned)t < 2)
                ++team_counts[t];
        }
    }

    const s_network_session_peer *host_peer = membership->get_peer(local_peer_index);
    int needed_groups = (active_count + 3) / 4;
    if (needed_groups > 4)
        needed_groups = 4;

    bool changed = false;

    // 1. Remove any virtual bot peers that are no longer needed (removes their players too).
    for (long p = membership->get_first_peer(); p != -1;) {
        long next_p = membership->get_next_peer(p);
        const s_network_session_peer *vp = membership->get_peer(p);
        if (vp && bot_is_virtual_peer(vp->secure_address)) {
            int g = (int)vp->secure_address.identifier[5] - 12;
            if (g < 0 || g >= needed_groups) {
                membership->remove_peer(p);
                changed = true;
            }
        }
        p = next_p;
    }

    // 2. Ensure each needed virtual bot peer exists (descending free peer slots 15..0).
    long group_peer_indices[4] = {-1, -1, -1, -1};
    for (int g = 0; g < needed_groups; ++g) {
        s_transport_secure_address addr;
        make_bot_peer_address(12 + (g & 3), &addr);
        long peer_idx = membership->get_peer_from_secure_address(&addr);
        if (peer_idx == -1) {
            for (long cand = 15; cand >= 0; --cand) {
                if (!membership->is_peer_valid(cand)) {
                    peer_idx = cand;
                    break;
                }
            }
            if (peer_idx != -1 &&
                membership->add_peer(peer_idx, (e_network_session_peer_state)8,
                                     host_peer->peer_version, &addr, 0, 0)) {
                changed = true;
            } else {
                peer_idx = -1;
            }
        }
        group_peer_indices[g] = peer_idx;
    }

    // 3. Remove any existing bot players that are no longer desired or sitting on the wrong (peer, user) slot.
    for (long p = membership->get_first_player(); p != -1;) {
        long next_p = membership->get_next_player(p);
        const s_network_session_player *pl = membership->get_player(p);
        if (pl && bot_identifier(pl->identifier)) {
            int id = (int)pl->identifier.data[7];
            bool keep = false;
            for (int k = 0; k < active_count; ++k) {
                if (g_lobby.slots[active_indices[k]].id == id) {
                    long want_peer = group_peer_indices[k / 4];
                    long want_user = k % 4;
                    if (want_peer != -1 && pl->peer_index == want_peer && pl->peer_user_index == want_user)
                        keep = true;
                    break;
                }
            }
            if (!keep) {
                membership->remove_player(p);
                changed = true;
            }
        }
        p = next_p;
    }

    // 4. Add or update desired bots on their virtual peer.
    for (int k = 0; k < active_count; ++k) {
        long peer_idx = group_peer_indices[k / 4];
        long user_idx = k % 4;
        if (peer_idx == -1)
            continue;

        BotSlotConfig &slot = g_lobby.slots[active_indices[k]];
        int team = slot.team;
        if (g_lobby.team_mode == 0) {
            team = (team_counts[0] <= team_counts[1]) ? 0 : 1;
            ++team_counts[team];
            slot.team = team;
        } else if (g_lobby.team_mode == 1) {
            team = (primary_human_team == 0) ? 1 : 0;
            slot.team = team;
        }

        s_player_identifier pid;
        make_bot_identifier(slot.id, &pid);
        long player_idx = membership->get_player_from_identifier(&pid);
        if (player_idx == -1) {
            for (long cand = 15; cand >= 0; --cand) {
                if (!membership->is_player_valid(cand)) {
                    player_idx = cand;
                    break;
                }
            }
            if (player_idx != -1) {
                s_network_session_player *pl = &membership->m_current_membership.players[player_idx];
                memset(pl, 0, sizeof(*pl));
                membership->m_current_membership.valid_player_mask.set(player_idx, true);
                ++membership->m_current_membership.player_count;
                pl->identifier = pid;
                pl->peer_index = peer_idx;
                pl->peer_user_index = user_idx;
                pl->player_sequence_number = membership->m_current_membership.player_sequence_number;
                membership->m_current_membership.player_sequence_number =
                    (membership->m_current_membership.player_sequence_number + 1) % 0x100000;
                pl->left_game = false;
                pl->controller_index = (e_controller_index)user_idx;
                s_network_session_peer *vp = membership->get_peer(peer_idx);
                vp->user_player_indices[user_idx] = player_idx;
                ++vp->player_count;
                changed = true;
            }
        }
        if (player_idx != -1) {
            s_network_session_player *pl = membership->get_player(player_idx);
            s_player_configuration_from_client client_cfg;
            s_player_configuration_from_host host_cfg;
            fill_bot_configuration(slot, team, team_game, &client_cfg, &host_cfg);
            if (memcmp(&pl->configuration.client, &client_cfg, sizeof(client_cfg)) != 0 ||
                memcmp(&pl->configuration.host, &host_cfg, sizeof(host_cfg)) != 0 ||
                pl->peer_index != peer_idx ||
                pl->peer_user_index != user_idx ||
                pl->controller_index != (e_controller_index)user_idx) {
                pl->configuration.client = client_cfg;
                pl->configuration.host = host_cfg;
                pl->peer_index = peer_idx;
                pl->peer_user_index = user_idx;
                pl->controller_index = (e_controller_index)user_idx;
                changed = true;
            }
        }
    }

    // 5. Keep virtual bot peers' properties in sync with the host peer.
    unsigned short valid_peer_mask = (unsigned short)membership->get_peer_valid_mask();
    for (int g = 0; g < needed_groups; ++g) {
        long peer_idx = group_peer_indices[g];
        if (peer_idx == -1)
            continue;
        s_network_session_peer *vp = membership->get_peer(peer_idx);
        s_network_session_peer_properties props = {};
        set_wstr(props.name, 16, "Bots");
        set_wstr(props.session_name, 32, "Bots");
        props.map_content_mask = host_peer->properties.map_content_mask;
        props.map_id = host_peer->properties.map_id;
        props.map_status = 4;
        props.map_progress = 100;
        props.hopper_identifier = host_peer->properties.hopper_identifier;
        props.upstream_bandwidth = host_peer->properties.upstream_bandwidth;
        props.downstream_bandwidth = host_peer->properties.downstream_bandwidth;
        props.nat_type = 1;
        props.connectivity.peer_connectivity_mask = valid_peer_mask;
        props.connectivity.peer_probe_mask = valid_peer_mask;
        props.language = host_peer->properties.language;
        props.determinism_version = host_peer->properties.determinism_version;
        props.determinism_compatible_version = host_peer->properties.determinism_compatible_version;
        if (memcmp(&vp->properties, &props, sizeof(props)) != 0) {
            vp->properties = props;
            changed = true;
        }
    }

    if (changed)
        membership->increment_update();

    g_lobby.dirty = false;
    g_lobby.last_sync_update_number = membership->m_current_membership.update_number;
    g_lobby.last_sync_mode = (int)mode;
    g_lobby.last_sync_teams = team_game;
}

bool bot_lobby_populate_initial_participants(game_machine_options &machines, game_player_options *players,
                                             bool team_game) {
    ensure_initialized();
    if (network_life_cycle_squad_session_get_ui_game_mode() != _gui_game_mode_multiplayer)
        return false;

    int active_indices[k_max_bots];
    int active_count = 0;
    for (int i = 0; i < k_max_bots; ++i)
        if (g_lobby.slots[i].active)
            active_indices[active_count++] = i;
    if (active_count == 0)
        return false;

    int team_counts[2] = {0, 0};
    int primary_human_team = 0;
    bool found_human = false;
    for (int i = 0; i < 16; ++i) {
        if (players[i].valid && !bot_identifier(players[i].player_identifier)) {
            int t = players[i].configuration.host.user_team_index;
            if (!found_human && (unsigned)t < 8) {
                primary_human_team = t;
                found_human = true;
            }
            if ((unsigned)t < 2)
                ++team_counts[t];
        }
    }

    int seats = 4, machine = -1, placed = 0;
    for (int slot = 15; slot >= 0 && placed < active_count; --slot) {
        if (players[slot].valid)
            continue;
        if (seats == 4) {
            for (machine = 15; machine >= 0 && (machines.valid_machine_mask & (1u << machine)); --machine) {}
            if (machine < 0)
                break;
            s_machine_identifier id = {{0x02, 'B', 'O', 'T', 0, (unsigned char)machine}};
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
        BotSlotConfig &cfg = g_lobby.slots[active_indices[placed]];
        int team = cfg.team;
        if (g_lobby.team_mode == 0) {
            team = (team_counts[0] <= team_counts[1]) ? 0 : 1;
            ++team_counts[team];
        } else if (g_lobby.team_mode == 1) {
            team = (primary_human_team == 0) ? 1 : 0;
        }
        game_player_options &p = players[slot];
        p = game_player_options{};
        p.valid = true;
        p.machine_identifier = machines.machines[machine];
        p.user_index = p.controller_index = seats++;
        make_bot_identifier(cfg.id, &p.player_identifier);
        fill_bot_configuration(cfg, team, team_game, &p.configuration.client, &p.configuration.host);
        ++placed;
    }
    return placed > 0;
}

// ============================================================================
// Matchmaking Host Give-Up Bot Backfill & Server Hopper Config ('h3bt' chunk)
// ============================================================================
void bot_matchmaking_set_hopper_config_chunk(const void *data, unsigned long size) {
    if (!data || size == 0) {
        g_hopper_bots = {};
        g_hopper_bots.fallback = h3bots::default_hopper_bot_rule();
        return;
    }
    h3bots::HopperBotTable parsed = {};
    if (h3bots::parse_hopper_bot_table(data, size, parsed)) {
        g_hopper_bots = parsed;
        bot_log("[mm-bots] loaded hopper bot config chunk (%lu bytes, %d hopper rules)", size, parsed.count);
    } else {
        g_hopper_bots = {};
        g_hopper_bots.fallback = h3bots::default_hopper_bot_rule();
        bot_log("[mm-bots] ignored invalid hopper bot config chunk (%lu bytes)", size);
    }
}

void bot_matchmaking_reset_search_timer() {
    g_mm.search_start_ms = GetTickCount();
    g_mm.timer_running = true;
    g_mm.backfill_active = false;
}

void bot_matchmaking_clear_backfill() {
    g_mm.search_start_ms = 0;
    g_mm.timer_running = false;
    g_mm.backfill_active = false;
    g_mm.default_difficulty = k_legendary_difficulty;
    g_mm.hopper_id = -1;
    g_mm.hopper_name[0] = 0;
    for (int i = 0; i < k_max_bots; ++i)
        g_mm.difficulties[i] = k_legendary_difficulty;
}

bool bot_matchmaking_should_promote_to_gather(const c_hopper_configuration *hopper) {
    const long give_up_seconds = parse_mm_give_up_seconds(hopper);
    if (give_up_seconds <= 0)
        return false;
    const unsigned long now = GetTickCount();
    if (!g_mm.timer_running) {
        g_mm.search_start_ms = now;
        g_mm.timer_running = true;
        return false;
    }
    const long elapsed_seconds = (long)(now - g_mm.search_start_ms) / 1000;
    const long promote_at = give_up_seconds / 2;
    return elapsed_seconds >= (promote_at > 1 ? promote_at : 1);
}

bool bot_matchmaking_try_backfill_group(c_network_session *group, const c_hopper_configuration *hopper, bool force_now) {
    ensure_initialized();
    if (!group || !group->established() || !group->is_host() || !hopper)
        return false;
    if (bot_session_has_virtual_bots(group))
        return false;

    const long give_up_seconds = parse_mm_give_up_seconds(hopper);
    if (give_up_seconds <= 0)
        return false;

    const unsigned long now = GetTickCount();
    if (!g_mm.timer_running) {
        g_mm.search_start_ms = now;
        g_mm.timer_running = true;
    }
    const long elapsed_seconds = (long)(now - g_mm.search_start_ms) / 1000;
    if (!force_now && elapsed_seconds < give_up_seconds)
        return false;

    c_network_session_membership *membership = group->get_session_membership_for_update();
    if (!membership || !membership->has_membership() || !membership->all_peers_established())
        return false;

    const long local_peer_index = membership->m_local_peer_index;
    if (local_peer_index < 0 || local_peer_index >= 16)
        return false;
    const s_network_session_peer *host_peer = membership->get_peer(local_peer_index);
    if (!host_peer)
        return false;

    // Locate the host's human player to mirror valid matchmaking stats & hopper access flags.
    const s_network_session_player *host_player = nullptr;
    int humans = 0;
    for (long p = membership->get_first_player(); p != -1; p = membership->get_next_player(p)) {
        const s_network_session_player *pl = membership->get_player(p);
        if (!pl || bot_identifier(pl->identifier))
            continue;
        ++humans;
        if (!host_player && pl->peer_index == local_peer_index)
            host_player = pl;
    }
    if (humans <= 0)
        return false;
    if (!host_player) {
        for (long p = membership->get_first_player(); p != -1; p = membership->get_next_player(p)) {
            const s_network_session_player *pl = membership->get_player(p);
            if (pl && !bot_identifier(pl->identifier)) {
                host_player = pl;
                break;
            }
        }
    }

    long max_players = hopper->get_maximum_player_count();
    long min_players = hopper->get_minimum_player_count();
    if (max_players < 2)
        max_players = 2;
    if (max_players > 16)
        max_players = 16;
    if (min_players < 1)
        min_players = 1;
    if (min_players > max_players)
        min_players = max_players;

    // If enough humans already joined to satisfy minimum and we weren't forced by team-balance failure, leave pure human.
    if (!force_now && humans >= min_players)
        return false;

    long target_players = max_players;
    if (hopper->is_team_based() && (target_players & 1) != 0 && target_players - 1 >= min_players)
        --target_players;

    int needed_bots = (int)(target_players - humans);
    if (needed_bots <= 0)
        return false;
    if (needed_bots > k_max_bots)
        needed_bots = k_max_bots;

    // Ensure group has enough open slots to hold the target player count.
    if (membership->m_current_membership.public_slot_count < target_players)
        membership->set_slot_counts(0, target_players, false);

    // Group bots as solo parties (1 bot per virtual peer) unless hopper requires min_party_size > 1,
    // so pick_teams_for_group_internal can balance around any human party sizes cleanly.
    long min_party = hopper->get_minimum_party_size();
    if (min_party < 1)
        min_party = 1;
    if (min_party > 4)
        min_party = 4;

    const bool team_game = hopper->is_team_based();
    const wchar_t *used_names[k_max_bots] = {};
    int used_name_count = 0;
    int placed = 0;
    long bot_peer_indices[k_max_bots];
    int bot_peer_count = 0;

    for (int i = 0; i < needed_bots; ++i) {
        const int bot_id = i + 1;
        long peer_idx = -1;
        long user_idx = 0;

        if (min_party > 1 && (i % min_party) != 0 && bot_peer_count > 0) {
            peer_idx = bot_peer_indices[bot_peer_count - 1];
            user_idx = i % min_party;
        } else {
            for (long cand = 15; cand >= 0; --cand) {
                if (!membership->is_peer_valid(cand)) {
                    peer_idx = cand;
                    break;
                }
            }
            if (peer_idx == -1)
                break;
            s_transport_secure_address addr;
            make_bot_peer_address(32 + bot_id, &addr);
            const unsigned __int64 party_nonce = 0x4833424f54000000ULL + (unsigned __int64)(bot_peer_count + 1);
            if (!membership->add_peer(peer_idx, (e_network_session_peer_state)8,
                                      host_peer->peer_version, &addr, party_nonce, 0)) {
                break;
            }
            bot_peer_indices[bot_peer_count++] = peer_idx;
            user_idx = 0;
        }

        long player_idx = -1;
        for (long cand = 15; cand >= 0; --cand) {
            if (!membership->is_player_valid(cand)) {
                player_idx = cand;
                break;
            }
        }
        if (player_idx == -1)
            break;

        assign_unique_bot_name(g_mm.names[i], bot_id, membership, used_names, used_name_count);
        used_names[used_name_count++] = g_mm.names[i];

        s_player_identifier pid;
        make_bot_identifier(bot_id, &pid);
        s_network_session_player *pl = &membership->m_current_membership.players[player_idx];
        memset(pl, 0, sizeof(*pl));
        membership->m_current_membership.valid_player_mask.set(player_idx, true);
        ++membership->m_current_membership.player_count;
        pl->identifier = pid;
        pl->peer_index = peer_idx;
        pl->peer_user_index = user_idx;
        pl->player_sequence_number = membership->m_current_membership.player_sequence_number;
        membership->m_current_membership.player_sequence_number =
            (membership->m_current_membership.player_sequence_number + 1) % 0x100000;
        pl->left_game = false;
        pl->controller_index = (e_controller_index)user_idx;

        s_network_session_peer *vp = membership->get_peer(peer_idx);
        vp->user_player_indices[user_idx] = player_idx;
        ++vp->player_count;

        s_player_configuration_from_client client_cfg;
        s_player_configuration_from_host host_cfg;
        fill_bot_configuration_raw(bot_id, g_mm.names[i], i & 1, team_game, true, host_player, &client_cfg, &host_cfg);
        pl->configuration.client = client_cfg;
        pl->configuration.host = host_cfg;
        ++placed;
    }

    if (placed <= 0)
        return false;

    // Sync virtual peer properties (map mask, determinism, connectivity, hopper) with the host peer.
    unsigned short valid_peer_mask = (unsigned short)membership->get_peer_valid_mask();
    unsigned short bot_peer_mask = 0;
    for (int i = 0; i < bot_peer_count; ++i) {
        if (bot_peer_indices[i] >= 0 && bot_peer_indices[i] < 16)
            bot_peer_mask |= (unsigned short)(1u << bot_peer_indices[i]);
        s_network_session_peer *vp = membership->get_peer(bot_peer_indices[i]);
        if (!vp)
            continue;
        s_network_session_peer_properties props = {};
        set_wstr(props.name, 16, "Bots");
        set_wstr(props.session_name, 32, "Bots");
        props.map_content_mask = host_peer->properties.map_content_mask;
        props.map_id = host_peer->properties.map_id;
        props.map_status = 4;
        props.map_progress = 100;
        props.hopper_identifier = host_peer->properties.hopper_identifier;
        props.upstream_bandwidth = host_peer->properties.upstream_bandwidth;
        props.downstream_bandwidth = host_peer->properties.downstream_bandwidth;
        props.nat_type = 1;
        props.connectivity.peer_connectivity_mask = valid_peer_mask;
        props.connectivity.peer_probe_mask = valid_peer_mask;
        props.language = host_peer->properties.language;
        props.determinism_version = host_peer->properties.determinism_version;
        props.determinism_compatible_version = host_peer->properties.determinism_compatible_version;
        props.status_flags = host_peer->properties.status_flags;
        vp->properties = props;
    }
    if (s_network_session_peer *hp_mut = membership->get_peer(local_peer_index)) {
        hp_mut->properties.connectivity.peer_connectivity_mask |= bot_peer_mask;
        hp_mut->properties.connectivity.peer_probe_mask |= bot_peer_mask;
    }

    const h3bots::HopperBotRule rule = resolve_mm_rule(hopper);
    const int hopper_id = (int)hopper->get_hopper_identifier();
    const char *hopper_name = hopper->get_name();
    unsigned int mix_seed = (unsigned int)now ^ ((unsigned int)hopper_id * 2654435761u) ^ ((unsigned int)humans * 40503u);
    if (mix_seed == 0)
        mix_seed = 0x4833424fu;
    const int dom_diff = h3bots::dominant_rule_difficulty(rule);
    for (int i = 0; i < k_max_bots; ++i)
        g_mm.difficulties[i] = dom_diff;
    h3bots::assign_bot_difficulties(rule, needed_bots, mix_seed, g_mm.difficulties);
    g_mm.default_difficulty = dom_diff;
    g_mm.hopper_id = hopper_id;
    strncpy(g_mm.hopper_name, hopper_name ? hopper_name : "", sizeof(g_mm.hopper_name) - 1);
    g_mm.hopper_name[sizeof(g_mm.hopper_name) - 1] = 0;

    membership->increment_update();
    g_mm.backfill_active = true;
    char mix_summary[128] = {};
    format_mm_mix_summary(g_mm.difficulties, placed, mix_summary, sizeof(mix_summary));
    bot_log("[mm-bots] give-up timer reached (%lds): backfilled %d bots into hopper %d (%s) [%s] (humans=%d total=%d max=%ld)",
            elapsed_seconds, placed, hopper_id, g_mm.hopper_name, mix_summary, humans, humans + placed, max_players);
    return true;
}

// ============================================================================
// Custom Games: Native Root Game Options -> Bots Submenus
// ============================================================================
bool bot_game_options_is_root_options(long category) {
    if (network_life_cycle_squad_session_get_ui_game_mode() != _gui_game_mode_multiplayer)
        return false;
    // Root Game Options categories for all Custom Games multiplayer engines
    // (159=CTF, 160=Slayer, 161=Oddball, 162=KOTH, 164=Juggernaut, 165=Territories,
    //  166=Assault, 167=Infection, 168=VIP; 163=Sandbox/Forge excluded).
    return category >= 159 && category <= 168 && category != 163;
}

bool bot_game_options_is_bot_category(long category) {
    return category == k_bot_opt_cat_root || category == k_bot_opt_cat_individual;
}

bool bot_game_options_is_bot_parameter(long parameter) {
    if (parameter == k_bot_opt_param_count ||
        parameter == k_bot_opt_param_difficulty ||
        parameter == k_bot_opt_param_team_mode) {
        return true;
    }
    return parameter >= k_bot_opt_param_individual_base &&
           parameter < k_bot_opt_param_individual_base + k_max_bots;
}

long bot_game_options_root_extra_count(long category) {
    return bot_game_options_is_root_options(category) ? 1 : 0;
}

long bot_game_options_root_category_id() {
    return k_bot_opt_cat_root;
}

bool bot_game_options_root_extra_get_string_id(long value_name, long *value) {
    if (!value)
        return false;
    if (value_name == _game_options_string_value) {
        *value = _game_options_string_elipsis;
        return true;
    }
    return false;
}

bool bot_game_options_root_extra_get_text(long value_name, wchar_t *out, long max_chars) {
    if (!out || max_chars <= 0)
        return false;
    if (value_name == _game_options_string_name) {
        set_wstr(out, max_chars, "Bots");
        return true;
    }
    if (value_name == _game_options_string_description) {
        set_wstr(out, max_chars, "Configure AI bots, difficulty, and team assignment for this custom game.");
        return true;
    }
    return false;
}

long bot_game_options_category_item_count(long category, const c_game_variant *variant) {
    ensure_initialized();
    if (category == k_bot_opt_cat_root)
        return variant_has_teams(variant) ? 4 : 3;
    if (category == k_bot_opt_cat_individual)
        return count_active_bots();
    return 0;
}

bool bot_game_options_category_get_string_id(long category, const c_game_variant *variant, long index, long value_name, long *value) {
    ensure_initialized();
    if (!value || value_name != _game_options_string_value)
        return false;
    if (category == k_bot_opt_cat_root && root_row_kind_at(index, variant) == _bot_row_individual) {
        if (count_active_bots() > 0) {
            *value = _game_options_string_elipsis;
            return true;
        }
    }
    return false;
}

bool bot_game_options_category_get_text(long category, const c_game_variant *variant, long index, long value_name, wchar_t *out, long max_chars) {
    ensure_initialized();
    if (!out || max_chars <= 0)
        return false;

    if (category == k_bot_opt_cat_root) {
        const e_bot_root_row_kind row = root_row_kind_at(index, variant);
        char buf[256] = {};
        switch (row) {
        case _bot_row_count:
            if (value_name == _game_options_string_name) {
                set_wstr(out, max_chars, "Bot Count");
                return true;
            }
            if (value_name == _game_options_string_value) {
                int cur = count_active_bots();
                int cap = max_allowed_bots();
                if (cur <= 0)
                    set_wstr(out, max_chars, "None");
                else if (cap > 0 && cur >= cap) {
                    snprintf(buf, sizeof(buf), "Fill Lobby (%d)", cur);
                    set_wstr(out, max_chars, buf);
                } else {
                    snprintf(buf, sizeof(buf), "%d", cur);
                    set_wstr(out, max_chars, buf);
                }
                return true;
            }
            if (value_name == _game_options_string_description) {
                set_wstr(out, max_chars, "Choose how many AI bots to add to your custom game lobby.");
                return true;
            }
            return false;

        case _bot_row_difficulty:
            if (value_name == _game_options_string_name) {
                set_wstr(out, max_chars, "Bot Difficulty");
                return true;
            }
            if (value_name == _game_options_string_value) {
                set_wstr(out, max_chars, k_diff_names[g_lobby.default_difficulty]);
                return true;
            }
            if (value_name == _game_options_string_description) {
                set_wstr(out, max_chars, k_diff_descs[g_lobby.default_difficulty]);
                return true;
            }
            return false;

        case _bot_row_team_mode:
            if (value_name == _game_options_string_name) {
                set_wstr(out, max_chars, "Team Assignment");
                return true;
            }
            if (value_name == _game_options_string_value) {
                set_wstr(out, max_chars, k_team_mode_names[g_lobby.team_mode]);
                return true;
            }
            if (value_name == _game_options_string_description) {
                set_wstr(out, max_chars, k_team_mode_descs[g_lobby.team_mode]);
                return true;
            }
            return false;

        case _bot_row_individual:
            if (value_name == _game_options_string_name) {
                set_wstr(out, max_chars, "Individual Bots");
                return true;
            }
            if (value_name == _game_options_string_value) {
                if (count_active_bots() <= 0) {
                    set_wstr(out, max_chars, "None");
                    return true;
                }
                return false; // Falls through to _game_options_string_elipsis ("...")
            }
            if (value_name == _game_options_string_description) {
                set_wstr(out, max_chars,
                         count_active_bots() > 0
                             ? "Customize the difficulty of each individual bot in your lobby."
                             : "Add bots using Bot Count to customize individual bot difficulties.");
                return true;
            }
            return false;

        default:
            return false;
        }
    }

    if (category == k_bot_opt_cat_individual) {
        int slot_idx = get_active_bot_slot_by_ordinal((int)index);
        if (slot_idx < 0)
            return false;
        const BotSlotConfig &s = g_lobby.slots[slot_idx];
        if (value_name == _game_options_string_name) {
            if (s.name[0]) {
                long i = 0;
                for (; s.name[i] && i + 1 < max_chars; ++i)
                    out[i] = s.name[i];
                out[i] = 0;
            } else {
                char buf[32] = {};
                snprintf(buf, sizeof(buf), "Bot %d", s.id);
                set_wstr(out, max_chars, buf);
            }
            return true;
        }
        if (value_name == _game_options_string_value) {
            char buf[64] = {};
            if (!s.custom_difficulty)
                snprintf(buf, sizeof(buf), "Default (%s)", k_diff_names[g_lobby.default_difficulty]);
            else
                snprintf(buf, sizeof(buf), "%s", k_diff_names[s.difficulty]);
            set_wstr(out, max_chars, buf);
            return true;
        }
        if (value_name == _game_options_string_description) {
            set_wstr(out, max_chars, k_diff_descs[s.difficulty]);
            return true;
        }
    }

    return false;
}

bool bot_game_options_is_subcategory_item(long category, const c_game_variant *variant, long index, long *out_child_category) {
    ensure_initialized();
    if (category == k_bot_opt_cat_root && root_row_kind_at(index, variant) == _bot_row_individual) {
        if (count_active_bots() > 0) {
            if (out_child_category)
                *out_child_category = k_bot_opt_cat_individual;
            return true;
        }
    }
    return false;
}

bool bot_game_options_is_parameter_item(long category, const c_game_variant *variant, long index, long *out_parameter, long *out_datasource_name,
                                        long *out_current_index) {
    ensure_initialized();
    if (category == k_bot_opt_cat_root) {
        switch (root_row_kind_at(index, variant)) {
        case _bot_row_count:
            if (out_parameter) *out_parameter = k_bot_opt_param_count;
            if (out_datasource_name) *out_datasource_name = k_bot_opt_ds_count;
            if (out_current_index) {
                int cur = count_active_bots();
                int cap = max_allowed_bots();
                *out_current_index = cur > cap ? cap : cur;
            }
            return true;
        case _bot_row_difficulty:
            if (out_parameter) *out_parameter = k_bot_opt_param_difficulty;
            if (out_datasource_name) *out_datasource_name = k_bot_opt_ds_difficulty;
            if (out_current_index) *out_current_index = g_lobby.default_difficulty;
            return true;
        case _bot_row_team_mode:
            if (out_parameter) *out_parameter = k_bot_opt_param_team_mode;
            if (out_datasource_name) *out_datasource_name = k_bot_opt_ds_team_mode;
            if (out_current_index) *out_current_index = g_lobby.team_mode;
            return true;
        default:
            return false;
        }
    }

    if (category == k_bot_opt_cat_individual) {
        int slot_idx = get_active_bot_slot_by_ordinal((int)index);
        if (slot_idx < 0)
            return false;
        const BotSlotConfig &s = g_lobby.slots[slot_idx];
        if (out_parameter) *out_parameter = k_bot_opt_param_individual_base + slot_idx;
        if (out_datasource_name) *out_datasource_name = k_bot_opt_ds_individual_base + slot_idx;
        if (out_current_index) *out_current_index = s.custom_difficulty ? (s.difficulty + 1) : 0;
        return true;
    }

    return false;
}

long bot_game_options_category_parameter_count(long category, const c_game_variant *variant) {
    ensure_initialized();
    if (category == k_bot_opt_cat_root)
        return variant_has_teams(variant) ? 3 : 2;
    if (category == k_bot_opt_cat_individual)
        return count_active_bots();
    return 0;
}

bool bot_game_options_category_parameter_at(long category, const c_game_variant *variant, long ordinal, long *out_parameter, long *out_datasource_name) {
    ensure_initialized();
    if (category == k_bot_opt_cat_root) {
        if (ordinal == 0) {
            if (out_parameter) *out_parameter = k_bot_opt_param_count;
            if (out_datasource_name) *out_datasource_name = k_bot_opt_ds_count;
            return true;
        }
        if (ordinal == 1) {
            if (out_parameter) *out_parameter = k_bot_opt_param_difficulty;
            if (out_datasource_name) *out_datasource_name = k_bot_opt_ds_difficulty;
            return true;
        }
        if (ordinal == 2 && variant_has_teams(variant)) {
            if (out_parameter) *out_parameter = k_bot_opt_param_team_mode;
            if (out_datasource_name) *out_datasource_name = k_bot_opt_ds_team_mode;
            return true;
        }
        return false;
    }

    if (category == k_bot_opt_cat_individual) {
        int slot_idx = get_active_bot_slot_by_ordinal((int)ordinal);
        if (slot_idx < 0)
            return false;
        if (out_parameter) *out_parameter = k_bot_opt_param_individual_base + slot_idx;
        if (out_datasource_name) *out_datasource_name = k_bot_opt_ds_individual_base + slot_idx;
        return true;
    }

    return false;
}

long bot_game_options_parameter_item_count(long parameter) {
    ensure_initialized();
    if (parameter == k_bot_opt_param_count)
        return max_allowed_bots() + 1; // 0 (None) .. cap (Fill Lobby)
    if (parameter == k_bot_opt_param_difficulty)
        return 5;
    if (parameter == k_bot_opt_param_team_mode)
        return 3;
    if (parameter >= k_bot_opt_param_individual_base &&
        parameter < k_bot_opt_param_individual_base + k_max_bots)
        return 6; // Default + 5 difficulties
    return 0;
}

bool bot_game_options_parameter_get_integer(long parameter, long index, long value_name, long *value) {
    if (!value || value_name != _game_options_string_value)
        return false;
    if (!bot_game_options_is_bot_parameter(parameter))
        return false;
    if (index < 0 || index >= bot_game_options_parameter_item_count(parameter))
        return false;
    *value = index;
    return true;
}

bool bot_game_options_parameter_get_text(long parameter, long index, long value_name, wchar_t *out, long max_chars) {
    ensure_initialized();
    if (!out || max_chars <= 0)
        return false;
    const long count = bot_game_options_parameter_item_count(parameter);
    if (index < 0 || index >= count)
        return false;

    char buf[256] = {};
    if (parameter == k_bot_opt_param_count) {
        const int cap = max_allowed_bots();
        if (value_name == _game_options_string_name) {
            if (index == 0)
                set_wstr(out, max_chars, "None");
            else if (cap > 0 && index == cap) {
                snprintf(buf, sizeof(buf), "Fill Lobby (%d)", cap);
                set_wstr(out, max_chars, buf);
            } else {
                snprintf(buf, sizeof(buf), "%ld", index);
                set_wstr(out, max_chars, buf);
            }
            return true;
        }
        if (value_name == _game_options_string_description) {
            if (index == 0)
                set_wstr(out, max_chars, "No AI bots will be added to this custom game.");
            else if (cap > 0 && index == cap)
                set_wstr(out, max_chars, "Fill all remaining open slots in the lobby with AI bots.");
            else {
                snprintf(buf, sizeof(buf), "Add %ld AI %s to the custom game lobby.", index, index == 1 ? "bot" : "bots");
                set_wstr(out, max_chars, buf);
            }
            return true;
        }
        return false;
    }

    if (parameter == k_bot_opt_param_difficulty) {
        if (value_name == _game_options_string_name) {
            set_wstr(out, max_chars, k_diff_names[index]);
            return true;
        }
        if (value_name == _game_options_string_description) {
            set_wstr(out, max_chars, k_diff_descs[index]);
            return true;
        }
        return false;
    }

    if (parameter == k_bot_opt_param_team_mode) {
        if (value_name == _game_options_string_name) {
            set_wstr(out, max_chars, k_team_mode_names[index]);
            return true;
        }
        if (value_name == _game_options_string_description) {
            set_wstr(out, max_chars, k_team_mode_descs[index]);
            return true;
        }
        return false;
    }

    if (parameter >= k_bot_opt_param_individual_base &&
        parameter < k_bot_opt_param_individual_base + k_max_bots) {
        if (value_name == _game_options_string_name) {
            if (index == 0) {
                snprintf(buf, sizeof(buf), "Default (%s)", k_diff_names[g_lobby.default_difficulty]);
                set_wstr(out, max_chars, buf);
            } else {
                set_wstr(out, max_chars, k_diff_names[index - 1]);
            }
            return true;
        }
        if (value_name == _game_options_string_description) {
            if (index == 0) {
                snprintf(buf, sizeof(buf), "Use the default Bot Difficulty (%s).", k_diff_names[g_lobby.default_difficulty]);
                set_wstr(out, max_chars, buf);
            } else {
                set_wstr(out, max_chars, k_diff_descs[index - 1]);
            }
            return true;
        }
        return false;
    }

    return false;
}

bool bot_game_options_parameter_commit(long parameter, long index) {
    ensure_initialized();
    if (parameter == k_bot_opt_param_count) {
        if (index < 0)
            return false;
        const int cap = max_allowed_bots();
        set_bot_count((int)(index > cap ? cap : index));
        return true;
    }
    const long count = bot_game_options_parameter_item_count(parameter);
    if (index < 0 || index >= count)
        return false;

    if (parameter == k_bot_opt_param_difficulty) {
        set_default_difficulty((int)index);
        return true;
    }
    if (parameter == k_bot_opt_param_team_mode) {
        set_team_mode((int)index);
        return true;
    }
    if (parameter >= k_bot_opt_param_individual_base &&
        parameter < k_bot_opt_param_individual_base + k_max_bots) {
        int slot_idx = (int)(parameter - k_bot_opt_param_individual_base);
        if (slot_idx < 0 || slot_idx >= k_max_bots || !g_lobby.slots[slot_idx].active)
            return false;
        if (index == 0) {
            g_lobby.slots[slot_idx].custom_difficulty = false;
            g_lobby.slots[slot_idx].difficulty = g_lobby.default_difficulty;
        } else {
            g_lobby.slots[slot_idx].custom_difficulty = true;
            g_lobby.slots[slot_idx].difficulty = (int)(index - 1);
        }
        g_lobby.dirty = true;
        bot_lobby_sync_session();
        return true;
    }
    return false;
}

// ============================================================================
// Per-Bot Player Select Popup Actions (Custom Games Active Roster)
// ============================================================================
bool bot_lobby_player_select_get_text(long action_id, const s_player_identifier &target,
                                      wchar_t *out, long max_chars) {
    if (g_mm.backfill_active || network_life_cycle_squad_session_get_ui_game_mode() != _gui_game_mode_multiplayer)
        return false;
    BotSlotConfig *slot = find_slot_by_identifier(target);
    if (!slot || !slot->active)
        return false;
    char buf[128] = {};
    switch (action_id) {
    case k_bot_action_difficulty:
        snprintf(buf, sizeof(buf), "DIFFICULTY: %s", k_diff_upper[slot->difficulty]);
        break;
    case k_bot_action_team:
        snprintf(buf, sizeof(buf), "TEAM: %s", k_team_names[slot->team & 7]);
        break;
    case k_bot_action_remove:
        snprintf(buf, sizeof(buf), "REMOVE BOT");
        break;
    default:
        return false;
    }
    set_wstr(out, max_chars, buf);
    return true;
}

bool bot_lobby_player_select_chosen(c_gui_player_select_screen_widget *screen, long chosen) {
    if (!screen)
        return false;
    if (g_mm.backfill_active || network_life_cycle_squad_session_get_ui_game_mode() != _gui_game_mode_multiplayer)
        return false;
    BotSlotConfig *slot = find_slot_by_identifier(screen->m_player_identifier);
    if (!slot || !slot->active)
        return false;

    switch (chosen) {
    case k_bot_action_difficulty:
        slot->difficulty = (slot->difficulty + 1) % 5;
        slot->custom_difficulty = true;
        g_lobby.dirty = true;
        bot_lobby_sync_session();
        user_interface_play_sound((e_user_interface_sound_effect)1, screen->m_core_definition.sound_override_index);
        return true;
    case k_bot_action_team:
        if (!custom_games_team_mode_available())
            return true;
        g_lobby.team_mode = 2; // Switch to Manual team mode on explicit edit
        slot->team = (slot->team + 1) % 2;
        g_lobby.dirty = true;
        bot_lobby_sync_session();
        user_interface_play_sound((e_user_interface_sound_effect)1, screen->m_core_definition.sound_override_index);
        return true;
    case k_bot_action_remove:
        slot->active = false;
        slot->name[0] = 0;
        g_lobby.count = count_active_bots();
        g_lobby.dirty = true;
        bot_lobby_sync_session();
        screen->transition_out_with_transition_type(0, _screen_transition_normal);
        return true;
    default:
        return false;
    }
}
