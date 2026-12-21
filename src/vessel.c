/* vessel.c - the cog and the barge: where they sail, wages, holds, buying. */
#include "vessel.h"
#include "raymath.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

const VesselDef VESSELS[VESSEL_COUNT] = {
    [VESSEL_COG]   = { "Cog", "A broad, high-sided sea ship with one square sail. Sea and coast; a big hold.",
                       2000, 1200, 8, YARD_COG },
    [VESSEL_BARGE] = { "River barge", "A flat-bottomed boat, rowed, sailed or towed. Rivers, lakes and the coastal shallows.",
                       400, 240, 2, YARD_BARGE },
};

/* Names of the period: saints, the Virgin, and the towns' own ships. */
const char *const SHIP_NAMES[] = {
    "Marienknecht", "Sankt Jürgen", "Katharina", "Christoffer", "Heilige Geist", "Gertrud",
    "Sankt Niklas", "Maria", "Barbara", "Peter", "Dorothea", "Sankt Olav",
};
const int SHIP_NAME_COUNT = (int)(sizeof SHIP_NAMES / sizeof SHIP_NAMES[0]);

static bool on_river(const World *w, int tile)
{
    return w->river && w->river[tile] >= RIVER_NAVIGABLE;
}

/* Days per level-5 tile (scaled by the world's tile size like caravans). */
static float base_days(const World *w, VesselType v, int tile)
{
    Terrain t = w->terrain[tile];
    if (v == VESSEL_COG) {
        /* Up the estuaries to the river ports: Hamburg, Bremen, Stettin, London. */
        if (on_river(w, tile) && w->estuary && w->estuary[tile] <= COG_RIVER_REACH) return 1.5f;
        switch (t) {
        case TERRAIN_SHALLOWS: return 1.0f;
        case TERRAIN_SEA:
        case TERRAIN_DEEP_SEA: return 0.9f;
        default:               return -1.0f;
        }
    }
    if (on_river(w, tile)) return 1.5f;
    if (t == TERRAIN_LAKE) return 1.2f;
    if (t == TERRAIN_SHALLOWS) return 1.5f;
    return -1.0f;
}

bool vessel_can_enter(const World *w, VesselType v, int tile)
{
    return tile >= 0 && tile < w->tileCount && base_days(w, v, tile) >= 0;
}

float vessel_step_days(const World *w, VesselType v, int tile)
{
    float d = base_days(w, v, tile);
    return d < 0 ? d : d * w->travelScale;
}

/* Tiles within PORT_REACH steps of a town's tile (itself included): the
 * harbour approach, by river mouth, channel or quay. Many towns sit a tile or
 * two from open water on these hexes (Lübeck up the Trave, London up the
 * Thames, Bruges behind the Zwin). Returns how many were written. */
#define PORT_REACH 2
#define APPROACH_MAX 64
static int approach_tiles(const World *w, int tile, int *out)
{
    int n = 0, start = 0;
    out[n++] = tile;
    for (int step = 0; step < PORT_REACH; step++) {
        int end = n;
        for (int i = start; i < end; i++) {
            const Tile *t = &w->tiles[out[i]];
            for (int k = 0; k < t->cornerCount; k++) {
                int nb = t->neighbors[k];
                bool seen = false;
                for (int j = 0; j < n && !seen; j++) seen = out[j] == nb;
                if (!seen && n < APPROACH_MAX) out[n++] = nb;
            }
        }
        start = end;
    }
    return n;
}

static bool in_list(const int *list, int n, int tile)
{
    for (int i = 0; i < n; i++) if (list[i] == tile) return true;
    return false;
}

bool vessel_port_ok(const World *w, VesselType v, int city)
{
    int near[APPROACH_MAX];
    int n = approach_tiles(w, w->cities[city].tile, near);
    for (int i = 0; i < n; i++) if (vessel_can_enter(w, v, near[i])) return true;
    return false;
}

/* Binary min-heap of (f, tile), as in travel.c. */
typedef struct { float f; int tile; } HeapItem;
typedef struct { HeapItem *items; int count; } Heap;

static void heap_push(Heap *h, float f, int tile)
{
    int i = h->count++;
    h->items[i] = (HeapItem){ f, tile };
    while (i > 0) {
        int p = (i - 1) / 2;
        if (h->items[p].f <= h->items[i].f) break;
        HeapItem t = h->items[p]; h->items[p] = h->items[i]; h->items[i] = t;
        i = p;
    }
}

static int heap_pop(Heap *h)
{
    int top = h->items[0].tile;
    h->items[0] = h->items[--h->count];
    int i = 0;
    for (;;) {
        int l = 2 * i + 1, r = l + 1, m = i;
        if (l < h->count && h->items[l].f < h->items[m].f) m = l;
        if (r < h->count && h->items[r].f < h->items[m].f) m = r;
        if (m == i) break;
        HeapItem t = h->items[m]; h->items[m] = h->items[i]; h->items[i] = t;
        i = m;
    }
    return top;
}

bool vessel_find_route(const World *w, VesselType v, int from, int to, Route *out)
{
    memset(out, 0, sizeof(*out));
    if (from < 0 || to < 0 || from >= w->tileCount || to >= w->tileCount) return false;
    if (from == to) {
        out->tiles = malloc(sizeof(int));
        out->tiles[0] = from;
        out->count = 1;
        return true;
    }
    int n = w->tileCount;
    float *g = malloc(sizeof(float) * n);
    int *prev = malloc(sizeof(int) * n);
    unsigned char *closed = calloc(n, 1);
    Heap heap = { malloc(sizeof(HeapItem) * n * MAX_TILE_CORNERS), 0 };
    for (int i = 0; i < n; i++) { g[i] = FLT_MAX; prev[i] = -1; }

    /* Heuristic: straight-line tiles remaining x the cheapest step. */
    float spacing = world_tile_spacing(w);
    float cheapest = (v == VESSEL_COG ? 0.9f : 1.2f) * w->travelScale * 0.95f;
    float portDays = 0.5f * w->travelScale;   /* a tile of harbour approach */
    int nearFrom[APPROACH_MAX], nearTo[APPROACH_MAX];
    int nFrom = approach_tiles(w, from, nearFrom), nTo = approach_tiles(w, to, nearTo);
    Vector3 goal = w->tiles[to].center;

    g[from] = 0;
    heap_push(&heap, 0, from);
    bool found = false;
    while (heap.count) {
        int cur = heap_pop(&heap);
        if (closed[cur]) continue;
        closed[cur] = 1;
        if (cur == to) { found = true; break; }
        const Tile *t = &w->tiles[cur];
        for (int k = 0; k < t->cornerCount; k++) {
            int nb = t->neighbors[k];
            if (nb == cur || closed[nb]) continue;
            float cost = vessel_step_days(w, v, nb);
            if (cost < 0 && (in_list(nearFrom, nFrom, nb) || in_list(nearTo, nTo, nb))) cost = portDays;   /* leaving or entering harbour */
            if (cost < 0) continue;
            float ng = g[cur] + cost;
            if (ng < g[nb]) {
                g[nb] = ng;
                prev[nb] = cur;
                heap_push(&heap, ng + Vector3Distance(w->tiles[nb].center, goal) / spacing * cheapest, nb);
            }
        }
    }
    if (found) {
        int len = 0;
        for (int c = to; c != -1; c = prev[c]) len++;
        out->tiles = malloc(sizeof(int) * len);
        out->count = len;
        int i = len - 1;
        for (int c = to; c != -1; c = prev[c]) out->tiles[i--] = c;
        out->days = g[to];
    }
    free(g); free(prev); free(closed); free(heap.items);
    return found;
}

float voyage_step_days(const World *w, VesselType v, int tile)
{
    float d = vessel_step_days(w, v, tile);
    return d < 0 ? 0.5f * w->travelScale : d;
}

VoyageCost voyage_cost(const Player *p, int ship, const Route *r)
{
    VoyageCost c = { r->days, 0, 0, 0 };
    if (ship < 0 || ship >= p->shipCount) return c;
    int whole = (int)c.days;
    if ((float)whole < c.days) whole++;
    c.wages = whole * VESSELS[p->ships[ship].type].wage;
    c.provisions = travel_provisions(c.days, inv_upkeep_per_day(&p->inv));
    c.owed = ship_wages_owed(&p->ships[ship], p->day);
    return c;
}

SailCheck voyage_check(const Player *p, int ship, const Route *r)
{
    if (ship < 0 || ship >= p->shipCount) return SAIL_NO_SHIP;
    const Ship *s = &p->ships[ship];
    if (s->tile != p->tile) return SAIL_NOT_HERE;
    if (!r || r->count < 2 || r->tiles[0] != s->tile) return SAIL_NO_ROUTE;
    VoyageCost c = voyage_cost(p, ship, r);
    if (inv_purse(&p->inv) < c.owed + c.wages + c.provisions) return SAIL_NO_COIN;
    return SAIL_OK;
}

const char *voyage_check_text(SailCheck why)
{
    switch (why) {
    case SAIL_OK:         return "Sail";
    case SAIL_NO_SHIP:    return "No such ship";
    case SAIL_NOT_HERE:   return "Your ship lies elsewhere";
    case SAIL_NO_COIN:    return "Not enough coin for wages and provisions";
    case SAIL_NO_ROUTE:   return "She can't reach it";
    }
    return "";
}

int ship_wages_owed(const Ship *s, int day)
{
    int days = day - s->paidDay;
    return days > 0 ? days * VESSELS[s->type].wage : 0;
}

int ship_pay_wages(Inventory *purse, Ship *s, int day)
{
    int wage = VESSELS[s->type].wage;
    int days = day - s->paidDay;
    if (days <= 0) return 0;
    int afford = inv_purse(purse) / wage;
    if (afford < days) days = afford;
    int paid = days * wage;
    inv_pay(purse, paid);
    s->paidDay += days;
    return paid;
}

float ship_hold_space(const Ship *s)
{
    return (float)VESSELS[s->type].hold - inv_weight(&s->hold);
}

bool ship_can_load(const Ship *s, int good, int n)
{
    if (n <= 0) return true;
    if (GOODS[good].carry > 0) return false;   /* no pack animals in the hold */
    return GOODS[good].weight * (float)n <= ship_hold_space(s) + 1e-4f;
}

ShipBuy ship_can_buy(const World *w, const Player *p, int city, VesselType v)
{
    if (city < 0 || city >= w->cityCount || !(w->cities[city].yard & VESSELS[v].yard)) return BUY_NO_YARD;
    if (p->tile != w->cities[city].tile) return BUY_NOT_HERE;
    if (!vessel_port_ok(w, v, city)) return BUY_NOT_PORT;
    if (p->shipCount >= MAX_SHIPS) return BUY_FLEET_FULL;
    if (inv_purse(&p->inv) < VESSELS[v].price) return BUY_NO_COIN;
    return BUY_OK;
}

const char *ship_buy_text(ShipBuy why)
{
    switch (why) {
    case BUY_OK:         return "Buy";
    case BUY_NO_YARD:    return "Not built here";
    case BUY_NOT_PORT:   return "No water it can sail from here";
    case BUY_NO_COIN:    return "Not enough coin";
    case BUY_FLEET_FULL: return "You own as many ships as you can manage";
    case BUY_NOT_HERE:   return "Travel here first";
    }
    return "";
}

int ship_buy(const World *w, Player *p, int city, VesselType v)
{
    if (ship_can_buy(w, p, city, v) != BUY_OK) return -1;
    inv_pay(&p->inv, VESSELS[v].price);
    /* The first name no ship of yours carries yet. */
    int name = 0;
    for (bool taken = true; taken && name < SHIP_NAME_COUNT; ) {
        taken = false;
        for (int i = 0; i < p->shipCount; i++) if (p->ships[i].name == name) { taken = true; name++; break; }
    }
    Ship *s = &p->ships[p->shipCount];
    *s = (Ship){ .type = v, .name = name % SHIP_NAME_COUNT, .tile = w->cities[city].tile, .paidDay = p->day };
    return p->shipCount++;
}

int ship_sale_price(const Ship *s)
{
    return VESSELS[s->type].price * 3 / 5;
}

int ship_sell(Player *p, int index)
{
    if (index < 0 || index >= p->shipCount) return -1;
    Ship *s = &p->ships[index];
    if (s->tile != p->tile || inv_weight(&s->hold) > 0 || ship_wages_owed(s, p->day) > 0) return -1;
    for (int g = 0; g < GOOD_COUNT; g++) if (s->hold.count[g]) return -1;
    int got = ship_sale_price(s);
    inv_receive(&p->inv, got, -1);
    p->ships[index] = p->ships[--p->shipCount];
    return got;
}

int cargo_movable(const Player *p, int ship, int good, bool toHold)
{
    if (ship < 0 || ship >= p->shipCount || good < 0 || good >= GOOD_COUNT) return 0;
    const Ship *s = &p->ships[ship];
    if (s->tile != p->tile || good_is_coin(good) || GOODS[good].carry > 0) return 0;
    int have = toHold ? p->inv.count[good] : s->hold.count[good];
    float w = GOODS[good].weight;
    if (w <= 0) return have;
    float room = toHold ? ship_hold_space(s) : (float)inv_capacity(&p->inv) - inv_weight(&p->inv);
    int fit = room > 0 ? (int)floorf(room / w + 1e-4f) : 0;
    return have < fit ? have : fit;
}

int cargo_move(Player *p, int ship, int good, int n, bool toHold)
{
    int can = cargo_movable(p, ship, good, toHold);
    if (n > can) n = can;
    if (n <= 0) return 0;
    Inventory *from = toHold ? &p->inv : &p->ships[ship].hold, *to = toHold ? &p->ships[ship].hold : &p->inv;
    int moved[TIER_COUNT];   /* Common first, finer tiers after; each keeps its tier */
    n = inv_take_any(from, good, n, moved);
    for (int t = 0; t < TIER_COUNT; t++) inv_add_tier(to, good, t, moved[t]);
    return n;
}

Inventory cargo_trade_store(const Player *p, int ship)
{
    Inventory st = p->ships[ship].hold;
    for (int g = 0; g < GOOD_COUNT; g++) if (good_is_coin(g)) st.count[g] = p->inv.count[g];
    st.fixedCapacity = VESSELS[p->ships[ship].type].hold;
    return st;
}

void cargo_trade_commit(Player *p, int ship, Inventory *store)
{
    Ship *s = &p->ships[ship];
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (good_is_coin(g)) p->inv.count[g] = store->count[g];
        else if (GOODS[g].carry > 0) p->inv.count[g] += store->count[g];   /* animals bought go to the caravan */
        else { s->hold.count[g] = store->count[g]; memcpy(s->hold.fine[g], store->fine[g], sizeof s->hold.fine[g]); }
    }
    s->hold.fixedCapacity = 0;
    *store = cargo_trade_store(p, ship);
}

const char *ship_name(const Ship *s)
{
    return SHIP_NAMES[s->name >= 0 && s->name < SHIP_NAME_COUNT ? s->name : 0];
}
