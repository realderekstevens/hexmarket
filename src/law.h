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

/* ------------------------------------------------ exports and customs */

#define LAW_EXPORT_BANNED (-1)
/* Duty (percent of a good's worth) a realm takes on it leaving its lands,
 * 0 if free to go, or LAW_EXPORT_BANNED. */
int  law_export_duty(const struct World *w, int realm, int good);

/* Customs on leaving realm `from` for realm `to` (anywhere else, -1 too)
 * with what's in a caravan and, sailing, a ship's hold (NULL if none). */
typedef struct Customs {
    int banned;             /* a good that may not leave, or -1 */
    int duty;               /* d to pay, at face value */
    int dutyGood;           /* the good paying most of it, or -1 */
} Customs;
Customs law_customs(const struct World *w, int from, int to, const Inventory *caravan, const Inventory *hold);
/* One line for the panel: "Customs: raw wool pays 33% (50 d) leaving the
 * Kingdom of England", "" when there's nothing to say. */
void law_customs_text(const struct World *w, int from, Customs c, char *out, int len);

/* Fine when caught: half the base value of the goods, at least 10 d. */
int  law_fine(int baseValue);

#endif
