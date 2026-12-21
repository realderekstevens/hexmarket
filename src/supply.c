/* supply.c - supply and demand in each town (see supply.h). */
#include "supply.h"
#include "world.h"
#include "trade.h"
#include "mint.h"
#include "travel.h"
#include "works.h"
#include "shipping.h"

#include <math.h>
#include <string.h>

float supply_depth(const World *w, int city, int good)
{
    float d;
    if (good_is_coin(good)) d = 50000.0f / (float)GOODS[good].value;   /* money markets are deep */
    else {
        d = 1200.0f / (float)(GOODS[good].value > 0 ? GOODS[good].value : 1);
        if (d < 3.0f) d = 3.0f;
        if (d > 200.0f) d = 200.0f;
    }
    if (city >= 0 && city < w->cityCount) {
        int pop = w->cities[city].population;
        if (pop > 0) d *= fmaxf(SUPPLY_DEPTH_MIN_K, sqrtf((float)pop / SUPPLY_DEPTH_POP));   /* more people, deeper market */
        else if (w->cities[city].capital) d *= 1.5f;      /* no figures (Earth): capitals are bigger markets */
    }
    return d;
}

float supply_level(const World *w, int city, int good)
{
    if (city < 0 || city >= w->cityCount || good == GOOD_PENNY) return 1.0f;
    float s = w->cities[city].surplus[good];
    if (s == 0.0f) return 1.0f;
    float l = expf(-s / supply_depth(w, city, good));
    return l < SUPPLY_MIN_LEVEL ? SUPPLY_MIN_LEVEL : (l > SUPPLY_MAX_LEVEL ? SUPPLY_MAX_LEVEL : l);
}

void supply_record(World *w, int city, int good, int units)
{
    supply_add(w, city, good, (float)units);
}

void supply_add(World *w, int city, int good, float units)
{
    if (city < 0 || city >= w->cityCount || good == GOOD_PENNY) return;
    float *s = &w->cities[city].surplus[good];
    *s += units;
    /* Past the bounds more units change nothing, so don't bank them. */
    float cap = supply_depth(w, city, good) * 1.2f;
    if (*s > cap) *s = cap;
    if (*s < -cap) *s = -cap;
}

void supply_record_deal(World *w, int city, const Basket *b)
{
    for (int g = 0; g < GOOD_COUNT; g++)   /* coins too: they flow like goods */
        if (b->sell[g] != b->buy[g]) supply_record(w, city, g, b->sell[g] - b->buy[g]);
}

float supply_bustle(const World *w, int city)
{
    return city >= 0 && city < w->cityCount ? w->cities[city].bustle : 0;
}

void supply_bustle_add(World *w, int city, float amount)
{
    if (city < 0 || city >= w->cityCount) return;
    float *b = &w->cities[city].bustle;
    *b = fminf(1.0f, fmaxf(0.0f, *b + amount));
}

const char *supply_bustle_name(float b)
{
    return b < 0.15f ? "Quiet" : b < 0.4f ? "Lively" : b < 0.7f ? "Busy" : "Bustling";
}

void supply_settle(World *w, int day)
{
    if (day <= w->supplyDay) return;
    float keep = powf(0.5f, 1.0f / SUPPLY_HALF_LIFE);
    /* Day by day: surpluses fade, then the mines add theirs. */
    for (int c = 0; c < w->cityCount; c++) w->cities[c].bustle = 0;   /* a new day: the markets are quiet again */
    for (int d = w->supplyDay; d < day; d++) {
        for (int c = 0; c < w->cityCount; c++)
            for (int g = 0; g < GOOD_COUNT; g++) {
                float *s = &w->cities[c].surplus[g];
                if (*s == 0.0f) continue;
                *s *= keep;
                if (fabsf(*s) < 0.001f) *s = 0.0f;   /* small enough for a village's daily wine */
            }
        mint_day(w);
        works_day(w, d + 1);
        shipping_day(w, d + 1);
        travel_roads_day(w);
    }
    w->supplyDay = day;
}

void supply_reset(World *w, int day)
{
    for (int c = 0; c < w->cityCount; c++) memset(w->cities[c].surplus, 0, sizeof w->cities[c].surplus);
    w->supplyDay = day;
    shipping_reset(w);
}

float town_worth(const World *w, int city, int good)
{
    return (float)GOODS[good].value * supply_level(w, city, good);
}
