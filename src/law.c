/* law.c - contraband rules. */
#include "law.h"
#include "world.h"

#include <stdio.h>
#include <string.h>



bool law_is_contraband(const struct World *w, int realm, int good)
{
    if (!w->def) return false;
    for (int i = 0; i < w->def->banCount; i++)
        if (w->def->bans[i].realm == realm && w->def->bans[i].good == good) return true;
    return false;
}

void law_banned_text(const struct World *w, int realm, char *out, int outLen)
{
    out[0] = 0;
    if (!w->def) return;
    for (int i = 0; i < w->def->banCount; i++) {
        const BanDef *ban = &w->def->bans[i];
        if (ban->realm != realm) continue;
        size_t len = strlen(out);
        snprintf(out + len, outLen - len, "%s%s", len ? ", " : "", GOODS[ban->good].name);
    }
}

int law_contraband_units(const struct World *w, int realm, const Inventory *inv, int *baseValue)
{
    int units = 0, value = 0;
    for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g)) {
        if (!inv->count[g] || !law_is_contraband(w, realm, g)) continue;
        units += inv->count[g];
        value += inv->count[g] * GOODS[g].value;
    }
    if (baseValue) *baseValue = value;
    return units;
}

int law_fine(int baseValue)
{
    int f = baseValue / 2;
    return f < 10 ? 10 : f;
}

/* ------------------------------------------------ exports and customs */

int law_export_duty(const World *w, int realm, int good)
{
    if (!w->def || realm < 0) return 0;
    for (int i = 0; i < w->def->exportCount; i++) {
        const ExportDef *e = &w->def->exports[i];
        if (e->realm == realm && e->good == good) return e->dutyPct;
    }
    return 0;
}

Customs law_customs(const World *w, int from, int to, const Inventory *caravan, const Inventory *hold)
{
    Customs c = { -1, 0, -1 };
    if (from < 0 || from == to || !w->def || !w->def->exportCount) return c;
    int most = 0;
    for (int g = 0; g < GOOD_COUNT; g++) {
        int n = (caravan ? caravan->count[g] : 0) + (hold ? hold->count[g] : 0);
        if (!n) continue;
        int pct = law_export_duty(w, from, g);
        if (pct == LAW_EXPORT_BANNED) { if (c.banned < 0) c.banned = g; continue; }
        if (pct <= 0) continue;
        int d = (n * GOODS[g].value * pct + 99) / 100;
        c.duty += d;
        if (d > most) { most = d; c.dutyGood = g; }
    }
    return c;
}

void law_customs_text(const World *w, int from, Customs c, char *out, int len)
{
    if (len) out[0] = 0;
    if (from < 0 || from >= w->realmCount) return;
    if (c.banned >= 0)
        snprintf(out, (size_t)len, "Customs: no %s may leave the %s. Sell or leave them first.", GOODS[c.banned].name, w->realms[from].name);
    else if (c.duty > 0)
        snprintf(out, (size_t)len, "Customs: %s pays %d%% (%d d in all) leaving the %s.", GOODS[c.dutyGood].name,
                 law_export_duty(w, from, c.dutyGood), c.duty, w->realms[from].name);
}
