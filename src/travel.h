/* travel.h - caravan routes over the tile graph.
 *
 * Each tile costs a number of days to enter, set by its terrain. Snow and
 * open sea are impassable; shallows can be crossed by hiring boats along
 * the coast (which is how a caravan reaches London or crosses the Bosporus). */
#ifndef TRAVEL_H
#define TRAVEL_H

#include <stdbool.h>
#include "world.h"

typedef struct Route {
    int *tiles;             /* from start to destination, inclusive */
    int count;
    float days;             /* total, excluding the start tile */
} Route;

float travel_tile_days(Terrain t);  /* days per level-5 tile; < 0 = impassable */
/* Days to enter a tile of this terrain on this world (scaled by tile size). */
float travel_step_days(const World *w, Terrain t);
/* Provisions for a journey of `days` at `perDay` pennies a day. */
int   travel_provisions(float days, int perDay);
bool  travel_find_route(const World *w, int from, int to, Route *out);
void  route_free(Route *r);

#endif
