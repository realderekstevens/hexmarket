/* wasteland.h - the map of Texas after the bombs (Apocalypse Trader Tycoon). */
#ifndef WASTELAND_H
#define WASTELAND_H

#include <stdbool.h>
#include "globe.h"

/* Inside Texas (Natural Earth outline, us_states.h)? */
bool texas_land(float lat, float lon);
/* Inside Texas or a state that touches it (Oklahoma, New Mexico, Louisiana, Arkansas)? */
bool frontier_land(float lat, float lon);
/* Reworks the Texas island map's tiles: land, roads, ruins, craters. */
void wasteland_dress(World *w);

#endif
