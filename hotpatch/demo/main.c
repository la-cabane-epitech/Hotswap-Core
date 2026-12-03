/* Programme cible : il ne connaît pas Hotswap. Aucun include, aucun appel. */
#include "game.h"

#include <unistd.h>

int main(void)
{
    for (;;) {
        game_tick();
        usleep(200 * 1000);
    }
}
