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

void works_day(World *w)
{
    for (int i = 0; w->def && i < w->def->workCount; i++) {
        const WorkDef *wk = &w->def->works[i];
        int c = work_city(w, wk);
        if (c >= 0) supply_add(w, c, wk->good, work_output(wk));
    }
}
