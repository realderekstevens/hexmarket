/* ride.c - gas, pushing, iodine and pumps (see ride.h). */
#include "ride.h"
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

float ride_gas(const World *w, Terrain t)
{
    return ride_gas_km(t) * world_tile_km(w);
}

void ride_fit_pack(const World *w, Player *p)
{
    if (!world_is_wasteland(w)) { p->inv.pack = NULL; return; }
    p->pack.binCount = 1;
    p->pack.bins[0].w = RIDE_PACK_W;
    p->pack.bins[0].h = RIDE_PACK_H;
    p->inv.pack = &p->pack;
    pack_sync(&p->pack, &p->inv);
}

RideState ride_state(const Player *p)
{
    return (RideState){ p->fuel, p->inv.count[GOOD_GASOLINE], p->inv.count[GOOD_DIRT_BIKE] > 0, false };
}

float ride_step(const World *w, RideState *s, int tile)
{
    float days = travel_tile_step(w, tile), need = ride_gas(w, w->terrain[tile]);
    s->pushing = true;
    if (!s->bike) return days * RIDE_WALK;
    if (s->fuel < need && s->cans > 0) { s->cans--; s->fuel += RIDE_CAN; }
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
        } else out.gas += ride_gas(w, w->terrain[t]);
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
    float room = fmaxf(0, RIDE_TANK - p->fuel);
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
    p->fuel = fminf(RIDE_TANK, p->fuel + gallons);
    return true;
}
