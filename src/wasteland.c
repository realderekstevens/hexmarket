/* wasteland.c - Texas about 25 years after the bombs, for Apocalypse Trader
 * Tycoon. Built over the Texas island map: its own land types and colours,
 * craters ringed by hot zones and scorched ground, ruined cities, and roads
 * that are whole hexes (the hex IS the road; nothing is drawn over it). */
#include <math.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "wasteland.h"
#include "earth.h"
#include "raymath.h"
#include "us_states.h"
#include "texas_cities.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof(a[0])))
#define EARTH_KM 6371.0f

static const TerrainSkin WASTE_SKIN = {
    .rim = { 176, 104, 62, 255 },
    .type = {
        [TERRAIN_DEEP_SEA]  = { "Black Gulf",     {  20,  40,  43, 255 } },
        [TERRAIN_SEA]       = { "Oily Gulf",      {  27,  54,  56, 255 } },
        [TERRAIN_SHALLOWS]  = { "Oily shallows",  {  42,  78,  76, 255 } },
        [TERRAIN_LAKE]      = { "Bad water",      {  52,  86,  80, 255 } },
        [TERRAIN_PLAINS]    = { "Dead grass",     { 164, 128,  80, 255 } },
        [TERRAIN_STEPPE]    = { "Dust flats",     { 186, 138,  88, 255 } },
        [TERRAIN_DESERT]    = { "Rust desert",    { 184, 104,  60, 255 } },
        [TERRAIN_FOREST]    = { "Dead pines",     {  98,  82,  68, 255 } },
        [TERRAIN_HEATH]     = { "Thorn scrub",    { 140, 104,  68, 255 } },
        [TERRAIN_MARSH]     = { "Tar marsh",      {  76,  74,  60, 255 } },
        [TERRAIN_HILLS]     = { "Cedar breaks",   { 128,  88,  62, 255 } },
        [TERRAIN_MOUNTAINS] = { "Bare mountains", { 112,  66,  50, 255 } },
        [TERRAIN_HIGHWAY]   = { "Paved road",     {  58,  56,  60, 255 } },
        [TERRAIN_DIRT_ROAD] = { "Dirt road",      { 212, 172, 118, 255 } },
        [TERRAIN_RUINS]     = { "Ruins",          { 132, 124, 122, 255 } },
        [TERRAIN_SCORCHED]  = { "Scorched earth", {  74,  58,  52, 255 } },
        [TERRAIN_HOT_ZONE]  = { "Hot zone",       { 134, 168,  52, 255 } },
        [TERRAIN_CRATER]    = { "Crater",         {  24,  20,  22, 255 } },
    },
};

static bool ring_contains(const ShapeRing *r, float lat, float lon)
{
    bool in = false;
    for (int i = 0, j = r->count - 1; i < r->count; j = i++) {
        float ai = r->ll[i * 2], oi = r->ll[i * 2 + 1], aj = r->ll[j * 2], oj = r->ll[j * 2 + 1];
        if ((ai > lat) != (aj > lat) && lon < (oj - oi) * (lat - ai) / (aj - ai) + oi) in = !in;
    }
    return in;
}

bool texas_land(float lat, float lon)
{
    for (int i = 0; i < COUNT(STATE_TX); i++) if (ring_contains(&STATE_TX[i], lat, lon)) return true;
    return false;
}

typedef struct State { const ShapeRing *rings; int count; float lat0, lat1, lon0, lon1; } State;
bool frontier_land(float lat, float lon)
{
    static const State NEIGHBOURS[] = {
        { STATE_OK, COUNT(STATE_OK), 33.6f, 37.01f, -103.01f, -94.4f }, { STATE_NM, COUNT(STATE_NM), 31.3f, 37.01f, -109.06f, -103.0f },
        { STATE_LA, COUNT(STATE_LA), 28.8f, 33.03f, -94.06f, -88.7f },  { STATE_AR, COUNT(STATE_AR), 32.99f, 36.51f, -94.63f, -89.6f },
    };
    for (int s = 0; s < COUNT(NEIGHBOURS); s++) {
        const State *n = &NEIGHBOURS[s];
        if (lat < n->lat0 || lat > n->lat1 || lon < n->lon0 || lon > n->lon1) continue;
        for (int i = 0; i < n->count; i++) if (ring_contains(&n->rings[i], lat, lon)) return true;
    }
    return lat < 36.6f && lon > -106.7f && lon < -93.4f && texas_land(lat, lon);
}

/* ------------------------------------------------------------ the bombs */

typedef struct Blast { float lat, lon, craterKm, hotKm, scorchKm; } Blast;
static const Blast BLASTS[] = {
    { 29.74f,  -95.25f, 15, 36, 66 },   /* Houston: the refineries */
    { 32.80f,  -96.80f, 13, 30, 56 },   /* Dallas */
    { 32.76f,  -97.40f, 10, 26, 50 },   /* Fort Worth */
    { 29.43f,  -98.52f, 12, 30, 52 },   /* San Antonio: the bases */
    { 31.14f,  -97.78f,  9, 23, 40 },   /* Killeen: the Army post */
    { 35.32f, -101.56f, 11, 29, 52 },   /* Amarillo: the warhead plant */
    { 31.82f, -106.40f, 10, 25, 44 },   /* El Paso */
    { 32.42f,  -99.84f,  8, 21, 38 },   /* Abilene */
    { 35.44f,  -97.42f, 11, 28, 50 },   /* Oklahoma City: the air depot */
    { 35.06f, -106.58f, 11, 28, 48 },   /* Albuquerque: the labs */
    { 29.96f,  -90.10f, 11, 28, 48 },   /* New Orleans: the port */
    { 32.50f,  -93.68f,  9, 23, 42 },   /* Shreveport: the bombers */
    { 34.84f,  -92.22f,  9, 23, 40 },   /* Little Rock */
};

/* ------------------------------------------------------------ the roads
 * lat, lon along each road; the hexes between the points become road. */

typedef struct Road { bool paved; int count; const float (*at)[2]; } Road;
#define ROAD(name) static const float name[][2]

ROAD(I10) = { {31.76f,-106.49f},{31.17f,-105.36f},{31.04f,-104.83f},{31.09f,-104.05f},{30.89f,-102.88f},{30.71f,-101.20f},{30.57f,-100.64f},
              {30.49f,-99.77f},{30.05f,-99.14f},{29.79f,-98.73f},{29.42f,-98.49f},{29.57f,-97.96f},{29.71f,-96.54f},{29.79f,-95.82f},
              {29.76f,-95.37f},{29.80f,-94.98f},{30.08f,-94.13f},{30.09f,-93.74f} };
ROAD(I20) = { {31.09f,-104.05f},{31.42f,-103.49f},{31.59f,-102.89f},{31.85f,-102.37f},{32.00f,-102.08f},{32.25f,-101.48f},{32.47f,-100.41f},
              {32.45f,-99.73f},{32.40f,-98.82f},{32.76f,-97.80f},{32.75f,-97.33f},{32.78f,-96.80f},{32.74f,-96.28f},{32.52f,-95.41f},
              {32.45f,-94.73f},{32.48f,-94.06f} };
ROAD(I35) = { {27.51f,-99.49f},{28.44f,-99.24f},{28.89f,-99.10f},{29.42f,-98.49f},{29.70f,-98.12f},{29.88f,-97.94f},{30.27f,-97.74f},
              {30.63f,-97.68f},{31.10f,-97.34f},{31.55f,-97.15f},{32.01f,-97.13f},{32.78f,-96.80f},{33.21f,-97.13f},{33.70f,-97.15f} };
ROAD(I35W) = { {32.01f,-97.13f},{32.75f,-97.33f},{33.21f,-97.13f} };
ROAD(I37) = { {29.42f,-98.49f},{28.97f,-98.48f},{28.46f,-98.18f},{27.80f,-97.42f} };
ROAD(I45) = { {32.78f,-96.80f},{32.10f,-96.47f},{31.46f,-96.06f},{30.72f,-95.55f},{30.31f,-95.46f},{29.76f,-95.37f},{29.32f,-94.90f} };
ROAD(I27) = { {33.58f,-101.86f},{34.18f,-101.71f},{35.19f,-101.83f} };
ROAD(I40) = { {35.18f,-103.02f},{35.19f,-101.83f},{35.21f,-100.25f},{35.22f,-100.02f} };
ROAD(I30) = { {32.78f,-96.80f},{33.14f,-96.11f},{33.14f,-95.60f},{33.16f,-94.97f},{33.43f,-94.08f} };
ROAD(US287) = { {35.19f,-101.83f},{34.43f,-100.20f},{33.91f,-98.49f},{33.23f,-97.59f},{32.75f,-97.33f} };
ROAD(US59) = { {27.51f,-99.49f},{28.46f,-98.18f},{28.81f,-97.00f},{29.76f,-95.37f},{31.34f,-94.73f},{31.60f,-94.66f},{32.54f,-94.37f},{33.43f,-94.08f} };
ROAD(US77) = { {28.81f,-97.00f},{27.80f,-97.60f},{27.52f,-97.86f},{26.19f,-97.70f},{25.95f,-97.49f} };

ROAD(D290E) = { {30.27f,-97.74f},{30.17f,-96.40f},{29.76f,-95.37f} };
ROAD(D290W) = { {30.27f,-97.74f},{30.27f,-98.87f},{30.49f,-99.77f} };
ROAD(D71)   = { {30.27f,-97.74f},{30.75f,-98.68f},{31.13f,-99.34f},{31.46f,-100.44f},{32.25f,-101.48f},{33.58f,-101.86f} };
ROAD(D277)  = { {29.37f,-100.90f},{30.57f,-100.64f},{31.46f,-100.44f},{32.45f,-99.73f},{33.59f,-99.26f},{33.91f,-98.49f} };
ROAD(D90)   = { {29.42f,-98.49f},{29.21f,-99.79f},{29.37f,-100.90f},{30.14f,-102.39f},{30.21f,-103.24f},{30.36f,-103.66f},{30.31f,-104.02f},{31.04f,-104.83f} };
ROAD(D385)  = { {29.33f,-103.21f},{30.21f,-103.24f},{30.89f,-102.88f},{31.85f,-102.37f},{32.72f,-102.65f},{33.58f,-101.86f} };
ROAD(D83)   = { {29.37f,-100.90f},{28.71f,-100.45f},{27.51f,-99.45f},{26.38f,-98.82f},{26.20f,-98.23f},{26.19f,-97.70f} };
ROAD(D6)    = { {31.55f,-97.15f},{30.67f,-96.37f},{30.17f,-96.40f} };
ROAD(D84)   = { {31.55f,-97.15f},{31.71f,-98.98f},{32.45f,-99.73f} };
ROAD(D82)   = { {33.58f,-101.86f},{33.59f,-99.26f},{33.91f,-98.49f},{33.63f,-97.13f},{33.66f,-95.56f},{33.43f,-94.08f} };
ROAD(D69)   = { {33.14f,-96.11f},{32.35f,-95.30f},{31.60f,-94.66f} };
ROAD(D31)   = { {31.55f,-97.15f},{32.10f,-96.47f},{32.35f,-95.30f} };
ROAD(D87N)  = { {35.19f,-101.83f},{36.06f,-102.52f},{36.46f,-102.98f} };
ROAD(D60)   = { {35.19f,-101.83f},{35.54f,-100.96f},{36.40f,-100.80f} };
ROAD(D44)   = { {27.51f,-99.49f},{27.80f,-97.60f} };
ROAD(D35)   = { {27.85f,-97.40f},{28.81f,-97.00f} };

/* Over the line. */
ROAD(I10W) = { {31.76f,-106.49f},{32.31f,-106.78f},{32.27f,-107.76f},{32.35f,-108.71f},{32.25f,-109.04f} };
ROAD(I10E) = { {30.09f,-93.74f},{30.23f,-93.20f},{30.22f,-92.02f},{30.45f,-91.15f},{29.95f,-90.07f} };
ROAD(I20E) = { {32.48f,-94.06f},{32.50f,-93.75f},{32.51f,-92.10f},{32.35f,-90.98f} };
ROAD(I49)  = { {32.50f,-93.75f},{31.30f,-92.45f},{30.22f,-92.02f} };
ROAD(I25)  = { {32.31f,-106.78f},{34.06f,-106.89f},{35.08f,-106.65f},{35.69f,-105.94f},{35.60f,-105.22f},{36.90f,-104.44f} };
ROAD(I40W) = { {35.18f,-103.02f},{35.17f,-103.72f},{34.94f,-104.68f},{35.08f,-106.65f},{35.15f,-107.85f},{35.53f,-108.74f} };
ROAD(I40E) = { {35.22f,-100.02f},{35.51f,-98.97f},{35.47f,-97.52f},{35.44f,-95.98f},{35.39f,-94.40f},{35.28f,-93.13f},{34.75f,-92.29f},{35.13f,-90.20f} };
ROAD(I35N) = { {33.70f,-97.15f},{34.17f,-97.13f},{35.47f,-97.52f},{36.40f,-97.33f},{36.98f,-97.34f} };
ROAD(I44)  = { {33.91f,-98.49f},{34.60f,-98.40f},{35.05f,-97.94f},{35.47f,-97.52f},{36.15f,-95.99f},{36.88f,-94.80f} };
ROAD(I30E) = { {33.43f,-94.08f},{33.67f,-93.59f},{34.36f,-92.81f},{34.75f,-92.29f} };
ROAD(US71) = { {33.43f,-94.08f},{34.58f,-94.24f},{35.39f,-94.40f},{36.06f,-94.17f} };
ROAD(X285) = { {35.69f,-105.94f},{35.00f,-105.67f},{34.60f,-105.20f},{33.39f,-104.52f},{32.42f,-104.23f},{31.42f,-103.49f} };
ROAD(X84)  = { {33.58f,-101.86f},{34.40f,-103.20f},{34.94f,-104.68f},{35.60f,-105.22f} };
ROAD(X70)  = { {34.40f,-103.20f},{33.39f,-104.52f},{33.33f,-105.67f},{32.90f,-105.96f},{32.31f,-106.78f} };
ROAD(X550) = { {35.69f,-105.94f},{35.90f,-106.90f},{35.53f,-108.74f} };
ROAD(X69)  = { {33.70f,-96.55f},{34.93f,-95.77f},{35.75f,-95.37f},{36.15f,-95.99f} };
ROAD(X82)  = { {33.63f,-97.13f},{33.70f,-96.55f},{33.66f,-95.56f} };
ROAD(X412) = { {36.06f,-102.52f},{36.68f,-101.48f},{36.43f,-99.39f},{36.40f,-97.88f},{36.40f,-97.33f},{36.15f,-95.99f},{36.06f,-94.17f} };
ROAD(X81)  = { {36.40f,-97.88f},{35.53f,-97.98f},{35.05f,-97.94f},{34.17f,-97.13f},{34.93f,-95.77f},{35.39f,-94.40f} };
ROAD(X171) = { {33.43f,-94.08f},{32.90f,-94.00f},{32.10f,-93.90f},{31.30f,-92.45f} };
ROAD(X165) = { {30.23f,-93.20f},{31.30f,-92.45f},{32.51f,-92.10f},{34.22f,-92.00f},{34.75f,-92.29f} };
ROAD(X7)   = { {34.36f,-92.81f},{34.50f,-93.05f},{35.28f,-93.13f},{36.06f,-94.17f} };
ROAD(X64)  = { {35.28f,-93.13f},{35.60f,-91.60f},{35.84f,-90.70f},{35.13f,-90.20f} };
ROAD(X79)  = { {33.67f,-93.59f},{34.22f,-92.00f},{35.84f,-90.70f} };

#define R(p, a) { p, COUNT(a), a }
static const Road ROADS[] = {
    R(false, D290E), R(false, D290W), R(false, D71), R(false, D277), R(false, D90), R(false, D385), R(false, D83), R(false, D6), R(false, D84),
    R(false, X285), R(false, X84), R(false, X70), R(false, X550), R(false, X69), R(false, X82), R(false, X412), R(false, X81), R(false, X171),
    R(false, X165), R(false, X7), R(false, X64), R(false, X79),
    R(false, D82), R(false, D69), R(false, D31), R(false, D87N), R(false, D60), R(false, D44), R(false, D35),
    R(true, I10), R(true, I20), R(true, I35), R(true, I35W), R(true, I37), R(true, I45), R(true, I27), R(true, I40), R(true, I30),
    R(true, I10W), R(true, I10E), R(true, I20E), R(true, I49), R(true, I25), R(true, I40W), R(true, I40E), R(true, I35N), R(true, I44),
    R(true, I30E), R(true, US71),
    R(true, US287), R(true, US59), R(true, US77),   /* paved last: it wins where they share a hex */
};

/* Cities over the line that are ruins now. */
static const float ABROAD_RUINS[][2] = {
    { 35.47f, -97.52f }, { 36.15f, -95.99f }, { 34.60f, -98.40f }, { 36.40f, -97.88f }, { 34.17f, -97.13f }, { 34.93f, -95.77f }, { 35.75f, -95.37f },
    { 36.43f, -99.39f }, { 36.68f, -101.48f }, { 35.33f, -96.92f }, { 36.75f, -95.98f }, { 35.51f, -98.97f }, { 35.08f, -106.65f }, { 32.31f, -106.78f },
    { 35.69f, -105.94f }, { 33.39f, -104.52f }, { 34.40f, -103.20f }, { 35.53f, -108.74f }, { 32.42f, -104.23f }, { 36.73f, -108.20f }, { 32.90f, -105.96f },
    { 32.27f, -107.76f }, { 34.06f, -106.89f }, { 29.95f, -90.07f }, { 30.45f, -91.15f }, { 32.50f, -93.75f }, { 30.22f, -92.02f }, { 30.23f, -93.20f },
    { 31.30f, -92.45f }, { 32.51f, -92.10f }, { 29.60f, -90.72f }, { 30.48f, -90.10f }, { 34.75f, -92.29f }, { 36.06f, -94.17f }, { 35.39f, -94.40f },
    { 35.84f, -90.70f }, { 34.22f, -92.00f }, { 34.50f, -93.05f }, { 33.21f, -92.66f }, { 35.25f, -91.73f }, { 35.28f, -93.13f },
};

/* ------------------------------------------------------------ helpers */

static float lattice(int x, int y, uint32_t salt)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + salt * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xFFFFFF) / (float)0xFFFFFF;
}

static float value_noise(float x, float y, uint32_t salt)
{
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    return Lerp(Lerp(lattice(xi, yi, salt), lattice(xi + 1, yi, salt), fx),
                Lerp(lattice(xi, yi + 1, salt), lattice(xi + 1, yi + 1, salt), fx), fy);
}

/* 0..1, patches about 1/freq degrees across. */
static float patches(float lat, float lon, float freq, uint32_t salt)
{
    return 0.6f * value_noise(lon * freq, lat * freq, salt) + 0.28f * value_noise(lon * freq * 2.1f, lat * freq * 2.1f, salt + 1)
         + 0.12f * value_noise(lon * freq * 4.3f, lat * freq * 4.3f, salt + 2);
}

static float km_between(float la0, float lo0, float la1, float lo1)
{
    float d = Vector3DotProduct(earth_latlon_to_unit(la0, lo0), earth_latlon_to_unit(la1, lo1));
    return acosf(Clamp(d, -1.0f, 1.0f)) * EARTH_KM;
}

static int tile_at(const World *w, Vector3 dir)
{
    return world_tile_of_cell(w, geogrid_locate(w->grid, dir));
}

/* The lie of the land: pines in the east, brush in the south, the Hill
 * Country, dust on the high plains, desert and bare mountains out west. */
static Terrain waste_land(float lat, float lon, float elev, float relief, bool coast)
{
    float n = patches(lat, lon, 1.3f, 11), m = patches(lat, lon, 3.2f, 47);
    if (lon < -103.05f && lat > 31.95f) {                                        /* New Mexico: high all over, so only what stands up is a mountain */
        if (relief > 330.0f || elev > 2500.0f) return TERRAIN_MOUNTAINS;
        if (relief > 150.0f) return TERRAIN_HILLS;
        if (lon < -104.4f + 2.6f * (n - 0.5f) && (lat < 34.2f + (m - 0.5f) || lon < -106.9f + (n - 0.5f))) return m > 0.62f ? TERRAIN_HEATH : TERRAIN_DESERT;
        return m > 0.66f ? TERRAIN_HEATH : TERRAIN_STEPPE;
    }
    if (elev > 1650.0f || (relief > 230.0f && elev > 700.0f)) return TERRAIN_MOUNTAINS;
    if (relief > 75.0f) return TERRAIN_HILLS;                                   /* canyons and the caprock's edge */
    if (coast || (elev < 7.0f && m > 0.42f)) return TERRAIN_MARSH;
    if (lon < -102.6f + 1.6f * (n - 0.5f) && lat < 32.3f + (m - 0.5f)) return m > 0.66f ? TERRAIN_HEATH : TERRAIN_DESERT;
    float hx = (lon + 99.4f) / 1.7f, hy = (lat - 30.45f) / 1.0f;                 /* the Hill Country, a ragged oval */
    if (hx * hx + hy * hy < 0.45f + 1.1f * (0.6f * n + 0.4f * m)) return TERRAIN_HILLS;
    if (lon > -95.9f + 1.8f * (n - 0.5f) && lat > 29.9f) return m > 0.30f ? TERRAIN_FOREST : TERRAIN_PLAINS;
    if (lat < 29.3f + (n - 0.5f) && lon < -97.4f) return m > 0.62f ? TERRAIN_STEPPE : TERRAIN_HEATH;
    if (lon < -100.2f + 1.6f * (n - 0.5f)) return m > 0.68f ? TERRAIN_PLAINS : TERRAIN_STEPPE;
    if (n > 0.62f) return TERRAIN_HEATH;
    return TERRAIN_PLAINS;
}

void wasteland_dress(World *w)
{
    if (!w->regional) return;
    w->skin = &WASTE_SKIN;
    int n = w->tileCount;
    w->abroad = calloc((size_t)n, 1);
    #pragma omp parallel for schedule(static)
    for (int t = 0; t < n; t++) w->abroad[t] = !terrain_is_water(w->terrain[t]) && !texas_land(w->lat[t], w->lon[t]);

    /* The relief within ~7 km of each hex, and whether the sea is near: spread
     * hex by hex, so fine hexes see the same hills as coarse ones. */
    int reach = (int)roundf(6.9f / world_tile_km(w));
    if (reach < 1) reach = 1;
    float *lo = malloc(sizeof(float) * (size_t)n * 4), *hi = lo + n, *lo2 = hi + n, *hi2 = lo2 + n;
    unsigned char *sea = calloc((size_t)n * 2, 1), *sea2 = sea + n;
    for (int t = 0; t < n; t++) lo[t] = hi[t] = w->elevation[t];
    for (int pass = 0; pass < reach; pass++) {
        for (int t = 0; t < n; t++) {
            lo2[t] = lo[t]; hi2[t] = hi[t]; sea2[t] = sea[t];
            if (terrain_is_water(w->terrain[t])) continue;
            for (int k = 0; k < w->tiles[t].cornerCount; k++) {
                int nb = w->tiles[t].neighbors[k];
                if (terrain_is_water(w->terrain[nb])) { if (w->terrain[nb] != TERRAIN_LAKE) sea2[t] = 1; continue; }
                lo2[t] = fminf(lo2[t], lo[nb]); hi2[t] = fmaxf(hi2[t], hi[nb]);
                if (sea[nb] && pass < (reach + 1) / 2) sea2[t] = 1;
            }
        }
        memcpy(lo, lo2, sizeof(float) * (size_t)n); memcpy(hi, hi2, sizeof(float) * (size_t)n); memcpy(sea, sea2, (size_t)n);
    }
    for (int t = 0; t < n; t++)
        if (!terrain_is_water(w->terrain[t])) w->terrain[t] = waste_land(w->lat[t], w->lon[t], w->elevation[t], hi[t] - lo[t], sea[t]);
    free(lo);
    free(sea);

    /* Roads: every hex the line passes through. */
    float step = 0.2f * world_tile_spacing(w) / w->radius;
    for (int r = 0; r < COUNT(ROADS); r++)
        for (int i = 0; i + 1 < ROADS[r].count; i++) {
            Vector3 a = earth_latlon_to_unit(ROADS[r].at[i][0], ROADS[r].at[i][1]);
            Vector3 b = earth_latlon_to_unit(ROADS[r].at[i + 1][0], ROADS[r].at[i + 1][1]);
            int steps = (int)ceilf(Vector3Distance(a, b) / step);
            for (int s = 0; s <= steps; s++) {
                int t = tile_at(w, Vector3Normalize(Vector3Lerp(a, b, (float)s / steps)));
                if (t >= 0 && !terrain_is_water(w->terrain[t])) w->terrain[t] = ROADS[r].paved ? TERRAIN_HIGHWAY : TERRAIN_DIRT_ROAD;
            }
        }

    /* Every old city is a ruin, bombed or not (towns sit on them). */
    for (int i = 0; i < COUNT(TEXAS_PLACES) + COUNT(ABROAD_RUINS); i++) {
        const Place over = i < COUNT(TEXAS_PLACES) ? TEXAS_PLACES[i] : (Place){ "", ABROAD_RUINS[i - COUNT(TEXAS_PLACES)][0], ABROAD_RUINS[i - COUNT(TEXAS_PLACES)][1], PLACE_TOWN };
        const Place *p = &over;
        int t = tile_at(w, earth_latlon_to_unit(p->lat, p->lon));
        if (t < 0 || terrain_is_water(w->terrain[t])) continue;
        w->terrain[t] = TERRAIN_RUINS;
        /* On fine hexes a city is a sprawl of blocks, with the roads running through. */
        int block[128], count = 1;
        block[0] = t;
        for (int b = 0; b < count; b++)
            for (int k = 0; k < w->tiles[block[b]].cornerCount; k++) {
                int nb = w->tiles[block[b]].neighbors[k];
                Terrain tt = w->terrain[nb];
                if (count >= 128 || tt == TERRAIN_RUINS || terrain_is_water(tt)) continue;
                if (km_between(w->lat[nb], w->lon[nb], p->lat, p->lon) > 2.6f + 2.2f * lattice(nb, i, 5)) continue;
                if (tt != TERRAIN_HIGHWAY && tt != TERRAIN_DIRT_ROAD) { w->terrain[nb] = TERRAIN_RUINS; block[count++] = nb; }
            }
    }

    /* The bombs, with ragged edges. Roads survive the scorched ring, not the hot zone. */
    for (int t = 0; t < n; t++) {
        if (terrain_is_water(w->terrain[t])) continue;
        float ragged = 0.72f + 0.56f * patches(w->lat[t], w->lon[t], 5.0f, 91);
        for (int b = 0; b < COUNT(BLASTS); b++) {
            float d = km_between(w->lat[t], w->lon[t], BLASTS[b].lat, BLASTS[b].lon);
            Terrain now = w->terrain[t];
            if (d < BLASTS[b].craterKm) w->terrain[t] = TERRAIN_CRATER;
            else if (now == TERRAIN_CRATER) continue;
            else if (d < BLASTS[b].hotKm * ragged) w->terrain[t] = TERRAIN_HOT_ZONE;
            else if (d < BLASTS[b].scorchKm * ragged && now != TERRAIN_HOT_ZONE && now != TERRAIN_HIGHWAY && now != TERRAIN_DIRT_ROAD && now != TERRAIN_RUINS)
                w->terrain[t] = TERRAIN_SCORCHED;
        }
    }
}

