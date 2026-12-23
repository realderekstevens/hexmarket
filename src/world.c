/* world.c - builds the historical Earth (c. 1300) on the hex sphere. */
#include "world.h"
#include "scavenge.h"
#include "people.h"
#include "shipping.h"
#include "earth.h"
#include "hydro.h"
#include "travel.h"
#include "works.h"
#include "theme.h"
#include "raymath.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Found by tools/find_rotation.py: turns the grid so all 12 pentagons sit in
 * open ocean (each at least 4 degrees from any coast). */
#define EARTH_GRID_ROTATION (Quaternion){ -0.277617f, -0.425228f, 0.684979f, 0.522412f }

/* Land tiles further than this from every city are unclaimed. */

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
    [TERRAIN_HIGHWAY]   = { "Paved road", {  90,  90,  96, 255 }, false },
    [TERRAIN_DIRT_ROAD] = { "Dirt road",  { 200, 168, 120, 255 }, false },
    [TERRAIN_RUINS]     = { "Ruins",      { 130, 126, 126, 255 }, false },
    [TERRAIN_SCORCHED]  = { "Scorched earth", { 78, 64, 58, 255 }, false },
    [TERRAIN_HOT_ZONE]  = { "Hot zone",   { 134, 168,  52, 255 }, false },
    [TERRAIN_CRATER]    = { "Crater",     {  28,  24,  26, 255 }, false },
};

const char *terrain_name(Terrain t) { return TERRAIN_INFO[t].name; }
Color terrain_color(Terrain t) { return TERRAIN_INFO[t].color; }
bool terrain_is_water(Terrain t) { return TERRAIN_INFO[t].water; }
bool world_is_wasteland(const World *w) { return w && w->def && w->def->id == WORLD_ID_WASTELAND; }
const char *world_terrain_name(const World *w, Terrain t) { return w->skin && w->skin->type[t].name ? w->skin->type[t].name : terrain_name(t); }
Color world_terrain_color(const World *w, Terrain t) { return w->skin && w->skin->type[t].name ? w->skin->type[t].color : terrain_color(t); }

/* ------------------------------------------------------ realms and cities */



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

    /* Japan: forested mountains with rice plains on the lowlands and in the
     * basins. Tier-1 elevation averages away the peaks, so the bands sit
     * lower than the real tree line. (Korea's coast is left alone.) */
    bool japan = lat > 24.0f && lat < 46.0f && lon > 128.0f && lon < 146.5f && !(lat > 34.75f && lon < 130.5f);
    if (japan && precip >= 900.0f) {
        if (elev > 1150.0f) return n > 0.62f ? TERRAIN_FOREST : TERRAIN_MOUNTAINS;
        if (elev > 600.0f) return n > 0.46f ? TERRAIN_FOREST : TERRAIN_HILLS;
        if (elev < 5.0f && fine > 0.55f) return TERRAIN_MARSH;
        if (elev < 140.0f) return n > 0.60f ? TERRAIN_FOREST : TERRAIN_PLAINS;
        if (elev < 320.0f) return n > 0.40f ? TERRAIN_FOREST : TERRAIN_PLAINS;
        return TERRAIN_FOREST;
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

/* Realms, cities, traders and line work from a world definition, on a
 * world whose tiles and terrain are already built. */
static void world_populate(World *w, const WorldDef *def, uint32_t seed)
{
    int n = w->tileCount;
    w->def = def;
    w->realmCount = def->realmCount;
    for (int r = 0; r < def->realmCount; r++) w->realms[r] = (Realm){ def->realms[r].name, def->realms[r].color, -1 };

    w->cityCount = def->cityCount;
    for (int c = 0; c < def->cityCount; c++) {
        const CityDef *d = &def->cities[c];
        City *city = &w->cities[c];
        *city = (City){ .name = d->name, .lat = d->lat, .lon = d->lon, .realm = d->realm, .capital = d->capital, .yard = d->yard,
                        .kontor = d->kontor, .population = d->population, .tile = -1 };
        if (d->capital) w->realms[d->realm].capital = c;

        Vector3 pos = earth_latlon_to_unit(d->lat, d->lon);
        int tile = -1;
        if (w->island) tile = world_tile_of_cell(w, geogrid_locate(w->grid, pos));   /* ragged edges: no walking to it */
        if (tile < 0) tile = world_tile_nearest(w, pos);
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
        if (terrain_is_water(w->terrain[tile])) {
            /* Still at sea (fine maps): the nearest land tile within about 30 km. */
            int best = -1;
            float bestA = 0.3f;
            for (int i = 0; i < n; i++) {
                if (terrain_is_water(w->terrain[i])) continue;
                float a = angle_deg(pos, w->tiles[i].center);
                if (a < bestA) { bestA = a; best = i; }
            }
            if (best >= 0) tile = best;
        }
        city->tile = tile;
        w->city[tile] = (int16_t)c;
    }

    /* Each land tile joins the realm of its nearest city, within reach. */
    for (int i = 0; i < n; i++) {
        if (terrain_is_water(w->terrain[i])) continue;
        float best = def->realmReachDeg;
        for (int c = 0; c < w->cityCount; c++) {
            if (w->abroad && w->abroad[i] != w->abroad[w->cities[c].tile]) continue;    /* the state line holds */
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
}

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

    world_populate(w, &WORLD_EARTH_1300, seed);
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

int world_good_origin(const World *w, int good)
{
    if (!w->def || good < 0 || good >= GOOD_COUNT || w->def->origin[good] == NOT_IN_WORLD) return NO_REALM;
    return w->def->origin[good];
}

bool world_has_good(const World *w, int good)
{
    return !w->def || (good >= 0 && good < GOOD_COUNT && w->def->origin[good] != NOT_IN_WORLD);
}

/* ------------------------------------------------------------ regions */

static int64_t cell_key(const GeoGrid *g, int f, int i, int j)
{
    return ((int64_t)f * (g->N + 2) + i) * (g->N + 2) + j;
}

static uint32_t key_hash(int64_t k)
{
    uint64_t x = (uint64_t)k * 0x9E3779B97F4A7C15ull;
    return (uint32_t)(x >> 32);
}

static void cell_insert(World *w, int64_t key, int tile)
{
    uint32_t s = key_hash(key) & (uint32_t)(w->cellCap - 1);
    while (w->cellKeys[s] != -1) s = (s + 1) & (uint32_t)(w->cellCap - 1);
    w->cellKeys[s] = key;
    w->cellTile[s] = tile;
}

int world_tile_of_cell(const World *w, GeoCell c)
{
    if (!w->regional || !w->cellCap) return -1;
    int64_t key = cell_key(w->grid, c.f, c.i, c.j);
    uint32_t s = key_hash(key) & (uint32_t)(w->cellCap - 1);
    while (w->cellKeys[s] != -1) {
        if (w->cellKeys[s] == key) return w->cellTile[s];
        s = (s + 1) & (uint32_t)(w->cellCap - 1);
    }
    return -1;
}

static bool in_box(const World *w, float lat, float lon)
{
    return lat >= w->boxLat0 && lat <= w->boxLat1 && lon >= w->boxLon0 && lon <= w->boxLon1;
}

bool world_add_region_tiles(World *w, float lat0, float lat1, float lon0, float lon1)
{
    if (!w->grid || w->regional) return false;
    const GeoGrid *g = w->grid;
    int N = g->N;
    w->boxLat0 = lat0; w->boxLat1 = lat1; w->boxLon0 = lon0; w->boxLon1 = lon1;

    /* Pass 1: the owned cells inside the box, face by face (faces far from
     * the box are skipped). */
    Vector3 mid = earth_latlon_to_unit((lat0 + lat1) / 2, (lon0 + lon1) / 2);
    float reach = (fmaxf(lat1 - lat0, lon1 - lon0) * 0.5f + 40.0f) * DEG2RAD;   /* box half-size + a face's radius */
    GeoCell *cells = NULL;
    int count = 0, cap = 0;
    for (int f = 0; f < 20; f++) {
        if (acosf(Clamp(Vector3DotProduct(g->center[f], mid), -1, 1)) > reach) continue;
        for (int i = 0; i <= N; i++)
            for (int j = 0; i + j <= N; j++) {
                if (!geogrid_owns(g, f, i, j)) continue;
                float lat, lon;
                earth_unit_to_latlon(geogrid_pos(g, f, i, j), &lat, &lon);
                if (!in_box(w, lat, lon)) continue;
                if (count == cap) { cap = cap ? cap * 2 : 4096; cells = realloc(cells, sizeof(GeoCell) * cap); }
                cells[count++] = (GeoCell){ f, i, j };
            }
    }
    if (!count) { free(cells); return false; }

    w->cellCap = 1;
    while (w->cellCap < count * 2) w->cellCap <<= 1;
    w->cellKeys = malloc(sizeof(int64_t) * w->cellCap);
    w->cellTile = malloc(sizeof(int) * w->cellCap);
    for (int s = 0; s < w->cellCap; s++) w->cellKeys[s] = -1;
    w->regional = true;
    for (int t = 0; t < count; t++) cell_insert(w, cell_key(g, cells[t].f, cells[t].i, cells[t].j), t);

    int n = w->tileCount = count;
    w->tiles     = calloc(n, sizeof(Tile));
    w->terrain   = calloc(n, sizeof(Terrain));
    w->lat       = calloc(n, sizeof(float));
    w->lon       = calloc(n, sizeof(float));
    w->elevation = calloc(n, sizeof(float));
    w->precip    = calloc(n, sizeof(float));
    w->realm     = malloc(n * sizeof(int8_t));
    w->city      = malloc(n * sizeof(int16_t));
    memset(w->realm, -1, n * sizeof(int8_t));
    for (int i = 0; i < n; i++) w->city[i] = -1;

    /* Pass 2: geometry, neighbours (across each edge, in corner order, as
     * the line work expects) and the terrain the map draws. */
    float cellDeg = 63.43f / N;
    #pragma omp parallel for schedule(dynamic, 256)
    for (int t = 0; t < n; t++) {
        Tile *tile = &w->tiles[t];
        Vector3 c = geogrid_pos(g, cells[t].f, cells[t].i, cells[t].j), corners[6];
        int k = geogrid_corners(g, cells[t], corners);
        tile->id = t;
        tile->center = Vector3Scale(c, w->radius);
        tile->cornerCount = k;
        for (int e = 0; e < k; e++) {
            tile->corners[e] = Vector3Scale(corners[e], w->radius);
            Vector3 edgeMid = Vector3Normalize(Vector3Add(corners[e], corners[(e + 1) % k]));
            Vector3 across = Vector3Normalize(Vector3Subtract(Vector3Scale(edgeMid, 2.0f), c));
            int nb = world_tile_of_cell(w, geogrid_locate(g, across));
            tile->neighbors[e] = nb >= 0 ? nb : t;
        }
        w->terrain[t] = world_terrain_at(c, cellDeg, 0, &w->lat[t], &w->lon[t], &w->elevation[t], &w->precip[t]);
    }
    free(cells);
    /* Open water touching land reads as shallows (coastal boats). */
    for (int t = 0; t < n; t++) {
        Terrain tt = w->terrain[t];
        if (tt != TERRAIN_SEA && tt != TERRAIN_DEEP_SEA) continue;
        for (int e = 0; e < w->tiles[t].cornerCount; e++)
            if (!terrain_is_water(w->terrain[w->tiles[t].neighbors[e]])) { w->terrain[t] = TERRAIN_SHALLOWS; break; }
    }
    return true;
}

bool world_add_island_tiles(World *w, const float box[4], bool (*keep)(float lat, float lon), int ring, bool wholeLand)
{
    if (!world_add_region_tiles(w, box[0], box[1], box[2], box[3])) return false;
    int n = w->tileCount;

    /* Distance in tiles from the kept land, breadth-first over the box. */
    int *dist = malloc(sizeof(int) * n), *queue = malloc(sizeof(int) * n);
    int head = 0, tail = 0;
    /* A landmass is kept whole if any of it is accepted, so no island is cut
     * in two by keep()'s lines (Kunashir off Hokkaido). */
    #define ISLAND_LAND(t) (!terrain_is_water(w->terrain[t]) || w->terrain[t] == TERRAIN_LAKE)
    for (int t = 0; t < n; t++) dist[t] = -1;
    for (int t0 = 0; t0 < n; t0++) {
        if (!ISLAND_LAND(t0) || dist[t0] != -1) continue;
        int from = tail;
        bool ok = false;
        queue[tail++] = t0;
        dist[t0] = -2;      /* seen */
        for (int q = from; q < tail; q++) {
            int t = queue[q];
            ok |= keep(w->lat[t], w->lon[t]);
            for (int e = 0; e < w->tiles[t].cornerCount; e++) {
                int nb = w->tiles[t].neighbors[e];
                if (dist[nb] != -1 || !ISLAND_LAND(nb)) continue;
                dist[nb] = -2;
                queue[tail++] = nb;
            }
        }
        if (!ok) { tail = from; continue; }     /* a foreign landmass: not a seed */
        int to = from;
        for (int q = from; q < tail; q++)       /* cut land: only the accepted part */
            if (wholeLand || keep(w->lat[queue[q]], w->lon[queue[q]])) { dist[queue[q]] = 0; queue[to++] = queue[q]; }
        tail = to;
    }
    for (int t = 0; t < n; t++) if (dist[t] == -2) dist[t] = -1;
    #undef ISLAND_LAND
    while (head < tail) {
        int t = queue[head++];
        if (dist[t] >= ring) continue;
        for (int e = 0; e < w->tiles[t].cornerCount; e++) {
            int nb = w->tiles[t].neighbors[e];
            if (dist[nb] >= 0) continue;
            dist[nb] = dist[t] + 1;
            queue[tail++] = nb;
        }
    }
    /* Keep the land and the sea around it; drop foreign land in the ring. */
    uint8_t *kept = malloc(n);
    for (int t = 0; t < n; t++) kept[t] = dist[t] == 0 || (dist[t] > 0 && terrain_is_water(w->terrain[t]) && w->terrain[t] != TERRAIN_LAKE);

    /* Smooth the rim: fill sea notches (4+ kept neighbours) and cut sea spurs
     * (2 or fewer), a few rounds. Land is never cut, foreign land never added. */
    uint8_t *next = malloc(n);
    for (int round = 0; round < 4; round++) {
        bool changed = false;
        for (int t = 0; t < n; t++) {
            next[t] = kept[t];
            if (dist[t] == 0) continue;
            bool sea = terrain_is_water(w->terrain[t]) && w->terrain[t] != TERRAIN_LAKE;
            if (!sea) continue;
            int k = 0, edges = w->tiles[t].cornerCount;
            for (int e = 0; e < edges; e++) {
                int nb = w->tiles[t].neighbors[e];
                k += nb != t && kept[nb];
            }
            if (!kept[t] && k >= 4) next[t] = 1;
            else if (kept[t] && k <= 2) next[t] = 0;
            changed |= next[t] != kept[t];
        }
        memcpy(kept, next, n);
        if (!changed) break;
    }
    free(next);

    /* Cut land leaves holes where the outline misses a bay's shore or a
     * barrier island: whatever can't be reached from outside is filled. */
    if (!wholeLand) {
        uint8_t *outside = calloc(n, 1);
        head = tail = 0;
        for (int t = 0; t < n; t++) {
            bool edge = false;
            for (int e = 0; e < w->tiles[t].cornerCount; e++) edge |= w->tiles[t].neighbors[e] == t;
            if (edge && !kept[t]) { outside[t] = 1; queue[tail++] = t; }
        }
        while (head < tail) {
            int t = queue[head++];
            for (int e = 0; e < w->tiles[t].cornerCount; e++) {
                int nb = w->tiles[t].neighbors[e];
                if (kept[nb] || outside[nb]) continue;
                outside[nb] = 1;
                queue[tail++] = nb;
            }
        }
        for (int t = 0; t < n; t++) if (!outside[t]) kept[t] = 1;
        free(outside);
    }

    /* Only the largest connected piece stays: no stray islets or sea specks. */
    int *piece = dist;      /* reused: piece id per tile, -1 = not kept */
    for (int t = 0; t < n; t++) piece[t] = -1;
    int best = -1, bestSize = 0, pieces = 0;
    for (int t0 = 0; t0 < n; t0++) {
        if (!kept[t0] || piece[t0] >= 0) continue;
        head = tail = 0;
        queue[tail++] = t0;
        piece[t0] = pieces;
        while (head < tail) {
            int t = queue[head++];
            for (int e = 0; e < w->tiles[t].cornerCount; e++) {
                int nb = w->tiles[t].neighbors[e];
                if (!kept[nb] || piece[nb] >= 0) continue;
                piece[nb] = pieces;
                queue[tail++] = nb;
            }
        }
        if (tail > bestSize) { bestSize = tail; best = pieces; }
        pieces++;
    }
    int *remap = queue, m = 0;
    for (int t = 0; t < n; t++) remap[t] = piece[t] == best && best >= 0 ? m++ : -1;
    free(kept);
    free(dist);
    for (int t = 0; t < n; t++) {
        int to = remap[t];
        if (to < 0) continue;
        Tile tile = w->tiles[t];
        tile.id = to;
        for (int e = 0; e < tile.cornerCount; e++) {
            int nb = remap[tile.neighbors[e]];
            tile.neighbors[e] = nb >= 0 ? nb : to;    /* off the map: points back at itself */
        }
        w->tiles[to] = tile;
        w->terrain[to] = w->terrain[t];
        w->lat[to] = w->lat[t]; w->lon[to] = w->lon[t];
        w->elevation[to] = w->elevation[t]; w->precip[to] = w->precip[t];
        w->realm[to] = w->realm[t]; w->city[to] = w->city[t];
    }
    free(queue);
    w->tileCount = m;

    /* The cell hash names only the tiles that are left. */
    w->cellCap = 1;
    while (w->cellCap < m * 2) w->cellCap <<= 1;
    w->cellKeys = realloc(w->cellKeys, sizeof(int64_t) * w->cellCap);
    w->cellTile = realloc(w->cellTile, sizeof(int) * w->cellCap);
    for (int s = 0; s < w->cellCap; s++) w->cellKeys[s] = -1;
    for (int t = 0; t < m; t++) {
        GeoCell c = geogrid_locate(w->grid, w->tiles[t].center);
        cell_insert(w, cell_key(w->grid, c.f, c.i, c.j), t);
    }
    w->island = true;
    return true;
}

/* River lanes: every stored tile a river passes through, with the largest
 * river's weight (the great rivers 255, streams ~50). Rivers are sampled at a
 * third of a tile so a river's tiles form a connected chain. */
static void mark_rivers(World *w)
{
    if (!hydro_loaded() || !w->regional || !w->grid) return;
    w->river = calloc((size_t)w->tileCount, 1);
    float stepDeg = world_tile_spacing(w) / w->radius * RAD2DEG / 3.0f;
    for (int r = 0; r < hydro_river_count(); r++) {
        const HydroRiver *hr = hydro_river(r);
        uint8_t wt = (uint8_t)Clamp(hr->weight * 255.0f, 1.0f, 255.0f);
        for (int k = 0; k + 1 < hr->count; k++) {
            Vector2 a = hr->ll[k], b = hr->ll[k + 1];
            float d = fmaxf(fabsf(b.y - a.y), fabsf(b.x - a.x) * cosf(a.y * DEG2RAD));
            int n = (int)ceilf(d / stepDeg);
            for (int i = 0; i <= n; i++) {
                float t = n ? (float)i / n : 0.0f;
                Vector3 dir = earth_latlon_to_unit(Lerp(a.y, b.y, t), Lerp(a.x, b.x, t));
                int tile = world_tile_of_cell(w, geogrid_locate(w->grid, dir));
                if (tile >= 0 && w->river[tile] < wt) w->river[tile] = wt;
            }
        }
    }
    int *queue = malloc(sizeof(int) * (size_t)w->tileCount);
    int head = 0, tail = 0;

    /* The river lines stop where the estuary begins (the Elbe at Hamburg,
     * the Thames below London), often a few marsh tiles short of the sea on
     * these hexes. Join each big river's ends to the nearest sea within
     * ESTUARY_GAP tiles, so the lane reaches open water. */
    enum { ESTUARY_GAP = 8 };
    int *parent = malloc(sizeof(int) * (size_t)w->tileCount);
    uint8_t *depth = malloc((size_t)w->tileCount);
    for (int r = 0; r < hydro_river_count(); r++) {
        const HydroRiver *hr = hydro_river(r);
        uint8_t wt = (uint8_t)Clamp(hr->weight * 255.0f, 1.0f, 255.0f);
        if (wt < 100 || hr->count < 2) continue;   /* 100 = RIVER_NAVIGABLE (vessel.h) */
        for (int end = 0; end < 2; end++) {
            Vector2 p = hr->ll[end ? hr->count - 1 : 0];
            int start = world_tile_of_cell(w, geogrid_locate(w->grid, earth_latlon_to_unit(p.y, p.x)));
            if (start < 0) continue;
            head = tail = 0;
            queue[tail++] = start;
            parent[start] = -1;
            depth[start] = 0;
            int found = -1;
            /* Visited marks live in parent: reset the touched tiles afterwards. */
            while (head < tail && found < 0) {
                int t = queue[head++];
                Terrain tt = w->terrain[t];
                if (tt == TERRAIN_SHALLOWS || tt == TERRAIN_SEA || tt == TERRAIN_DEEP_SEA) { found = t; break; }
                if (depth[t] >= ESTUARY_GAP) continue;
                const Tile *tl = &w->tiles[t];
                for (int k = 0; k < tl->cornerCount; k++) {
                    int nb = tl->neighbors[k];
                    bool seen = false;
                    for (int q = 0; q < tail && !seen; q++) seen = queue[q] == nb;
                    if (seen) continue;
                    parent[nb] = t;
                    depth[nb] = (uint8_t)(depth[t] + 1);
                    queue[tail++] = nb;
                }
            }
            for (int t = found >= 0 ? parent[found] : -1; t >= 0; t = parent[t])
                if (w->river[t] < wt) w->river[t] = wt;
        }
    }
    free(parent);
    free(depth);

    /* Estuaries: breadth-first from sea water up the navigable rivers. */
    w->estuary = malloc((size_t)w->tileCount);
    head = tail = 0;
    for (int t = 0; t < w->tileCount; t++) {
        Terrain tt = w->terrain[t];
        bool sea = tt == TERRAIN_SHALLOWS || tt == TERRAIN_SEA || tt == TERRAIN_DEEP_SEA;
        w->estuary[t] = sea ? 0 : 255;
        if (sea) queue[tail++] = t;
    }
    while (head < tail) {
        int t = queue[head++];
        if (w->estuary[t] >= 254) continue;
        const Tile *tl = &w->tiles[t];
        for (int k = 0; k < tl->cornerCount; k++) {
            int nb = tl->neighbors[k];
            if (w->estuary[nb] != 255 || w->river[nb] < 100) continue;   /* 100 = RIVER_NAVIGABLE (vessel.h) */
            w->estuary[nb] = (uint8_t)(w->estuary[t] + 1);
            queue[tail++] = nb;
        }
    }
    free(queue);
}

bool world_build_regional(World *w, const WorldDef *def, float radius, uint32_t seed)
{
    if (!def->level) return false;
    world_build_implicit(w, def->level, radius, seed);
    w->name = def->name;
    if (def->keep) {
        if (!world_add_island_tiles(w, def->box, def->keep, def->seaRing, false)) return false;
        if (def->dress) def->dress(w);
    } else if (!world_add_region_tiles(w, def->box[0], def->box[1], def->box[2], def->box[3])) return false;
    world_populate(w, def, seed);
    mark_rivers(w);
    travel_build_roads(w);
    for (int i = 0; i < w->npcCount; i++) if (w->npcs[i].traveller) npc_plan_legs(w, &w->npcs[i]);   /* by the roads */
    people_build(w);
    shipping_build(w);
    scavenge_build(w);
    return true;
}

void world_free(World *w)
{
    free(w->cellKeys); free(w->cellTile);
    free(w->grid);
    free(w->tiles); free(w->terrain); free(w->lat); free(w->lon);
    free(w->elevation); free(w->precip); free(w->realm); free(w->city); free(w->river); free(w->estuary);
    free(w->coast); free(w->borders); free(w->npcs); free(w->sites); free(w->abroad);
    people_free(w);
    shipping_free(w);
    for (int i = 0; i < w->roadPathCount; i++) free(w->roadPaths[i].tiles);
    free(w->roadPaths); free(w->road); free(w->roadCond);
    memset(w, 0, sizeof(*w));
}

/* ------------------------------------------------ the year */

static const int MONTH_DAYS[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
static const char *const MONTH_NAMES[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

int world_day_of_year(const World *w, int day)
{
    if (!w->def || w->def->startDay <= 0) return 0;
    int d = (w->def->startDay - 1 + (day - 1)) % 365;
    if (d < 0) d += 365;
    return d + 1;
}

void world_doy_text(int doy, char *out, int len)
{
    int m = 0, d = doy;
    while (m < 11 && d > MONTH_DAYS[m]) d -= MONTH_DAYS[m++];
    snprintf(out, (size_t)len, "%d %s", d, MONTH_NAMES[m]);
}

int world_year(const World *w, int day)
{
    if (!w->def || !w->def->startDay) return 0;
    return w->def->startYear + (w->def->startDay - 1 + (day - 1)) / 365;
}

void world_date_text(const World *w, int day, bool withYear, char *out, int len)
{
    int doy = world_day_of_year(w, day);
    if (!doy) { if (len) out[0] = 0; return; }
    char dm[16];
    world_doy_text(doy, dm, sizeof dm);
    int year = w->def->startYear + (w->def->startDay - 1 + (day - 1)) / 365;
    if (withYear) snprintf(out, (size_t)len, "%s %d", dm, year);
    else snprintf(out, (size_t)len, "%s", dm);
}

int world_next_doy(const World *w, int day, int doy)
{
    int now = world_day_of_year(w, day);
    if (!now) return day;
    int ahead = doy - now;
    if (ahead < 0) ahead += 365;
    return day + ahead;
}

bool world_in_season(const SeasonDef *s, int doy)
{
    return s->from <= s->to ? (doy >= s->from && doy <= s->to) : (doy >= s->from || doy <= s->to);
}

const SeasonDef *world_season(const World *w, int city, int good)
{
    if (!w->def || city < 0 || city >= w->cityCount) return NULL;
    for (int i = 0; i < w->def->seasonCount; i++) {
        const SeasonDef *s = &w->def->seasons[i];
        if (s->good == good && !strcmp(s->city, w->cities[city].name)) return s;
    }
    return NULL;
}

int world_season_pct(const World *w, int city, int good, int day)
{
    if (town_work(w, city, good)) return 0;     /* the town's works carry the season (works.h) */
    const SeasonDef *s = world_season(w, city, good);
    int doy = world_day_of_year(w, day);
    if (!s || !doy) return 0;
    return world_in_season(s, doy) ? s->inPct : s->outPct;
}

bool world_caravan_boats(const World *w)
{
    return !(w->def && w->def->shipOnlySea);
}

float world_tile_km(const World *w)
{
    return world_tile_spacing(w) / w->radius * 6371.0f;
}
