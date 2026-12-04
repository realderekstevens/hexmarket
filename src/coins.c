/* coins.c - what coins are worth where (see coins.h). */
#include "coins.h"
#include "world.h"
#include "supply.h"
#include "mint.h"

#include <math.h>

int coin_of_realm(const World *w, int realm)
{
    if (realm < 0) return -1;
    for (int g = 0; g < GOOD_COUNT; g++)
        if (good_is_coin(g) && world_has_good(w, g) && world_good_origin(w, g) == realm) return g;
    return -1;
}

int coin_local(const World *w, int city)
{
    if (city >= 0 && city < w->cityCount) {
        int c = coin_of_realm(w, w->cities[city].realm);
        if (c >= 0) return c;
    }
    int best = GOOD_PENNY;
    for (int g = 0; g < GOOD_COUNT; g++)
        if (good_is_coin(g) && world_has_good(w, g) && world_good_origin(w, g) == NO_REALM && GOODS[g].value > GOODS[best].value) best = g;
    return best;
}

int coin_worth(const World *w, int city, int coin)
{
    if (!good_is_coin(coin)) return 0;
    if (coin == GOOD_PENNY || city < 0 || city >= w->cityCount) return GOODS[coin].value;
    float v = (float)GOODS[coin].value;
    int origin = world_good_origin(w, coin);
    if (origin >= 0 && origin != w->cities[city].realm) v *= 1.0f - COIN_FOREIGN_PCT / 100.0f;
    if (origin >= 0) v *= mint_power(w, origin);   /* new coin from its mines buys less */
    v *= supply_level(w, city, coin);
    int r = (int)lroundf(v);
    return r < 1 ? 1 : r;
}

void coin_worths(const World *w, int city, int *worth)
{
    for (int g = 0; g < GOOD_COUNT; g++) worth[g] = good_is_coin(g) ? coin_worth(w, city, g) : 0;
}

int purse_worth(const World *w, int city, const Inventory *inv)
{
    int v = 0;
    for (int g = 0; g < GOOD_COUNT; g++)
        if (good_is_coin(g) && inv->count[g]) v += inv->count[g] * coin_worth(w, city, g);
    return v;
}

int coin_place(const World *w, int tile)
{
    if (tile < 0 || tile >= w->tileCount) return -1;
    if (w->city && w->city[tile] >= 0) return w->city[tile];
    if (w->realm && w->realm[tile] >= 0) return w->realms[w->realm[tile]].capital;
    return -1;
}
