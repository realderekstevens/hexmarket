/* base.c - the lockup and the garage (see base.h). */
#include "base.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

const BaseDef BASES[BASE_LEVELS] = {
    [BASE_NONE]   = { "Nothing yet", "", 0, 0, 0 },
    [BASE_LOCKUP] = { "Lockup", "A steel roll-up door and a padlock. Room for one vehicle and what you can't carry.", 350, 800, 1 },
    [BASE_GARAGE] = { "Garage", "Three bays, a pit and a roof that mostly holds. As big as it gets.", 4000, 4000, 3 },
};

int base_city(const World *w)
{
    if (!world_is_wasteland(w)) return -1;
    for (int c = 0; c < w->cityCount; c++) if (!strcmp(w->cities[c].name, "Austin")) return c;
    return -1;
}

bool base_here(const World *w, const Player *p)
{
    int c = base_city(w);
    return c >= 0 && w->cities[c].tile == p->tile;
}

bool base_buy(const World *w, Player *p)
{
    if (!base_here(w, p) || p->base.level >= BASE_GARAGE || !inv_pay(&p->inv, BASES[p->base.level + 1].price)) return false;
    p->base.level++;
    return true;
}

int base_movable(const Player *p, int g, bool in)
{
    if (g < 0 || g >= GOOD_COUNT || good_is_coin(g) || GOODS[g].carry > 0) return 0;
    const Inventory *from = in ? &p->inv : &p->base.store;
    int have = from->count[g];
    if (in) {
        float room = (float)BASES[p->base.level].store - inv_weight(&p->base.store);
        int fit = GOODS[g].weight > 0 ? (int)floorf(fmaxf(room, 0) / GOODS[g].weight + 1e-4f) : have;
        return have < fit ? have : fit;
    }
    Inventory t = p->inv;   /* out: as many as the vehicle takes (more of one thing never fits better) */
    int lo = 0, hi = have;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        t.count[g] = p->inv.count[g] + mid;
        if (inv_fits(&t)) lo = mid; else hi = mid - 1;
    }
    return lo;
}

int base_move(Player *p, int g, int n, bool in)
{
    int can = base_movable(p, g, in);
    if (n > can) n = can;
    if (n <= 0) return 0;
    int moved[TIER_COUNT];
    Inventory before = *(in ? &p->inv : &p->base.store), keep = in ? p->base.store : p->inv;
    Inventory *from = in ? &p->inv : &p->base.store, *to = in ? &p->base.store : &p->inv;
    n = inv_take_any(from, g, n, moved);
    for (int t = 0; t < TIER_COUNT; t++) inv_add_tier(to, g, t, moved[t]);
    if (!in && !inv_fits(to)) {     /* different tiers don't stack, so it may take more room than thought */
        *from = before;
        *to = keep;
        return n > 1 ? base_move(p, g, n - 1, in) : 0;
    }
    return n;
}

Inventory base_trade_store(const Player *p)
{
    Inventory st = p->base.store;
    for (int g = 0; g < GOOD_COUNT; g++) if (good_is_coin(g)) st.count[g] = p->inv.count[g];
    st.fixedCapacity = BASES[p->base.level].store;
    st.pack = NULL;
    return st;
}

void base_trade_commit(Player *p, Inventory *store)
{
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (good_is_coin(g)) p->inv.count[g] = store->count[g];
        else { p->base.store.count[g] = store->count[g]; memcpy(p->base.store.fine[g], store->fine[g], sizeof store->fine[g]); }
    }
    *store = base_trade_store(p);
}
