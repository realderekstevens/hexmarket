/* player.h - the player's caravan and ships. */
#ifndef PLAYER_H
#define PLAYER_H

#include <stdbool.h>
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
#define MAX_SITES 640
typedef struct SiteState { uint8_t seen, used; int32_t day; } SiteState;   /* searches used, and the day of the last */

/* Your place in Austin (base.h). */
typedef struct Base { int level; Inventory store; } Base;

/* A vehicle of the wasteland's: a model and its ten parts (fleet.h). */
#define VEHICLE_PARTS 10
#define MAX_VEHICLES 7
#define MAX_CONVOY 4        /* on the road at once */
#define DRIVER_WAGE 8       /* d a day */
typedef struct Vehicle {
    uint8_t model;
    bool parked;            /* at your place in Austin; else on the road with you */
    bool driver;            /* a hired hand drives it */
    uint8_t maker[VEHICLE_PARTS];
    float cond[VEHICLE_PARTS];  /* 100 new .. 0 broken */
    float fuel;             /* gallons left in it while it's parked */
} Vehicle;

typedef struct Player {
    Inventory inv;          /* goods and coins */
    int day;
    int tile;               /* where the caravan is */
    float fuel;             /* the wasteland: gallons in the tanks of all you're driving (fleet.h) */
    Ship ships[MAX_SHIPS];
    int shipCount;
    Found found[GOOD_COUNT][TIER_COUNT];
    SiteState sites[MAX_SITES];
    Pack pack;              /* the wasteland: how the goods are stowed (inv.pack points here) */
    Base base;
    Vehicle vehicles[MAX_VEHICLES];
    int vehicleCount;
} Player;

#endif
