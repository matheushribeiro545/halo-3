# Materialize the PC-only bot hooks without changing the Xbox sources.
function(bot_insert anchor insertion)
  string(FIND "${body}" "${anchor}" offset)
  if(offset LESS 0)
    message(FATAL_ERROR "Bot hook in ${unit} no longer matches: ${anchor}")
  endif()
  string(REPLACE "${anchor}" "#if !defined(_XBOX) || defined(__clang__)\n${insertion}\n#endif\n${anchor}" result "${body}")
  set(body "${result}" PARENT_SCOPE)
endfunction()

function(bot_game_source unit original out)
  file(READ "${original}" body)
  if(unit STREQUAL "tu/networkinglibxbox/life_cycle_manager.cpp")
    bot_insert("        if (peer->properties.map_id != 0x10231971)"
      "        if (bot_is_virtual_peer(peer->secure_address)) continue;")
    bot_insert("            parameters->m_parameters.initial_participants.set(&machines, players);"
      "            if (session->m_session_type == _network_session_type_squad && parameters->m_parameters.ui_game_mode.get() &&\n                *parameters->m_parameters.ui_game_mode.get() == _gui_game_mode_multiplayer)\n                bot_add_initial_participants(machines, players, variant && variant->has_teams());")
  elseif(unit STREQUAL "tu/networkinglibxbox/network_session_membership.cpp")
    string(REPLACE
      "    if (network_session && !transport_secure_address_compare(secure_address, &own_address)) {"
      "#if !defined(_XBOX) || defined(__clang__)\n    if (network_session && !transport_secure_address_compare(secure_address, &own_address) && !bot_is_virtual_peer(*secure_address)) {\n#else\n    if (network_session && !transport_secure_address_compare(secure_address, &own_address)) {\n#endif"
      body "${body}")
    bot_insert("            bool test = true;"
      "            if (bot_is_virtual_peer(peer->secure_address)) continue;")
  elseif(unit STREQUAL "tu/networkinglibxbox/network_session_interface.cpp")
    string(REPLACE
      "    if (peer_index == membership->m_local_peer_index) {"
      "#if !defined(_XBOX) || defined(__clang__)\n    if (peer_index == membership->m_local_peer_index || bot_is_virtual_peer(*membership->get_peer_address(peer_index))) {\n#else\n    if (peer_index == membership->m_local_peer_index) {\n#endif"
      body "${body}")
    bot_insert("            long peer_status = peer->properties.map_status;"
      "            if (bot_is_virtual_peer(peer->secure_address)) continue;")
  elseif(unit STREQUAL "tu/networkinglibxbox/network_session_parameters.cpp")
    bot_insert("        unsigned __int64 parameters_requiring_update = 0;"
      "        if (bot_is_virtual_peer(*membership->get_peer_address(peer_index))) continue;")
    bot_insert("        if (!m_observer->observer_channel_connected(m_session->observer_owner(), channel_index))"
      "        if (channel_index == -1) continue;")
  elseif(unit STREQUAL "tu/networkinglibxbox/network_session_host.cpp")
    string(REPLACE
      "        if (TEST_BIT(excluded_peer_mask, peer_index))"
      "#if !defined(_XBOX) || defined(__clang__)\n        if (TEST_BIT(excluded_peer_mask, peer_index) || bot_is_virtual_peer(*membership->get_peer_address(peer_index)))\n#else\n        if (TEST_BIT(excluded_peer_mask, peer_index))\n#endif"
      body "${body}")
  elseif(unit STREQUAL "tu/networkinglibxbox/simulation_watcher.cpp")
    bot_insert("                watcher_transport_secure_address_extract_identifier(membership->get_peer_address(peer_index),"
      "                if (bot_is_virtual_peer(*membership->get_peer_address(peer_index))) { machine_valid_mask &= ~(1ul << peer_index); continue; }")
    bot_insert("                s_machine_identifier &identifier = identifiers[i];"
      "                if (bot_is_virtual_peer(peer_array[i].secure_address)) { valid.set(i, false); continue; }")
    bot_insert("            setup_view(peer_index, &membership->m_current_membership.peers[peer_index], observer_channel_index);"
      "            if (observer_channel_index == -1) continue;")
    bot_insert("            if (!player_machine_exists)"
      "            player_machine_exists |= bot_has_player(player_index, player->identifier);")
    bot_insert("                        if (watcher_find_machine(identifiers, valid.m_storage[0], &player_identifier) == -1)"
      "                        if (bot_has_machine(player_identifier)) continue;")
    bot_insert("    if (network_player_valid_flags.test(player_index))"
      "    if (bot_has_player(player_index, player->identifier)) return false;")
  elseif(unit STREQUAL "tu/networkinglibxbox/simulation_world.cpp")
    bot_insert("        watcher->apply_machines_to_players();" "        bot_append_machines(update);")
    # build_update continues with the normal quantization/encoding path.
    bot_insert("            if (is_authority() && this->m_gamestate_flushed) {"
      "            bot_build_actions(this, update_storage);\n            bot_build_client_actions(this);")
  elseif(unit STREQUAL "tu/blamlibxbox/player_control.cpp")
    bot_insert("            player_control_update_state_actions(user_index);"
      "            if (campaign_bot_build_action(user_index, player_index, action)) user->action.look = action->facing;")
  elseif(unit STREQUAL "tu/objectslibxbox/device_controls.cpp")
    bot_insert("            toggled = true;" "            campaign_bot_record_switch(object_index);")
  elseif(unit STREQUAL "tu/blamlibxbox/game_state.cpp")
    bot_insert("        bool metagame_blocks_change = false;" "        campaign_bot_record_win();")
  elseif(unit STREQUAL "tu/objectslibxbox/damage.cpp")
    bot_insert("            if (game_globals->options.game_mode == 1)\n                campaign_metagame_handle_kill"
      "            campaign_bot_record_kill(object_index, result->owner_player_index);")
  elseif(unit STREQUAL "tu/blamlibxbox/players.cpp")
    bot_insert("    unsigned long player_offset = (input_user_index + offsetof(s_user_globals, player_indices) / sizeof(long)) * sizeof(long);"
      "    if ((unsigned long)input_user_index >= 4) return;")
    bot_insert("    SET_BIT(unit->unit.unit_flags, 28, action->velocity_exceeds_motion_tracker_threshold);"
      "    if (unit->unit.parent_seat_index != NONE && action->primary > .5f && unit->unit.primary_trigger <= .5f && !(action->flags & (1u << 18)))\n        bot_driver_horn(player_index, unit_index);")
  elseif(unit STREQUAL "tu/blamlibxbox/multiplayer_game_hopper.cpp")
    bot_insert("    unsigned int account_flags = (unsigned int)(xuid >> 48);"
      "    if (bot_is_bot_xuid(xuid)) return true;")
  elseif(unit STREQUAL "tu/interfacelibxbox/gui_screen_pregame_lobby.cpp")
    bot_insert("    if (user_interface_squad_exists() && user_interface_get_session_game_mode() == _session_game_mode_pregame) {"
      "    bot_lobby_sync_session();")
  elseif(unit STREQUAL "tu/interfacelibxbox/gui_player_select_screen_widget.cpp")
    bot_insert("    virtual bool get_string_id_value(long index, long property, long *out_value);"
      "    virtual bool get_text_value(long index, long property, c_static_wchar_string<1024> *out_value) {\n        if (index >= 0 && index < m_item_count && out_value)\n            return bot_lobby_player_select_get_text(m_item_ids[index], m_target_player, out_value->m_string, 1024);\n        return false;\n    }")
    bot_insert("        datasource->add_action(_player_select_string_service_record,"
      "        if (bot_identifier(datasource->m_target_player)) {\n            datasource->add_action(0x7b01, true);\n            datasource->add_action(0x7b02, squad_leader);\n            datasource->add_action(0x7b04, squad_leader);\n            return;\n        }")
    bot_insert("            switch (chosen)\n            {"
      "            if (bot_lobby_player_select_chosen(this, chosen)) return true;")
  elseif(unit STREQUAL "tu/interfacelibxbox/c_gui_text_widget.cpp")
    bot_insert("            if (!found && use_text && data->get_text_value(element_handle, name, &string))"
      "            if (!found && (use_string_id || use_string_list) && !use_text && data->get_text_value(element_handle, name, &string)) {\n                source_data.type = 2;\n                source_data.source_id = name;\n                source_data.string_id = element_handle;\n                this->set_text_internal(string.get_string(), &source_data, force);\n                found = true;\n            }")
  else()
    return()
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${original}")
  set(file "${CMAKE_BINARY_DIR}/bot-sources/${unit}")
  get_filename_component(dir "${file}" DIRECTORY)
  file(MAKE_DIRECTORY "${dir}")
  file(WRITE "${file}.in" "#line 1 \"${original}\"\n#if !defined(_XBOX) || defined(__clang__)\n#include \"${HALO3_PORT}/sdk/bots/session.h\"\n#endif\n${body}")
  configure_file("${file}.in" "${file}" COPYONLY)
  set(${out} "${file}" PARENT_SCOPE)
endfunction()
