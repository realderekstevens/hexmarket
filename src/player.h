/* player.h - the player's caravan and ships. */
#ifndef PLAYER_H
#define PLAYER_H

#include <stdint.h>
#include "goods.h"

#define MAX_SHIPS 4

/* A ship you own. It waits in port where you left it, with its own hold,
 * and its crew earns wages every day. */
typedef struct Ship {
    int type;               /* VesselType */
    int name;               /* index into SHIP_NAMES */
    int tile;               /* the port it lies in */
    int paidDay;            /* crew paid up to (not including) this day */
    Inventory hold;
} Ship;

typedef struct Player {
    Inventory inv;          /* goods and coins */
    int day;
    int tile;               /* where the caravan is */
    Ship ships[MAX_SHIPS];
    int shipCount;
} Player;

#endif
