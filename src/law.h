/* law.h - contraband: goods a realm forbids, and the guards who enforce it.
 *
 * Banned goods sell at a black-market premium to traders willing to risk
 * it. Law-abiding traders refuse them, and snitches buy and then report you. */
#ifndef LAW_H
#define LAW_H

#include <stdbool.h>
#include <stdint.h>
#include "goods.h"

struct World;

#define LAW_BLACK_MARKET_PREMIUM 60   /* percent */

bool law_is_contraband(const struct World *w, int realm, int good);
/* "wine, ale" - the goods a realm bans, for display. */
void law_banned_text(const struct World *w, int realm, char *out, int outLen);
/* Contraband (for `realm`) in an inventory: count of units and base value. */
int  law_contraband_units(const struct World *w, int realm, const Inventory *inv, int *baseValue);

/* Fine when caught: half the base value of the goods, at least 10 d. */
int  law_fine(int baseValue);

#endif
