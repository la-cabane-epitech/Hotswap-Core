#ifndef DEMO_STATE_H
#define DEMO_STATE_H

/* Program state: lives in its own TU, so it survives reloads of game.c. */
struct game_state {
    int frame;
    int score;
};

extern struct game_state g_state;

#endif
