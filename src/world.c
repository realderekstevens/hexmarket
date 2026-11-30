/* world.c - builds the historical Earth (c. 1300) on the hex sphere. */
#include "world.h"
#include "earth.h"
#include "theme.h"
#include "raymath.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Found by tools/find_rotation.py: turns the grid so all 12 pentagons sit in
 * open ocean (each at least 4 degrees from any coast). */
#define EARTH_GRID_ROTATION (Quaternion){ -0.277617f, -0.425228f, 0.684979f, 0.522412f }

/* Land tiles further than this from every city are unclaimed. */
#define REALM_REACH_DEG 15.0f

/* ---------------------------------------------------------------- terrain */

static const struct { const char *name; Color color; bool water; } TERRAIN_INFO[TERRAIN_COUNT] = {
    [TERRAIN_DEEP_SEA]  = { "Deep sea",   {  39,  55,  80, 255 }, true  },
    [TERRAIN_SEA]       = { "Sea",        {  52,  74, 106, 255 }, true  },
    [TERRAIN_SHALLOWS]  = { "Shallows",   {  76, 108, 146, 255 }, true  },
    [TERRAIN_SEA_ICE]   = { "Sea ice",    { 196, 206, 222, 255 }, true  },
    [TERRAIN_PLAINS]    = { "Plains",     { 163, 190, 140, 255 }, false },
    [TERRAIN_STEPPE]    = { "Steppe",     { 196, 196, 140, 255 }, false },
    [TERRAIN_DESERT]    = { "Desert",     { 226, 200, 146, 255 }, false },
    [TERRAIN_FOREST]    = { "Forest",     { 106, 145, 108, 255 }, false },
    [TERRAIN_JUNGLE]    = { "Jungle",     {  80, 124,  96, 255 }, false },
    [TERRAIN_TUNDRA]    = { "Tundra",     { 150, 166, 160, 255 }, false },
    [TERRAIN_HILLS]     = { "Hills",      { 176, 166, 128, 255 }, false },
    [TERRAIN_MOUNTAINS] = { "Mountains",  { 132, 126, 138, 255 }, false },
    [TERRAIN_SNOW]      = { "Snow",       { 236, 239, 244, 255 }, false },
};

const char *terrain_name(Terrain t) { return TERRAIN_INFO[t].name; }
Color terrain_color(Terrain t) { return TERRAIN_INFO[t].color; }
bool terrain_is_water(Terrain t) { return TERRAIN_INFO[t].water; }

/* ------------------------------------------------------ realms and cities */

typedef struct { const char *name; Color color; } RealmDef;
typedef struct { const char *name; float lat, lon; int realm; bool capital; } CityDef;

static const RealmDef REALMS[R_COUNT] = {
    [R_ENGLAND]   = { "Kingdom of England",      { 191,  97, 106, 255 } },
    [R_FRANCE]    = { "Kingdom of France",       {  94, 129, 172, 255 } },
    [R_HRE]       = { "Holy Roman Empire",       { 235, 203, 139, 255 } },
    [R_ITALY]     = { "Italian Republics",       { 143, 188, 187, 255 } },
    [R_BYZANTIUM] = { "Byzantine Empire",        { 180, 142, 173, 255 } },
    [R_MAMLUK]    = { "Mamluk Sultanate",        { 208, 135, 112, 255 } },
    [R_ILKHANATE] = { "Ilkhanate",               { 136, 192, 208, 255 } },
    [R_HORDE]     = { "Golden Horde",            { 214, 170, 100, 255 } },
    [R_CHAGATAI]  = { "Chagatai Khanate",        { 163, 190, 140, 255 } },
    [R_YUAN]      = { "Yuan Dynasty",            { 210, 120, 140, 255 } },
};

static const CityDef CITIES[] = {
    { "London",         51.51f,  -0.13f, R_ENGLAND,   true  },
    { "Paris",          48.86f,   2.35f, R_FRANCE,    true  },
    { "Bruges",         51.21f,   3.22f, R_FRANCE,    false },
    { "Marseille",      43.30f,   5.37f, R_FRANCE,    false },
    { "Prague",         50.08f,  14.44f, R_HRE,       true  },
    { "Lubeck",         53.87f,  10.69f, R_HRE,       false },
    { "Cologne",        50.94f,   6.96f, R_HRE,       false },
    { "Nuremberg",      49.45f,  11.08f, R_HRE,       false },
    { "Venice",         45.44f,  12.33f, R_ITALY,     true  },
    { "Genoa",          44.41f,   8.93f, R_ITALY,     false },
    { "Florence",       43.77f,  11.26f, R_ITALY,     false },
    { "Constantinople", 41.01f,  28.98f, R_BYZANTIUM, true  },
    { "Thessalonica",   40.64f,  22.94f, R_BYZANTIUM, false },
    { "Trebizond",      41.00f,  39.72f, R_BYZANTIUM, false },
    { "Cairo",          30.04f,  31.24f, R_MAMLUK,    true  },
    { "Alexandria",     31.20f,  29.92f, R_MAMLUK,    false },
    { "Damascus",       33.51f,  36.29f, R_MAMLUK,    false },
    { "Tabriz",         38.08f,  46.29f, R_ILKHANATE, true  },
    { "Baghdad",        33.31f,  44.36f, R_ILKHANATE, false },
    { "Hormuz",         27.10f,  56.45f, R_ILKHANATE, false },
    { "Sarai",          47.20f,  47.40f, R_HORDE,     true  },
    { "Kaffa",          45.03f,  35.38f, R_HORDE,     false },
    { "Novgorod",       58.52f,  31.27f, R_HORDE,     false },
    { "Samarkand",      39.65f,  66.96f, R_CHAGATAI,  true  },
    { "Bukhara",        39.77f,  64.42f, R_CHAGATAI,  false },
    { "Kashgar",        39.47f,  75.99f, R_CHAGATAI,  false },
    { "Khanbaliq",      39.90f, 116.40f, R_YUAN,      true  },
    { "Hangzhou",       30.27f, 120.15f, R_YUAN,      false },
    { "Quanzhou",       24.87f, 118.68f, R_YUAN,      false },
    { "Dunhuang",       40.14f,  94.66f, R_YUAN,      false },
};
#define CITY_COUNT ((int)(sizeof(CITIES) / sizeof(CITIES[0])))

/* ----------------------------------------------------------------- helpers */

static float hash01(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return (x & 0xFFFFFF) / (float)0xFFFFFF;
}

/* Rough annual mean temperature (C) from latitude and altitude. */
static float estimate_temperature(float lat, float elevation)
{
    float a = fabsf(lat);
    float t = 28.0f - 0.5f * fmaxf(0.0f, a - 12.0f);
    if (elevation > 0) t -= 6.5f * elevation / 1000.0f;
    return t;
}

static Terrain classify_land(float lat, float elev, float precip, float noise)
{
    float t = estimate_temperature(lat, elev);
    if (elev > 3800.0f) return (t < -4.0f) ? TERRAIN_SNOW : TERRAIN_MOUNTAINS;
    if (t < -6.0f) return TERRAIN_SNOW;
    if (elev > 2000.0f) return TERRAIN_MOUNTAINS;
    if (t < -1.0f) return TERRAIN_TUNDRA;

    if (precip < 0.0f) {                 /* outside CHIRPS coverage (>50 deg) */
        if (t < 3.0f) return TERRAIN_FOREST;   /* boreal forest */
        precip = 650.0f;                 /* temperate default, varied below */
    }
    precip *= 0.75f + 0.6f * noise;      /* break up uniform bands */

    if (elev > 1200.0f && precip >= 200.0f) return TERRAIN_HILLS;
    if (precip < 200.0f) return TERRAIN_DESERT;
    if (precip < 450.0f) return TERRAIN_STEPPE;
    if (t >= 20.0f && precip > 1600.0f) return TERRAIN_JUNGLE;
    if (precip >= 900.0f) return TERRAIN_FOREST;
    return TERRAIN_PLAINS;
}

static Terrain classify_water(float lat, float elev)
{
    if (lat > 72.0f || lat < -68.0f) return TERRAIN_SEA_ICE;
    if (elev > -150.0f) return TERRAIN_SHALLOWS;
    if (elev > -2000.0f) return TERRAIN_SEA;
    return TERRAIN_DEEP_SEA;
}

static float angle_deg(Vector3 a, Vector3 b)
{
    float d = Vector3DotProduct(Vector3Normalize(a), Vector3Normalize(b));
    return acosf(Clamp(d, -1.0f, 1.0f)) * RAD2DEG;
}

int world_tile_nearest_from(const World *w, Vector3 p, int start)
{
    /* Greedy walk over neighbours: on a Voronoi tiling of the sphere, moving
     * to whichever neighbour is closer always ends at the nearest tile. */
    Vector3 d = Vector3Normalize(p);
    int cur = (start >= 0 && start < w->tileCount) ? start : 0;
    float curDot = Vector3DotProduct(d, w->tiles[cur].center);
    for (;;) {
        const Tile *t = &w->tiles[cur];
        int next = -1;
        for (int k = 0; k < t->cornerCount; k++) {
            float dot = Vector3DotProduct(d, w->tiles[t->neighbors[k]].center);
            if (dot > curDot) { curDot = dot; next = t->neighbors[k]; }
        }
        if (next < 0) return cur;
        cur = next;
    }
}

int world_tile_nearest(const World *w, Vector3 p)
{
    return world_tile_nearest_from(w, p, 0);
}

float world_tile_spacing(const World *w)
{
    if (w->grid) return 1.1071487f / (float)w->grid->N * w->radius;
    const Tile *t = &w->tiles[w->tileCount / 2];
    return Vector3Distance(t->center, w->tiles[t->neighbors[0]].center);
}

/* Edge between tile and its k-th neighbour runs between corners k and k+1. */
static Segment tile_edge(const Tile *t, int k)
{
    return (Segment){ t->corners[k], t->corners[(k + 1) % t->cornerCount] };
}

/* ------------------------------------------------------------------- build */

bool world_build_earth(World *w, int subdivisions, float radius, uint32_t seed)
{
    return world_build_earth_ex(w, subdivisions, radius, seed, WORLD_FULL);
}

bool world_build_earth_ex(World *w, int subdivisions, float radius, uint32_t seed, WorldDetail detail)
{
    memset(w, 0, sizeof(*w));
    w->name = detail == WORLD_FULL ? "Earth, Anno 1300" : "Hex stress test";
    w->detail = detail;
    w->radius = radius;
    w->subdivisions = subdivisions;
    w->seed = seed;
    w->travelScale = ldexpf(1.0f, 5 - subdivisions);
    w->cellCount = 10LL * (1LL << (2 * subdivisions)) + 2;

    SphereMesh sm = BuildSphereMesh(subdivisions, radius);
    int pentagons = 0;
    w->tiles = BuildTiles(&sm, radius, &w->tileCount, &pentagons);
    SM_Free(&sm);
    if (!w->tiles) return false;

    /* Orient the grid on the Earth. */
    Quaternion q = EARTH_GRID_ROTATION;
    #pragma omp parallel for schedule(static)
    for (int i = 0; i < w->tileCount; i++) {
        Tile *t = &w->tiles[i];
        t->center = Vector3RotateByQuaternion(t->center, q);
        for (int k = 0; k < t->cornerCount; k++) t->corners[k] = Vector3RotateByQuaternion(t->corners[k], q);
    }

    int n = w->tileCount;
    w->terrain   = calloc(n, sizeof(Terrain));
    w->lat       = calloc(n, sizeof(float));
    w->lon       = calloc(n, sizeof(float));
    w->elevation = calloc(n, sizeof(float));
    w->precip    = calloc(n, sizeof(float));
    w->realm     = malloc(n * sizeof(int8_t));
    w->city      = malloc(n * sizeof(int16_t));
    memset(w->realm, -1, n * sizeof(int8_t));
    for (int i = 0; i < n; i++) w->city[i] = -1;

    /* Terrain: sample the tile centre and its corners, majority decides land. */
    #pragma omp parallel for schedule(dynamic, 4096)
    for (int i = 0; i < n; i++) {
        Tile *t = &w->tiles[i];
        earth_unit_to_latlon(t->center, &w->lat[i], &w->lon[i]);

        int landVotes = 0, samples = 0, precipN = 0;
        float elevLand = 0, elevAll = 0, precipSum = 0;
        for (int k = -1; k < t->cornerCount; k++) {
            /* corners pulled halfway in so we sample this tile, not its neighbours */
            Vector3 p = (k < 0) ? t->center : Vector3Lerp(t->center, t->corners[k], 0.5f);
            float la, lo;
            earth_unit_to_latlon(p, &la, &lo);
            EarthSample s = earth_sample(la, lo);
            samples++;
            elevAll += s.elevation;
            if (s.land) { landVotes++; elevLand += s.elevation; }
            if (s.precip >= 0) { precipSum += s.precip; precipN++; }
        }
        bool land = landVotes * 2 > samples;
        w->elevation[i] = land ? elevLand / landVotes : elevAll / samples;
        if (land && w->elevation[i] < 0) w->elevation[i] = 0; /* below-sea-level land (Caspian depression) */
        w->precip[i] = precipN ? precipSum / precipN : -1.0f;
        w->terrain[i] = land ? classify_land(w->lat[i], w->elevation[i], w->precip[i], hash01((uint32_t)i * 2654435761u))
                             : classify_water(w->lat[i], w->elevation[i]);
    }
    /* Any open water touching land reads as shallows. (Only land/water is
     * read, which this pass never changes, so it parallelises safely.) */
    #pragma omp parallel for schedule(static)
    for (int i = 0; i < n; i++) {
        Terrain t = w->terrain[i];
        if (t != TERRAIN_SEA && t != TERRAIN_DEEP_SEA) continue;
        for (int k = 0; k < w->tiles[i].cornerCount; k++) {
            if (!terrain_is_water(w->terrain[w->tiles[i].neighbors[k]])) { w->terrain[i] = TERRAIN_SHALLOWS; break; }
        }
    }

    if (detail == WORLD_TERRAIN_ONLY) return true;

    /* Realms and cities. */
    w->realmCount = R_COUNT;
    for (int r = 0; r < R_COUNT; r++) w->realms[r] = (Realm){ REALMS[r].name, REALMS[r].color, -1 };

    w->cityCount = CITY_COUNT;
    for (int c = 0; c < CITY_COUNT; c++) {
        const CityDef *d = &CITIES[c];
        City *city = &w->cities[c];
        *city = (City){ d->name, d->lat, d->lon, d->realm, d->capital, -1, 0, 0 };
        if (d->capital) w->realms[d->realm].capital = c;

        Vector3 pos = earth_latlon_to_unit(d->lat, d->lon);
        int tile = world_tile_nearest(w, pos);
        if (terrain_is_water(w->terrain[tile])) {
            /* Coastal city landed on a sea tile: move to the closest land neighbour. */
            int best = -1;
            float bestDot = -2;
            for (int k = 0; k < w->tiles[tile].cornerCount; k++) {
                int nb = w->tiles[tile].neighbors[k];
                if (terrain_is_water(w->terrain[nb])) continue;
                float dot = Vector3DotProduct(pos, Vector3Normalize(w->tiles[nb].center));
                if (dot > bestDot) { bestDot = dot; best = nb; }
            }
            if (best >= 0) tile = best;
        }
        city->tile = tile;
        w->city[tile] = (int16_t)c;
    }

    /* Each land tile joins the realm of its nearest city, within reach. */
    for (int i = 0; i < n; i++) {
        if (terrain_is_water(w->terrain[i])) continue;
        float best = REALM_REACH_DEG;
        for (int c = 0; c < w->cityCount; c++) {
            float a = angle_deg(w->tiles[i].center, w->tiles[w->cities[c].tile].center);
            if (a < best) { best = a; w->realm[i] = (int8_t)w->cities[c].realm; }
        }
    }

    npcs_generate(w, seed);
    travellers_generate(w, seed);

    /* Line work: coastlines and realm borders. Count first, then allocate. */
    for (int pass = 0; pass < 2; pass++) {
    if (pass == 1) {
        w->coast = malloc(sizeof(Segment) * (w->coastCount + 1));
        w->borders = malloc(sizeof(Segment) * (w->borderCount + 1));
        w->coastCount = w->borderCount = 0;
    }
    for (int i = 0; i < n; i++) {
        Tile *t = &w->tiles[i];
        bool water = terrain_is_water(w->terrain[i]);
        for (int k = 0; k < t->cornerCount; k++) {
            int nb = t->neighbors[k];
            if (nb < i) continue; /* each shared edge once */
            bool nbWater = terrain_is_water(w->terrain[nb]);
            if (water != nbWater) { if (pass) w->coast[w->coastCount] = tile_edge(t, k); w->coastCount++; }
            else if (!water && w->realm[i] != w->realm[nb]) { if (pass) w->borders[w->borderCount] = tile_edge(t, k); w->borderCount++; }
        }
    }
    }
    return true;
}

Terrain world_terrain_at(Vector3 dir, float cellDeg, uint32_t hash, float *latOut, float *lonOut, float *elevOut, float *precipOut)
{
    float lat, lon;
    earth_unit_to_latlon(dir, &lat, &lon);
    EarthSample s = earth_sample_for(lat, lon, cellDeg);
    float elev = s.elevation;
    if (s.land && elev < 0) elev = 0;
    if (latOut) *latOut = lat;
    if (lonOut) *lonOut = lon;
    if (elevOut) *elevOut = elev;
    if (precipOut) *precipOut = s.precip;
    return s.land ? classify_land(lat, elev, s.precip, hash01(hash)) : classify_water(lat, elev);
}

bool world_build_implicit(World *w, int level, float radius, uint32_t seed)
{
    memset(w, 0, sizeof(*w));
    w->name = "Hex stress test";
    w->detail = WORLD_IMPLICIT;
    w->radius = radius;
    w->subdivisions = level;
    w->seed = seed;
    w->travelScale = ldexpf(1.0f, 5 - level);
    w->grid = malloc(sizeof(GeoGrid));
    geogrid_init(w->grid, level, EARTH_GRID_ROTATION);
    w->cellCount = geogrid_cell_count(w->grid);
    w->tileCount = w->cellCount > 2147483647LL ? 2147483647 : (int)w->cellCount;
    return true;
}

void world_free(World *w)
{
    free(w->grid);
    free(w->tiles); free(w->terrain); free(w->lat); free(w->lon);
    free(w->elevation); free(w->precip); free(w->realm); free(w->city);
    free(w->coast); free(w->borders); free(w->npcs);
    memset(w, 0, sizeof(*w));
}
