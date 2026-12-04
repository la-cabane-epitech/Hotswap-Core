/* Edit this file while the demo is running, then save. */
#include "game.h"

#include <stdio.h>

#include "config.h"
#include "state.h"

static const char* message(void) { return "Bonjour v3"; }

static int points(void) { return 1; }

void game_tick(void) {
  g_state.frame++;
  g_state.score += points();
  printf("[frame %3d] score=%4d  %s (%s)\n", g_state.frame, g_state.score,
         message(), DEMO_LEVEL);
  fflush(stdout);
}
