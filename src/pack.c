/* pack.c - stowing goods on a grid (see pack.h). */
#include "pack.h"

#include <stdlib.h>
#include <string.h>

typedef struct Shape { int8_t w, h, stack; } Shape;
static const Shape SHAPES[GOOD_COUNT] = {
    [GOOD_SCRAP] = { 2, 2, 2 },         [GOOD_COPPER_WIRE] = { 2, 1, 2 },   [GOOD_CIRCUITS] = { 1, 1, 3 },
    [GOOD_SOLAR] = { 3, 2, 1 },         [GOOD_ALTERNATOR] = { 2, 1, 1 },    [GOOD_RADIATOR] = { 3, 2, 2 },
    [GOOD_SPARK_PLUGS] = { 1, 1, 6 },   [GOOD_CARBURETOR] = { 1, 1, 1 },    [GOOD_TIRES] = { 2, 2, 1 },
    [GOOD_STEERING_WHEEL] = { 2, 2, 3 }, [GOOD_HAND_TOOLS] = { 3, 1, 2 },   [GOOD_DUCT_TAPE] = { 1, 1, 3 },
    [GOOD_GASOLINE] = { 1, 2, 1 },      [GOOD_CANNED_FOOD] = { 1, 1, 4 },   [GOOD_CORN] = { 2, 1, 4 },
    [GOOD_WATER] = { 1, 2, 2 },         [GOOD_WHISKEY] = { 1, 2, 2 },       [GOOD_COFFEE] = { 1, 1, 2 },
    [GOOD_ANTIBIOTICS] = { 1, 1, 6 },   [GOOD_IODINE] = { 1, 1, 6 },        [GOOD_SEEDS] = { 1, 1, 8 },
    [GOOD_JEANS] = { 2, 1, 3 },         [GOOD_LEATHER_JACKET] = { 2, 2, 2 }, [GOOD_RIFLE] = { 4, 1, 2 },
    [GOOD_PAPERBACKS] = { 1, 1, 4 },    [GOOD_MANUALS] = { 1, 1, 2 },       [GOOD_GUITAR] = { 4, 2, 1 },
};

bool pack_shape(int g, int *w, int *h, int *stack)
{
    *w = *h = *stack = 1;
    if (g < 0 || g >= GOOD_COUNT || good_is_coin(g) || GOODS[g].carry > 0) return false;
    Shape s = SHAPES[g].w ? SHAPES[g] : (Shape){ 1, 1, 1 };
    *w = s.w; *h = s.h; *stack = s.stack;
    return true;
}

void pack_item_size(const PackItem *it, int *w, int *h)
{
    int stack;
    if (!pack_shape(it->good, w, h, &stack)) *w = *h = 1;
    if (it->turned) { int t = *w; *w = *h; *h = t; }
}

typedef unsigned char Taken[PACK_MAX_BINS][PACK_MAX_H][PACK_MAX_W];

static void mark(Taken t, const PackItem *it, unsigned char v)
{
    int w, h;
    pack_item_size(it, &w, &h);
    for (int y = it->y; y < it->y + h; y++) for (int x = it->x; x < it->x + w; x++) t[it->bin][y][x] = v;
}

static bool room(const Pack *p, Taken t, int bin, int x, int y, int w, int h)
{
    if (bin < 0 || bin >= p->binCount || x < 0 || y < 0 || x + w > p->bins[bin].w || y + h > p->bins[bin].h) return false;
    for (int yy = y; yy < y + h; yy++) for (int xx = x; xx < x + w; xx++) if (t[bin][yy][xx]) return false;
    return true;
}

/* First free spot, either way round. */
static bool place(Pack *p, Taken t, int good, int tier, int n)
{
    if (p->count >= PACK_MAX_ITEMS) return false;
    PackItem it = { .good = (int16_t)good, .tier = (int8_t)tier, .n = (int16_t)n };
    for (int b = 0; b < p->binCount; b++)
        for (int turn = 0; turn < 2; turn++) {
            it.turned = turn;
            int w, h;
            pack_item_size(&it, &w, &h);
            if (turn && w == h) break;
            for (int y = 0; y + h <= p->bins[b].h; y++)
                for (int x = 0; x + w <= p->bins[b].w; x++) {
                    if (!room(p, t, b, x, y, w, h)) continue;
                    it.bin = (int8_t)b; it.x = (int8_t)x; it.y = (int8_t)y;
                    mark(t, &it, 1);
                    p->items[p->count++] = it;
                    return true;
                }
        }
    return false;
}

static int by_size(const void *a, const void *b)
{
    int wa, ha, wb, hb, s;
    int ga = ((const int *)a)[0], gb = ((const int *)b)[0];
    pack_shape(ga, &wa, &ha, &s); pack_shape(gb, &wb, &hb, &s);
    int la = wa > ha ? wa : ha, lb = wb > hb ? wb : hb;
    if (wa * ha != wb * hb) return wb * hb - wa * ha;
    if (la != lb) return lb - la;
    if (ga != gb) return ga - gb;
    return ((const int *)b)[1] - ((const int *)a)[1];
}

/* All of it, biggest things first. */
static bool repack(Pack *p, const int want[GOOD_COUNT][TIER_COUNT])
{
    int list[GOOD_COUNT * TIER_COUNT][2], n = 0;
    for (int g = 0; g < GOOD_COUNT; g++) for (int t = 0; t < TIER_COUNT; t++) if (want[g][t] > 0) { list[n][0] = g; list[n++][1] = t; }
    qsort(list, (size_t)n, sizeof list[0], by_size);
    Taken taken = { 0 };
    p->count = 0;
    for (int i = 0; i < n; i++) {
        int g = list[i][0], w, h, stack;
        pack_shape(g, &w, &h, &stack);
        for (int left = want[g][list[i][1]]; left > 0; left -= stack)
            if (!place(p, taken, g, list[i][1], left < stack ? left : stack)) return false;
    }
    return true;
}

static bool sync(Pack *p, const int want[GOOD_COUNT][TIER_COUNT])
{
    int have[GOOD_COUNT][TIER_COUNT] = { 0 };
    bool valid = true;
    for (int i = 0; i < p->count; i++) {
        PackItem *it = &p->items[i];
        int w, h;
        pack_item_size(it, &w, &h);
        if (it->good < 0 || it->good >= GOOD_COUNT || it->tier < 0 || it->tier >= TIER_COUNT || it->bin < 0 || it->bin >= p->binCount ||
            it->x < 0 || it->y < 0 || it->x + w > p->bins[it->bin].w || it->y + h > p->bins[it->bin].h) { valid = false; break; }
        have[it->good][it->tier] += it->n;
    }
    if (!valid) return repack(p, want);     /* another vehicle: start over */
    if (!memcmp(have, want, sizeof have)) return true;
    /* Out: from the smallest stacks, so they empty. */
    for (int g = 0; g < GOOD_COUNT; g++)
        for (int t = 0; t < TIER_COUNT; t++)
            while (have[g][t] > want[g][t]) {
                int best = -1;
                for (int i = 0; i < p->count; i++)
                    if (p->items[i].good == g && p->items[i].tier == t && (best < 0 || p->items[i].n < p->items[best].n)) best = i;
                int k = have[g][t] - want[g][t];
                if (k >= p->items[best].n) { k = p->items[best].n; p->items[best] = p->items[--p->count]; }
                else p->items[best].n -= (int16_t)k;
                have[g][t] -= k;
            }
    /* In: top up what's there, then find room. */
    Taken taken = { 0 };
    for (int i = 0; i < p->count; i++) {
        PackItem *it = &p->items[i];
        mark(taken, it, 1);
        int w, h, stack;
        pack_shape(it->good, &w, &h, &stack);
        int k = want[it->good][it->tier] - have[it->good][it->tier];
        if (k > stack - it->n) k = stack - it->n;
        if (k > 0) { it->n += (int16_t)k; have[it->good][it->tier] += k; }
    }
    for (int g = 0; g < GOOD_COUNT; g++)
        for (int t = 0; t < TIER_COUNT; t++) {
            int w, h, stack;
            if (have[g][t] >= want[g][t] || !pack_shape(g, &w, &h, &stack)) continue;
            for (int left = want[g][t] - have[g][t]; left > 0; left -= stack)
                if (!place(p, taken, g, t, left < stack ? left : stack)) return repack(p, want);
        }
    return true;
}

static void wanted(const Inventory *inv, int want[GOOD_COUNT][TIER_COUNT])
{
    memset(want, 0, sizeof(int) * GOOD_COUNT * TIER_COUNT);
    int w, h, s;
    for (int g = 0; g < GOOD_COUNT; g++)
        if (inv->count[g] > 0 && pack_shape(g, &w, &h, &s)) for (int t = 0; t < TIER_COUNT; t++) want[g][t] = inv_tier(inv, g, t);
}

bool pack_sync(Pack *p, const Inventory *inv)
{
    int want[GOOD_COUNT][TIER_COUNT];
    wanted(inv, want);
    Pack next = *p;
    if (!sync(&next, want)) return false;
    *p = next;
    return true;
}

bool pack_would_hold(const Pack *p, const Inventory *inv)
{
    int want[GOOD_COUNT][TIER_COUNT];
    wanted(inv, want);
    Pack next = *p;
    return sync(&next, want);
}

int pack_at(const Pack *p, int bin, int x, int y)
{
    for (int i = 0; i < p->count; i++) {
        const PackItem *it = &p->items[i];
        int w, h;
        pack_item_size(it, &w, &h);
        if (it->bin == bin && x >= it->x && x < it->x + w && y >= it->y && y < it->y + h) return i;
    }
    return -1;
}

bool pack_free(const Pack *p, int i, int bin, int x, int y, bool turned)
{
    PackItem it = p->items[i];
    it.turned = turned;
    int w, h;
    pack_item_size(&it, &w, &h);
    Taken t = { 0 };
    for (int k = 0; k < p->count; k++) if (k != i) mark(t, &p->items[k], 1);
    return room(p, t, bin, x, y, w, h);
}

bool pack_move(Pack *p, int i, int bin, int x, int y, bool turned)
{
    if (i < 0 || i >= p->count) return false;
    PackItem *it = &p->items[i];
    if (pack_free(p, i, bin, x, y, turned)) {
        it->bin = (int8_t)bin; it->x = (int8_t)x; it->y = (int8_t)y; it->turned = turned;
        return true;
    }
    int on = pack_at(p, bin, x, y), w, h, stack;
    if (on < 0 || on == i || p->items[on].good != it->good || p->items[on].tier != it->tier) return false;
    pack_shape(it->good, &w, &h, &stack);
    int k = stack - p->items[on].n;
    if (k <= 0) return false;
    if (k > it->n) k = it->n;
    p->items[on].n += (int16_t)k;
    it->n -= (int16_t)k;
    if (it->n <= 0) p->items[i] = p->items[--p->count];
    return true;
}

bool pack_tidy(Pack *p)
{
    int want[GOOD_COUNT][TIER_COUNT] = { 0 };
    for (int i = 0; i < p->count; i++) want[p->items[i].good][p->items[i].tier] += p->items[i].n;
    Pack next = *p;
    if (!repack(&next, want)) return false;
    *p = next;
    return true;
}

int pack_cells(const Pack *p, int *used)
{
    int total = 0, u = 0;
    for (int b = 0; b < p->binCount; b++) total += p->bins[b].w * p->bins[b].h;
    for (int i = 0; i < p->count; i++) { int w, h; pack_item_size(&p->items[i], &w, &h); u += w * h; }
    if (used) *used = u;
    return total;
}
