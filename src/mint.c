/* mint.c - mines, mints and inflation (see mint.h). */
#include "mint.h"
#include "world.h"
#include "supply.h"

#include <math.h>
#include <stdio.h>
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
    for (int r = 0; r < w->realmCount; r++) w->realms[r].minted -= w->realms[r].minted / MINT_DRAIN_DAYS;
    for (int i = 0; i < w->def->mineCount; i++) {
        const MineDef *m = &w->def->mines[i];
        int c = mine_city(w, m);
        if (c < 0 || !mine_open(w, i)) continue;
        if (good_is_coin(m->good)) w->realms[w->cities[c].realm].minted += m->perDay * (float)GOODS[m->good].value;
        else supply_add(w, c, m->good, m->perDay);
    }
}

void mint_reset(World *w)
{
    for (int r = 0; r < w->realmCount; r++) w->realms[r].minted = 0.0f;
    for (int i = 0; i < WORLD_MAX_MINES; i++) w->mineShut[i] = false;
}

bool mine_open(const World *w, int mine)
{
    return mine >= 0 && mine < WORLD_MAX_MINES && !w->mineShut[mine];
}

const char *mint_policy(World *w)
{
    static char news[256];
    if (!w->def) return NULL;
    for (int i = 0; i < w->def->mineCount && i < WORLD_MAX_MINES; i++) {
        const MineDef *m = &w->def->mines[i];
        if (!good_is_coin(m->good)) continue;      /* policy is about money */
        int r = mine_realm(w, m);
        if (r < 0) continue;
        int idx = mint_index(w, r);
        if (!w->mineShut[i] && idx >= MINT_SHUT_INDEX) {
            w->mineShut[i] = true;
            snprintf(news, sizeof news, "News: with prices up %d%%, the %s shuts the %s mine to steady its coin.", idx - 100, w->realms[r].name, m->name);
            return news;
        }
        if (w->mineShut[i] && idx <= MINT_OPEN_INDEX) {
            w->mineShut[i] = false;
            snprintf(news, sizeof news, "News: prices have settled, and the %s opens the %s mine again.", w->realms[r].name, m->name);
            return news;
        }
    }
    return NULL;
}
