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
/* One day of every work's output. */
void  works_day(struct World *w);

#endif
