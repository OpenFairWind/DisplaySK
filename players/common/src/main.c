/* The Raspberry Pi players: SDL on the desktop, DRM/KMS or fbdev on the console. */
#include "player.h"

int main(int argc, char **argv)
{
    int rc = player_init(argc, argv);
    return rc >= 0 ? rc : player_run();
}
