/* world.h - everything about one world lives in a World struct (no globals),
 * so more worlds can be loaded side by side later. */
#ifndef WORLD_H
#define WORLD_H

#include <stdbool.h>
#include <stdint.h>
#include "raylib.h"
#include "hexsphere.h"
#include "npc.h"
#include "geogrid.h"

typedef enum Terrain {
    TERRAIN_DEEP_SEA,
    TERRAIN_SEA,
    TERRAIN_SHALLOWS,
    TERRAIN_SEA_ICE,
    TERRAIN_PLAINS,
    TERRAIN_STEPPE,
    TERRAIN_DESERT,
    TERRAIN_FOREST,
    TERRAIN_JUNGLE,
    TERRAIN_TUNDRA,
    TERRAIN_HILLS,
    TERRAIN_MOUNTAINS,
    TERRAIN_SNOW,
    TERRAIN_LAKE,           /* fresh water (from the hydro data) */
    TERRAIN_MARSH,          /* fens, bogs and coastal marsh */
    TERRAIN_HEATH,          /* sandy heath of the North European plain */
    TERRAIN_COUNT
} Terrain;

const char *terrain_name(Terrain t);
Color       terrain_color(Terrain t);
bool        terrain_is_water(Terrain t);

/* Realms of the Earth world, c. 1300. Goods reference these as origins. */
typedef enum RealmId {
    R_ENGLAND, R_FRANCE, R_HRE, R_ITALY, R_BYZANTIUM, R_MAMLUK,
    R_ILKHANATE, R_HORDE, R_CHAGATAI, R_YUAN, R_COUNT
} RealmId;

typedef enum WorldDetail {
    WORLD_FULL,             /* terrain, realms, cities, traders, border lines */
    WORLD_TERRAIN_ONLY,     /* just the tiles and their terrain */
    WORLD_IMPLICIT          /* no stored tiles: computed from a GeoGrid on demand */
} WorldDetail;

#define WORLD_MAX_REALMS 16
#define WORLD_MAX_CITIES 64

typedef struct Realm {
    const char *name;
    Color color;
    int capital;            /* index into World.cities */
} Realm;

typedef struct City {
    const char *name;
    float lat, lon;         /* degrees */
    int realm;              /* index into World.realms */
    bool capital;
    int tile;               /* tile the city sits on */
    int firstNpc, npcCount; /* range in World.npcs */
    int marketDay;          /* weekday of the weekly market, 0 = Monday */
} City;

typedef struct Segment { Vector3 a, b; } Segment;

typedef struct World {
    const char *name;
    uint32_t seed;          /* rebuilds the same world (and traders) */
    float radius;
    int subdivisions;
    WorldDetail detail;
    float travelScale;      /* days per tile relative to level 5 (tiles halve in width per level) */
    GeoGrid *grid;          /* WORLD_IMPLICIT only; tiles and per-tile arrays are NULL */
    int64_t cellCount;      /* tiles on the sphere (can exceed tileCount's range) */

    int tileCount;
    Tile *tiles;            /* geometry: centre, corners, neighbours */

    /* Per-tile data, all tileCount long. */
    Terrain *terrain;
    float *lat, *lon;       /* degrees */
    float *elevation;       /* metres */
    float *precip;          /* mm/yr, < 0 unknown */
    int8_t *realm;          /* -1 = unclaimed */
    int16_t *city;          /* -1 = none */

    Realm realms[WORLD_MAX_REALMS];
    int realmCount;
    City cities[WORLD_MAX_CITIES];
    int cityCount;

    Npc *npcs;
    int npcCount;

    /* Precomputed line work for the renderer. */
    Segment *coast;   int coastCount;
    Segment *borders; int borderCount;
} World;

/* Build the historical Earth (c. 1300) at the given subdivision level. */
bool world_build_earth(World *w, int subdivisions, float radius, uint32_t seed);
bool world_build_earth_ex(World *w, int subdivisions, float radius, uint32_t seed, WorldDetail detail);

/* A huge map with no stored tiles: terrain is sampled where it's drawn. */
bool world_build_implicit(World *w, int level, float radius, uint32_t seed);

/* Terrain at a direction on the Earth (one sample), for implicit maps.
 * cellDeg is the tile size, so the finest data that helps gets used. */
Terrain world_terrain_at(Vector3 dir, float cellDeg, uint32_t hash, float *lat, float *lon, float *elevation, float *precip);

/* Average distance between neighbouring tile centres (same units as radius). */
float world_tile_spacing(const World *w);
void world_free(World *w);

/* Tile whose centre is closest to the direction of p (any length). */
int world_tile_nearest(const World *w, Vector3 p);
/* Same, walking from a nearby tile: fast for picking (start < 0 = anywhere). */
int world_tile_nearest_from(const World *w, Vector3 p, int start);

#endif
