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

/* Realms of the Earth world, c. 1300, in world_earth.c's order. Each world
 * numbers its own realms; these names are for Earth code and tests. */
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
    uint8_t yard;           /* shipyard: YARD_COG | YARD_BARGE bits (0 = none) */
    int tile;               /* tile the city sits on */
    int firstNpc, npcCount; /* range in World.npcs */
    int marketDay;          /* weekday of the weekly market, 0 = Monday */
} City;

typedef struct Segment { Vector3 a, b; } Segment;

/* ------------------------------------------------ world definitions
 * Everything that differs between worlds (Earth c. 1300, the Hanse c. 1400):
 * the realms, the cities, the laws and where each good comes from. */

typedef struct RealmDef {
    const char *name;
    Color color;
    struct { int tag, pct; } culture[3];   /* what the realm is short of (pays more for); tag -1 ends */
    const char *names[12];                 /* names its traders are given */
    int look;               /* portrait style: an index into looks.c's tables (Earth's realm order) */
} RealmDef;

enum { YARD_COG = 1, YARD_BARGE = 2 };   /* bits: which vessels a town's shipyard builds */
typedef struct CityDef { const char *name; float lat, lon; int realm; bool capital; uint8_t yard; } CityDef;
typedef struct BanDef { int realm, good; } BanDef;      /* a good a realm forbids */

typedef struct WorldDef {
    const char *name;
    const RealmDef *realms; int realmCount;
    const CityDef *cities;  int cityCount;
    const BanDef *bans;     int banCount;
    float realmReachDeg;    /* land joins the nearest city's realm within this */
    int level;              /* regional worlds: grid level, and the lat/lon box */
    float box[4];           /* lat0, lat1, lon0, lon1 (level 0 = the whole Earth) */
    int8_t origin[GOOD_COUNT];   /* the realm each good comes from, NO_REALM, or NOT_IN_WORLD */
    int id;                 /* recorded in saves: WORLD_ID_EARTH, WORLD_ID_HANSE */
    const char *key;        /* short name for files: "earth", "hanse" */
    const char *start;      /* the town a new game begins in */
} WorldDef;

enum { WORLD_ID_EARTH = 0, WORLD_ID_HANSE = 1 };

extern const WorldDef WORLD_EARTH_1300;     /* world_earth.c */
extern const WorldDef WORLD_HANSE_1400;     /* world_hanse.c */

typedef struct World {
    const char *name;
    const WorldDef *def;    /* realms, cities, laws, origins (NULL for terrain-only maps) */
    uint32_t seed;          /* rebuilds the same world (and traders) */
    float radius;
    int subdivisions;
    WorldDetail detail;
    float travelScale;      /* days per tile relative to level 5 (tiles halve in width per level) */
    GeoGrid *grid;          /* WORLD_IMPLICIT only; drawing and picking use it */
    int64_t cellCount;      /* tiles on the sphere (can exceed tileCount's range) */
    /* A regional map (world_add_region_tiles) also stores the tiles inside
     * its lat/lon box as ordinary tiles, for routes, cities and realms; this
     * hash finds a grid cell's stored tile. Without it, tiles are NULL. */
    bool regional;
    float boxLat0, boxLat1, boxLon0, boxLon1;
    int64_t *cellKeys;      /* open addressing, cellCap slots, -1 = empty */
    int *cellTile;
    int cellCap;

    int tileCount;
    Tile *tiles;            /* geometry: centre, corners, neighbours */

    /* Per-tile data, all tileCount long. */
    Terrain *terrain;
    float *lat, *lon;       /* degrees */
    float *elevation;       /* metres */
    float *precip;          /* mm/yr, < 0 unknown */
    int8_t *realm;          /* -1 = unclaimed */
    int16_t *city;          /* -1 = none */
    uint8_t *river;         /* navigable river through the tile: 0 none, else 255 x weight
                             * (regional worlds with river data; NULL otherwise) */
    uint8_t *estuary;       /* river tiles: steps up the river from the sea (0 = sea water,
                             * 255 = farther or not a river); for sea ships on estuaries */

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

/* Give an implicit map stored tiles inside a lat/lon box (degrees): terrain,
 * neighbours and coast lines, like a small stored world. Neighbours outside
 * the box point back at the tile itself, so walks and routes stop there. */
bool world_add_region_tiles(World *w, float lat0, float lat1, float lon0, float lon1);
/* The stored tile of a grid cell on a regional map, or -1 outside the box. */
int  world_tile_of_cell(const World *w, GeoCell c);

/* Terrain at a direction on the Earth (one sample), for implicit maps.
 * cellDeg is the tile size, so the finest data that helps gets used. */
Terrain world_terrain_at(Vector3 dir, float cellDeg, uint32_t hash, float *lat, float *lon, float *elevation, float *precip);

/* Average distance between neighbouring tile centres (same units as radius). */
float world_tile_spacing(const World *w);
/* A regional world (def->level > 0): the implicit grid, its box stored as
 * tiles, then the definition's realms, cities and traders on them. */
bool world_build_regional(World *w, const WorldDef *def, float radius, uint32_t seed);
void world_free(World *w);

#define NOT_IN_WORLD (-2)       /* WorldDef.origin: nobody trades this good here */

/* The realm a good comes from in this world, or NO_REALM. */
int world_good_origin(const World *w, int good);
/* Whether the good is traded in this world at all (always, without a def). */
bool world_has_good(const World *w, int good);

/* Tile whose centre is closest to the direction of p (any length). */
int world_tile_nearest(const World *w, Vector3 p);
/* Same, walking from a nearby tile: fast for picking (start < 0 = anywhere). */
int world_tile_nearest_from(const World *w, Vector3 p, int start);

#endif
