/* works.h - where goods are made: salt pans, looms, breweries, mines.
 *
 * Each work employs people (WorkDef.workers) and turns out goods every day
 * into its town's market (supply.h), keeping them plentiful there. Output
 * is counted in worth: each worker makes WORK_D_PER_WORKER d of goods a
 * day, so a work's pull on local prices follows its headcount, whatever
 * the good. */
#ifndef WORKS_H
#define WORKS_H

#include <stdbool.h>

struct World;
struct WorkDef;

#define WORK_D_PER_WORKER 0.025f

/* The town a work belongs to (-1 if missing). */
int   work_city(const struct World *w, const struct WorkDef *wk);
/* Units of its good a day. */
float work_output(const struct WorkDef *wk);
/* Townspeople at a town's works (rural workers not counted). */
int   works_employed(const struct World *w, int city);
/* What a town's people use up, in d of goods per 1,000 people a day: a
 * staple basket (grain, beer, fish, salt, cloth, timber, a little wine and
 * linen). Towns without a population (Earth) use nothing. */
#define TOWN_GRAIN_D 1.25f
float town_need_d(int good);
/* Units of a good a town uses a day. */
float town_use(const struct World *w, int city, int good);
/* The town's work making a good, or NULL. */
const struct WorkDef *town_work(const struct World *w, int city, int good);
/* d a day of a good made at a town's works (good < 0: of everything). */
float work_made_d(const struct World *w, int city, int good);
/* Why a good is cheap or dear in a town, in a short phrase ("the salt
 * pans work for the whole coast", "London eats more than it grows"); ""
 * when its price is ordinary. */
void  town_price_reason(const struct World *w, int city, int good, char *out, int len);
/* One day of every work's output, and of every town's needs. */
void  works_day(struct World *w);

#endif
