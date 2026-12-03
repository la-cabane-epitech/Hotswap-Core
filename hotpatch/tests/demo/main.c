/* Target program: it knows nothing about Hotswap. No include, no call. */
#include <unistd.h>

#include "game.h"

int main(void) {
  for (;;) {
    game_tick();
    usleep(200 * 1000);
  }
}
