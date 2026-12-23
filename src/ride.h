/* ride.h - riding the wasteland: gas by the hex, pushing the bike when it
 * runs dry, iodine for the hot zones, and the pumps.
 *
 * Nothing here can strand you: with no gas you push, with no bike you walk,
 * and a rider with no money is let through. It only takes longer. */
#ifndef RIDE_H
#define RIDE_H

#include <stdbool.h>
#include "player.h"
#include "travel.h"
#include "world.h"

#define RIDE_TANK 5.0f          /* gallons in the dirt bike: three in its own tank, two in the one strapped to its side */
#define RIDE_CAN 1.0f           /* gallons in one GOOD_GASOLINE; poured in as the tank runs dry */
#define RIDE_PUSH 4.0f          /* pushing the bike takes this many times as long */
#define RIDE_WALK 3.0f          /* and walking without one, this many */
#define RIDE_DOSE_KM 41.4f      /* hot ground one box of iodine pills is good for */
#define KM_PER_MILE 1.609f

/* Gallons to cross a kilometre of this terrain, and one of this world's hexes. */
float ride_gas_km(Terrain t);
bool  ride_road(Terrain t);
float ride_gas(const World *w, Terrain t);

/* What the going depends on, stepped hex by hex. */
typedef struct RideState {
    float fuel;
    int cans;
    bool bike;              /* something to drive, whatever it is */
    float gas, road, rough; /* burn and days against the dirt bike's (fleet.h) */
    bool pushing;           /* the last hex was pushed (or walked) */
} RideState;
RideState ride_state(const Player *p);
/* Enter a tile: burns gas, pours in cans, and returns the days it took. */
float ride_step(const World *w, RideState *s, int tile);

typedef struct RidePlan {
    float days, gas;
    int cans;               /* poured in on the way */
    int pushFrom;           /* route index of the first hex pushed or walked, -1 = rides all the way */
    int pushed;             /* hexes pushed or walked */
    float miles, pushMiles, hotMiles;
    int hot;                /* hot hexes that need iodine */
    int iodine;             /* boxes to take for them */
} RidePlan;
RidePlan ride_plan(const World *w, const Player *p, const Route *r);

/* Gas at a town's pump: d per gallon, what its traders ask for a can. */
int  ride_pump_price(const World *w, int city);
/* What filling the tank costs, or as much as the purse allows. */
int  ride_fill_cost(const World *w, const Player *p, int city, float *gallons);
bool ride_fill(const World *w, Player *p, int city);

#endif
