/* collection.c - the collection book. */
#include "collection.h"
#include "world.h"

bool collection_has(const World *w, int g, int t)
{
    if (g < 0 || g >= GOOD_COUNT || t < 0 || t >= TIER_COUNT || !world_has_good(w, g)) return false;
    return t == TIER_COMMON || good_has_tiers(g);
}

int collection_note(const World *w, Player *p, int day, int city, int *best)
{
    int fresh = 0, top = -1;
    if (day < 1) day = 1;
    for (int g = 0; g < GOOD_COUNT; g++)
        for (int t = 0; t < TIER_COUNT; t++) {
            if (p->found[g][t].day > 0 || !collection_has(w, g, t)) continue;
            bool held = inv_tier(&p->inv, g, t) > 0;
            for (int s = 0; s < p->shipCount && !held; s++) held = inv_tier(&p->ships[s].hold, g, t) > 0;
            held = held || inv_tier(&p->base.store, g, t) > 0;
            if (!held) continue;
            p->found[g][t] = (Found){ day, (int16_t)city };
            fresh++;
            if (top < 0 || t > top / GOOD_COUNT || (t == top / GOOD_COUNT && GOODS[g].value > GOODS[top % GOOD_COUNT].value)) top = g + t * GOOD_COUNT;
        }
    if (best) *best = top;
    return fresh;
}

int collection_found(const World *w, const Player *p, int tier, int *total)
{
    int found = 0, all = 0;
    for (int g = 0; g < GOOD_COUNT; g++)
        for (int t = 0; t < TIER_COUNT; t++) {
            if ((tier >= 0 && t != tier) || !collection_has(w, g, t)) continue;
            all++;
            found += p->found[g][t].day > 0;
        }
    if (total) *total = all;
    return found;
}
