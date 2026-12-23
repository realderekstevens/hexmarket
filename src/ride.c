/* ride.c - gas, pushing, iodine and pumps (see ride.h). */
#include "ride.h"
#include "fleet.h"
#include "npc.h"

#include <math.h>
#include <stddef.h>

float ride_gas_km(Terrain t)
{
    switch (t) {
    case TERRAIN_HIGHWAY:   return 0.0120f;  /* 83 km to the gallon */
    case TERRAIN_DIRT_ROAD: return 0.0145f;
    case TERRAIN_RUINS:     return 0.0160f;
    case TERRAIN_HOT_ZONE:  return 0.0174f;
    case TERRAIN_HEATH:
    case TERRAIN_SCORCHED:  return 0.0196f;
    case TERRAIN_DESERT:    return 0.0210f;
    case TERRAIN_FOREST:    return 0.0218f;
    case TERRAIN_HILLS:     return 0.0232f;
    case TERRAIN_MARSH:     return 0.0290f;
    case TERRAIN_MOUNTAINS: return 0.0319f;
    default:                return 0.0181f;  /* plains and the like */
    }
}

bool ride_road(Terrain t) { return t == TERRAIN_HIGHWAY || t == TERRAIN_DIRT_ROAD; }

float ride_gas(const World *w, Terrain t)
{
    return ride_gas_km(t) * world_tile_km(w);
}

RideState ride_state(const Player *p)
{
    return (RideState){ .fuel = p->fuel, .cans = p->inv.count[GOOD_GASOLINE], .bike = fleet_rolling(p) > 0,
                        .gas = fleet_gas(p), .road = fleet_days(p, true), .rough = fleet_days(p, false) };
}

float ride_step(const World *w, RideState *s, int tile)
{
    Terrain t = w->terrain[tile];
    float days = travel_tile_step(w, tile), need = ride_gas(w, t) * s->gas;
    s->pushing = true;
    if (!s->bike) return days * RIDE_WALK;
    days *= ride_road(t) ? s->road : s->rough;
    while (s->fuel < need && s->cans > 0) { s->cans--; s->fuel += RIDE_CAN; }
    if (s->fuel < need) { s->fuel = 0; return days * RIDE_PUSH; }   /* the last drop goes */
    s->fuel -= need;
    s->pushing = false;
    return days;
}

RidePlan ride_plan(const World *w, const Player *p, const Route *r)
{
    RidePlan out = { .pushFrom = -1 };
    RideState s = ride_state(p);
    int cans = s.cans;
    /* Already in the green: getting out of it is free. */
    bool leaving = r->count > 0 && w->terrain[r->tiles[0]] == TERRAIN_HOT_ZONE;
    for (int i = 1; i < r->count; i++) {
        int t = r->tiles[i];
        out.days += ride_step(w, &s, t);
        if (s.pushing) {
            if (out.pushFrom < 0) out.pushFrom = i;
            out.pushed++;
        } else out.gas += ride_gas(w, w->terrain[t]) * s.gas;
        bool hot = w->terrain[t] == TERRAIN_HOT_ZONE;
        if (!hot) leaving = false;
        else if (!leaving) out.hot++;
    }
    /* Stopping in there: enough to come out again too. */
    if (r->count > 1 && w->terrain[r->tiles[r->count - 1]] == TERRAIN_HOT_ZONE) out.hot *= 2;
    out.cans = cans - s.cans;
    float mi = world_tile_km(w) / KM_PER_MILE;
    out.miles = (r->count > 0 ? r->count - 1 : 0) * mi;
    out.pushMiles = out.pushed * mi;
    out.hotMiles = out.hot * mi;
    out.iodine = (int)ceilf(out.hot * world_tile_km(w) / RIDE_DOSE_KM - 0.01f);
    return out;
}

int ride_pump_price(const World *w, int city)
{
    const City *c = &w->cities[city];
    int sum = 0;
    for (int i = 0; i < c->npcCount; i++) sum += npc_sell_price(w, &w->npcs[c->firstNpc + i], GOOD_GASOLINE);
    int d = c->npcCount ? (sum + c->npcCount / 2) / c->npcCount : GOODS[GOOD_GASOLINE].value;
    return d > 1 ? d : 1;
}

int ride_fill_cost(const World *w, const Player *p, int city, float *gallons)
{
    int price = ride_pump_price(w, city), purse = inv_purse(&p->inv);
    float room = fmaxf(0, fleet_tank(p) - p->fuel);
    int cost = room < 0.05f ? 0 : (int)ceilf(room * (float)price - 0.001f);
    if (cost > purse) { cost = purse; room = (float)purse / (float)price; }
    if (gallons) *gallons = cost > 0 ? room : 0;
    return cost;
}

bool ride_fill(const World *w, Player *p, int city)
{
    float gallons;
    int cost = ride_fill_cost(w, p, city, &gallons);
    if (cost <= 0 || !inv_pay(&p->inv, cost)) return false;
    p->fuel = fminf(fleet_tank(p), p->fuel + gallons);
    return true;
}
