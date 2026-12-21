/* supply.h - supply and demand in each town.
 *
 * Every town keeps a running surplus of each good: units sold into its
 * market add to it, units bought out take from it. The surplus fades back
 * to nothing over the weeks (SUPPLY_HALF_LIFE days), and the town's traders
 * price the good by it: plenty makes it cheap, scarcity dear. How far a
 * unit moves the price depends on the market's depth: a cartload of grain
 * does to Hamburg what a few bolts of silk do. */
#ifndef SUPPLY_H
#define SUPPLY_H

struct World;
struct Basket;

#define SUPPLY_HALF_LIFE 10.0f      /* days for a surplus or shortage to halve */
/* Market depth grows with the square root of a town's people, 1 at
 * SUPPLY_DEPTH_POP (never below SUPPLY_DEPTH_MIN_K): London's market is
 * three times as deep as Visby's. Towns with no figures use 1, x1.5 for
 * capitals. */
#define SUPPLY_DEPTH_POP 10000.0f
#define SUPPLY_DEPTH_MIN_K 0.5f
/* A good's underlying worth in a town: its value at the town's level. */
float town_worth(const struct World *w, int city, int good);
#define SUPPLY_MIN_LEVEL 0.35f      /* the cheapest a flood makes a good */
#define SUPPLY_MAX_LEVEL 2.5f       /* the dearest a shortage makes it */

/* Units of a good that move its price at a town by a factor of e. */
float supply_depth(const struct World *w, int city, int good);
/* The price multiplier of a good at a town (1 = normal). */
float supply_level(const struct World *w, int city, int good);
/* Units sold into a town's market (> 0) or bought out of it (< 0). */
void  supply_record(struct World *w, int city, int good, int units);
void  supply_add(struct World *w, int city, int good, float units);   /* fractional (mines) */
/* Everything a deal moved: what you sold the town and what you bought. */
void  supply_record_deal(struct World *w, int city, const struct Basket *b);
/* Momentum: each deal makes a market busier for the rest of the day, and a
 * busy market pays more for what you bring (up to BUSTLE_BID_PCT) and asks
 * a little more for what it sells (BUSTLE_ASK_PCT). It's gone by morning. */
#define BUSTLE_BID_PCT 8.0f
#define BUSTLE_ASK_PCT 4.0f
float supply_bustle(const struct World *w, int city);
void  supply_bustle_add(struct World *w, int city, float amount);
const char *supply_bustle_name(float bustle);   /* Quiet, Lively, Busy, Bustling */

/* Let surpluses fade up to `day`. */
void  supply_settle(struct World *w, int day);
/* Level markets everywhere, as of `day`. */
void  supply_reset(struct World *w, int day);

#endif
