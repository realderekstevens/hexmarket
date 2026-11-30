/* player.h - the player's caravan. */
#ifndef PLAYER_H
#define PLAYER_H

#include "goods.h"

typedef struct Player {
    Inventory inv;          /* goods and coins */
    int day;
    int tile;               /* where the caravan is */
} Player;

#endif
