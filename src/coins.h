/* coins.h - what coins are worth where.
 *
 * Coins are goods. Their face value (GOODS[].value) is the metal in them,
 * counted in pennies of account ("d"). A market trader takes them at their
 * worth in that town: at face in the realm that minted them, 10% less
 * abroad (the money changer's cut), and up or down with the town's supply
 * of them like any other good. Pennies are the unit of account and are
 * always worth 1 d. Officials (yards, crews, fines) take coin at face. */
#ifndef COINS_H
#define COINS_H

#include "goods.h"

struct World;
struct Inventory;

#define COIN_FOREIGN_PCT 10      /* abroad, coins count for this much less */

/* The coin minted in a realm (its home coin), or -1. */
int  coin_of_realm(const struct World *w, int realm);
/* The coin a town pays out in: its realm's own, or the largest of the
 * world's common coins. */
int  coin_local(const struct World *w, int city);
/* What one coin counts for at a town, in d (city < 0: face value). */
int  coin_worth(const struct World *w, int city, int coin);
/* All coins' worth at a town (0 for goods that aren't coins). */
void coin_worths(const struct World *w, int city, int *worth);
/* What a purse is worth at a town. */
int  purse_worth(const struct World *w, int city, const struct Inventory *inv);
/* The town to value money by on a tile: the town there, else its realm's
 * capital (-1 if neither). */
int  coin_place(const struct World *w, int tile);

#endif
