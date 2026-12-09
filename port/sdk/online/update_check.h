// port/sdk/online: one-shot release update check triggered only on arriving at the Main Menu or a Pregame Lobby.
// No background polling: a single worker thread performs one HTTP/HTTPS request per menu/lobby arrival (initial boot
// or returning from a match) and posts a GUIDE_TOAST_UPDATE banner when a newer release tag is published.
#ifndef PORT_ONLINE_UPDATE_CHECK_H
#define PORT_ONLINE_UPDATE_CHECK_H

#include "../runtime/port_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

// Called from UI update (invite_lobby.cpp):
//   in_menu_or_lobby: 1 while on Main Menu or Pregame Lobby, 0 otherwise.
//   in_game:          1 while in gameplay (re-arms the check for the next return to Main Menu / Lobby).
//   ready_to_show:    1 once intro video/fade-in have cleared so a toast will be visible on screen.
// Never blocks and never polls: initial arrival checks once; leaving for gameplay re-arms for return.
PORT_MS_ABI void port_update_check_on_menu_state(int in_menu_or_lobby, int in_game, int ready_to_show);

// Helpers exposed for unit testing (port/tests/unit/test_update_check.c).
int port_update_version_is_newer(const char *current, const char *latest);
int port_update_parse_tag_from_response(const char *raw, unsigned int len, char *tag_out, unsigned int tag_cap);
int port_update_parse_url(const char *url, int *use_tls, char *host, unsigned int host_cap, unsigned short *port,
    char *path, unsigned int path_cap);
void port_update_check_reset_for_test(void);
int port_update_check_is_in_flight(void);

#ifdef __cplusplus
}
#endif

#endif
