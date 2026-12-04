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
