/* earth.h - sample baked real-world data (land mask, elevation, rainfall). */
#ifndef EARTH_H
#define EARTH_H

#include <stdbool.h>
#include "raylib.h"

typedef struct EarthSample {
    bool  land;        /* from the 0.25 degree land mask */
    float elevation;   /* metres; negative = ocean depth */
    float precip;      /* mm per year; < 0 when unknown (outside 50S..50N) */
} EarthSample;

EarthSample earth_sample(float latDeg, float lonDeg);

/* Convention shared with tools/find_rotation.py:
 * x = cos(lat) sin(lon), y = sin(lat), z = cos(lat) cos(lon). */
Vector3 earth_latlon_to_unit(float latDeg, float lonDeg);
void    earth_unit_to_latlon(Vector3 v, float *latDeg, float *lonDeg);

#endif
