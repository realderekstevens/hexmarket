/* vessel.h - ships you own: the cog and the river barge.
 *
 * A cog sails the sea and the coast with a large hold; a barge works the
 * rivers, lakes and coastal shallows with a small one. Both are bought at
 * shipyard towns, wait in port where you leave them, and pay their crew
 * every day. Rivers are lanes of tiles marked from the river data
 * (World.river). */
#ifndef VESSEL_H
#define VESSEL_H

#include <stdbool.h>
#include "world.h"
#include "player.h"
#include "travel.h"

typedef enum VesselType { VESSEL_COG, VESSEL_BARGE, VESSEL_COUNT } VesselType;

typedef struct VesselDef {
    const char *name;
    const char *about;
    int price;              /* pennies at a shipyard */
    int hold;               /* capacity, in the same units as goods' weight */
    int wage;               /* crew wages, pennies per day */
    int yard;               /* the YARD_ bit of shipyards that build it */
} VesselDef;

extern const VesselDef VESSELS[VESSEL_COUNT];

/* Rivers at least this big (World.river) carry barges. */
#define RIVER_NAVIGABLE 100
/* A cog sails up a river this many tiles from the sea (the estuary), about
 * 70 km on the Hanse map: far enough for Hamburg, not for Magdeburg. */
#define COG_RIVER_REACH 5

extern const char *const SHIP_NAMES[];
extern const int SHIP_NAME_COUNT;

/* Can this vessel sail into the tile? (The harbour approach to the start
 * and end of a voyage is open to it too; see vessel_find_route.) */
bool  vessel_can_enter(const World *w, VesselType v, int tile);
/* Days to sail into a tile, or < 0 if it can't. */
float vessel_step_days(const World *w, VesselType v, int tile);
/* A town is a port for this vessel if water it sails lies within two tiles
 * (the harbour approach: river mouth, channel or quay). */
bool  vessel_port_ok(const World *w, VesselType v, int city);
/* Cheapest voyage between two tiles (normally two port towns). Tiles within
 * two steps of either end can be crossed as harbour approach. */
bool  vessel_find_route(const World *w, VesselType v, int from, int to, Route *out);

/* Days to sail into one tile of a voyage's route: the vessel's own cost,
 * or the harbour approach (half a day per level-5 tile) where it couldn't
 * otherwise go. Summed over a route's tiles this gives Route.days. */
float voyage_step_days(const World *w, VesselType v, int tile);

typedef struct VoyageCost {
    float days;
    int wages;              /* the crew, for every day begun */
    int provisions;         /* you and your animals, as on land */
    int owed;               /* wages from before, paid when she sails */
} VoyageCost;
VoyageCost voyage_cost(const Player *p, int ship, const Route *r);

typedef enum SailCheck {
    SAIL_OK, SAIL_NO_SHIP, SAIL_NOT_HERE, SAIL_NO_COIN, SAIL_NO_ROUTE
} SailCheck;
/* Can the caravan board this ship and sail the route? The ship must lie
 * where the caravan is, and the purse cover the voyage and any wages owed. */
SailCheck voyage_check(const Player *p, int ship, const Route *r);
const char *voyage_check_text(SailCheck why);

/* Wages the crew is owed by `day`. */
int   ship_wages_owed(const Ship *s, int day);
/* Pay the crew from the purse for as many whole days as it covers; returns
 * the pennies paid. */
int   ship_pay_wages(Inventory *purse, Ship *s, int day);
/* Room left in the hold, and whether n more of a good fit. */
float ship_hold_space(const Ship *s);
bool  ship_can_load(const Ship *s, int good, int n);

typedef enum ShipBuy {
    BUY_OK, BUY_NO_YARD, BUY_NOT_PORT, BUY_NO_COIN, BUY_FLEET_FULL, BUY_NOT_HERE
} ShipBuy;
/* Why (or whether) the player can buy this vessel in this town now. */
ShipBuy ship_can_buy(const World *w, const Player *p, int city, VesselType v);
const char *ship_buy_text(ShipBuy why);
/* Buy: pays, and the new ship lies in the town's port with its wages paid
 * to today. Returns the ship's index, or -1. */
int   ship_buy(const World *w, Player *p, int city, VesselType v);
/* What a shipyard pays for your ship (a fraction of its price). */
int   ship_sale_price(const Ship *s);
/* Sell a ship lying where the caravan is, with an empty hold and its crew
 * paid. Returns the pennies received, or -1. */
int   ship_sell(Player *p, int index);
/* The ship's display name, e.g. "Marienknecht". */
const char *ship_name(const Ship *s);

#endif
