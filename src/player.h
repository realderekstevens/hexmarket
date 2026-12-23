/* player.h - the player's caravan and ships. */
#ifndef PLAYER_H
#define PLAYER_H

#include <stdint.h>
#include "goods.h"
#include "pack.h"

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

/* The collection: when and where you first held each good at each tier
 * (day 0 = not yet). See collection.h. */
typedef struct Found { int32_t day; int16_t city; } Found;

/* What you know of a scavenging site (scavenge.h). */
#define MAX_SITES 320
typedef struct SiteState { uint8_t seen, used; int32_t day; } SiteState;   /* searches used, and the day of the last */

/* Your place in Austin (base.h). */
typedef struct Base { int level; Inventory store; } Base;

typedef struct Player {
    Inventory inv;          /* goods and coins */
    int day;
    int tile;               /* where the caravan is */
    float fuel;             /* the wasteland: gallons in the bike's tank (ride.h) */
    Ship ships[MAX_SHIPS];
    int shipCount;
    Found found[GOOD_COUNT][TIER_COUNT];
    SiteState sites[MAX_SITES];
    Pack pack;              /* the wasteland: how the goods are stowed (inv.pack points here) */
    Base base;
} Player;

#endif
