/* mint.h - mines, mints and what new coin does to prices.
 *
 * Mines produce every day. A silver (or gold) mine's output goes straight
 * to its realm's mint as new coin; a copper or iron mine's goes to the
 * market of its town, keeping the metal cheap there. Each realm starts with
 * a stock of coin in circulation (WorldDef.moneyStock, in d); every coin
 * minted on top of it makes each one buy a little less:
 *     power = stock / (stock + minted)
 * so prices counted in that coin rise (inflation). The price index is
 * 100 / power: 100 when the game begins. New coin also drains away (worn,
 * clipped, hoarded, carried abroad): `minted` shrinks by 1/MINT_DRAIN_DAYS
 * a day, so a mine running steadily holds prices at a level rather than
 * pushing them up for ever. */
#define MINT_DRAIN_DAYS 1200.0f
#ifndef MINT_H
#define MINT_H

#include <stdbool.h>

struct World;
struct MineDef;

/* The town a mine sends its output to, and that town's realm. */
int   mine_city(const struct World *w, const struct MineDef *m);
int   mine_realm(const struct World *w, const struct MineDef *m);
/* What one of a realm's coins buys, relative to the start (1 = as then). */
float mint_power(const struct World *w, int realm);
/* Prices counted in a realm's coin, start = 100. */
int   mint_index(const struct World *w, int realm);
/* One day of mining and minting. */
void  mint_day(struct World *w);
/* Mining policy: a realm whose price index reaches MINT_SHUT_INDEX shuts
 * its silver mines to steady its coin, and opens them again at
 * MINT_OPEN_INDEX. Returns news of a change (static text), or NULL. */
#define MINT_SHUT_INDEX 115
#define MINT_OPEN_INDEX 105
const char *mint_policy(struct World *w);
bool  mine_open(const struct World *w, int mine);
/* Back to the coin in circulation at the start, every mine open. */
void  mint_reset(struct World *w);

#endif
