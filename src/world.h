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
    /* The wasteland's own (wasteland.c); new kinds go at the end. */
    TERRAIN_HIGHWAY,        /* paved road: the whole hex */
    TERRAIN_DIRT_ROAD,
    TERRAIN_RUINS,
    TERRAIN_SCORCHED,
    TERRAIN_HOT_ZONE,       /* radioactive */
    TERRAIN_CRATER,
    TERRAIN_COUNT
} Terrain;

const char *terrain_name(Terrain t);
Color       terrain_color(Terrain t);
bool        terrain_is_water(Terrain t);
/* A world's own names and colours for its terrain, and its haze. */
typedef struct TerrainSkin {
    Color rim;
    struct { const char *name; Color color; } type[TERRAIN_COUNT];   /* no name = the usual look */
} TerrainSkin;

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
#define WASTE_TEXAS_TOWNS 24    /* the wasteland's first towns are Texas's, ... */
#define WASTE_TEXAS_FACTIONS 6  /* and its first factions; saves before version 18 have only these */

typedef struct Realm {
    const char *name;
    Color color;
    int capital;            /* index into World.cities */
    float minted;           /* d of new coin minted since the start, less what has drained away (mint.h) */
    int mendDays;           /* days left of mending its roads (travel.h), 0 = not mending */
} Realm;

typedef struct City {
    const char *name;
    float lat, lon;         /* degrees */
    int realm;              /* index into World.realms */
    bool capital;
    uint8_t yard;           /* shipyard: YARD_COG | YARD_BARGE bits (0 = none) */
    bool kontor;            /* a Hanse Kontor: League merchants trade on better terms */
    int population;         /* townspeople (0 = unknown) */
    int tile;               /* tile the city sits on */
    int firstNpc, npcCount; /* range in World.npcs */
    int firstPerson, personCount;   /* range in World.people (people.h) */
    int marketDay;          /* weekday of the weekly market, 0 = Monday */
    float surplus[GOOD_COUNT];  /* units sold in lately (< 0: bought out), see supply.h */
    float bustle;           /* today's trading momentum, 0..1 (supply.h); gone overnight */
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
    int toll;               /* d per 10 road tiles in its lands */
    float roadCare;         /* the repair its roads drift to, 0..1 (1 = kept sound) */
} RealmDef;

enum { YARD_COG = 1, YARD_BARGE = 2 };   /* bits: which vessels a town's shipyard builds */
/* population: townspeople c. the world's year (0 = unknown); see the
 * world's table for the sources. */
typedef struct CityDef { const char *name; float lat, lon; int realm; bool capital; uint8_t yard; bool kontor; int population; } CityDef;

/* A good whose price at one town follows the year: cheap in its season
 * (herring at Skanör from mid-August), dear out of it. Days of the year
 * run 1..365. */
typedef struct SeasonDef {
    const char *city;
    int good;
    int from, to;           /* in season from day `from` to day `to` of the year */
    int inPct, outPct;      /* price change in and out of season */
    const char *about;      /* "the Scania herring market" */
    const char *what;       /* the good in a sentence: "herring" */
} SeasonDef;
typedef struct BanDef { int realm, good; } BanDef;
/* A mine: its output (units a day) goes to a town. Coin goods are minted
 * there (new money for the realm); other goods reach its market. */
/* What a realm does about a good leaving its lands: dutyPct of its worth
 * paid to customs on the way out, or LAW_EXPORT_BANNED (-1). */
typedef struct ExportDef { int realm, good, dutyPct; } ExportDef;
/* A road: the towns it joins, in order (NULL ends the list). The way
 * between each pair is laid over the land when the world is built. */
typedef struct RoadDef { const char *name; const char *towns[8]; } RoadDef;
typedef struct MineDef { const char *name; int good; float perDay; const char *town; } MineDef;
/* A work: a town's salt pans, looms, breweries, or a mine or fishery up
 * country whose output comes to the town. `workers` people work there;
 * rural ones live outside the town (not counted in its population). */
/* A town's people by class (people.h's PopClass order: nobles, clergy,
 * burghers, peasants, laborers, soldiers), for figures taken from Europa
 * Universalis V or elsewhere. Towns without one split their population. */
typedef struct PopDef { const char *town; int count[6]; } PopDef;
typedef struct WorkDef { const char *name; const char *town; int good; int workers; bool rural; bool mine; const char *about; } WorkDef;

typedef struct World World;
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
    int startDay, startYear;    /* calendar: day of the year the game begins (0 = no calendar) */
    const SeasonDef *seasons; int seasonCount;
    bool shipOnlySea;       /* caravans hire no coastal boats: the sea is for your ships */
    int kontorPct;          /* better prices for you at Kontor towns (you're a League merchant) */
    const MineDef *mines; int mineCount;
    const ExportDef *exports; int exportCount;
    const RoadDef *roads; int roadCount;
    const WorkDef *works; int workCount;
    const PopDef *pops; int popCount;   /* townspeople by class (people.h); may be empty */
    float moneyStock;       /* d of each realm's coin in circulation at the start (0 = no minting) */
    /* Island maps (world_add_island_tiles): the land kept, the sea around it,
     * and what reworks the tiles before the towns go in. */
    bool (*keep)(float lat, float lon);
    int seaRing;
    void (*dress)(World *w);
    const float *tileDays;  /* days per level-5 tile by terrain, < 0 = no way through (NULL = travel_tile_days) */
    TradeBook tradeBook;    /* which set of professions its traders follow (npc.h) */
    struct { int good, count; } outfit[4];   /* what you set out with (none: a packhorse and wool) */
    bool shipping;          /* the towns trade with each other (shipping.h) */
} WorldDef;

enum { WORLD_ID_EARTH = 0, WORLD_ID_HANSE = 1, WORLD_ID_WASTELAND = 2 };

extern const WorldDef WORLD_EARTH_1300;     /* world_earth.c */
extern const WorldDef WORLD_HANSE_1400;     /* world_hanse.c */
extern const WorldDef WORLD_WASTELAND;      /* world_wasteland.c */

typedef struct WorldRoad { int road; int *tiles; int count; } WorldRoad;   /* road: index into def->roads */

struct World {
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
    bool island;            /* only some of the box is stored (world_add_island_tiles): draw just those tiles */
    float boxLat0, boxLat1, boxLon0, boxLon1;
    int64_t *cellKeys;      /* open addressing, cellCap slots, -1 = empty */
    int *cellTile;
    int cellCap;

    int tileCount;
    Tile *tiles;            /* geometry: centre, corners, neighbours */

    /* Per-tile data, all tileCount long. */
    Terrain *terrain;
    const TerrainSkin *skin;   /* NULL = the usual names and colours */
    float *lat, *lon;       /* degrees */
    float *elevation;       /* metres */
    float *precip;          /* mm/yr, < 0 unknown */
    int8_t *realm;          /* -1 = unclaimed */
    int16_t *city;          /* -1 = none */
    uint8_t *river;         /* navigable river through the tile: 0 none, else 255 x weight
                             * (regional worlds with river data; NULL otherwise) */
    uint8_t *estuary;       /* river tiles: steps up the river from the sea (0 = sea water,
                             * 255 = farther or not a river); for sea ships on estuaries */

    uint8_t *road;          /* 1 on a road tile (NULL: no roads in this world) */
    float *roadCond;        /* road tiles' repair, 0..1 (1 = sound): how much quicker they are */
    /* Each stretch of road between two towns, as tiles, for drawing. */
    struct WorldRoad *roadPaths; int roadPathCount;

    Realm realms[WORLD_MAX_REALMS];
    int realmCount;
    City cities[WORLD_MAX_CITIES];
    int cityCount;

    Npc *npcs;
    int npcCount;
    unsigned char *abroad;  /* the wasteland: 1 = over the Texas line (TRAVEL_OUT), else NULL */
    struct Site *sites; int siteCount;        /* places to scavenge (scavenge.h) */
    struct Person *people;  /* the townspeople, town by town (people.h); not saved */
    int peopleCount;
    int supplyDay;          /* town surpluses have faded up to this day */
    struct TradeLink *links; int linkCount;   /* trade between the towns (shipping.h); not saved */
    float *linkFlow;        /* linkCount x GOOD_COUNT: d carried lately, + = a to b */
#define WORLD_MAX_MINES 16
    bool mineShut[WORLD_MAX_MINES];   /* closed by its realm (mint.h) */
#define WORLD_MAX_WORKS 32
    float workYear[WORLD_MAX_WORKS];  /* this year's output of each work, 1 = an ordinary year (works.h) */
    int workYearOf;                   /* the year workYear was rolled for (0 = not yet) */
    int workStaff[WORLD_MAX_WORKS];   /* townspeople hired at each work (people.h); 0 = use its headcount */

    /* Precomputed line work for the renderer. */
    Segment *coast;   int coastCount;
    Segment *borders; int borderCount;
};

/* Texas after the bombs: its own words and money. */
bool world_is_wasteland(const World *w);
const char *world_terrain_name(const World *w, Terrain t);
Color       world_terrain_color(const World *w, Terrain t);

/* Build the historical Earth (c. 1300) at the given subdivision level. */
bool world_build_earth(World *w, int subdivisions, float radius, uint32_t seed);
bool world_build_earth_ex(World *w, int subdivisions, float radius, uint32_t seed, WorldDetail detail);

/* A huge map with no stored tiles: terrain is sampled where it's drawn. */
bool world_build_implicit(World *w, int level, float radius, uint32_t seed);

/* Give an implicit map stored tiles inside a lat/lon box (degrees): terrain,
 * neighbours and coast lines, like a small stored world. Neighbours outside
 * the box point back at the tile itself, so walks and routes stop there. */
bool world_add_region_tiles(World *w, float lat0, float lat1, float lon0, float lon1);
/* An island map: the box's tiles, then only the land that keep() accepts
 * and the sea within `ring` tiles of it. Everything else (other countries'
 * coasts, open ocean) is dropped and the map floats in empty space. */
/* wholeLand: keep a landmass whole if any of it is accepted (islands);
 * otherwise cut the land exactly where keep() says (states on a continent). */
bool world_add_island_tiles(World *w, const float box[4], bool (*keep)(float lat, float lon), int ring, bool wholeLand);
/* The stored tile of a grid cell on a regional map, or -1 outside the box. */
int  world_tile_of_cell(const World *w, GeoCell c);

/* Terrain at a direction on the Earth (one sample), for implicit maps.
 * cellDeg is the tile size, so the finest data that helps gets used. */
Terrain world_terrain_at(Vector3 dir, float cellDeg, uint32_t hash, float *lat, float *lon, float *elevation, float *precip);

/* Average distance between neighbouring tile centres (same units as radius). */
float world_tile_spacing(const World *w);
/* The same in kilometres. */
float world_tile_km(const World *w);
/* A regional world (def->level > 0): the implicit grid, its box stored as
 * tiles, then the definition's realms, cities and traders on them. */
bool world_build_regional(World *w, const WorldDef *def, float radius, uint32_t seed);

/* ------------------------------------------------ the year */

/* Day of the year (1..365) of game day `day`, or 0 if this world keeps no
 * calendar (Earth counts days only). */
int  world_day_of_year(const World *w, int day);
/* The calendar year of game day `day` (0 without a calendar). */
int  world_year(const World *w, int day);
/* "4 May 1400" ("" without a calendar); short drops the year. */
void world_date_text(const World *w, int day, bool withYear, char *out, int len);
/* "15 Aug" for a day of the year. */
void world_doy_text(int doy, char *out, int len);
/* The game day on which day-of-year `doy` next comes, on or after `day`. */
int  world_next_doy(const World *w, int day, int doy);
/* Price change (percent) of a good at a town on a day, from its season. */
int  world_season_pct(const World *w, int city, int good, int day);
/* The season of a good at a town, or NULL. */
const SeasonDef *world_season(const World *w, int city, int good);
bool world_in_season(const SeasonDef *s, int doy);
/* Whether caravans can enter a tile by hired boat here. */
bool world_caravan_boats(const World *w);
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
