/* hydro.h - rivers and lakes of Europe (Natural Earth, public domain), baked
 * by tools/bake_hydro.py into assets/earth/hydro.bin. */
#ifndef HYDRO_H
#define HYDRO_H

#include <stdbool.h>
#include "raylib.h"

typedef struct HydroRiver {
    float weight;           /* 0..1: 1 for the great rivers (Rhine, Vistula), ~0.2 for streams */
    int count;
    const Vector2 *ll;      /* count points, x = lon, y = lat (degrees) */
} HydroRiver;

bool  hydro_load(const char *path);     /* safe to call once; false if missing */
bool  hydro_loaded(void);
bool  hydro_is_lake(float lat, float lon);
/* 0..1: how close to a river (1 on the river itself), for floodplain colour. */
float hydro_floodplain(float lat, float lon);
int   hydro_river_count(void);
const HydroRiver *hydro_river(int i);

#endif
