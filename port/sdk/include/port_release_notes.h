// Single source of truth for the current PC release version and its launch MOTD popup card.
// Shown once per version on interactive main-menu launch (set HALO3_SHOW_UPDATE_TOAST=1 to preview again,
// or 0 to suppress).
#pragma once

#define PORT_RELEASE_VERSION "v0.11.0-beta.1"
#define PORT_RELEASE_MOTD_HEADER "HALO 3 UPDATED"
#define PORT_RELEASE_MOTD_SUBTITLE "TITLE UPDATE " PORT_RELEASE_VERSION

typedef struct {
    const char *heading;
    const char *detail;
} port_release_note_item;

static const port_release_note_item k_port_release_notes[] = {
    { "Custom Games Bots",
      "Add up to 15 AI bots from Game Options or the Active Roster, with 5 difficulty levels and team options." },
    { "Matchmaking Backfill",
      "Empty matchmaking slots now fill with bots after the search timer, with server-controlled difficulty mixes." },
    { "Vehicle & Platform AI",
      "Bots pilot and fight across all 24 multiplayer maps, including Warthog crews, Elephants, and Scarabs." },
};
