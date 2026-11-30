/* earth.c - lookups into the baked Earth grids. */
#include "earth.h"
#include "earth_data.h"
#include "world_mask.h"

#include <math.h>

static int wrap_col(int c, int w) { return ((c % w) + w) % w; }

/* Bilinear lookup into a 0.5 degree grid whose cell centres sit at
 * (-89.75 + 0.5 r, -179.75 + 0.5 c). */
static float grid_bilinear_i16(const int16_t *g, float lat, float lon)
{
    float fr = (lat + 89.75f) * 2.0f;
    float fc = (lon + 179.75f) * 2.0f;
    int r0 = (int)floorf(fr), c0 = (int)floorf(fc);
    float tr = fr - r0, tc = fc - c0;
    int r1 = r0 + 1;
    if (r0 < 0) r0 = 0;
    if (r1 > EARTH_DATA_H_ROWS - 1) r1 = EARTH_DATA_H_ROWS - 1;
    if (r0 > EARTH_DATA_H_ROWS - 1) r0 = EARTH_DATA_H_ROWS - 1;
    int ca = wrap_col(c0, EARTH_DATA_W), cb = wrap_col(c0 + 1, EARTH_DATA_W);
    float a = g[r0 * EARTH_DATA_W + ca], b = g[r0 * EARTH_DATA_W + cb];
    float c = g[r1 * EARTH_DATA_W + ca], d = g[r1 * EARTH_DATA_W + cb];
    return (a + (b - a) * tc) * (1 - tr) + (c + (d - c) * tc) * tr;
}

static float grid_nearest_precip(float lat, float lon)
{
    int r = (int)floorf((lat + 90.0f) * 2.0f);
    int c = wrap_col((int)floorf((lon + 180.0f) * 2.0f), EARTH_DATA_W);
    if (r < 0 || r >= EARTH_DATA_H_ROWS) return -1.0f;
    uint16_t p = earth_precip[r * EARTH_DATA_W + c];
    return (p == 0xFFFF) ? -1.0f : (float)p;
}

EarthSample earth_sample(float latDeg, float lonDeg)
{
    EarthSample s;
    s.land = world_mask_is_land(latDeg, lonDeg);
    s.elevation = grid_bilinear_i16(earth_elevation, latDeg, lonDeg);
    s.precip = grid_nearest_precip(latDeg, lonDeg);
    return s;
}

Vector3 earth_latlon_to_unit(float latDeg, float lonDeg)
{
    float la = latDeg * DEG2RAD, lo = lonDeg * DEG2RAD;
    return (Vector3){ cosf(la) * sinf(lo), sinf(la), cosf(la) * cosf(lo) };
}

void earth_unit_to_latlon(Vector3 v, float *latDeg, float *lonDeg)
{
    float len = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
    float y = v.y / len;
    if (y > 1) y = 1;
    if (y < -1) y = -1;
    *latDeg = asinf(y) * RAD2DEG;
    *lonDeg = atan2f(v.x, v.z) * RAD2DEG;
}
