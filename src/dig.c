/* dig.c - the rubble board (see dig.h). */
#include "dig.h"

#include <stdlib.h>
#include <string.h>

static uint32_t roll(uint32_t *s)
{
    uint32_t x = (*s += 0x9E3779B9u);
    x = (x ^ (x >> 16)) * 0x7FEB352Du;
    x = (x ^ (x >> 15)) * 0x846CA68Bu;
    return x ^ (x >> 16);
}

void dig_start(Dig *d, const Inventory *haul, uint32_t seed, int hours)
{
    memset(d, 0, sizeof *d);
    d->hours = d->day = hours;
    int n = 0;
    for (int r = -DIG_RADIUS; r <= DIG_RADIUS; r++)
        for (int q = -DIG_RADIUS; q <= DIG_RADIUS; q++)
            if (abs(q + r) <= DIG_RADIUS)
                d->cells[n++] = (DigCell){ .q = (int8_t)q, .r = (int8_t)r, .cost = roll(&seed) % 5 == 0 ? 2 : 1, .good = -1 };

    int each = 1, piles;        /* units to a pile: as few as keeps the piles few */
    for (;; each++) {
        piles = 0;
        for (int g = 0; g < GOOD_COUNT; g++)
            for (int t = 0; t < TIER_COUNT; t++) piles += (inv_tier(haul, g, t) + each - 1) / each;
        if (piles <= DIG_MAX_PILES || each >= 99) break;
    }
    int order[DIG_CELLS];
    for (int i = 0; i < DIG_CELLS; i++) order[i] = i;
    for (int i = DIG_CELLS - 1; i > 0; i--) {
        int k = (int)(roll(&seed) % (uint32_t)(i + 1)), was = order[i];
        order[i] = order[k];
        order[k] = was;
    }
    for (int g = 0; g < GOOD_COUNT; g++)
        for (int t = 0; t < TIER_COUNT; t++)
            for (int left = inv_tier(haul, g, t); left > 0 && d->piles < DIG_CELLS - 1; left -= each) {
                DigCell *c = &d->cells[order[d->piles++]];
                c->good = (int16_t)g;
                c->tier = (uint8_t)t;
                c->n = (int16_t)(left < each ? left : each);
            }
    for (int i = d->piles; i < DIG_CELLS; i++)      /* somewhere to start */
        if (dig_beside(d, order[i]) > 0) { d->cells[order[i]].open = true; break; }
}

bool dig_adjacent(const Dig *d, int a, int b)
{
    int q = d->cells[a].q - d->cells[b].q, r = d->cells[a].r - d->cells[b].r;
    return a != b && abs(q) <= 1 && abs(r) <= 1 && abs(q + r) <= 1;
}

int dig_beside(const Dig *d, int i)
{
    int n = 0;
    for (int k = 0; k < DIG_CELLS; k++) n += !d->cells[k].open && d->cells[k].good >= 0 && dig_adjacent(d, i, k);
    return n;
}

bool dig_clear(Dig *d, int i, Inventory *found)
{
    if (i < 0 || i >= DIG_CELLS) return false;
    DigCell *c = &d->cells[i];
    if (c->open || c->cost > d->hours || dig_over(d)) return false;
    c->open = true;
    d->hours -= c->cost;
    if (c->good >= 0) {
        d->found++;
        inv_add_tier(found, c->good, c->tier, c->n);
    }
    return true;
}

bool dig_over(const Dig *d)
{
    if (d->found >= d->piles) return true;
    for (int i = 0; i < DIG_CELLS; i++) if (!d->cells[i].open && d->cells[i].cost <= d->hours) return false;
    return true;
}
