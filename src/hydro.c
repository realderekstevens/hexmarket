/* hydro.c - loads the baked rivers and lakes; builds a floodplain raster. */
#include "hydro.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
    bool loaded;
    float lon0, lat0, step;
    int w, h;
    uint8_t *lakeBits;      /* w*h bits */
    uint8_t *flood;         /* w*h bytes, 0..255 */
    HydroRiver *rivers;
    Vector2 *points;
    int riverCount;
} H;

bool hydro_loaded(void) { return H.loaded; }
int hydro_river_count(void) { return H.riverCount; }
const HydroRiver *hydro_river(int i) { return &H.rivers[i]; }

static bool cell_of(float lat, float lon, int *x, int *y)
{
    if (!H.loaded) return false;
    *x = (int)floorf((lon - H.lon0) / H.step);
    *y = (int)floorf((lat - H.lat0) / H.step);
    return *x >= 0 && *y >= 0 && *x < H.w && *y < H.h;
}

bool hydro_is_lake(float lat, float lon)
{
    int x, y;
    if (!cell_of(lat, lon, &x, &y)) return false;
    size_t i = (size_t)y * H.w + x;
    return (H.lakeBits[i >> 3] >> (i & 7)) & 1;
}

float hydro_floodplain(float lat, float lon)
{
    int x, y;
    if (!cell_of(lat, lon, &x, &y)) return 0.0f;
    return H.flood[(size_t)y * H.w + x] / 255.0f;
}

/* Stamp a soft disc of radius rKm around (lat, lon). */
static void stamp(float lat, float lon, float rKm, float strength)
{
    float rLat = rKm / 111.2f, rLon = rKm / (111.2f * fmaxf(0.2f, cosf(lat * 0.017453293f)));
    int x0 = (int)floorf((lon - rLon - H.lon0) / H.step), x1 = (int)floorf((lon + rLon - H.lon0) / H.step);
    int y0 = (int)floorf((lat - rLat - H.lat0) / H.step), y1 = (int)floorf((lat + rLat - H.lat0) / H.step);
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < H.h; y++)
        for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < H.w; x++) {
            float dx = (H.lon0 + (x + 0.5f) * H.step - lon) / rLon, dy = (H.lat0 + (y + 0.5f) * H.step - lat) / rLat;
            float d = dx * dx + dy * dy;
            if (d >= 1.0f) continue;
            float v = strength * (1.0f - d * d);      /* soft edge */
            uint8_t *c = &H.flood[(size_t)y * H.w + x];
            if (v * 255.0f > *c) *c = (uint8_t)(v * 255.0f);
        }
}

bool hydro_load(const char *path)
{
    if (H.loaded) return true;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char magic[4];
    bool ok = fread(magic, 1, 4, f) == 4 && memcmp(magic, "HYD1", 4) == 0 &&
              fread(&H.lon0, 4, 1, f) == 1 && fread(&H.lat0, 4, 1, f) == 1 && fread(&H.step, 4, 1, f) == 1 &&
              fread(&H.w, 4, 1, f) == 1 && fread(&H.h, 4, 1, f) == 1 && H.w > 0 && H.h > 0 && H.w < 100000 && H.h < 100000;
    size_t bytes = ok ? ((size_t)H.w * H.h + 7) / 8 : 0;
    if (ok) { H.lakeBits = malloc(bytes); ok = fread(H.lakeBits, 1, bytes, f) == bytes; }
    if (ok) ok = fread(&H.riverCount, 4, 1, f) == 1 && H.riverCount >= 0 && H.riverCount < 1000000;
    if (ok) {
        /* Read every river into one point array. */
        long start = ftell(f);
        int total = 0;
        for (int i = 0; i < H.riverCount && ok; i++) {
            float wgt; int n;
            ok = fread(&wgt, 4, 1, f) == 1 && fread(&n, 4, 1, f) == 1 && n >= 0 && n < 10000000;
            if (ok) { total += n; ok = fseek(f, (long)n * 8, SEEK_CUR) == 0; }
        }
        if (ok) {
            fseek(f, start, SEEK_SET);
            H.rivers = calloc(H.riverCount ? H.riverCount : 1, sizeof(HydroRiver));
            H.points = malloc(sizeof(Vector2) * (total ? total : 1));
            int used = 0;
            for (int i = 0; i < H.riverCount && ok; i++) {
                int n;
                ok = fread(&H.rivers[i].weight, 4, 1, f) == 1 && fread(&n, 4, 1, f) == 1 && used + n <= total &&
                     fread(&H.points[used], 8, n, f) == (size_t)n;
                H.rivers[i].count = n;
                H.rivers[i].ll = &H.points[used];
                used += n;
            }
        }
    }
    fclose(f);
    if (!ok) {
        free(H.lakeBits); free(H.rivers); free(H.points);
        memset(&H, 0, sizeof(H));
        return false;
    }
    H.loaded = true;

    /* Floodplain: a band a few km either side of each river, wider for big ones. */
    H.flood = calloc((size_t)H.w * H.h, 1);
    for (int i = 0; i < H.riverCount; i++) {
        const HydroRiver *r = &H.rivers[i];
        float rKm = 2.5f + 6.0f * r->weight, strength = 0.55f + 0.45f * r->weight;
        for (int k = 0; k + 1 < r->count; k++) {
            Vector2 a = r->ll[k], b = r->ll[k + 1];
            float km = hypotf((b.x - a.x) * 111.2f * cosf(a.y * 0.017453293f), (b.y - a.y) * 111.2f);
            int steps = (int)(km / 1.0f) + 1;
            for (int s = 0; s < steps; s++) {
                float t = (float)s / steps;
                stamp(a.y + (b.y - a.y) * t, a.x + (b.x - a.x) * t, rKm, strength);
            }
        }
    }
    return true;
}
