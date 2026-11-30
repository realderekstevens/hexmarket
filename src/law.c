/* law.c - contraband rules. */
#include "law.h"
#include "world.h"

#include <stdio.h>
#include <string.h>

typedef struct { int realm; int good; } Ban;

static const Ban BANS[] = {
    { R_MAMLUK,    GOOD_WINE },      /* the sultans' bans on alcohol */
    { R_MAMLUK,    GOOD_ALE },
    { R_YUAN,      GOOD_SALT },      /* state salt monopoly */
    { R_FRANCE,    GOOD_SALT },      /* the gabelle */
    { R_BYZANTIUM, GOOD_SILK },      /* imperial silk monopoly */
};
#define BAN_COUNT ((int)(sizeof(BANS) / sizeof(BANS[0])))

bool law_is_contraband(int realm, int good)
{
    for (int i = 0; i < BAN_COUNT; i++)
        if (BANS[i].realm == realm && BANS[i].good == good) return true;
    return false;
}

void law_banned_text(int realm, char *out, int outLen)
{
    out[0] = 0;
    for (int i = 0; i < BAN_COUNT; i++) {
        if (BANS[i].realm != realm) continue;
        size_t len = strlen(out);
        snprintf(out + len, outLen - len, "%s%s", len ? ", " : "", GOODS[BANS[i].good].name);
    }
}

int law_contraband_units(int realm, const Inventory *inv, int *baseValue)
{
    int units = 0, value = 0;
    for (int g = COIN_COUNT; g < GOOD_COUNT; g++) {
        if (!inv->count[g] || !law_is_contraband(realm, g)) continue;
        units += inv->count[g];
        value += inv->count[g] * GOODS[g].value;
    }
    if (baseValue) *baseValue = value;
    return units;
}

bool law_inspected(uint32_t seed, int day, int tile)
{
    uint32_t x = seed * 0x9E3779B1u ^ (uint32_t)day * 0x85EBCA77u ^ (uint32_t)tile * 0xC2B2AE3Du;
    x ^= x >> 15; x *= 0x2C1B3C6Du; x ^= x >> 12; x *= 0x297A2D39u; x ^= x >> 15;
    return (int)(x % 100) < LAW_INSPECTION_CHANCE;
}

int law_fine(int baseValue)
{
    int f = baseValue / 2;
    return f < 10 ? 10 : f;
}
