/* fleet.c - vehicles, parts, wear, dealers and mechanics (see fleet.h). */
#include "fleet.h"
#include "base.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

const ModelDef MODELS[VEH_MODELS] = {
    /*                 name                          kind                    maker            price  tank  gas   road  rough  carry   w   h  up scale tires truck */
    [VEH_XR400]    = { "Honda XR400",                "Dirt bike",            MAKER_HONDA,      450,   5, 1.0f, 1.00f, 1.00f,    60,  6,  5, 1, 1.0f,  2, false },
    [VEH_GOLDWING] = { "Honda Gold Wing",            "Bike and sidecar",     MAKER_HONDA,     1700,   9, 1.4f, 0.92f, 1.45f,   180,  8,  6, 1, 1.4f,  3, false },
    [VEH_BAJA]     = { "Subaru Baja",                "Small pickup",         MAKER_SUBARU,    4800,  17, 2.1f, 0.88f, 1.12f,   600, 12,  7, 2, 2.0f,  4, true },
    [VEH_F150]     = { "Ford F-150",                 "Pickup",               MAKER_FORD,      8500,  26, 3.0f, 0.88f, 1.08f,  1400, 14, 10, 3, 2.5f,  4, true },
    [VEH_KODIAK]   = { "Chevrolet Kodiak",           "Box truck",            MAKER_CHEVROLET, 19000, 45, 5.0f, 0.98f, 1.70f,  5000, 18, 12, 5, 4.0f,  6, true },
    [VEH_LTL9000]  = { "Ford LTL 9000",              "Semi and trailer",     MAKER_FORD,     44000, 150, 9.0f, 1.00f, 2.60f, 16000, 24, 14, 9, 7.0f, 10, true },
};

const PartDef PARTS[PART_SLOTS] = {
    [PART_ENGINE]       = { "Engine",       150, 16000, -1 },
    [PART_CARBURETOR]   = { "Carburetor",    75,  8000, GOOD_CARBURETOR },
    [PART_PLUGS]        = { "Spark plugs",   24,  5000, GOOD_SPARK_PLUGS },
    [PART_BATTERY]      = { "Battery",       18,  7000, GOOD_BATTERY },
    [PART_ALTERNATOR]   = { "Alternator",   105, 11000, GOOD_ALTERNATOR },
    [PART_RADIATOR]     = { "Radiator",      85,  9000, GOOD_RADIATOR },
    [PART_TRANSMISSION] = { "Transmission", 110, 13000, -1 },
    [PART_BRAKES]       = { "Brakes",        30,  6000, -1 },
    [PART_SUSPENSION]   = { "Suspension",    55,  8000, -1 },
    [PART_TIRES]        = { "Tires",         95,  5500, GOOD_TIRES },
};

const char *maker_name(int m)
{
    static const char *NAMES[MAKER_COUNT] = { "Honda", "Subaru", "Ford", "Chevrolet", "Toyota", "Dodge" };
    return m >= 0 && m < MAKER_COUNT ? NAMES[m] : "Unknown";
}

static uint32_t mix(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
static uint32_t next(uint32_t *s) { *s += 0x9E3779B9u; return mix(*s); }
static float unit(uint32_t *s) { return (float)(next(s) & 0xFFFFFF) / 16777216.0f; }

/* ------------------------------------------------------------ one vehicle */

Vehicle vehicle_new(VehicleModel m)
{
    Vehicle v = { .model = (uint8_t)m };
    for (int i = 0; i < PART_SLOTS; i++) { v.maker[i] = (uint8_t)MODELS[m].maker; v.cond[i] = 100; }
    return v;
}

Vehicle vehicle_used(VehicleModel m, uint32_t seed, float quality)
{
    Vehicle v = vehicle_new(m);
    uint32_t r = mix(seed ^ 0xF1EE7u);
    for (int i = 0; i < PART_SLOTS; i++) {
        if (unit(&r) > 0.45f + 0.5f * quality) v.maker[i] = (uint8_t)(next(&r) % MAKER_COUNT);
        v.cond[i] = fminf(100, 30 + 55 * quality + 30 * unit(&r) - 10);
    }
    return v;
}

int vehicle_matching(const Vehicle *v)
{
    int n = 0;
    for (int i = 0; i < PART_SLOTS; i++) n += v->maker[i] == MODELS[v->model].maker;
    return n;
}

int vehicle_broken(const Vehicle *v)
{
    int n = 0;
    for (int i = 0; i < PART_SLOTS; i++) n += v->cond[i] <= 0;
    return n;
}

float vehicle_condition(const Vehicle *v)
{
    float s = 0;
    for (int i = 0; i < PART_SLOTS; i++) s += v->cond[i];
    return s / (100.0f * PART_SLOTS);
}

float vehicle_performance(const Vehicle *v)
{
    float p = (1.0f - 0.02f * (float)(PART_SLOTS - vehicle_matching(v))) * (0.75f + 0.25f * vehicle_condition(v));
    int broken = vehicle_broken(v);
    if (broken) p *= 0.65f * powf(0.85f, (float)(broken - 1));
    return fmaxf(0.3f, p);
}

int vehicle_value(const Vehicle *v)
{
    return (int)lroundf((float)MODELS[v->model].price * (0.35f + 0.65f * vehicle_condition(v)) * (0.85f + 0.015f * (float)vehicle_matching(v)));
}

/* ------------------------------------------------------------ all together */

int fleet_lead(const Player *p)
{
    int first = -1;
    for (int i = 0; i < p->vehicleCount; i++) {
        if (p->vehicles[i].parked) continue;
        if (!p->vehicles[i].driver) return i;
        if (first < 0) first = i;
    }
    return first;
}

int fleet_rolling(const Player *p)
{
    int n = 0;
    for (int i = 0; i < p->vehicleCount; i++) n += !p->vehicles[i].parked;
    return n;
}
int fleet_parked(const Player *p) { return p->vehicleCount - fleet_rolling(p); }

bool fleet_truck(const Player *p)
{
    for (int i = 0; i < p->vehicleCount; i++) if (MODELS[p->vehicles[i].model].truck) return true;
    return false;
}

float fleet_tank(const Player *p)
{
    float t = 0;
    for (int i = 0; i < p->vehicleCount; i++) if (!p->vehicles[i].parked) t += MODELS[p->vehicles[i].model].tank;
    return t;
}

float fleet_gas(const Player *p)
{
    float g = 0;
    for (int i = 0; i < p->vehicleCount; i++) if (!p->vehicles[i].parked) g += MODELS[p->vehicles[i].model].gas / vehicle_performance(&p->vehicles[i]);
    return g;
}

float fleet_days(const Player *p, bool road)
{
    float worst = 0;
    for (int i = 0; i < p->vehicleCount; i++) {
        if (p->vehicles[i].parked) continue;
        const ModelDef *m = &MODELS[p->vehicles[i].model];
        worst = fmaxf(worst, (road ? m->road : m->rough) / vehicle_performance(&p->vehicles[i]));
    }
    return worst > 0 ? worst : 1;
}

int fleet_upkeep(const Player *p)
{
    int u = inv_upkeep_per_day(&p->inv);
    for (int i = 0; i < p->vehicleCount; i++)
        if (!p->vehicles[i].parked) u += MODELS[p->vehicles[i].model].upkeep + (p->vehicles[i].driver ? DRIVER_WAGE : 0);
    return u;
}

/* The load limit and the grids, lead vehicle's first. */
static void fit_room(Player *p)
{
    int carry = BASE_CARRY, lead = fleet_lead(p);
    p->pack.binCount = 0;
    for (int k = -1; k < p->vehicleCount; k++) {
        int i = k < 0 ? lead : k;
        if (i < 0 || (k >= 0 && k == lead) || p->vehicles[i].parked || p->pack.binCount >= PACK_MAX_BINS) continue;
        const ModelDef *m = &MODELS[p->vehicles[i].model];
        carry += m->carry;
        p->pack.bins[p->pack.binCount].w = (int8_t)m->w;
        p->pack.bins[p->pack.binCount++].h = (int8_t)m->h;
    }
    if (!p->pack.binCount) { p->pack.binCount = 1; p->pack.bins[0].w = 4; p->pack.bins[0].h = 3; }   /* on foot */
    p->inv.fixedCapacity = carry;
    p->inv.pack = &p->pack;
}

void fleet_fit(const World *w, Player *p)
{
    if (!world_is_wasteland(w)) { p->inv.pack = NULL; p->inv.fixedCapacity = 0; return; }
    while (p->inv.count[GOOD_DIRT_BIKE] > 0) {      /* saves from when the bike was a good */
        p->inv.count[GOOD_DIRT_BIKE]--;
        if (!fleet_rolling(p)) fleet_add(p, vehicle_used(VEH_XR400, w->seed, 0.7f));
        else inv_receive(&p->inv, GOODS[GOOD_DIRT_BIKE].value, GOOD_SILVER_DOLLAR);
    }
    fit_room(p);
    pack_sync(&p->pack, &p->inv);
}

bool fleet_load_fits(const Player *then)
{
    static Player t;
    t = *then;
    fit_room(&t);
    return inv_fits(&t.inv);
}

int fleet_wear(Player *p, float km, bool road, int *which)
{
    int news = -1;
    for (int i = 0; i < p->vehicleCount; i++) {
        Vehicle *v = &p->vehicles[i];
        if (v->parked) continue;
        for (int s = 0; s < PART_SLOTS; s++) {
            float rough = road ? 1.0f : s == PART_TIRES || s == PART_SUSPENSION ? 2.0f : 1.4f;
            float was = v->cond[s];
            v->cond[s] = fmaxf(0, was - 100.0f * km * rough / PARTS[s].life);
            if ((was >= PART_WORN && v->cond[s] < PART_WORN) || (was > 0 && v->cond[s] <= 0)) { news = s; if (which) *which = i; }
        }
    }
    return news;
}

int fleet_add(Player *p, Vehicle v)
{
    if (p->vehicleCount >= MAX_VEHICLES) return -1;
    p->vehicles[p->vehicleCount] = v;
    return p->vehicleCount++;
}

/* What's in the tanks is shared on the road; a vehicle that parks keeps its share. */
static void park(Player *p, int i)
{
    float all = fleet_tank(p), share = all > 0 ? p->fuel * MODELS[p->vehicles[i].model].tank / all : 0;
    p->vehicles[i].fuel = share;
    p->fuel -= share;
    p->vehicles[i].parked = true;
    p->vehicles[i].driver = false;
}
static void unpark(Player *p, int i)
{
    p->vehicles[i].parked = false;
    p->fuel += p->vehicles[i].fuel;
    p->vehicles[i].fuel = 0;
}

bool fleet_swap(const World *w, Player *p, int i)
{
    if (!base_here(w, p) || i < 0 || i >= p->vehicleCount || !p->vehicles[i].parked) return false;
    int lead = fleet_lead(p);
    static Player t;
    t = *p;
    if (lead >= 0) park(&t, lead);
    unpark(&t, i);
    if (fleet_parked(&t) > BASES[p->base.level].spaces || !fleet_load_fits(&t)) return false;
    *p = t;
    fleet_fit(w, p);
    return true;
}

bool fleet_bring(const World *w, Player *p, int i)
{
    if (!base_here(w, p) || i < 0 || i >= p->vehicleCount || !p->vehicles[i].parked || fleet_rolling(p) >= MAX_CONVOY) return false;
    p->vehicles[i].driver = fleet_lead(p) >= 0;
    unpark(p, i);
    fleet_fit(w, p);
    return true;
}

/* Somebody of the road party is always you. */
static void take_seat(Player *p)
{
    int lead = fleet_lead(p);
    if (lead >= 0) p->vehicles[lead].driver = false;
}

bool fleet_park(const World *w, Player *p, int i)
{
    if (!base_here(w, p) || i < 0 || i >= p->vehicleCount || p->vehicles[i].parked || fleet_rolling(p) < 2 ||
        fleet_parked(p) >= BASES[p->base.level].spaces) return false;
    static Player t;
    t = *p;
    park(&t, i);
    if (!fleet_load_fits(&t)) return false;
    *p = t;
    take_seat(p);
    fleet_fit(w, p);
    return true;
}

static void drop(Player *p, int i)
{
    for (int k = i; k + 1 < p->vehicleCount; k++) p->vehicles[k] = p->vehicles[k + 1];
    p->vehicleCount--;
}

bool fleet_can_sell(const World *w, const Player *p, int i)
{
    int city = p->tile >= 0 ? w->city[p->tile] : -1;
    if (!dealer_here(w, city) || i < 0 || i >= p->vehicleCount) return false;
    if (p->vehicles[i].parked) return base_here(w, p);
    if (fleet_rolling(p) < 2) return false;
    static Player t;
    t = *p;
    drop(&t, i);
    return fleet_load_fits(&t);
}

bool fleet_sell(const World *w, Player *p, int i)
{
    if (!fleet_can_sell(w, p, i)) return false;
    inv_receive(&p->inv, dealer_trade_in(&p->vehicles[i]), GOOD_SILVER_DOLLAR);
    drop(p, i);
    take_seat(p);
    p->fuel = fminf(p->fuel, fleet_tank(p));
    fleet_fit(w, p);
    return true;
}

void fleet_take_wheel(const World *w, Player *p, int i)
{
    int lead = fleet_lead(p);
    if (i < 0 || i >= p->vehicleCount || p->vehicles[i].parked || i == lead) return;
    if (lead >= 0) p->vehicles[lead].driver = true;
    p->vehicles[i].driver = false;
    fleet_fit(w, p);
}

/* ------------------------------------------------------------ dealers */

bool dealer_here(const World *w, int city) { return world_is_wasteland(w) && city >= 0 && w->cities[city].capital; }

int dealer_lot(const World *w, int city, int day, Vehicle out[DEALER_LOT])
{
    if (!dealer_here(w, city)) return 0;
    uint32_t r = mix(w->seed ^ (uint32_t)city * 7919u ^ (uint32_t)(day / 14) * 104729u);
    /* Something small, something middling, something big: so there's always a next step. */
    int model[DEALER_LOT] = { (int)(next(&r) % 2), VEH_BAJA + (int)(next(&r) % 2), VEH_KODIAK + (int)(next(&r) % 2) };
    for (int i = 0; i < DEALER_LOT; i++) { uint32_t s = next(&r); out[i] = vehicle_used((VehicleModel)model[i], s, 0.3f + 0.7f * unit(&r)); }
    return DEALER_LOT;
}

int dealer_price(const Vehicle *v) { return vehicle_value(v); }
int dealer_trade_in(const Vehicle *v) { return (int)lroundf(0.6f * (float)vehicle_value(v)); }

const char *dealer_problem(const World *w, const Player *p, const Vehicle *v, BuyHow how)
{
    int lead = fleet_lead(p), cost = dealer_price(v);
    static Player t;
    t = *p;
    if (how == BUY_TRADE_IN) {
        if (lead < 0) return NULL;
        cost -= dealer_trade_in(&p->vehicles[lead]);
        t.vehicles[lead] = *v;
        t.vehicles[lead].driver = false;
        if (!fleet_load_fits(&t)) return "Your load won't fit in it";
    } else if (how == BUY_DRIVER) {
        if (fleet_rolling(p) >= MAX_CONVOY) return "Your convoy's long enough";
        if (p->vehicleCount >= MAX_VEHICLES) return "You own enough";
    } else {
        if (!base_here(w, p) || !p->base.level) return "Nowhere to park it";
        if (fleet_parked(p) >= BASES[p->base.level].spaces) return "Your place is full";
        if (p->vehicleCount >= MAX_VEHICLES) return "You own enough";
    }
    return inv_purse(&p->inv) < cost ? "Can't afford it" : NULL;
}

bool dealer_buy(const World *w, Player *p, const Vehicle *v, BuyHow how)
{
    if (dealer_problem(w, p, v, how)) return false;
    int lead = fleet_lead(p), cost = dealer_price(v);
    Vehicle bought = *v;
    if (how == BUY_TRADE_IN && lead >= 0) {
        cost -= dealer_trade_in(&p->vehicles[lead]);
        p->vehicles[lead] = bought;     /* the gas is drained across, as far as it goes in */
        p->fuel = fminf(p->fuel, fleet_tank(p));
    } else {
        bought.parked = how == BUY_PARK;
        bought.driver = how == BUY_DRIVER && lead >= 0;
        fleet_add(p, bought);
    }
    if (cost > 0 && !inv_pay(&p->inv, cost)) return false;
    if (cost < 0) inv_receive(&p->inv, -cost, GOOD_SILVER_DOLLAR);
    fleet_fit(w, p);
    return true;
}

/* ------------------------------------------------------------ parts */

void mechanic_makers(const World *w, int city, int out[2])
{
    uint32_t r = mix(w->seed ^ (uint32_t)city * 31337u);
    out[0] = city % MAKER_COUNT;    /* each maker has its towns */
    out[1] = (out[0] + 1 + (int)(next(&r) % (MAKER_COUNT - 1))) % MAKER_COUNT;
}

int part_price(const Vehicle *v, int slot) { return (int)lroundf((float)PARTS[slot].price * MODELS[v->model].scale); }

bool mechanic_fit(Player *p, int i, int slot, int maker)
{
    if (i < 0 || i >= p->vehicleCount || slot < 0 || slot >= PART_SLOTS || !inv_pay(&p->inv, part_price(&p->vehicles[i], slot))) return false;
    p->vehicles[i].maker[slot] = (uint8_t)maker;
    p->vehicles[i].cond[slot] = 100;
    return true;
}

int part_units(const Vehicle *v, int slot)
{
    const ModelDef *m = &MODELS[v->model];
    if (slot == PART_TIRES) return m->tires;
    if (slot == PART_PLUGS) return m->scale < 1.2f ? 1 : m->scale < 2 ? 2 : m->scale < 3 ? 4 : 8;
    return m->scale < 4 ? 1 : 2;
}

bool part_fit_own(Player *p, int i, int slot)
{
    if (i < 0 || i >= p->vehicleCount || slot < 0 || slot >= PART_SLOTS || PARTS[slot].good < 0) return false;
    Vehicle *v = &p->vehicles[i];
    int g = PARTS[slot].good, need = part_units(v, slot), tier = -1;
    if (p->inv.count[g] < need) return false;
    if (good_is_coin(g)) { p->inv.count[g] -= need; tier = TIER_COMMON; }
    else for (int left = need, t = TIER_COUNT - 1; t >= 0 && left > 0; t--) {     /* your finest; as good as the worst of them */
        int k = inv_tier(&p->inv, g, t);
        if (k > left) k = left;
        if (k <= 0) continue;
        inv_take_tier(&p->inv, g, t, k);
        left -= k;
        tier = t;
    }
    static const float COND[TIER_COUNT] = { 75, 85, 95, 100, 100 };
    uint32_t r = mix((uint32_t)p->day * 40503u ^ (uint32_t)slot * 977u ^ (uint32_t)(p->vehicles[i].cond[slot] * 1000.0f) ^ (uint32_t)inv_purse(&p->inv) * 31u);
    bool own = tier >= TIER_LEGENDARY || unit(&r) < 0.4f;
    v->maker[slot] = (uint8_t)(own ? (uint32_t)MODELS[v->model].maker : next(&r) % MAKER_COUNT);
    v->cond[slot] = COND[tier < 0 ? 0 : tier];
    return true;
}

int patch_tape(const Vehicle *v) { return MODELS[v->model].truck ? 2 : 1; }

bool part_patch(Player *p, int i, int slot)
{
    if (i < 0 || i >= p->vehicleCount || slot < 0 || slot >= PART_SLOTS) return false;
    Vehicle *v = &p->vehicles[i];
    if (v->cond[slot] >= PART_WORN || p->inv.count[GOOD_DUCT_TAPE] < patch_tape(v)) return false;
    inv_take_any(&p->inv, GOOD_DUCT_TAPE, patch_tape(v), NULL);
    v->cond[slot] = PART_PATCHED;
    return true;
}
