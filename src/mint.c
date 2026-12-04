/* mint.c - mines, mints and inflation (see mint.h). */
#include "mint.h"
#include "world.h"
#include "supply.h"

#include <math.h>
#include <string.h>

int mine_city(const World *w, const MineDef *m)
{
    for (int c = 0; c < w->cityCount; c++) if (!strcmp(w->cities[c].name, m->town)) return c;
    return -1;
}

int mine_realm(const World *w, const MineDef *m)
{
    int c = mine_city(w, m);
    return c >= 0 ? w->cities[c].realm : -1;
}

float mint_power(const World *w, int realm)
{
    if (!w->def || w->def->moneyStock <= 0 || realm < 0 || realm >= w->realmCount) return 1.0f;
    float stock = w->def->moneyStock;
    return stock / (stock + w->realms[realm].minted);
}

int mint_index(const World *w, int realm)
{
    return (int)lroundf(100.0f / mint_power(w, realm));
}

void mint_day(World *w)
{
    if (!w->def) return;
    for (int i = 0; i < w->def->mineCount; i++) {
        const MineDef *m = &w->def->mines[i];
        int c = mine_city(w, m);
        if (c < 0) continue;
        if (good_is_coin(m->good)) w->realms[w->cities[c].realm].minted += m->perDay * (float)GOODS[m->good].value;
        else supply_add(w, c, m->good, m->perDay);
    }
}

void mint_reset(World *w)
{
    for (int r = 0; r < w->realmCount; r++) w->realms[r].minted = 0.0f;
}
