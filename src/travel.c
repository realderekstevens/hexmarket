/* travel.c - A* over the hex sphere. */
#include "travel.h"
#include "raymath.h"

#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

float travel_tile_days(Terrain t)
{
    switch (t) {
    case TERRAIN_PLAINS:    return 3.0f;
    case TERRAIN_STEPPE:    return 3.0f;
    case TERRAIN_FOREST:    return 4.0f;
    case TERRAIN_DESERT:    return 5.0f;
    case TERRAIN_TUNDRA:    return 5.0f;
    case TERRAIN_HILLS:     return 5.0f;
    case TERRAIN_JUNGLE:    return 6.0f;
    case TERRAIN_MOUNTAINS: return 8.0f;
    case TERRAIN_HEATH:     return 3.0f;
    case TERRAIN_MARSH:     return 6.0f;
    case TERRAIN_SHALLOWS:  return 4.0f;   /* coastal boats */
    case TERRAIN_LAKE:      return 4.0f;   /* river and lake boats */
    default:                return -1.0f;  /* snow, sea ice, open sea */
    }
}

const char *travel_days_text(float days)
{
    static char buf[32];
    if (days < 0.75f) return "half a day";
    if (days < 1.25f) return "a day";
    snprintf(buf, sizeof buf, days < 10 ? "%.1f days" : "%.0f days", days);
    return buf;
}

int travel_provisions(float days, int perDay)
{
    int whole = (int)days;
    if ((float)whole < days) whole++;   /* a part day still needs feeding */
    return whole * perDay;
}

float travel_step_days(const World *w, Terrain t)
{
    if (t == TERRAIN_SHALLOWS && !world_caravan_boats(w)) return -1.0f;   /* the sea is for your ships */
    float d = w->def && w->def->tileDays ? w->def->tileDays[t] : travel_tile_days(t);
    return d < 0 ? d : d * w->travelScale;
}

/* Binary min-heap of (f, tile). */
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

static HeapItem heap_pop(Heap *h)
{
    HeapItem top = h->items[0];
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

float travel_tile_step(const World *w, int tile)
{
    float d = travel_step_days(w, w->terrain[tile]);
    if (d > 0 && w->road && w->road[tile] && !terrain_is_water(w->terrain[tile])) {
        float cond = w->roadCond ? w->roadCond[tile] : 1.0f;     /* a ruined road is no help */
        d *= 1.0f - (1.0f - TRAVEL_ROAD_FACTOR) * cond;
    }
    return d;
}

bool travel_find_route(const World *w, int from, int to, Route *out)
{
    return travel_find_route_ex(w, from, to, 0, out);
}

bool travel_find_route_ex(const World *w, int from, int to, int flags, Route *out)
{
    memset(out, 0, sizeof(*out));
    bool own = w->def && w->def->tileDays;      /* a world with its own going */
    if (from < 0 || to < 0 || (own ? w->def->tileDays[w->terrain[to]] : travel_tile_days(w->terrain[to])) < 0) return false;
    bool hotOk = (flags & TRAVEL_HOT) != 0;
    if (!hotOk && w->terrain[to] == TERRAIN_HOT_ZONE) return false;
    bool outOk = (flags & TRAVEL_OUT) || !w->abroad || w->abroad[from];
    if (!outOk && w->abroad[to]) return false;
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

    /* Admissible heuristic: straight-line tiles remaining x cheapest tile. */
    float spacing = Vector3Distance(w->tiles[0].center, w->tiles[w->tiles[0].neighbors[0]].center);
    if (w->island) spacing = world_tile_spacing(w);   /* tile 0 may sit on the rim, its own neighbour */
    Vector3 goal = w->tiles[to].center;
    float cheapest = 3.0f * (w->road && !(flags & TRAVEL_NO_ROADS) ? TRAVEL_ROAD_FACTOR : 1.0f);   /* days per tile at best */
    if (own) {
        cheapest = FLT_MAX;
        for (int k = 0; k < TERRAIN_COUNT; k++) if (w->def->tileDays[k] > 0) cheapest = fminf(cheapest, w->def->tileDays[k]);
    }

    g[from] = 0;
    heap_push(&heap, 0, from);
    bool found = false;
    while (heap.count) {
        int cur = heap_pop(&heap).tile;
        if (closed[cur]) continue;
        closed[cur] = 1;
        if (cur == to) { found = true; break; }
        const Tile *t = &w->tiles[cur];
        for (int k = 0; k < t->cornerCount; k++) {
            int nb = t->neighbors[k];
            if (closed[nb]) continue;
            if ((flags & TRAVEL_LAND_ONLY) && terrain_is_water(w->terrain[nb])) continue;
            if (!hotOk && w->terrain[nb] == TERRAIN_HOT_ZONE) continue;
            if (!outOk && w->abroad[nb]) continue;
            float cost = (flags & TRAVEL_NO_ROADS) ? travel_step_days(w, w->terrain[nb]) : travel_tile_step(w, nb);
            if (cost < 0) continue;
            if (w->terrain[nb] == TERRAIN_HOT_ZONE) cost *= TRAVEL_HOT_SHY;    /* only where it saves real time */
            float ng = g[cur] + cost;
            if (ng < g[nb]) {
                g[nb] = ng;
                prev[nb] = cur;
                float h = Vector3Distance(w->tiles[nb].center, goal) / spacing * cheapest * w->travelScale * 0.95f;
                heap_push(&heap, ng + h, nb);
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
        if (hotOk) {    /* the true days, without the shyness */
            out->days = 0;
            for (int k = 1; k < len; k++) out->days += travel_tile_step(w, out->tiles[k]);
        }
    }
    free(g); free(prev); free(closed); free(heap.items);
    return found;
}

void route_free(Route *r)
{
    free(r->tiles);
    memset(r, 0, sizeof(*r));
}

/* ------------------------------------------------ roads */

void travel_build_roads(World *w)
{
    if (!w->def || !w->def->roadCount || !w->tileCount) return;
    w->road = calloc((size_t)w->tileCount, 1);
    w->roadCond = malloc(sizeof(float) * (size_t)w->tileCount);
    for (int t = 0; t < w->tileCount; t++) w->roadCond[t] = 1.0f;
    int cap = 0;
    for (int r = 0; r < w->def->roadCount; r++)
        for (int k = 0; k + 1 < 8 && w->def->roads[r].towns[k + 1]; k++) cap++;
    w->roadPaths = calloc((size_t)(cap ? cap : 1), sizeof(WorldRoad));
    for (int r = 0; r < w->def->roadCount; r++) {
        const RoadDef *rd = &w->def->roads[r];
        for (int k = 0; k + 1 < 8 && rd->towns[k + 1]; k++) {
            int a = -1, b = -1;
            for (int c = 0; c < w->cityCount; c++) {
                if (!strcmp(w->cities[c].name, rd->towns[k])) a = w->cities[c].tile;
                if (!strcmp(w->cities[c].name, rd->towns[k + 1])) b = w->cities[c].tile;
            }
            Route route;
            if (a < 0 || b < 0 || !travel_find_route_ex(w, a, b, TRAVEL_NO_ROADS | TRAVEL_LAND_ONLY, &route)) continue;
            for (int i = 0; i < route.count; i++) w->road[route.tiles[i]] = 1;
            w->roadPaths[w->roadPathCount++] = (WorldRoad){ r, route.tiles, route.count };   /* keeps the tiles */
        }
    }
}

static bool tolled(const World *w, int t)
{
    return w->road ? w->road[t] != 0 : w->terrain[t] == TERRAIN_HIGHWAY;
}

int travel_route_tolls(const World *w, const Route *r)
{
    if ((!w->road && !world_is_wasteland(w)) || !w->def || r->count < 2) return 0;
    int count[WORLD_MAX_REALMS] = { 0 };
    for (int k = 1; k < r->count; k++) {
        int t = r->tiles[k];
        if (tolled(w, t) && w->realm[t] >= 0 && w->realm[t] < WORLD_MAX_REALMS) count[w->realm[t]]++;
    }
    int toll = 0;
    for (int i = 0; i < w->realmCount && i < w->def->realmCount; i++)
        if (count[i] && !w->road) toll += (int)ceilf(count[i] * world_tile_km(w) / TRAVEL_TOLL_KM * (float)w->def->realms[i].toll);
        else if (count[i]) toll += (count[i] * w->def->realms[i].toll + 9) / 10;
    return toll;
}

void travel_roads_day(World *w)
{
    if (!w->road || !w->roadCond || !w->def) return;
    double sum[WORLD_MAX_REALMS] = { 0 }; int n[WORLD_MAX_REALMS] = { 0 };
    for (int t = 0; t < w->tileCount; t++) {
        if (!w->road[t]) continue;
        int r = w->realm[t];
        bool mending = r >= 0 && r < w->realmCount && w->realms[r].mendDays > 0;
        float care = r >= 0 && r < w->def->realmCount ? w->def->realms[r].roadCare : 0.5f;
        if (mending) w->roadCond[t] += (1.0f - w->roadCond[t]) / TRAVEL_MEND_RATE;
        else w->roadCond[t] += (care - w->roadCond[t]) / TRAVEL_ROAD_DRIFT_DAYS;
        if (r >= 0 && r < WORLD_MAX_REALMS) { sum[r] += w->roadCond[t]; n[r]++; }
    }
    for (int r = 0; r < w->realmCount; r++) {
        if (w->realms[r].mendDays > 0) w->realms[r].mendDays--;
        else if (n[r] && sum[r] / n[r] < TRAVEL_MEND_BELOW) w->realms[r].mendDays = TRAVEL_MEND_DAYS;
    }
}

void travel_roads_reset(World *w)
{
    for (int r = 0; r < w->realmCount; r++) w->realms[r].mendDays = 0;
    if (!w->roadCond) return;
    for (int t = 0; t < w->tileCount; t++) w->roadCond[t] = 1.0f;
}

float travel_realm_road_cond(const World *w, int realm)
{
    if (!w->road || !w->roadCond) return -1;
    double sum = 0; int n = 0;
    for (int t = 0; t < w->tileCount; t++)
        if (w->road[t] && w->realm[t] == realm) { sum += w->roadCond[t]; n++; }
    return n ? (float)(sum / n) : -1;
}

RoadState travel_road_state(float cond)
{
    return cond > 0.85f ? ROAD_SOUND : cond > 0.6f ? ROAD_WORN : cond > 0.35f ? ROAD_RUTTED : ROAD_RUINED;
}

const char *travel_road_state_name(RoadState s)
{
    static const char *names[] = { "sound", "worn", "rutted", "ruined" };
    return names[s];
}
