/* shipping.c - the towns trade with each other (see shipping.h). */
#include "shipping.h"
#include "world.h"
#include "supply.h"
#include "travel.h"
#include "vessel.h"
#include "law.h"
#include "goods.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

float shipping_friction(bool sea, float days)
{
    return SHIPPING_BASE + days * (sea ? SHIPPING_SEA_DAY : SHIPPING_LAND_DAY);
}

void shipping_free(World *w)
{
    for (int i = 0; i < w->linkCount; i++) free(w->links[i].tiles);
    free(w->links);
    free(w->linkFlow);
    w->links = NULL;
    w->linkFlow = NULL;
    w->linkCount = 0;
}

void shipping_build(World *w)
{
    shipping_free(w);
    if (!w->def || !w->def->shipping || w->cityCount < 2) return;
    int n = w->cityCount;
    w->links = calloc((size_t)(n * (n - 1) / 2), sizeof(TradeLink));
    if (!w->links) return;
    for (int a = 0; a < n; a++)
        for (int b = a + 1; b < n; b++) {
            TradeLink best = { .a = a, .b = b, .days = -1 };
            Route r;
            if (vessel_port_ok(w, VESSEL_COG, a) && vessel_port_ok(w, VESSEL_COG, b) &&
                vessel_find_route(w, VESSEL_COG, w->cities[a].tile, w->cities[b].tile, &r)) {
                if (r.days <= SHIPPING_MAX_SEA_DAYS) {
                    best.sea = true; best.days = r.days; best.friction = shipping_friction(true, r.days);
                    best.tiles = r.tiles; best.count = r.count; r.tiles = NULL;   /* keep the way */
                }
                route_free(&r);
            }
            if (travel_find_route_ex(w, w->cities[a].tile, w->cities[b].tile, TRAVEL_LAND_ONLY, &r)) {
                float f = shipping_friction(false, r.days);
                /* Neighbours a few days apart by road trade by cart: a cog
                 * route between them is the harbour approaches cut short. */
                bool near = r.days <= SHIPPING_CART_DAYS;
                if (r.days <= SHIPPING_MAX_LAND_DAYS && (best.days < 0 || near || f < best.friction)) {
                    free(best.tiles);
                    best.sea = false; best.days = r.days; best.friction = f;
                    best.tiles = r.tiles; best.count = r.count; r.tiles = NULL;
                }
                route_free(&r);
            }
            if (best.days >= 0) w->links[w->linkCount++] = best;
            else free(best.tiles);
        }
    w->linkFlow = calloc((size_t)w->linkCount * GOOD_COUNT, sizeof(float));
}

bool shipping_sea_open(const World *w, int day)
{
    int doy = world_day_of_year(w, day);
    return !doy || (doy > SHIPPING_ICE_TO && doy < SHIPPING_ICE_FROM);
}

void shipping_reset(World *w)
{
    if (w->linkFlow) memset(w->linkFlow, 0, (size_t)w->linkCount * GOOD_COUNT * sizeof(float));
}

/* Goods the carriers deal in: not coin (it moves with the trade), not
 * horses and the like, and only what this world has. */
static bool carried(const World *w, int g)
{
    return world_has_good(w, g) && !good_is_coin(g) && !good_has_tag(g, TAG_ANIMAL);
}

void shipping_day(World *w, int day)
{
    if (!w->linkCount) return;
    bool seaOpen = shipping_sea_open(w, day);
    float keep = powf(0.5f, 1.0f / SHIPPING_FLOW_HALF_LIFE);
    float lvl[WORLD_MAX_CITIES], depth[WORLD_MAX_CITIES];
    int duty[WORLD_MAX_REALMS];
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (!carried(w, g)) continue;
        for (int r = 0; r < w->realmCount && r < WORLD_MAX_REALMS; r++) duty[r] = law_export_duty(w, r, g);
        for (int c = 0; c < w->cityCount; c++) {
            lvl[c] = logf(supply_level(w, c, g));
            depth[c] = supply_depth(w, c, g);
        }
        /* Work out every link's flow on today's prices, then move it, so
         * the order of the links doesn't matter. */
        float move[WORLD_MAX_CITIES] = { 0 };
        for (int i = 0; i < w->linkCount; i++) {
            const TradeLink *l = &w->links[i];
            float *flow = &w->linkFlow[(size_t)i * GOOD_COUNT + g];
            *flow *= keep;
            if (fabsf(*flow) < 0.01f) *flow = 0;
            if (l->sea && !seaOpen) continue;
            float gap = lvl[l->b] - lvl[l->a];   /* > 0: dearer at b, so a -> b */
            int from = gap > 0 ? l->a : l->b, to = gap > 0 ? l->b : l->a;
            int rf = w->cities[from].realm;
            int d = rf == w->cities[to].realm || rf < 0 || rf >= WORLD_MAX_REALMS ? 0 : duty[rf];   /* no customs at home */
            if (d == LAW_EXPORT_BANNED) continue;
            float excess = fabsf(gap) - l->friction - d / 100.0f;
            if (excess <= 0) continue;
            /* Close a share of the excess gap: the share falls off with the
             * days on the way, and the units it takes follow both markets'
             * depths (a big town absorbs more before its price moves). */
            float k = SHIPPING_RATE / (1.0f + l->days / SHIPPING_REACH_DAYS);
            float units = k * excess * depth[from] * depth[to] / (depth[from] + depth[to]);
            move[from] -= units;
            move[to] += units;
            *flow += (gap > 0 ? 1.0f : -1.0f) * units * (float)GOODS[g].value;
        }
        for (int c = 0; c < w->cityCount; c++) if (move[c] != 0) supply_add(w, c, g, move[c]);
    }
}

int shipping_link(const World *w, int a, int b)
{
    for (int i = 0; i < w->linkCount; i++)
        if ((w->links[i].a == a && w->links[i].b == b) || (w->links[i].a == b && w->links[i].b == a)) return i;
    return -1;
}

float shipping_flow(const World *w, int from, int to, int good)
{
    int i = shipping_link(w, from, to);
    if (i < 0 || good < 0 || good >= GOOD_COUNT) return 0;
    float f = w->linkFlow[(size_t)i * GOOD_COUNT + good];
    if (w->links[i].a != from) f = -f;
    return f > 0 ? f : 0;
}

int shipping_main_source(const World *w, int city, int good, float *d)
{
    int best = -1;
    float bestD = 0;
    for (int c = 0; c < w->cityCount; c++) {
        if (c == city) continue;
        float f = shipping_flow(w, c, city, good);
        if (f > bestD) { bestD = f; best = c; }
    }
    if (d) *d = bestD;
    return best;
}

float shipping_link_traffic(const World *w, int link)
{
    if (link < 0 || link >= w->linkCount) return 0;
    float t = 0;
    for (int g = 0; g < GOOD_COUNT; g++) t += fabsf(w->linkFlow[(size_t)link * GOOD_COUNT + g]);
    return t;
}

bool shipping_news(const World *w, int *last, char *out, int len)
{
    int best = -1;
    float bestD = SHIPPING_NEWS_D;
    for (int i = 0; i < w->linkCount; i++)
        for (int g = 0; g < GOOD_COUNT; g++) {
            float f = fabsf(w->linkFlow[(size_t)i * GOOD_COUNT + g]);
            int key = i * GOOD_COUNT + g;
            if (f > bestD && key != *last) { bestD = f; best = key; }
        }
    if (best < 0) return false;
    *last = best;
    const TradeLink *l = &w->links[best / GOOD_COUNT];
    int g = best % GOOD_COUNT;
    bool ab = w->linkFlow[best] > 0;
    const char *from = w->cities[ab ? l->a : l->b].name, *to = w->cities[ab ? l->b : l->a].name;
    char good[40];
    good_in_text(g, good, sizeof good);
    if (l->sea) snprintf(out, len, "News from %s: cogs from %s bring %s by the shipload.", to, from, good);
    else snprintf(out, len, "News from %s: carters bring %s in from %s, cartload after cartload.", to, good, from);
    return true;
}
