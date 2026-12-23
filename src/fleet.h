/* fleet.h - what you drive: vehicles, the ten parts each is made of, how they
 * wear, and dealers and mechanics.
 *
 * Every part has a maker and a condition. Parts by the vehicle's own maker
 * work best together; mixed ones cost speed and gas, and so does wear. A part
 * that gives out only slows you down: nothing here strands you. */
#ifndef FLEET_H
#define FLEET_H

#include <stdbool.h>
#include "player.h"
#include "world.h"

typedef enum Maker { MAKER_HONDA, MAKER_SUBARU, MAKER_FORD, MAKER_CHEVROLET, MAKER_TOYOTA, MAKER_DODGE, MAKER_COUNT } Maker;
typedef enum PartSlot {
    PART_ENGINE, PART_CARBURETOR, PART_PLUGS, PART_BATTERY, PART_ALTERNATOR, PART_RADIATOR, PART_TRANSMISSION, PART_BRAKES,
    PART_SUSPENSION, PART_TIRES, PART_SLOTS
} PartSlot;
_Static_assert(PART_SLOTS == VEHICLE_PARTS, "player.h's part count");
typedef enum VehicleModel { VEH_XR400, VEH_GOLDWING, VEH_BAJA, VEH_F150, VEH_KODIAK, VEH_LTL9000, VEH_MODELS } VehicleModel;

typedef struct ModelDef {
    const char *name, *kind;    /* "Honda XR400", "dirt bike" */
    Maker maker;
    int price;
    float tank;             /* gallons */
    float gas;              /* burn against the dirt bike's */
    float road, rough;      /* days against the dirt bike's, on roads and off them */
    int carry;              /* pounds */
    int w, h;               /* squares */
    int upkeep;             /* d a day */
    float scale;            /* what its parts cost against the bike's */
    int tires;              /* how many it stands on */
    bool truck;             /* a cab: gets you out of Texas */
} ModelDef;
extern const ModelDef MODELS[VEH_MODELS];

typedef struct PartDef {
    const char *name;
    int price;              /* fitted by a mechanic, for the bike */
    float life;             /* km from new to nothing on roads */
    int good;               /* the good that is this part, -1 = only a mechanic has them */
} PartDef;
extern const PartDef PARTS[PART_SLOTS];

#define PART_WORN 25.0f     /* below this you hear about it */

const char *maker_name(int maker);

/* A vehicle all by its own maker and in perfect order; and one with a past
 * (quality 0..1), always the same for a seed. */
Vehicle vehicle_new(VehicleModel m);
Vehicle vehicle_used(VehicleModel m, uint32_t seed, float quality);
int   vehicle_matching(const Vehicle *v);       /* parts by its own maker */
int   vehicle_broken(const Vehicle *v);         /* parts at nothing */
float vehicle_condition(const Vehicle *v);      /* 0..1, the average */
float vehicle_performance(const Vehicle *v);    /* 0.3..1: divides speed, multiplies gas */
int   vehicle_value(const Vehicle *v);          /* d, by condition */

/* The road party: every vehicle not parked. */
int   fleet_lead(const Player *p);              /* the one you drive, -1 = on foot */
int   fleet_rolling(const Player *p);           /* how many are with you */
int   fleet_parked(const Player *p);
bool  fleet_truck(const Player *p);             /* one of yours is a truck */
float fleet_tank(const Player *p);              /* gallons, all together */
float fleet_gas(const Player *p);               /* burn against a perfect dirt bike */
float fleet_days(const Player *p, bool road);   /* the slowest one's days against it */
int   fleet_upkeep(const Player *p);            /* you, your vehicles and drivers, d a day */
/* Fits the pack and the load limit to the road party, turns a dirt bike from
 * an old save into a vehicle, and ties the inventory to the pack. */
void  fleet_fit(const World *w, Player *p);
/* Would what you carry fit if the vehicles were as in `then`? */
bool  fleet_load_fits(const Player *then);

/* A hex ridden: parts wear. Returns the slot of a part that just got worn or
 * just gave out (its vehicle in *which), else -1. */
int   fleet_wear(Player *p, float km, bool road, int *which);

/* Adds a vehicle to the road party (you drive it if you've none). */
int   fleet_add(Player *p, Vehicle v);
/* Swaps what you drive for vehicle i in the garage. Austin only. */
bool  fleet_swap(const World *w, Player *p, int i);

/* The convoy: others of yours come along with a hired driver each, for a wage a
 * day. From the garage; back into it; or sold at a dealer's. The last vehicle
 * you have on the road can't be parked or sold. */
bool  fleet_bring(const World *w, Player *p, int i);
bool  fleet_park(const World *w, Player *p, int i);
bool  fleet_can_sell(const World *w, const Player *p, int i);
bool  fleet_sell(const World *w, Player *p, int i);
/* Change seats: you drive i, and your vehicle gets its driver. */
void  fleet_take_wheel(const World *w, Player *p, int i);

/* The dealer at a faction's seat: three vehicles, others every two weeks. */
#define DEALER_LOT 3
bool  dealer_here(const World *w, int city);
int   dealer_lot(const World *w, int city, int day, Vehicle out[DEALER_LOT]);
int   dealer_price(const Vehicle *v);
int   dealer_trade_in(const Vehicle *v);        /* what yours brings */
typedef enum BuyHow { BUY_TRADE_IN, BUY_PARK, BUY_DRIVER } BuyHow;     /* ..., or hire someone to drive it behind you */
/* NULL if it goes, else why not. */
const char *dealer_problem(const World *w, const Player *p, const Vehicle *v, BuyHow how);
bool  dealer_buy(const World *w, Player *p, const Vehicle *v, BuyHow how);

/* The town's mechanic fits new parts of two makers. */
void  mechanic_makers(const World *w, int city, int out[2]);
int   part_price(const Vehicle *v, int slot);
bool  mechanic_fit(Player *p, int vehicle, int slot, int maker);
/* Fitting a part you carry (your finest): takes as many as it needs. Who made
 * it, you find out then. */
int   part_units(const Vehicle *v, int slot);
bool  part_fit_own(Player *p, int vehicle, int slot);
/* Tape: brings a worn part back to PATCHED for a roll or two. */
#define PART_PATCHED 40.0f
int   patch_tape(const Vehicle *v);
bool  part_patch(Player *p, int vehicle, int slot);

#endif
