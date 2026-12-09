#pragma once
#if !defined(_XBOX) || defined(__clang__)
// Only main_game.cpp is compiled with this header. The adapter calls the
// original entry point with the final roster before game systems initialize.
#define game_initialize_for_new_map bot_initialize_for_new_map
#endif
