#pragma once
struct game_machine_options;
struct game_player_options;
struct simulation_machine_update;
struct s_machine_identifier;
struct s_player_identifier;
struct s_transport_secure_address;
class c_simulation_world;
struct simulation_update;
struct player_action;
class c_gui_screen_widget;
class c_gui_list_widget;
class c_gui_list_item_widget;
class c_gui_data;
class c_controller_input_message;
class c_player_select_actions_datasource;
class c_gui_player_select_screen_widget;
class c_network_session;
class c_hopper_configuration;
class c_game_variant;
struct s_tag_block;

// Core bot identity & simulation hooks
bool bot_identifier(const s_player_identifier &);
bool bot_is_virtual_machine(const s_machine_identifier &);
bool bot_is_virtual_peer(const s_transport_secure_address &);
bool bot_is_bot_xuid(unsigned __int64 xuid);
void bot_add_initial_participants(game_machine_options &, game_player_options *, bool team_game);
void bot_append_machines(simulation_machine_update *);
bool bot_has_machine(const s_machine_identifier &);
bool bot_has_player(long slot, const s_player_identifier &);
void bot_build_actions(c_simulation_world *, simulation_update *);
void bot_build_client_actions(c_simulation_world *);
bool campaign_bot_build_action(long user, long player, player_action *);
void campaign_bot_record_kill(long victim, long killer);
void campaign_bot_record_switch(long object);
void campaign_bot_record_win();
void bot_driver_horn(long player_index, long unit_index);

// Lobby bot configuration & live session membership sync (Custom Games scoped)
void bot_lobby_sync_session();
void bot_lobby_clear_all();
void bot_lobby_reset_local_config();
bool bot_lobby_make_room_for_humans(c_network_session *session, long needed_peers, long needed_players);
long bot_session_real_peer_count(const c_network_session *session);
bool bot_lobby_populate_initial_participants(game_machine_options &machines, game_player_options *players, bool team_game);
int bot_lobby_get_count();
int bot_lobby_get_default_difficulty();
int bot_lobby_get_difficulty_for_player(const s_player_identifier &);
int bot_lobby_get_archetype_for_player(const s_player_identifier &);
int bot_lobby_get_synthetic_skill_for_xuid(unsigned __int64 xuid);

// Custom Games root Game Options -> Bots native submenu hooks
bool bot_game_options_is_root_options(long category);
bool bot_game_options_is_bot_category(long category);
bool bot_game_options_is_bot_parameter(long parameter);
long bot_game_options_root_extra_count(long category);
long bot_game_options_category_item_count(long category, const c_game_variant *variant);
bool bot_game_options_category_get_string_id(long category, const c_game_variant *variant, long index, long value_name, long *value);
bool bot_game_options_category_get_text(long category, const c_game_variant *variant, long index, long value_name, wchar_t *out, long max_chars);
bool bot_game_options_root_extra_get_string_id(long value_name, long *value);
bool bot_game_options_root_extra_get_text(long value_name, wchar_t *out, long max_chars);
long bot_game_options_root_category_id();
bool bot_game_options_is_subcategory_item(long category, const c_game_variant *variant, long index, long *out_child_category);
bool bot_game_options_is_parameter_item(long category, const c_game_variant *variant, long index, long *out_parameter, long *out_datasource_name, long *out_current_index);
long bot_game_options_category_parameter_count(long category, const c_game_variant *variant);
bool bot_game_options_category_parameter_at(long category, const c_game_variant *variant, long ordinal, long *out_parameter, long *out_datasource_name);
long bot_game_options_parameter_item_count(long parameter);
bool bot_game_options_parameter_get_integer(long parameter, long index, long value_name, long *value);
bool bot_game_options_parameter_get_text(long parameter, long index, long value_name, wchar_t *out, long max_chars);
bool bot_game_options_parameter_commit(long parameter, long index);

// Active Roster Player Select popup hooks (Custom Games)
bool bot_lobby_player_select_chosen(c_gui_player_select_screen_widget *screen, long chosen);
bool bot_lobby_player_select_get_text(long action_id, const s_player_identifier &target, wchar_t *out, long max_chars);

// Matchmaking give-up bot backfill & server hopper config hooks
void bot_matchmaking_set_hopper_config_chunk(const void *data, unsigned long size);
void bot_matchmaking_reset_search_timer();
void bot_matchmaking_clear_backfill();
bool bot_matchmaking_should_promote_to_gather(const c_hopper_configuration *hopper);
bool bot_matchmaking_try_backfill_group(c_network_session *group, const c_hopper_configuration *hopper, bool force_now);
int bot_matchmaking_get_default_difficulty();
int bot_matchmaking_get_difficulty_for_player(const s_player_identifier &);

// High-level bot mission directives (no pathing shortcuts: bot solves navigation, boarding, piloting & dismount itself)
void bot_set_directive_goto(int slot, float x, float y, float z, long platform_object);
void bot_set_directive_pilot(int slot, long vehicle_object, float dest_x, float dest_y, float dest_z, float arrive_radius);
void bot_clear_directive(int slot);
bool bot_directive_is_done(int slot);
int bot_directive_phase(int slot);
bool bot_platform_local_to_world(long platform_object, float lx, float ly, float lz, float *wx, float *wy, float *wz);
bool bot_platform_world_to_local(long platform_object, float wx, float wy, float wz, float *lx, float *ly, float *lz);
bool bot_session_has_virtual_bots(const c_network_session *session);
