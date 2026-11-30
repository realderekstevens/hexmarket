/* earth.h - sample real-world data (land, elevation, rainfall).
 *
 * Three tiers, best available wins:
 *   built-in   0.5 degree grids compiled into the game (always there)
 *   tier 1     0.125 degree file shipped in assets/earth (trading maps)
 *   tier 2     full resolution tiles (1 arc-minute elevation, 0.05 degree
 *              rainfall) built locally by tools/bake_earth; used only where
 *              tiles are small enough to benefit (the streamed huge maps)
 */
#ifndef EARTH_H
#define EARTH_H

#include <stdbool.h>
#include "raylib.h"

typedef struct EarthSample {
    bool  land;
    float elevation;   /* metres; negative = ocean depth */
    float precip;      /* mm per year; < 0 when unknown (outside 50S..50N) */
} EarthSample;

/* Load tier 1 (path may be NULL) and point at the tier 2 tile directory
 * (may be NULL or missing). Safe to call again to switch. */
void earth_init(const char *tier1Path, const char *hdDir);
bool earth_has_tier1(void);
bool earth_has_hd(void);
float earth_data_resolution(void);       /* degrees of the best loaded grid */

EarthSample earth_sample(float latDeg, float lonDeg);
/* Same, choosing data to suit a tile of about cellDeg degrees. */
EarthSample earth_sample_for(float latDeg, float lonDeg, float cellDeg);

/* Convention shared with tools/find_rotation.py:
 * x = cos(lat) sin(lon), y = sin(lat), z = cos(lat) cos(lon). */
Vector3 earth_latlon_to_unit(float latDeg, float lonDeg);
void    earth_unit_to_latlon(Vector3 v, float *latDeg, float *lonDeg);

#endif
