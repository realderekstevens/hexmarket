/* travel.c - A* over the hex sphere. */
#include "travel.h"
#include "raymath.h"

#include <float.h>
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

int travel_provisions(float days, int perDay)
{
    int whole = (int)days;
    if ((float)whole < days) whole++;   /* a part day still needs feeding */
    return whole * perDay;
}

float travel_step_days(const World *w, Terrain t)
{
    if (t == TERRAIN_SHALLOWS && !world_caravan_boats(w)) return -1.0f;   /* the sea is for your ships */
    float d = travel_tile_days(t);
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

bool travel_find_route(const World *w, int from, int to, Route *out)
{
    memset(out, 0, sizeof(*out));
    if (from < 0 || to < 0 || travel_tile_days(w->terrain[to]) < 0) return false;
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
    Vector3 goal = w->tiles[to].center;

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
            float cost = travel_step_days(w, w->terrain[nb]);
            if (cost < 0) continue;
            float ng = g[cur] + cost;
            if (ng < g[nb]) {
                g[nb] = ng;
                prev[nb] = cur;
                float h = Vector3Distance(w->tiles[nb].center, goal) / spacing * 3.0f * w->travelScale * 0.95f;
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
    }
    free(g); free(prev); free(closed); free(heap.items);
    return found;
}

void route_free(Route *r)
{
    free(r->tiles);
    memset(r, 0, sizeof(*r));
}
