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
/* "half a day", "a day", "3.4 days" (static text). */
const char *travel_days_text(float days);
bool  travel_find_route(const World *w, int from, int to, Route *out);

/* Roads halve the days to cross a tile. */
#define TRAVEL_ROAD_FACTOR 0.5f
/* Days to enter a tile, its road included. */
float travel_tile_step(const World *w, int tile);
enum { TRAVEL_NO_ROADS = 1, TRAVEL_LAND_ONLY = 2, TRAVEL_HOT = 4, TRAVEL_OUT = 8 };
#define TRAVEL_HOT_SHY 2.0f     /* a hot hex counts for this many when choosing the way */
/* travel_find_route with flags: ignore roads, or keep off the water (for
 * laying roads). Hot zones are only crossed with TRAVEL_HOT, and the Texas
 * line with TRAVEL_OUT (or if you're already over it). */
bool  travel_find_route_ex(const World *w, int from, int to, int flags, Route *out);
/* Lay the world's roads (WorldDef.roads) over the land. */
void  travel_build_roads(World *w);
/* Tolls for a route: each realm's toll for the road tiles (in the wasteland, the
 * paved hexes) in its lands
 * (per 10 tiles, rounded up; in the wasteland per TRAVEL_TOLL_KM). */
#define TRAVEL_TOLL_KM 64.4f    /* 40 miles */
int   travel_route_tolls(const World *w, const Route *r);
/* A day of upkeep: each road tile drifts toward its realm's road care. */
#define TRAVEL_ROAD_DRIFT_DAYS 240.0f
/* A realm whose roads (on average) fall to ruin mends them: for
 * TRAVEL_MEND_DAYS they head back to sound, TRAVEL_MEND_RATE days to close
 * the gap; then neglect sets in again. */
#define TRAVEL_MEND_DAYS 120
#define TRAVEL_MEND_RATE 60.0f
#define TRAVEL_MEND_BELOW 0.35f
void  travel_roads_day(World *w);
void  travel_roads_reset(World *w);   /* every road sound again */
/* The average repair of a realm's road tiles, or -1 if it has none. */
float travel_realm_road_cond(const World *w, int realm);
typedef enum { ROAD_SOUND, ROAD_WORN, ROAD_RUTTED, ROAD_RUINED } RoadState;
RoadState   travel_road_state(float cond);
const char *travel_road_state_name(RoadState s);   /* "sound", "worn", ... */
void  route_free(Route *r);

#endif
