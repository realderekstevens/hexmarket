/* law.h - contraband: goods a realm forbids, and the guards who enforce it.
 *
 * Banned goods sell at a black-market premium to traders willing to risk
 * it. Law-abiding traders refuse them, snitches buy and then report you,
 * and guards may search your caravan when you arrive in a city. */
#ifndef LAW_H
#define LAW_H

#include <stdbool.h>
#include <stdint.h>
#include "goods.h"

struct World;

#define LAW_BLACK_MARKET_PREMIUM 60   /* percent */
#define LAW_INSPECTION_CHANCE    30   /* percent, on arrival in a city */

bool law_is_contraband(int realm, int good);
/* "wine, ale" - the goods a realm bans, for display. */
void law_banned_text(int realm, char *out, int outLen);
/* Contraband (for `realm`) in an inventory: count of units and base value. */
int  law_contraband_units(int realm, const Inventory *inv, int *baseValue);

/* Deterministic search roll for arriving at `tile` on `day`. */
bool law_inspected(uint32_t seed, int day, int tile);
/* Fine when caught: half the base value of the goods, at least 10 d. */
int  law_fine(int baseValue);

#endif
