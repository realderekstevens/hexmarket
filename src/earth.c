/* earth.c - lookups into the Earth data tiers. */
#include "earth.h"
#include "earth_data.h"
#include "world_mask.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int wrap_col(int c, int w) { return ((c % w) + w) % w; }

/* ------------------------------------------------------------ built in */

/* Bilinear lookup into a 0.5 degree grid whose cell centres sit at
 * (-89.75 + 0.5 r, -179.75 + 0.5 c). */
static float builtin_elevation(float lat, float lon)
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
    const int16_t *g = earth_elevation;
    float a = g[r0 * EARTH_DATA_W + ca], b = g[r0 * EARTH_DATA_W + cb];
    float c = g[r1 * EARTH_DATA_W + ca], d = g[r1 * EARTH_DATA_W + cb];
    return (a + (b - a) * tc) * (1 - tr) + (c + (d - c) * tc) * tr;
}

static float builtin_precip(float lat, float lon)
{
    int r = (int)floorf((lat + 90.0f) * 2.0f);
    int c = wrap_col((int)floorf((lon + 180.0f) * 2.0f), EARTH_DATA_W);
    if (r < 0 || r >= EARTH_DATA_H_ROWS) return -1.0f;
    uint16_t p = earth_precip[r * EARTH_DATA_W + c];
    return (p == 0xFFFF) ? -1.0f : (float)p;
}

/* ------------------------------------------------------------ tier 1 */

typedef struct {
    int w, h;
    float cell, lat0, lon0;     /* lat0/lon0: centre of cell (0, 0) */
    int step;
    int16_t *elev;
    uint8_t *precip;
} Tier1;

static Tier1 g_t1;

static bool load_tier1(const char *path)
{
    free(g_t1.elev);
    free(g_t1.precip);
    memset(&g_t1, 0, sizeof(g_t1));
    if (!path) return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char magic[4];
    uint32_t ver, w, h, step;
    float cell, lat0, lon0;
    bool ok = fread(magic, 1, 4, f) == 4 && !memcmp(magic, "HXE1", 4) && fread(&ver, 4, 1, f) == 1 && ver == 1 &&
              fread(&w, 4, 1, f) == 1 && fread(&h, 4, 1, f) == 1 && fread(&cell, 4, 1, f) == 1 &&
              fread(&lat0, 4, 1, f) == 1 && fread(&lon0, 4, 1, f) == 1 && fread(&step, 4, 1, f) == 1 &&
              w > 0 && h > 0 && w <= 100000 && h <= 100000;
    if (ok) {
        g_t1.elev = malloc(sizeof(int16_t) * w * h);
        g_t1.precip = malloc((size_t)w * h);
        ok = fread(g_t1.elev, sizeof(int16_t), (size_t)w * h, f) == (size_t)w * h &&
             fread(g_t1.precip, 1, (size_t)w * h, f) == (size_t)w * h;
    }
    fclose(f);
    if (!ok) { free(g_t1.elev); free(g_t1.precip); memset(&g_t1, 0, sizeof(g_t1)); return false; }
    g_t1 = (Tier1){ (int)w, (int)h, cell, lat0, lon0, (int)step, g_t1.elev, g_t1.precip };
    return true;
}

static float tier1_elevation(float lat, float lon)
{
    float fr = (lat - g_t1.lat0) / g_t1.cell, fc = (lon - g_t1.lon0) / g_t1.cell;
    int r0 = (int)floorf(fr), c0 = (int)floorf(fc);
    float tr = fr - r0, tc = fc - c0;
    int r1 = r0 + 1;
    if (r0 < 0) { r0 = 0; tr = 0; }
    if (r1 > g_t1.h - 1) r1 = g_t1.h - 1;
    if (r0 > g_t1.h - 1) r0 = g_t1.h - 1;
    int ca = wrap_col(c0, g_t1.w), cb = wrap_col(c0 + 1, g_t1.w);
    const int16_t *g = g_t1.elev;
    float a = g[(size_t)r0 * g_t1.w + ca], b = g[(size_t)r0 * g_t1.w + cb];
    float c = g[(size_t)r1 * g_t1.w + ca], d = g[(size_t)r1 * g_t1.w + cb];
    return (a + (b - a) * tc) * (1 - tr) + (c + (d - c) * tc) * tr;
}

static float tier1_precip(float lat, float lon)
{
    int r = (int)floorf((lat + 90.0f) / g_t1.cell);
    int c = wrap_col((int)floorf((lon + 180.0f) / g_t1.cell), g_t1.w);
    if (r < 0 || r >= g_t1.h) return -1.0f;
    uint8_t p = g_t1.precip[(size_t)r * g_t1.w + c];
    return p == 255 ? -1.0f : (float)p * g_t1.step;
}

/* ------------------------------------------------------------ tier 2 */

#define HD_TILE_DEG 10
#define HD_TY 18
#define HD_TX 36
#define HD_E 600
#define HD_P 200

typedef struct { int16_t elev[HD_E * HD_E]; uint8_t precip[HD_P * HD_P]; bool hasPrecip; int step; } HdTile;

static char g_hdDir[1024];
static bool g_hd;
static HdTile *volatile g_tiles[HD_TY][HD_TX];
static bool g_tileMissing[HD_TY][HD_TX];

static HdTile *hd_tile(int ty, int tx)
{
    if (ty < 0) ty = 0;
    if (ty >= HD_TY) ty = HD_TY - 1;
    tx = wrap_col(tx, HD_TX);
    HdTile *t = g_tiles[ty][tx];
    if (t || g_tileMissing[ty][tx]) return t;
    /* Load once; workers may race here, so serialise the load itself. */
    #pragma omp critical(earth_hd_load)
    {
        if (!g_tiles[ty][tx] && !g_tileMissing[ty][tx]) {
            char path[1200];
            snprintf(path, sizeof path, "%s/tile_%02d_%02d.bin", g_hdDir, ty, tx);
            FILE *f = fopen(path, "rb");
            HdTile *nt = NULL;
            if (f) {
                char magic[4];
                uint32_t hdr[7];
                nt = malloc(sizeof(HdTile));
                bool ok = fread(magic, 1, 4, f) == 4 && !memcmp(magic, "HXT1", 4) && fread(hdr, 4, 7, f) == 7 &&
                          hdr[3] == HD_E && hdr[4] == HD_P &&
                          fread(nt->elev, sizeof(int16_t), HD_E * HD_E, f) == HD_E * HD_E &&
                          fread(nt->precip, 1, HD_P * HD_P, f) == HD_P * HD_P;
                if (ok) { nt->hasPrecip = hdr[5] != 0; nt->step = (int)hdr[6]; }
                else { free(nt); nt = NULL; }
                fclose(f);
            }
            if (nt) g_tiles[ty][tx] = nt;
            else g_tileMissing[ty][tx] = true;
        }
        t = g_tiles[ty][tx];
    }
    return t;
}

/* Elevation at global 1 arc-minute grid point (row from the south pole). */
static float hd_point(int row, int col, bool *ok)
{
    if (row < 0) row = 0;
    if (row > HD_TY * HD_E - 1) row = HD_TY * HD_E - 1;
    col = wrap_col(col, HD_TX * HD_E);
    HdTile *t = hd_tile(row / HD_E, col / HD_E);
    if (!t) { *ok = false; return 0; }
    return t->elev[(row % HD_E) * HD_E + col % HD_E];
}

static bool hd_sample(float lat, float lon, EarthSample *s)
{
    float fr = (lat + 90.0f) * 60.0f, fc = (lon + 180.0f) * 60.0f;
    int r0 = (int)floorf(fr), c0 = (int)floorf(fc);
    float tr = fr - r0, tc = fc - c0;
    bool ok = true;
    float a = hd_point(r0, c0, &ok), b = hd_point(r0, c0 + 1, &ok);
    float c = hd_point(r0 + 1, c0, &ok), d = hd_point(r0 + 1, c0 + 1, &ok);
    if (!ok) return false;
    s->elevation = (a + (b - a) * tc) * (1 - tr) + (c + (d - c) * tc) * tr;

    int ty = (int)floorf((lat + 90.0f) / HD_TILE_DEG), tx = (int)floorf((lon + 180.0f) / HD_TILE_DEG);
    HdTile *t = hd_tile(ty, tx);
    s->precip = -1.0f;
    if (t && t->hasPrecip) {
        int i = (int)floorf((lat - (-90.0f + ty * HD_TILE_DEG)) / 0.05f), j = (int)floorf((lon - (-180.0f + tx * HD_TILE_DEG)) / 0.05f);
        if (i >= 0 && i < HD_P && j >= 0 && j < HD_P && t->precip[i * HD_P + j] != 255) s->precip = (float)t->precip[i * HD_P + j] * t->step;
    }
    /* Fine coastlines come from the elevation; the coarse mask settles land
     * below sea level (Qattara, Turpan, the Dead Sea shores). */
    s->land = s->elevation > 0.0f || (world_mask_is_land(lat, lon) && s->elevation > -450.0f);
    return true;
}

/* ------------------------------------------------------------ public */

void earth_init(const char *tier1Path, const char *hdDir)
{
    load_tier1(tier1Path);
    for (int y = 0; y < HD_TY; y++)
        for (int x = 0; x < HD_TX; x++) { free(g_tiles[y][x]); g_tiles[y][x] = NULL; g_tileMissing[y][x] = false; }
    g_hd = false;
    g_hdDir[0] = 0;
    if (hdDir && hdDir[0]) {
        char idx[1200];
        snprintf(idx, sizeof idx, "%s/index.txt", hdDir);
        FILE *f = fopen(idx, "r");
        if (f) { fclose(f); snprintf(g_hdDir, sizeof g_hdDir, "%s", hdDir); g_hd = true; }
    }
}

bool earth_has_tier1(void) { return g_t1.elev != NULL; }
bool earth_has_hd(void) { return g_hd; }
float earth_data_resolution(void) { return g_hd ? 1.0f / 60.0f : (g_t1.elev ? g_t1.cell : 0.5f); }

EarthSample earth_sample(float latDeg, float lonDeg)
{
    EarthSample s;
    s.land = world_mask_is_land(latDeg, lonDeg);
    if (g_t1.elev) {
        s.elevation = tier1_elevation(latDeg, lonDeg);
        s.precip = tier1_precip(latDeg, lonDeg);
    } else {
        s.elevation = builtin_elevation(latDeg, lonDeg);
        s.precip = builtin_precip(latDeg, lonDeg);
    }
    return s;
}

EarthSample earth_sample_for(float latDeg, float lonDeg, float cellDeg)
{
    EarthSample s;
    if (g_hd && cellDeg < 0.1f && hd_sample(latDeg, lonDeg, &s)) return s;
    return earth_sample(latDeg, lonDeg);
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
