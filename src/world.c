/* world.c - builds the historical Earth (c. 1300) on the hex sphere. */
#include "world.h"
#include "earth.h"
#include "hydro.h"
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
    [TERRAIN_LAKE]      = { "Lake",       {  92, 134, 160, 255 }, true  },
    [TERRAIN_MARSH]     = { "Marsh",      { 128, 152, 128, 255 }, false },
    [TERRAIN_HEATH]     = { "Heath",      { 168, 164, 122, 255 }, false },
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

/* Smooth value noise on the sphere, so forests, heaths and clearings form
 * patches tens of km across instead of a per-tile speckle. */
static float lattice(int x, int y, int z)
{
    uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u;
    return hash01(h);
}

static float value_noise(Vector3 p)
{
    int xi = (int)floorf(p.x), yi = (int)floorf(p.y), zi = (int)floorf(p.z);
    float fx = p.x - xi, fy = p.y - yi, fz = p.z - zi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy); fz = fz * fz * (3 - 2 * fz);
    float c[2][2][2];
    for (int dz = 0; dz < 2; dz++)
        for (int dy = 0; dy < 2; dy++)
            for (int dx = 0; dx < 2; dx++) c[dz][dy][dx] = lattice(xi + dx, yi + dy, zi + dz);
    float x00 = Lerp(c[0][0][0], c[0][0][1], fx), x10 = Lerp(c[0][1][0], c[0][1][1], fx);
    float x01 = Lerp(c[1][0][0], c[1][0][1], fx), x11 = Lerp(c[1][1][0], c[1][1][1], fx);
    return Lerp(Lerp(x00, x10, fy), Lerp(x01, x11, fy), fz);
}

/* Fractal noise with features about featureKm across, roughly 0..1. */
static float fbm(Vector3 dir, float featureKm, int octaves)
{
    float f = 6371.0f / featureKm, amp = 0.5f, sum = 0, norm = 0;
    for (int o = 0; o < octaves; o++) {
        sum += amp * value_noise(Vector3Scale(dir, f));
        norm += amp;
        f *= 2.03f; amp *= 0.5f;
    }
    return sum / norm;
}

/* Land cover c. 1300. South of the Alps and outside Europe, rainfall decides
 * (as before). Across temperate and northern Europe, where the rainfall data
 * stops at 50 N, cover follows what the medieval landscape was like: forested
 * uplands, cleared lowland farmland with woods, heath on the sandy northern
 * plain, marsh on the low coasts and fens, and bog-dotted boreal forest. */
static Terrain classify_land(Vector3 dir, float lat, float lon, float elev, float precip)
{
    float t = estimate_temperature(lat, elev);
    if (elev > 3800.0f) return (t < -4.0f) ? TERRAIN_SNOW : TERRAIN_MOUNTAINS;
    if (t < -6.0f) return TERRAIN_SNOW;
    if (elev > 2000.0f) return TERRAIN_MOUNTAINS;
    if (t < -1.0f) return TERRAIN_TUNDRA;

    float woods = fbm(dir, 70.0f, 4);              /* large forest patches */
    float fine = fbm(Vector3Add(dir, (Vector3){ 3.1f, 1.7f, 2.3f }), 18.0f, 3);
    float n = woods * 0.8f + fine * 0.2f;

    /* Europe north of the Mediterranean, with a ragged southern edge. */
    float edge = 45.5f + 3.0f * (fbm(dir, 150.0f, 2) - 0.5f);
    bool europe = lon > -12.0f && lon < 45.0f && lat > edge;
    if (europe || precip < 0.0f) {
        if (elev > 1200.0f) return n > 0.55f ? TERRAIN_FOREST : TERRAIN_HILLS;
        if (t < 4.5f) {                            /* boreal: forest and bog */
            if (elev < 200.0f && fine < 0.36f) return TERRAIN_MARSH;
            return n > 0.30f ? TERRAIN_FOREST : TERRAIN_PLAINS;
        }
        if (elev > 650.0f) return n > 0.36f ? TERRAIN_FOREST : TERRAIN_HILLS;
        if (elev > 280.0f) return n > 0.42f ? TERRAIN_FOREST : TERRAIN_PLAINS;
        if (elev < 4.0f && fine > 0.30f) return TERRAIN_MARSH;          /* fens and coastal marsh */
        bool sandy = lat > 51.8f && lat < 56.5f && lon > 4.5f && lon < 17.0f && elev < 110.0f;
        if (sandy && woods < 0.45f && fine > 0.46f) return TERRAIN_HEATH;
        if (n > 0.56f) return TERRAIN_FOREST;
        return TERRAIN_PLAINS;
    }

    precip *= 0.75f + 0.6f * n;                    /* break up uniform bands */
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

        int landVotes = 0, samples = 0, precipN = 0, lakeVotes = 0;
        float elevLand = 0, elevAll = 0, precipSum = 0;
        for (int k = -1; k < t->cornerCount; k++) {
            /* corners pulled halfway in so we sample this tile, not its neighbours */
            Vector3 p = (k < 0) ? t->center : Vector3Lerp(t->center, t->corners[k], 0.5f);
            float la, lo;
            earth_unit_to_latlon(p, &la, &lo);
            EarthSample s = earth_sample(la, lo);
            if (s.land && hydro_is_lake(la, lo)) { s.land = false; lakeVotes++; }
            samples++;
            elevAll += s.elevation;
            if (s.land) { landVotes++; elevLand += s.elevation; }
            if (s.precip >= 0) { precipSum += s.precip; precipN++; }
        }
        bool land = landVotes * 2 > samples;
        w->elevation[i] = land ? elevLand / landVotes : elevAll / samples;
        if (land && w->elevation[i] < 0) w->elevation[i] = 0; /* below-sea-level land (Caspian depression) */
        w->precip[i] = precipN ? precipSum / precipN : -1.0f;
        w->terrain[i] = land ? classify_land(Vector3Normalize(t->center), w->lat[i], w->lon[i], w->elevation[i], w->precip[i])
                             : (lakeVotes * 2 > samples ? TERRAIN_LAKE : classify_water(w->lat[i], w->elevation[i]));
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
    if (s.land && hydro_is_lake(lat, lon)) {
        if (latOut) *latOut = lat;
        if (lonOut) *lonOut = lon;
        if (elevOut) *elevOut = s.elevation;
        if (precipOut) *precipOut = s.precip;
        return TERRAIN_LAKE;
    }
    float elev = s.elevation;
    if (s.land && elev < 0) elev = 0;
    if (latOut) *latOut = lat;
    if (lonOut) *lonOut = lon;
    if (elevOut) *elevOut = elev;
    if (precipOut) *precipOut = s.precip;
    (void)hash;
    return s.land ? classify_land(Vector3Normalize(dir), lat, lon, elev, s.precip) : classify_water(lat, elev);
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
