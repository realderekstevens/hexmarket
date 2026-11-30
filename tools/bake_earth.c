/* bake_earth.c - turn the raw downloads from tools/fetch_earth.py into the
 * game's terrain data.
 *
 *   bake_earth tier1 <rawdir> <out.bin>
 *       0.125 degree grid (2880 x 1440): elevation = mean of the ~56 ETOPO1
 *       points in each cell, rainfall = mean of the CHIRPS cells in it over
 *       2016-2020. ~12 MB, shipped in the repo (assets/earth/).
 *
 *   bake_earth tier2 <rawdir> <outdir>
 *       Full resolution in 10 x 10 degree tiles (648 files): 1 arc-minute
 *       elevation (600 x 600) and 0.05 degree rainfall (200 x 200). ~480 MB,
 *       built locally (default ~/.local/share/hexmarket/earth-hd).
 *
 * Rainfall is stored as uint8 in 50 mm/yr steps; 255 = no data (CHIRPS only
 * covers 50S..50N). Elevation is int16 metres. All little-endian.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define ETOPO_ROWS 10801
#define ETOPO_COLS 21601
#define CHIRPS_ROWS 2000
#define CHIRPS_COLS 7200
#define PRECIP_STEP 50
#define PRECIP_NONE 255

static const int YEARS[] = { 2016, 2017, 2018, 2019, 2020 };
#define YEAR_COUNT 5

static void *read_file(const char *path, size_t expect)
{
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(1); }
    void *buf = malloc(expect);
    size_t got = fread(buf, 1, expect, f);
    fclose(f);
    if (got != expect) { fprintf(stderr, "%s: expected %zu bytes, got %zu\n", path, expect, got); exit(1); }
    return buf;
}

static int32_t be32(const uint8_t *p) { return (int32_t)((uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]); }
static float bef32(const uint8_t *p) { uint32_t u = (uint32_t)be32(p); float f; memcpy(&f, &u, 4); return f; }

/* Elevation as int16, rows south to north. */
static int16_t *load_etopo(const char *dir)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/etopo_1m.be32", dir);
    size_t n = (size_t)ETOPO_ROWS * ETOPO_COLS;
    uint8_t *raw = read_file(path, n * 4);
    int16_t *e = malloc(n * sizeof(int16_t));
    for (size_t i = 0; i < n; i++) e[i] = (int16_t)be32(raw + i * 4);
    free(raw);
    return e;
}

/* Mean annual rainfall (mm), NaN where no data. */
static float *load_chirps(const char *dir)
{
    size_t n = (size_t)CHIRPS_ROWS * CHIRPS_COLS;
    float *sum = calloc(n, sizeof(float));
    uint8_t *cnt = calloc(n, 1);
    for (int y = 0; y < YEAR_COUNT; y++) {
        char path[1024];
        snprintf(path, sizeof path, "%s/chirps_005_%d.be32f", dir, YEARS[y]);
        uint8_t *raw = read_file(path, n * 4);
        for (size_t i = 0; i < n; i++) {
            float v = bef32(raw + i * 4);
            if (!isnan(v) && v >= 0) { sum[i] += v; cnt[i]++; }
        }
        free(raw);
    }
    for (size_t i = 0; i < n; i++) sum[i] = cnt[i] ? sum[i] / cnt[i] : NAN;
    free(cnt);
    return sum;
}

static uint8_t quantize_precip(float mm)
{
    if (isnan(mm)) return PRECIP_NONE;
    int q = (int)lroundf(mm / PRECIP_STEP);
    return (uint8_t)(q < 0 ? 0 : (q > 254 ? 254 : q));
}

static void put_u32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }
static void put_f32(FILE *f, float v) { fwrite(&v, 4, 1, f); }

/* ------------------------------------------------------------------ tier 1 */

static int tier1(const char *raw, const char *outPath)
{
    const int W = 2880, H = 1440;
    const double cell = 0.125;
    int16_t *e = load_etopo(raw);
    float *p = load_chirps(raw);

    int16_t *elev = malloc(sizeof(int16_t) * W * H);
    uint8_t *prec = malloc((size_t)W * H);
    double *sum = malloc(sizeof(double) * W);
    int *cnt = malloc(sizeof(int) * W);
    for (int r = 0; r < H; r++) {
        double lat0 = -90.0 + r * cell, lat1 = lat0 + cell;
        memset(sum, 0, sizeof(double) * W);
        memset(cnt, 0, sizeof(int) * W);
        /* ETOPO points with lat in [lat0, lat1); lon in [lon0, lon1). */
        int s0 = (int)ceil((lat0 + 90.0) * 60.0 - 1e-9), s1 = (int)ceil((lat1 + 90.0) * 60.0 - 1e-9);
        for (int s = s0; s < s1 && s < ETOPO_ROWS; s++) {
            const int16_t *row = e + (size_t)s * ETOPO_COLS;
            for (int c = 0; c < ETOPO_COLS - 1; c++) {      /* last column repeats lon -180 */
                int col = (int)(c / (cell * 60.0));
                sum[col] += row[c];
                cnt[col]++;
            }
        }
        for (int c = 0; c < W; c++) elev[(size_t)r * W + c] = (int16_t)lround(cnt[c] ? sum[c] / cnt[c] : 0);

        /* CHIRPS cells whose centres fall in the cell. */
        for (int c = 0; c < W; c++) {
            double lon0 = -180.0 + c * cell, lon1 = lon0 + cell;
            double ps = 0;
            int pn = 0;
            int k0 = (int)ceil((lat0 + 50.0) / 0.05 - 0.5 - 1e-9), k1 = (int)ceil((lat1 + 50.0) / 0.05 - 0.5 - 1e-9);
            int m0 = (int)ceil((lon0 + 180.0) / 0.05 - 0.5 - 1e-9), m1 = (int)ceil((lon1 + 180.0) / 0.05 - 0.5 - 1e-9);
            for (int k = k0; k < k1; k++) {
                if (k < 0 || k >= CHIRPS_ROWS) continue;
                for (int m = m0; m < m1; m++) {
                    float v = p[(size_t)k * CHIRPS_COLS + ((m % CHIRPS_COLS) + CHIRPS_COLS) % CHIRPS_COLS];
                    if (!isnan(v)) { ps += v; pn++; }
                }
            }
            prec[(size_t)r * W + c] = pn ? quantize_precip((float)(ps / pn)) : PRECIP_NONE;
        }
    }

    FILE *f = fopen(outPath, "wb");
    if (!f) { fprintf(stderr, "cannot write %s\n", outPath); return 1; }
    fwrite("HXE1", 1, 4, f);
    put_u32(f, 1);                   /* version */
    put_u32(f, W); put_u32(f, H);
    put_f32(f, (float)cell);
    put_f32(f, (float)(-90.0 + cell / 2)); put_f32(f, (float)(-180.0 + cell / 2));
    put_u32(f, PRECIP_STEP);
    fwrite(elev, sizeof(int16_t), (size_t)W * H, f);
    fwrite(prec, 1, (size_t)W * H, f);
    fclose(f);
    printf("wrote %s (%d x %d, %.1f MB)\n", outPath, W, H, (W * H * 3 + 32) / 1e6);
    free(e); free(p); free(elev); free(prec); free(sum); free(cnt);
    return 0;
}

/* ------------------------------------------------------------------ tier 2 */

#define TILE_DEG 10
#define TILE_E 600     /* 1 arc-minute points per tile side */
#define TILE_P 200     /* 0.05 degree cells per tile side */

static void mkdirs(const char *dir)
{
    char buf[1024];
    snprintf(buf, sizeof buf, "%s", dir);
    for (char *q = buf + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(buf, 0755); *q = '/'; }
    mkdir(buf, 0755);
}

static int tier2(const char *raw, const char *outDir)
{
    int16_t *e = load_etopo(raw);
    float *p = load_chirps(raw);
    mkdirs(outDir);
    int16_t *te = malloc(sizeof(int16_t) * TILE_E * TILE_E);
    uint8_t *tp = malloc(TILE_P * TILE_P);
    size_t bytes = 0;
    for (int ty = 0; ty < 180 / TILE_DEG; ty++)
        for (int tx = 0; tx < 360 / TILE_DEG; tx++) {
            for (int i = 0; i < TILE_E; i++)
                for (int j = 0; j < TILE_E; j++)
                    te[i * TILE_E + j] = e[(size_t)(ty * TILE_E + i) * ETOPO_COLS + tx * TILE_E + j];
            int latMin = -90 + ty * TILE_DEG;
            uint32_t hasPrecip = latMin >= -50 && latMin + TILE_DEG <= 50;
            for (int i = 0; i < TILE_P; i++)
                for (int j = 0; j < TILE_P; j++)
                    tp[i * TILE_P + j] = hasPrecip ? quantize_precip(p[(size_t)((latMin + 50) * 20 + i) * CHIRPS_COLS + tx * TILE_P + j])
                                                   : PRECIP_NONE;
            char path[1100];
            snprintf(path, sizeof path, "%s/tile_%02d_%02d.bin", outDir, ty, tx);
            FILE *f = fopen(path, "wb");
            if (!f) { fprintf(stderr, "cannot write %s\n", path); return 1; }
            fwrite("HXT1", 1, 4, f);
            put_u32(f, 1);
            put_u32(f, (uint32_t)ty); put_u32(f, (uint32_t)tx);
            put_u32(f, TILE_E); put_u32(f, TILE_P); put_u32(f, hasPrecip); put_u32(f, PRECIP_STEP);
            fwrite(te, sizeof(int16_t), TILE_E * TILE_E, f);
            fwrite(tp, 1, TILE_P * TILE_P, f);
            fclose(f);
            bytes += 32 + TILE_E * TILE_E * 2 + TILE_P * TILE_P;
        }
    char idx[1100];
    snprintf(idx, sizeof idx, "%s/index.txt", outDir);
    FILE *f = fopen(idx, "w");
    if (f) {
        fprintf(f, "hexmarket earth-hd 1\ntiles 18x36 of %d degrees\nelevation ETOPO1 1 arc-minute\nprecip CHIRPS v2.0 0.05 degree, 2016-2020 mean\n", TILE_DEG);
        fclose(f);
    }
    printf("wrote 648 tiles to %s (%.0f MB)\n", outDir, bytes / 1e6);
    free(e); free(p); free(te); free(tp);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "tier1")) return tier1(argv[2], argv[3]);
    if (argc == 4 && !strcmp(argv[1], "tier2")) return tier2(argv[2], argv[3]);
    fprintf(stderr, "usage: bake_earth tier1 <rawdir> <out.bin>\n       bake_earth tier2 <rawdir> <outdir>\n");
    return 2;
}
