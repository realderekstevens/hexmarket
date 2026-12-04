/* works.c - production (see works.h). */
#include "works.h"
#include "world.h"
#include "supply.h"

#include <string.h>

int work_city(const World *w, const WorkDef *wk)
{
    for (int c = 0; c < w->cityCount; c++) if (!strcmp(w->cities[c].name, wk->town)) return c;
    return -1;
}

float work_output(const WorkDef *wk)
{
    int value = GOODS[wk->good].value > 0 ? GOODS[wk->good].value : 1;
    return (float)wk->workers * WORK_D_PER_WORKER / (float)value;
}

int works_employed(const World *w, int city)
{
    int n = 0;
    for (int i = 0; w->def && i < w->def->workCount; i++) {
        const WorkDef *wk = &w->def->works[i];
        if (!wk->rural && work_city(w, wk) == city) n += wk->workers;
    }
    return n;
}

float town_need_d(int good)
{
    switch (good) {
    case GOOD_GRAIN:      return TOWN_GRAIN_D;
    case GOOD_BEER:       return 0.8f;
    case GOOD_SALT_FISH:  return 0.4f;
    case GOOD_SALT:       return 0.3f;
    case GOOD_STOCKFISH:  return 0.3f;
    case GOOD_WOOL_CLOTH: return 0.3f;
    case GOOD_TIMBER:     return 0.3f;
    case GOOD_WINE:       return 0.2f;
    case GOOD_LINEN:      return 0.15f;
    default:              return 0.0f;
    }
}

float town_use(const World *w, int city, int good)
{
    if (city < 0 || city >= w->cityCount || w->cities[city].population <= 0 || !world_has_good(w, good)) return 0.0f;
    int value = GOODS[good].value > 0 ? GOODS[good].value : 1;
    return w->cities[city].population / 1000.0f * town_need_d(good) / (float)value;
}

void works_day(World *w)
{
    for (int c = 0; c < w->cityCount; c++) {
        if (w->cities[c].population <= 0) continue;
        for (int g = 0; g < GOOD_COUNT; g++) {
            float u = town_use(w, c, g);
            if (u > 0) supply_add(w, c, g, -u);
        }
    }
    for (int i = 0; w->def && i < w->def->workCount; i++) {
        const WorkDef *wk = &w->def->works[i];
        int c = work_city(w, wk);
        if (c >= 0) supply_add(w, c, wk->good, work_output(wk));
    }
}
