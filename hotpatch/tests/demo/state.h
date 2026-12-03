#ifndef DEMO_STATE_H
#define DEMO_STATE_H

/* État du programme : vit dans sa propre TU, il survit donc aux rechargements de game.c. */
struct game_state {
    int frame;
    int score;
};

extern struct game_state g_state;

#endif
