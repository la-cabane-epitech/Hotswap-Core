/* Modifiez ce fichier pendant que la démo tourne, puis sauvegardez. */
#include "game.h"
#include "state.h"

#include <stdio.h>

static const char *message(void)
{
    return "Bonjour v3";
}

static int points(void)
{
    return 1;
}

void game_tick(void)
{
    g_state.frame++;
    g_state.score += points();
    printf("[frame %3d] score=%4d  %s\n", g_state.frame, g_state.score, message());
    fflush(stdout);
}
