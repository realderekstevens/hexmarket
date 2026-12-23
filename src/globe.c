/* globe.c - hex globe mesh, lighting shader, orbit camera, picking, overlays. */
#include "globe.h"
#include "scavenge.h"
#include "shipping.h"
#include "earth.h"
#include "hydro.h"
#include "theme.h"
#include "raymath.h"
#include "rlgl.h"
#include "figure3d.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define TINT_AMOUNT  0.38f
#define MAX_DIST_K   4.20f   /* furthest camera distance, in globe radii */
/* Regional maps: altitude is capped so the horizon stays out of view. */
#define REGION_MAX_DIST_K   1.42f
#define REGION_START_DIST_K 1.36f
#define REGION_TILT_DEG     24.0f
#define ISLAND_TILT_DEG     42.0f

/* Vertex colour alpha carries "distance to the tile's edge": 0 at the tile
 * centre, 1 on its outline. The fragment shader darkens a thin band near 1
 * to draw the hex grid, sized in screen pixels and faded out when tiles get
 * too small to show it, so the grid costs no extra geometry. Normals come
 * from the position, since the globe is a sphere at the origin. */
static const char *GLOBE_VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec4 vertexColor;\n"
    "uniform mat4 mvp;\n"
    "out vec4 fragColor; out vec3 fragPos;\n"
    "void main() {\n"
    "  fragColor = vertexColor;\n"
    "  fragPos = vertexPosition;\n"
    "  gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "}\n";

static const char *GLOBE_FS =
    "#version 330\n"
    "in vec4 fragColor; in vec3 fragPos;\n"
    "uniform vec3 lightDir; uniform vec3 camPos; uniform float gridStrength; uniform vec3 rimColor;\n"
    "out vec4 finalColor;\n"
    "void main() {\n"
    "  vec3 n = normalize(fragPos);\n"
    "  float diff = max(dot(n, normalize(lightDir)), 0.0);\n"
    "  vec3 v = normalize(camPos - fragPos);\n"
    "  float rim = pow(1.0 - max(dot(n, v), 0.0), 2.5);\n"
    "  vec3 c = fragColor.rgb * (0.62 + 0.48 * diff);\n"         /* softer shading */
    "  c = mix(c, vec3(dot(c, vec3(0.299, 0.587, 0.114))), 0.12);\n" /* a touch less saturated */
    "  float e = fragColor.a;\n"
    "  float px = max(fwidth(e), 1e-5);\n"                    /* edge units per pixel */
    "  float band = max(0.08, 1.2 * px);\n"                   /* a fine line, at least ~1.2 px */
    "  float line = smoothstep(1.0 - band - px, 1.0 - band, e);\n"
    "  float fade = clamp((1.0 / px - 4.0) / 6.0, 0.0, 1.0);\n" /* hide below ~4 px */
    "  c *= 1.0 - 0.12 * line * fade * gridStrength;\n"       /* a gentle grid */
    "  c = mix(c, rimColor, rim * 0.45);\n"   /* atmosphere: nord8, or the skin's */
    "  finalColor = vec4(c, 1.0);\n"
    "}\n";

/* ------------------------------------------------------------------ mesh */

#define CHUNK_MAX_VERTS 65535               /* 16-bit indices */
#define CHUNK_TARGET_TILES 8000

static Color mix_color(Color a, Color b, float t)
{
    return (Color){ (unsigned char)(a.r + (b.r - a.r) * t), (unsigned char)(a.g + (b.g - a.g) * t),
                    (unsigned char)(a.b + (b.b - a.b) * t), 255 };
}

static Color tile_color(const World *w, int i, const GlobeOptions *o)
{
    Color c = world_terrain_color(w, w->terrain[i]);
    if (o->showRealmTint && w->realm[i] >= 0) c = mix_color(c, w->realms[w->realm[i]].color, TINT_AMOUNT);
    /* A whisper of per-tile variation so large areas read as a mosaic. */
    uint32_t h = (uint32_t)i * 2654435761u;
    h ^= h >> 15;
    float k = 0.965f + 0.07f * ((h & 1023) / 1023.0f);
    return (Color){ (unsigned char)fminf(255, c.r * k), (unsigned char)fminf(255, c.g * k), (unsigned char)fminf(255, c.b * k), 255 };
}

/* Island maps show relief: each tile stands at a height from its elevation,
 * square-rooted so the lowlands still step up from the sea, and stretched far
 * beyond life (3,000 m is about a tile and a half) so it reads from above.
 * Other maps lie flat on the sphere (1). */
float globe_tile_lift(const World *w, int t)
{
    if (!w->island || t < 0) return 1.0f;
    float tile = fmaxf(world_tile_spacing(w) / w->radius, 0.00054f);     /* below level 11 the hills keep their height */
    bool water = terrain_is_water(w->terrain[t]) && w->terrain[t] != TERRAIN_LAKE;
    if (water) return 1.0f;
    float e = fmaxf(w->elevation[t], 0.0f);
    return 1.0f + tile * (0.08f + 1.6f * sqrtf(fminf(e, 3500.0f) / 3000.0f));
}

/* Vertices one tile adds to a chunk: its fan, plus its walls on relief maps. */
static int tile_vertex_cost(const World *w, int i)
{
    int k = w->tiles[i].cornerCount;
    return k + 1 + (w->island ? 4 * k : 0);
}

/* raylib decides "indexed or not" by whether mesh.indices is non-NULL, even
 * when drawing from the GPU buffer. GPU-only meshes point here instead. */
static unsigned short g_gpuOnlyIndices[1];

static void free_chunks(Globe *g)
{
    for (int i = 0; i < g->chunkCount; i++) {
        g->chunks[i].mesh.indices = NULL;   /* not ours to free */
        UnloadMesh(g->chunks[i].mesh);
    }
    free(g->chunks);
    g->chunks = NULL;
    g->chunkCount = 0;
}

/* Upload tiles order[from..to) as one mesh; CPU copies are dropped after. */
static GlobeChunk build_chunk(const World *w, const GlobeOptions *o, const int *order, int from, int to)
{
    GlobeChunk ch = { 0 };
    int tiles = to - from, maxV = tiles * (MAX_TILE_CORNERS + 1) * 5, maxI = tiles * MAX_TILE_CORNERS * 9;
    Mesh *m = &ch.mesh;
    m->vertices = MemAlloc(sizeof(float) * 3 * maxV);
    m->colors = MemAlloc(4 * maxV);
    m->indices = MemAlloc(sizeof(unsigned short) * maxI);
    int v = 0, ix = 0;
    Vector3 sum = { 0 };
    for (int k = from; k < to; k++) {
        int i = order[k];
        const Tile *t = &w->tiles[i];
        Color c = tile_color(w, i, o);
        int base = v;
        Vector3 pts[MAX_TILE_CORNERS + 1];
        float lift = globe_tile_lift(w, i);
        pts[0] = Vector3Scale(t->center, lift);
        for (int j = 0; j < t->cornerCount; j++) pts[j + 1] = Vector3Scale(t->corners[j], lift);
        for (int j = 0; j <= t->cornerCount; j++) {
            m->vertices[v * 3 + 0] = pts[j].x; m->vertices[v * 3 + 1] = pts[j].y; m->vertices[v * 3 + 2] = pts[j].z;
            m->colors[v * 4 + 0] = c.r; m->colors[v * 4 + 1] = c.g; m->colors[v * 4 + 2] = c.b;
            m->colors[v * 4 + 3] = j == 0 ? 0 : 255;
            v++;
        }
        /* Fan from the centre, wound counter-clockwise seen from outside. */
        Vector3 nrm = Vector3CrossProduct(Vector3Subtract(pts[1], pts[0]), Vector3Subtract(pts[2], pts[0]));
        bool flip = Vector3DotProduct(nrm, pts[0]) < 0;
        for (int j = 0; j < t->cornerCount; j++) {
            int a = base + 1 + j, b = base + 1 + (j + 1) % t->cornerCount;
            m->indices[ix++] = (unsigned short)base;
            m->indices[ix++] = (unsigned short)(flip ? b : a);
            m->indices[ix++] = (unsigned short)(flip ? a : b);
        }
        /* Relief: a wall down to each lower neighbour (the rim has its own). */
        for (int j = 0; lift > 1.0f && j < t->cornerCount; j++) {
            int nb = t->neighbors[j];
            if (nb == i) continue;
            float low = globe_tile_lift(w, nb);
            if (low >= lift) continue;
            Vector3 a = pts[1 + j], b = pts[1 + (j + 1) % t->cornerCount];
            Vector3 a2 = Vector3Scale(t->corners[j], low), b2 = Vector3Scale(t->corners[(j + 1) % t->cornerCount], low);
            Vector3 q[4] = { a, b, b2, a2 };
            int wb = v;
            for (int k = 0; k < 4; k++) {
                float f = k < 2 ? 0.72f : 0.5f;     /* shade the face, darker at its foot */
                m->vertices[v * 3 + 0] = q[k].x; m->vertices[v * 3 + 1] = q[k].y; m->vertices[v * 3 + 2] = q[k].z;
                m->colors[v * 4 + 0] = (unsigned char)(c.r * f); m->colors[v * 4 + 1] = (unsigned char)(c.g * f);
                m->colors[v * 4 + 2] = (unsigned char)(c.b * f); m->colors[v * 4 + 3] = 0;
                v++;
            }
            Vector3 out = Vector3Subtract(Vector3Scale(Vector3Add(a, b), 0.5f), pts[0]);
            Vector3 wn = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(a2, a));
            bool wf = Vector3DotProduct(wn, out) < 0;
            unsigned short tri[6] = { 0, 1, 3, 1, 2, 3 };
            if (wf) { tri[1] = 3; tri[2] = 1; tri[4] = 3; tri[5] = 2; }
            for (int k = 0; k < 6; k++) m->indices[ix++] = (unsigned short)(wb + tri[k]);
        }
        sum = Vector3Add(sum, t->center);
    }
    m->vertexCount = v;
    m->triangleCount = ix / 3;
    UploadMesh(m, false);
    MemFree(m->vertices); m->vertices = NULL;
    MemFree(m->colors); m->colors = NULL;
    MemFree(m->indices); m->indices = g_gpuOnlyIndices;

    /* Bounding cone for horizon culling. */
    ch.dir = Vector3Normalize(sum);
    float minDot = 1.0f;
    for (int k = from; k < to; k++) {
        float d = Vector3DotProduct(ch.dir, Vector3Normalize(w->tiles[order[k]].center));
        if (d < minDot) minDot = d;
    }
    ch.angle = acosf(Clamp(minDot, -1.0f, 1.0f)) + world_tile_spacing(w) / w->radius;
    return ch;
}

/* Island maps float in space: each edge at the map's rim gets a wall down
 * into the dark, so the map reads as a slab. Unindexed triangles, split
 * into chunks of whole walls. */
static void add_island_walls(Globe *g, const World *w, int *cap)
{
    const float depth = 1.0f - 2.5f * world_tile_spacing(w) / w->radius;
    enum { MAX_V = 60000 };
    float *verts = MemAlloc(sizeof(float) * 3 * MAX_V);
    unsigned char *cols = MemAlloc(4 * MAX_V);
    int v = 0;
    Vector3 sum = { 0 };
    int first = 0;  /* first vertex of this chunk, for the bounding cone */
    for (int t = 0; t <= w->tileCount; t++) {
        bool flush = t == w->tileCount || v + 6 * MAX_TILE_CORNERS > MAX_V;
        if (flush && v > first) {
            GlobeChunk ch = { 0 };
            Mesh *m = &ch.mesh;
            m->vertexCount = v;
            m->triangleCount = v / 3;
            m->vertices = verts;
            m->colors = cols;
            UploadMesh(m, false);
            m->vertices = NULL; m->colors = NULL;
            ch.dir = Vector3Normalize(sum);
            float minDot = 1.0f;
            for (int k = 0; k < v; k++) {
                Vector3 p = { verts[k * 3], verts[k * 3 + 1], verts[k * 3 + 2] };
                minDot = fminf(minDot, Vector3DotProduct(ch.dir, Vector3Normalize(p)));
            }
            ch.angle = acosf(Clamp(minDot, -1.0f, 1.0f));
            if (g->chunkCount == *cap) { *cap *= 2; g->chunks = realloc(g->chunks, sizeof(GlobeChunk) * *cap); }
            g->chunks[g->chunkCount++] = ch;
            v = first = 0;
            sum = (Vector3){ 0 };
        }
        if (t == w->tileCount) break;
        const Tile *tl = &w->tiles[t];
        Color c = world_terrain_color(w, w->terrain[t]);
        Color side = { (unsigned char)(c.r * 0.62f), (unsigned char)(c.g * 0.62f), (unsigned char)(c.b * 0.62f), 0 };
        for (int e = 0; e < tl->cornerCount; e++) {
            if (tl->neighbors[e] != t) continue;
            float top = globe_tile_lift(w, t);
            Vector3 a = Vector3Scale(tl->corners[e], top), b = Vector3Scale(tl->corners[(e + 1) % tl->cornerCount], top);
            Vector3 a2 = Vector3Scale(tl->corners[e], depth), b2 = Vector3Scale(tl->corners[(e + 1) % tl->cornerCount], depth);
            Vector3 out = Vector3Subtract(Vector3Scale(Vector3Add(a, b), 0.5f), Vector3Scale(tl->center, top));
            Vector3 nrm = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(a2, a));
            bool flip = Vector3DotProduct(nrm, out) < 0;
            Vector3 q[6] = { a, b, a2, b, b2, a2 };
            if (flip) { q[1] = a2; q[2] = b; q[4] = a2; q[5] = b2; }
            for (int k = 0; k < 6; k++) {
                verts[v * 3] = q[k].x; verts[v * 3 + 1] = q[k].y; verts[v * 3 + 2] = q[k].z;
                /* Darker towards the bottom; alpha 0 keeps the grid lines off. */
                float f = (q[k].x == a2.x && q[k].y == a2.y) || (q[k].x == b2.x && q[k].y == b2.y) ? 0.12f : 1.0f;
                cols[v * 4] = (unsigned char)(side.r * f); cols[v * 4 + 1] = (unsigned char)(side.g * f);
                cols[v * 4 + 2] = (unsigned char)(side.b * f); cols[v * 4 + 3] = 0;
                v++;
            }
            sum = Vector3Add(sum, a);
        }
    }
    MemFree(verts);
    MemFree(cols);
}

static void rebuild_chunks(Globe *g, const World *w)
{
    free_chunks(g);
    int n = w->tileCount;

    /* Bucket tiles into roughly equal-area lat/lon cells about one chunk in
     * size, so each chunk is a compact patch that can be culled as a unit. */
    int cells = n / CHUNK_TARGET_TILES > 1 ? n / CHUNK_TARGET_TILES : 1;
    float cellDeg = sqrtf(41253.0f / cells);
    int bands = (int)ceilf(180.0f / cellDeg);
    int *cols = malloc(sizeof(int) * bands), *bandStart = malloc(sizeof(int) * (bands + 1));
    bandStart[0] = 0;
    for (int b = 0; b < bands; b++) {
        float mid = -90.0f + (b + 0.5f) * 180.0f / bands;
        cols[b] = (int)fmaxf(1.0f, roundf(360.0f * cosf(mid * DEG2RAD) / cellDeg));
        bandStart[b + 1] = bandStart[b] + cols[b];
    }
    int totalCells = bandStart[bands];
    int *cellOf = malloc(sizeof(int) * n), *count = calloc(totalCells + 1, sizeof(int));
    for (int i = 0; i < n; i++) {
        int b = (int)((w->lat[i] + 90.0f) / 180.0f * bands);
        if (b >= bands) b = bands - 1;
        if (b < 0) b = 0;
        int c = (int)((w->lon[i] + 180.0f) / 360.0f * cols[b]);
        if (c >= cols[b]) c = cols[b] - 1;
        if (c < 0) c = 0;
        cellOf[i] = bandStart[b] + c;
        count[cellOf[i] + 1]++;
    }
    for (int c = 0; c < totalCells; c++) count[c + 1] += count[c];
    int *order = malloc(sizeof(int) * n), *fill = malloc(sizeof(int) * totalCells);
    memcpy(fill, count, sizeof(int) * totalCells);
    for (int i = 0; i < n; i++) order[fill[cellOf[i]]++] = i;

    int cap = totalCells * 2 + 16;
    g->chunks = malloc(sizeof(GlobeChunk) * cap);
    for (int c = 0; c < totalCells; c++) {
        int from = count[c], end = count[c + 1];
        while (from < end) {
            int to = from, verts = 0;
            while (to < end && verts + tile_vertex_cost(w, order[to]) <= CHUNK_MAX_VERTS) verts += tile_vertex_cost(w, order[to++]);
            if (g->chunkCount == cap) { cap *= 2; g->chunks = realloc(g->chunks, sizeof(GlobeChunk) * cap); }
            g->chunks[g->chunkCount++] = build_chunk(w, &g->opts, order, from, to);
            from = to;
        }
    }
    if (w->island) add_island_walls(g, w, &cap);
    free(cols); free(bandStart); free(cellOf); free(count); free(order); free(fill);
    g->builtWith = g->opts;
}

/* ------------------------------------------------------------ streaming
 *
 * Huge maps (WORLD_IMPLICIT) store no tiles. Each icosahedron face is cut
 * into blocks of STREAM_B x STREAM_B lattice points at every level; the
 * blocks visible this frame are built on demand at the finest level where
 * tiles are still ~2 px wide, kept in an LRU cache, and drawn over a coarse
 * base globe that fills any gaps while blocks are being built. */

#define STREAM_B          64
#define STREAM_SLOTS      1400
#define STREAM_BASE_LEVEL 7
#define STREAM_BUILD_PER_FRAME 16
#define STREAM_TARGET_PX  2.2f

typedef struct { uint64_t key; GlobeChunk chunk; int lastFrame; bool used; } StreamSlot;

typedef struct StreamState {
    StreamSlot *slots;
    GlobeChunk *base;
    int baseCount, baseLevel;
    GeoGrid grids[MAX_STREAM_LEVEL + 1];     /* one per level, same orientation */
} StreamState;

typedef struct { int level, f, bi, bj; float priority; } BlockRef;

/* CPU-side mesh for one block, built on a worker thread. */
typedef struct { BlockRef ref; float *vertices; unsigned char *colors; unsigned short *indices; int v, ix; Vector3 dir; float angle; } BlockJob;

static uint64_t block_key(int level, int f, int bi, int bj)
{
    return ((uint64_t)level << 42) | ((uint64_t)f << 37) | ((uint64_t)bi << 18) | (uint64_t)bj;
}

static int blocks_per_side(int N) { return N >= STREAM_B ? N / STREAM_B : 1; }

static void block_range(int N, int b, int nb, int *lo, int *hi)
{
    int size = N >= STREAM_B ? STREAM_B : N + 1;
    *lo = b * size;
    *hi = (b == nb - 1) ? N + 1 : (b + 1) * size;      /* last block takes the edge row */
}

static Color shade(Color c, uint32_t hash)
{
    uint32_t h = hash * 2654435761u;
    h ^= h >> 15;
    float k = 0.965f + 0.07f * ((h & 1023) / 1023.0f);
    return (Color){ (unsigned char)fminf(255, c.r * k), (unsigned char)fminf(255, c.g * k), (unsigned char)fminf(255, c.b * k), 255 };
}

/* Terrain colour, greened along river valleys: the hex is sampled at its
 * centre and part-way to its corners so a river crossing it is caught. */
static Color cell_color(Vector3 center, const Vector3 *corners, int n, float cellDeg, uint32_t hash)
{
    float lat, lon;
    Terrain t = world_terrain_at(center, cellDeg, hash, &lat, &lon, NULL, NULL);
    Color c = terrain_color(t);
    if (hydro_loaded() && !terrain_is_water(t) && t != TERRAIN_SNOW && t != TERRAIN_MOUNTAINS) {
        float fp = hydro_floodplain(lat, lon);
        for (int k = 0; k < n; k += 2) {
            float la, lo;
            earth_unit_to_latlon(Vector3Lerp(center, corners[k], 0.6f), &la, &lo);
            fp = fmaxf(fp, 0.8f * hydro_floodplain(la, lo));
        }
        if (fp > 0.02f) c = mix_color(c, (Color){ 150, 200, 118, 255 }, 0.65f * fp);   /* water meadows */
    }
    return shade(c, hash);
}

static void build_block(const World *w, const GeoGrid *g, BlockJob *job)
{
    int N = g->N, nb = blocks_per_side(N), i0, i1, j0, j1;
    block_range(N, job->ref.bi, nb, &i0, &i1);
    block_range(N, job->ref.bj, nb, &j0, &j1);
    int cap = (i1 - i0) * (j1 - j0);
    job->vertices = malloc(sizeof(float) * 3 * cap * 7);
    job->colors = malloc(4 * cap * 7);
    job->indices = malloc(sizeof(unsigned short) * cap * 18);
    job->v = job->ix = 0;
    Vector3 sum = { 0 };
    int f = job->ref.f;
    for (int i = i0; i < i1; i++)
        for (int j = j0; j < j1 && i + j <= N; j++) {
            if (!geogrid_owns(g, f, i, j)) continue;
            GeoCell cell = { f, i, j };
            Vector3 corners[6];
            int n = geogrid_corners(g, cell, corners);
            Vector3 center = geogrid_pos(g, f, i, j);
            Color c = cell_color(center, corners, n, 63.43f / N, (uint32_t)(f * 73856093u) ^ (uint32_t)(i * 19349663u) ^ (uint32_t)(j * 83492791u));
            int base = job->v;
            Vector3 pts[7];
            pts[0] = center;
            for (int k = 0; k < n; k++) pts[k + 1] = corners[k];
            for (int k = 0; k <= n; k++) {
                int v = job->v++;
                job->vertices[v * 3 + 0] = pts[k].x * w->radius;
                job->vertices[v * 3 + 1] = pts[k].y * w->radius;
                job->vertices[v * 3 + 2] = pts[k].z * w->radius;
                job->colors[v * 4 + 0] = c.r; job->colors[v * 4 + 1] = c.g; job->colors[v * 4 + 2] = c.b;
                job->colors[v * 4 + 3] = k == 0 ? 0 : 255;
            }
            Vector3 nrm = Vector3CrossProduct(Vector3Subtract(pts[1], pts[0]), Vector3Subtract(pts[2], pts[0]));
            bool flip = Vector3DotProduct(nrm, pts[0]) < 0;
            for (int k = 0; k < n; k++) {
                int a = base + 1 + k, b = base + 1 + (k + 1) % n;
                job->indices[job->ix++] = (unsigned short)base;
                job->indices[job->ix++] = (unsigned short)(flip ? b : a);
                job->indices[job->ix++] = (unsigned short)(flip ? a : b);
            }
            sum = Vector3Add(sum, center);
        }
    job->dir = (job->v > 0) ? Vector3Normalize(sum) : geogrid_pos(g, f, i0, j0);
    float spacing = 1.1071487f / N;
    job->angle = spacing * (float)(i1 - i0) * 0.95f + spacing;
}

static GlobeChunk upload_block(BlockJob *job)
{
    GlobeChunk ch = { 0 };
    ch.dir = job->dir;
    ch.angle = job->angle;
    Mesh *m = &ch.mesh;
    m->vertexCount = job->v;
    m->triangleCount = job->ix / 3;
    m->vertices = job->vertices;
    m->colors = job->colors;
    m->indices = job->indices;
    if (job->v > 0) UploadMesh(m, false);
    free(job->vertices); free(job->colors); free(job->indices);
    m->vertices = NULL;
    m->colors = NULL;
    m->indices = g_gpuOnlyIndices;
    return ch;
}

static void unload_chunk(GlobeChunk *ch)
{
    ch->mesh.indices = NULL;
    if (ch->mesh.vertexCount > 0) UnloadMesh(ch->mesh);
    memset(ch, 0, sizeof(*ch));
}

static void build_jobs(const World *w, StreamState *st, BlockJob *jobs, int count)
{
    #pragma omp parallel for schedule(dynamic, 1)
    for (int k = 0; k < count; k++) build_block(w, &st->grids[jobs[k].ref.level], &jobs[k]);
}

static void stream_init(Globe *g, const World *w)
{
    StreamState *st = calloc(1, sizeof(StreamState));
    g->stream = st;
    int maxLevel = w->subdivisions;
    for (int L = 0; L <= maxLevel && L <= MAX_STREAM_LEVEL; L++) {
        geogrid_init(&st->grids[L], L, (Quaternion){ 0, 0, 0, 1 });
        /* Same orientation as the world's grid (the corners don't depend on level). */
        memcpy(st->grids[L].v, w->grid->v, sizeof(w->grid->v));
        for (int f = 0; f < 20; f++) st->grids[L].center[f] = w->grid->center[f];
    }
    st->slots = calloc(STREAM_SLOTS, sizeof(StreamSlot));

    /* Base globe: every block at a coarse level, built once. */
    st->baseLevel = maxLevel < STREAM_BASE_LEVEL ? maxLevel : STREAM_BASE_LEVEL;
    int nb = blocks_per_side(st->grids[st->baseLevel].N);
    BlockJob *jobs = calloc(20 * nb * nb, sizeof(BlockJob));
    int n = 0;
    for (int f = 0; f < 20; f++)
        for (int bi = 0; bi < nb; bi++)
            for (int bj = 0; bj < nb; bj++) {
                int lo, hi, lo2, hi2;
                block_range(st->grids[st->baseLevel].N, bi, nb, &lo, &hi);
                block_range(st->grids[st->baseLevel].N, bj, nb, &lo2, &hi2);
                if (lo + lo2 > st->grids[st->baseLevel].N) continue;
                jobs[n++].ref = (BlockRef){ st->baseLevel, f, bi, bj, 0 };
            }
    build_jobs(w, st, jobs, n);
    st->base = calloc(n, sizeof(GlobeChunk));
    for (int k = 0; k < n; k++) st->base[k] = upload_block(&jobs[k]);
    st->baseCount = n;
    free(jobs);
}

static void stream_free(Globe *g)
{
    StreamState *st = g->stream;
    if (!st) return;
    for (int k = 0; k < st->baseCount; k++) unload_chunk(&st->base[k]);
    for (int k = 0; k < STREAM_SLOTS; k++) if (st->slots[k].used) unload_chunk(&st->slots[k].chunk);
    free(st->base);
    free(st->slots);
    free(st);
    g->stream = NULL;
}

static int stream_find(StreamState *st, uint64_t key)
{
    for (int k = 0; k < STREAM_SLOTS; k++) if (st->slots[k].used && st->slots[k].key == key) return k;
    return -1;
}

static int stream_free_slot(StreamState *st, int frame)
{
    int oldest = -1;
    for (int k = 0; k < STREAM_SLOTS; k++) {
        if (!st->slots[k].used) return k;
        if (st->slots[k].lastFrame != frame && (oldest < 0 || st->slots[k].lastFrame < st->slots[oldest].lastFrame)) oldest = k;
    }
    if (oldest >= 0) { unload_chunk(&st->slots[oldest].chunk); st->slots[oldest].used = false; }
    return oldest;
}

static int cmp_priority(const void *a, const void *b)
{
    float pa = ((const BlockRef *)a)->priority, pb = ((const BlockRef *)b)->priority;
    return pa < pb ? -1 : pa > pb;
}

static void stream_draw(Globe *g, const World *w)
{
    StreamState *st = g->stream;
    static int frame = 0;
    frame++;
    float alt = g->distance - w->radius;
    float pxPerRad = (float)GetScreenHeight() / (2.0f * tanf(g->camera.fovy * 0.5f * DEG2RAD)) / fmaxf(alt, 1e-6f);
    int level = (int)floorf(log2f(1.1071487f * w->radius * pxPerRad / STREAM_TARGET_PX));
    if (level > w->subdivisions) level = w->subdivisions;
    if (level < st->baseLevel) level = st->baseLevel;
    g->streamLevel = level;

    /* The camera may be tilted, so cull against its real position and gaze. */
    Vector3 cam = g->camera.position;
    float d = Vector3Length(cam), r = w->radius;
    Vector3 camDir = Vector3Scale(cam, 1.0f / d);
    Vector3 fwd = Vector3Normalize(Vector3Subtract(g->camera.target, cam));
    float horizon = acosf(Clamp(r / d, -1.0f, 1.0f));
    float aspect = (float)GetScreenWidth() / (float)GetScreenHeight();
    float fovDiag = atanf(tanf(g->camera.fovy * 0.5f * DEG2RAD) * sqrtf(1.0f + aspect * aspect)) * 1.05f;

    g->chunksDrawn = 0;
    g->trianglesDrawn = 0;
    /* Base globe (pushed slightly inward when finer blocks draw over it). */
    Matrix baseM = level > st->baseLevel ? MatrixScale(0.9985f, 0.9985f, 0.9985f) : MatrixIdentity();
    for (int k = 0; k < st->baseCount; k++) {
        GlobeChunk *ch = &st->base[k];
        float a = acosf(Clamp(Vector3DotProduct(ch->dir, camDir), -1.0f, 1.0f));
        if (a - ch->angle > horizon || ch->mesh.vertexCount == 0) continue;
        DrawMesh(ch->mesh, g->material, baseM);
        g->chunksDrawn++;
        g->trianglesDrawn += ch->mesh.triangleCount;
    }
    if (level == st->baseLevel) { g->streamPending = 0; return; }

    /* Visible blocks at this level: inside the horizon and the view cone. */
    const GeoGrid *grid = &st->grids[level];
    int N = grid->N, nb = blocks_per_side(N);
    float spacing = 1.1071487f / N;
    static BlockRef *missing = NULL;
    static int missingCap = 0;
    int missingCount = 0;
    for (int f = 0; f < 20; f++) {
        if (acosf(Clamp(Vector3DotProduct(grid->center[f], camDir), -1.0f, 1.0f)) - 0.66f > horizon) continue;
        for (int bi = 0; bi < nb; bi++)
            for (int bj = 0; bj < nb; bj++) {
                int i0, i1, j0, j1;
                block_range(N, bi, nb, &i0, &i1);
                block_range(N, bj, nb, &j0, &j1);
                if (i0 + j0 > N) continue;
                int ic = (i0 + i1) / 2, jc = (j0 + j1) / 2;
                if (ic + jc > N) { ic = i0 + (N - i0 - j0) / 2; jc = j0 + (N - i0 - j0) / 2; }
                Vector3 c = geogrid_pos(grid, f, ic, jc);
                float phi = acosf(Clamp(Vector3DotProduct(c, camDir), -1.0f, 1.0f));
                float blockAngle = spacing * (float)(i1 - i0) * 0.95f + spacing;
                float phiMin = fmaxf(0.0f, phi - blockAngle);
                if (phiMin > horizon) continue;
                Vector3 toBlock = Vector3Subtract(Vector3Scale(c, r), cam);
                float dist = Vector3Length(toBlock);
                float off = acosf(Clamp(Vector3DotProduct(toBlock, fwd) / fmaxf(dist, 1e-9f), -1.0f, 1.0f));
                if (off - atanf(r * blockAngle / fmaxf(dist, 1e-9f)) > fovDiag) continue;

                uint64_t key = block_key(level, f, bi, bj);
                int slot = stream_find(st, key);
                if (slot >= 0) {
                    StreamSlot *s = &st->slots[slot];
                    s->lastFrame = frame;
                    if (s->chunk.mesh.vertexCount == 0) continue;
                    DrawMesh(s->chunk.mesh, g->material, MatrixIdentity());
                    g->chunksDrawn++;
                    g->trianglesDrawn += s->chunk.mesh.triangleCount;
                } else {
                    if (missingCount == missingCap) { missingCap = missingCap ? missingCap * 2 : 256; missing = realloc(missing, sizeof(BlockRef) * missingCap); }
                    missing[missingCount++] = (BlockRef){ level, f, bi, bj, phiMin };
                }
            }
    }
    g->streamPending = missingCount;

    /* Build the nearest missing blocks in parallel; they draw next frame. */
    if (missingCount) {
        qsort(missing, missingCount, sizeof(BlockRef), cmp_priority);
        int count = missingCount < STREAM_BUILD_PER_FRAME ? missingCount : STREAM_BUILD_PER_FRAME;
        BlockJob jobs[STREAM_BUILD_PER_FRAME];
        memset(jobs, 0, sizeof(jobs));
        for (int k = 0; k < count; k++) jobs[k].ref = missing[k];
        build_jobs(w, st, jobs, count);
        for (int k = 0; k < count; k++) {
            int slot = stream_free_slot(st, frame);
            GlobeChunk ch = upload_block(&jobs[k]);
            if (slot < 0) { unload_chunk(&ch); continue; }
            st->slots[slot] = (StreamSlot){ block_key(jobs[k].ref.level, jobs[k].ref.f, jobs[k].ref.bi, jobs[k].ref.bj), ch, frame, true };
        }
    }
    int cached = 0;
    for (int k = 0; k < STREAM_SLOTS; k++) cached += st->slots[k].used;
    g->streamCached = cached;
}

static void draw_cell_outline(const World *w, GeoCell cell, float lift, Color fill, Color line)
{
    Vector3 corners[6];
    int n = geogrid_corners(w->grid, cell, corners);
    Vector3 c = Vector3Scale(geogrid_pos(w->grid, cell.f, cell.i, cell.j), w->radius * lift);
    for (int k = 0; k < n; k++) {
        Vector3 a = Vector3Scale(corners[k], w->radius * lift), b = Vector3Scale(corners[(k + 1) % n], w->radius * lift);
        Vector3 nrm = Vector3CrossProduct(Vector3Subtract(a, c), Vector3Subtract(b, c));
        if (Vector3DotProduct(nrm, c) < 0) { Vector3 t = a; a = b; b = t; }
        DrawTriangle3D(c, a, b, fill);
        DrawLine3D(a, b, line);
    }
}

/* ------------------------------------------------------------- lifecycle */

/* Closest zoom for this map, in globe radii: near enough to see single tiles
 * (an island map's zoom factor brings it closer still). */
static float base_min_dist_k(const World *w)
{
    return fminf(1.22f, 1.0f + 40.0f * world_tile_spacing(w) / w->radius);
}


void globe_init(Globe *g, const World *w)
{
    memset(g, 0, sizeof(*g));
    g->opts = (GlobeOptions){ .showBorders = true, .showLabels = true, .showRealmTint = false, .showGrid = true, .showTrade = true };
    g->shader = LoadShaderFromMemory(GLOBE_VS, GLOBE_FS);
    g->locLightDir = GetShaderLocation(g->shader, "lightDir");
    g->locCamPos = GetShaderLocation(g->shader, "camPos");
    g->locGrid = GetShaderLocation(g->shader, "gridStrength");
    Vector3 rimColor = { 0.533f, 0.753f, 0.816f };
    if (w->skin) rimColor = (Vector3){ w->skin->rim.r / 255.0f, w->skin->rim.g / 255.0f, w->skin->rim.b / 255.0f };
    SetShaderValue(g->shader, GetShaderLocation(g->shader, "rimColor"), &rimColor, SHADER_UNIFORM_VEC3);
    g->material = LoadMaterialDefault();
    g->material.shader = g->shader;
    /* Close enough to see individual tiles, whatever the level. */
    g->minDistK = base_min_dist_k(w);
    if (w->grid && !w->island) stream_init(g, w);
    else rebuild_chunks(g, w);   /* island maps draw just their stored tiles */

    g->camera.up = (Vector3){ 0, 1, 0 };
    g->camera.fovy = 35.0f;
    g->camera.projection = CAMERA_PERSPECTIVE;
    g->distance = g->targetDistance = w->radius * 3.0f;
    g->hoverTile = g->selectedTile = -1;
    globe_look_at(g, 40.0f, 30.0f); /* start over the eastern Mediterranean */

    g->starCount = 420;
    g->stars = malloc(sizeof(Vector2) * g->starCount);
    g->starSize = malloc(sizeof(float) * g->starCount);
    unsigned int s = 1300;
    for (int i = 0; i < g->starCount; i++) {
        s = s * 1664525u + 1013904223u; g->stars[i].x = (s >> 8) / 16777216.0f;
        s = s * 1664525u + 1013904223u; g->stars[i].y = (s >> 8) / 16777216.0f;
        s = s * 1664525u + 1013904223u; g->starSize[i] = (s >> 8) / 16777216.0f;
    }
}

void globe_unload(Globe *g)
{
    free_chunks(g);
    stream_free(g);
    UnloadMaterial(g->material);   /* also unloads the shader */
    free(g->stars);
    free(g->starSize);
}

void globe_look_at(Globe *g, float lat, float lon)
{
    g->yaw = lon * DEG2RAD;
    g->pitch = Clamp(lat, -80.0f, 80.0f) * DEG2RAD;
    g->yawVel = g->pitchVel = 0;
}

/* ------------------------------------------------------------- update */

static void place_camera(Globe *g, const World *w)
{
    /* Look at the surface point under (yaw, pitch) from altitude distance - r,
     * leaning back towards the south by tilt. With no tilt this is the same
     * as orbiting the centre. */
    float cp = cosf(g->pitch), sp = sinf(g->pitch);
    Vector3 p = { cp * sinf(g->yaw), sp, cp * cosf(g->yaw) };
    Vector3 north = { -sp * sinf(g->yaw), cp, -sp * cosf(g->yaw) };
    float ct = cosf(g->tilt), st = sinf(g->tilt);
    Vector3 off = Vector3Subtract(Vector3Scale(p, ct), Vector3Scale(north, st));
    g->camera.target = Vector3Scale(p, w->radius);
    g->camera.position = Vector3Add(g->camera.target, Vector3Scale(off, g->distance - w->radius));
    g->camera.up = Vector3Add(Vector3Scale(north, ct), Vector3Scale(p, st));
    if (g->shiftX != 0.0f) {   /* title screen: globe off to one side, menu on the other */
        Vector3 fwd = Vector3Normalize(Vector3Subtract(g->camera.target, g->camera.position));
        Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, g->camera.up));
        Vector3 slide = Vector3Scale(right, -g->shiftX * g->distance);
        g->camera.position = Vector3Add(g->camera.position, slide);
        g->camera.target = Vector3Add(g->camera.target, slide);
    }
    /* Clip planes follow the altitude: raylib's default near plane (0.05)
     * is further than the surface when zoomed right in on a fine map, which
     * clipped the whole planet away. The far side of the globe is the limit. */
    double alt = g->distance - w->radius;
    double nearPlane = alt * 0.25 > 0.0002 ? alt * 0.25 : 0.0002;
    rlSetClipPlanes(nearPlane, g->distance + w->radius * 1.5);
}

static float region_zoom(const MapRegion *r)
{
    return r && r->zoom > 0 ? r->zoom : 1.0f;
}

static void clamp_to_region(Globe *g)
{
    const MapRegion *r = g->region;
    if (!r) return;
    float y = Clamp(g->yaw, r->lon0 * DEG2RAD, r->lon1 * DEG2RAD), p = Clamp(g->pitch, r->lat0 * DEG2RAD, r->lat1 * DEG2RAD);
    if (y != g->yaw) { g->yaw = y; g->yawVel = 0; }
    if (p != g->pitch) { g->pitch = p; g->pitchVel = 0; }
}

void globe_set_region(Globe *g, const World *w, const MapRegion *r)
{
    g->region = r;
    g->tilt = r ? (r->keep ? ISLAND_TILT_DEG : REGION_TILT_DEG) * DEG2RAD : 0.0f;   /* island maps lean further: relief */
    float z = region_zoom(r);
    g->minDistK = 1.0f + (base_min_dist_k(w) - 1.0f) / z;
    if (r) {
        globe_look_at(g, r->centerLat, r->centerLon);
        g->targetDistance = w->radius * (r->startDistK > 0 ? r->startDistK : 1.0f + (REGION_START_DIST_K - 1.0f) / z);
    }
}

void globe_update(Globe *g, const World *w, bool pointerBlocked, float dt)
{
    if (!w->grid && g->opts.showRealmTint != g->builtWith.showRealmTint) rebuild_chunks(g, w);

    Vector2 mouse = GetMousePosition();
    g->selectionChanged = false;

    /* Radians of rotation per pixel: keeps the surface under the cursor. */
    float perPixel = 1.15f * (g->distance - w->radius * 0.97f) / (w->radius * (float)GetScreenHeight());

    if (!pointerBlocked && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        g->dragging = true;
        g->dragTravel = 0;
        g->lastMouse = mouse;
        g->yawVel = g->pitchVel = 0;
    }
    if (g->dragging) {
        Vector2 d = Vector2Subtract(mouse, g->lastMouse);
        g->lastMouse = mouse;
        g->dragTravel += fabsf(d.x) + fabsf(d.y);
        float dy = -d.x * perPixel, dp = d.y * perPixel;
        g->yaw += dy;
        g->pitch += dp;
        if (dt > 0) {
            g->yawVel = Lerp(g->yawVel, dy / dt, 0.5f);
            g->pitchVel = Lerp(g->pitchVel, dp / dt, 0.5f);
        }
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
            g->dragging = false;
            if (g->dragTravel < 6.0f) {               /* it was a click */
                g->yawVel = g->pitchVel = 0;
                g->selectedTile = g->hoverTile;
                g->selectedCell = g->hoverCell;
                g->selectionChanged = true;
            }
        }
    } else {
        float decay = expf(-4.0f * dt);
        g->yaw += g->yawVel * dt;
        g->pitch += g->pitchVel * dt;
        g->yawVel *= decay;
        g->pitchVel *= decay;
    }
    g->pitch = Clamp(g->pitch, -80.0f * DEG2RAD, 80.0f * DEG2RAD);
    clamp_to_region(g);

    float wheel = pointerBlocked ? 0.0f : GetMouseWheelMove();
    /* Zoom scales the height above the surface, so it stays smooth from orbit
     * all the way down to individual tiles. */
    float alt = g->targetDistance - w->radius;
    if (wheel != 0) alt *= powf(0.85f, wheel);
    if (!pointerBlocked) {
        if (IsKeyDown(KEY_EQUAL) || IsKeyDown(KEY_KP_ADD)) alt *= 1.0f - 1.5f * dt;
        if (IsKeyDown(KEY_MINUS) || IsKeyDown(KEY_KP_SUBTRACT)) alt *= 1.0f + 1.5f * dt;
    }
    g->targetDistance = w->radius + alt;
    /* Keyboard orbit for people without a mouse handy. */
    float key = 1.4f * dt * (g->distance - w->radius * 0.97f) / w->radius;
    if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT))  g->yaw -= key;
    if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) g->yaw += key;
    if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP))    g->pitch = fminf(g->pitch + key, 80.0f * DEG2RAD);
    if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN))  g->pitch = fmaxf(g->pitch - key, -80.0f * DEG2RAD);

    clamp_to_region(g);
    g->targetDistance = Clamp(g->targetDistance, w->radius * g->minDistK, w->radius * (g->region ? REGION_MAX_DIST_K : MAX_DIST_K));
    g->distance = Lerp(g->distance, g->targetDistance, 1.0f - expf(-12.0f * dt));
    place_camera(g, w);

    /* Hover pick. */
    g->hoverTile = -1;
    if ((!pointerBlocked || g->dragging) && (IsCursorOnScreen() || g->cursorHeld)) {
        Ray ray = GetScreenToWorldRay(mouse, g->camera);
        RayCollision hit = GetRayCollisionSphere(ray, (Vector3){ 0, 0, 0 }, w->radius);
        if (hit.hit && w->grid) {
            /* Streamed maps have no stored tiles (0 stands for "a cell"); a
             * regional map picks its stored tile, none outside the box. */
            g->hoverCell = geogrid_locate(w->grid, hit.point);
            g->hoverTile = w->regional ? world_tile_of_cell(w, g->hoverCell) : 0;
            /* Relief: tiles stand above the sphere, so meet the ray at the
             * height of the tile found and look again (twice settles it). */
            for (int k = 0; k < 2 && w->island; k++) {
                float lift = globe_tile_lift(w, g->hoverTile);
                RayCollision h2 = GetRayCollisionSphere(ray, (Vector3){ 0, 0, 0 }, w->radius * lift);
                if (!h2.hit) break;
                g->hoverCell = geogrid_locate(w->grid, h2.point);
                int t2 = world_tile_of_cell(w, g->hoverCell);
                if (t2 == g->hoverTile) break;
                g->hoverTile = t2;
            }
        }
        else if (hit.hit) g->hoverTile = g->lastPick = world_tile_nearest_from(w, hit.point, g->lastPick);
        /* Over a town's dot or name label: that town's tile (the label
         * otherwise covers the hexes beside it). Last drawn wins. */
        bool onTown = false;
        for (int c = 0; c < w->cityCount && c < GLOBE_MAX_CITY_HITS; c++) {
            Rectangle r = g->cityHit[c];
            if (r.width <= 0 || !CheckCollisionPointRec(mouse, r)) continue;
            onTown = true;
            g->hoverTile = w->cities[c].tile;
            if (w->grid) g->hoverCell = geogrid_locate(w->grid, w->tiles[g->hoverTile].center);
        }
        for (int i = 0; !onTown && i < w->siteCount && i < 320; i++) {
            if (g->siteHit[i].width <= 0 || !CheckCollisionPointRec(mouse, g->siteHit[i])) continue;
            g->hoverTile = w->sites[i].tile;
            if (w->grid) g->hoverCell = geogrid_locate(w->grid, w->tiles[g->hoverTile].center);
        }
    }
}

/* --------------------------------------------------------------- drawing */

void globe_draw_background(Globe *g, const World *w)
{
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    if (w->island) { DrawRectangle(0, 0, sw, sh, BLACK); return; }   /* the map hangs in the dark */
    for (int i = 0; i < g->starCount; i++) {
        float s = g->starSize[i];
        unsigned char a = (unsigned char)(40 + 150 * s * s);
        Color c = (i % 7 == 0) ? (Color){ 136, 192, 208, a } : (Color){ 216, 222, 233, a };
        DrawCircleV((Vector2){ g->stars[i].x * sw, g->stars[i].y * sh }, 0.6f + 1.2f * s * s, c);
    }

    /* Atmosphere halo behind the limb (the regional view never shows it). */
    if (g->tilt > 0) return;
    Vector2 c =GetWorldToScreen((Vector3){ 0, 0, 0 }, g->camera);
    Vector3 fwd = Vector3Normalize(Vector3Negate(g->camera.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, g->camera.up));
    /* The visible limb is a bit smaller than the radius for a perspective camera. */
    float d = Vector3Length(g->camera.position), r = w->radius;
    float limb = r * sqrtf(fmaxf(d * d - r * r, 0.0001f)) / d;
    /* The limb circle sits on the camera's side of the centre. Off-centre views
     * project it as a slight oval, so fit a circle to points around it. */
    Vector3 upv = Vector3CrossProduct(right, fwd);
    Vector3 lc = Vector3Scale(fwd, -r * r / d);
    Vector2 pts[24], sum = { 0 };
    for (int k = 0; k < 24; k++) {
        float a = k * 2.0f * PI / 24;
        Vector3 e = Vector3Add(lc, Vector3Add(Vector3Scale(right, limb * cosf(a)), Vector3Scale(upv, limb * sinf(a))));
        pts[k] = GetWorldToScreen(e, g->camera);
        sum = Vector2Add(sum, pts[k]);
    }
    c = Vector2Scale(sum, 1.0f / 24);
    float rs = 0;
    for (int k = 0; k < 24; k++) rs += Vector2Distance(c, pts[k]) / 24;
    for (int i = 0; i < 16; i++) {
        float t0 = i / 16.0f, t1 = (i + 1) / 16.0f;
        unsigned char a = (unsigned char)(70 * (1.0f - t0) * (1.0f - t0));
        DrawRing(c, rs * (0.99f + 0.13f * t0), rs * (0.99f + 0.13f * t1), 0, 360, 128, (Color){ 136, 192, 208, a });
    }
}

/* Lines on the far side of the globe are hidden anyway; skipping them keeps
 * the finer maps (tens of thousands of coast edges) cheap. */
static void draw_segments(const Segment *s, int count, float lift, Color col, Vector3 camDir, float cosHorizon)
{
    for (int i = 0; i < count; i++) {
        if (Vector3DotProduct(s[i].a, camDir) < cosHorizon - 0.02f) continue;
        DrawLine3D(Vector3Scale(s[i].a, lift), Vector3Scale(s[i].b, lift), col);
    }
}

static void draw_tile_outline(const World *w, int i, float lift, Color fill, Color line)
{
    const Tile *t = &w->tiles[i];
    Vector3 c = Vector3Scale(t->center, lift);
    for (int k = 0; k < t->cornerCount; k++) {
        Vector3 a = Vector3Scale(t->corners[k], lift);
        Vector3 b = Vector3Scale(t->corners[(k + 1) % t->cornerCount], lift);
        Vector3 n = Vector3CrossProduct(Vector3Subtract(a, c), Vector3Subtract(b, c));
        if (Vector3DotProduct(n, c) < 0) { Vector3 tmp = a; a = b; b = tmp; }
        DrawTriangle3D(c, a, b, fill);
        DrawLine3D(a, b, line);
    }
}

void globe_draw(Globe *g, const World *w)
{
    /* Light from the upper left of the viewer, following the camera. */
    Vector3 fwd = Vector3Normalize(Vector3Negate(g->camera.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, g->camera.up));
    Vector3 up = Vector3CrossProduct(right, fwd);
    Vector3 light = Vector3Normalize(Vector3Add(Vector3Add(Vector3Scale(right, -0.55f), Vector3Scale(up, 0.6f)), Vector3Scale(fwd, -0.9f)));
    SetShaderValue(g->shader, g->locLightDir, &light, SHADER_UNIFORM_VEC3);
    SetShaderValue(g->shader, g->locCamPos, &g->camera.position, SHADER_UNIFORM_VEC3);

    BeginMode3D(g->camera);
    float grid = g->opts.showGrid ? 1.0f : 0.0f;
    SetShaderValue(g->shader, g->locGrid, &grid, SHADER_UNIFORM_FLOAT);
    /* Skip chunks entirely beyond the horizon. */
    Vector3 camDir = Vector3Normalize(g->camera.position);
    float camDist = Vector3Length(g->camera.position);
    float horizon = acosf(Clamp(w->radius / camDist, -1.0f, 1.0f));
    g->chunksDrawn = 0;
    g->trianglesDrawn = 0;
    if (g->stream) stream_draw(g, w);
    for (int i = 0; i < g->chunkCount; i++) {
        GlobeChunk *ch = &g->chunks[i];
        float a = acosf(Clamp(Vector3DotProduct(ch->dir, camDir), -1.0f, 1.0f));
        if (a - ch->angle > horizon) continue;
        DrawMesh(ch->mesh, g->material, MatrixIdentity());
        g->chunksDrawn++;
        g->trianglesDrawn += ch->mesh.triangleCount;
    }

    float cosH = w->radius / camDist;
    float lift = 1.0f + fminf(0.0015f, world_tile_spacing(w) * 0.15f);
    draw_segments(w->coast, w->coastCount, lift, (Color){ 46, 52, 64, 210 }, camDir, cosH);
    if (g->opts.showBorders) draw_segments(w->borders, w->borderCount, lift + 0.0005f, (Color){ 236, 239, 244, 190 }, camDir, cosH);

    /* Hover and selection outlines lie on the surface itself, painted over
     * the terrain without the depth test: lifted above it, the tilted camera
     * showed them half a tile off the hex they mark. Only on the near side. */
    rlDrawRenderBatchActive();
    rlDisableDepthTest();
    if (w->grid) {
        bool hover = g->hoverTile >= 0 && !(g->selectedTile >= 0 && geogrid_same(g->hoverCell, g->selectedCell));
        if (hover && Vector3DotProduct(geogrid_pos(w->grid, g->hoverCell.f, g->hoverCell.i, g->hoverCell.j), camDir) > cosH)
            draw_cell_outline(w, g->hoverCell, globe_tile_lift(w, w->island ? g->hoverTile : -1), (Color){ 236, 239, 244, 60 }, NORD8);
        if (g->selectedTile >= 0 && Vector3DotProduct(geogrid_pos(w->grid, g->selectedCell.f, g->selectedCell.i, g->selectedCell.j), camDir) > cosH)
            draw_cell_outline(w, g->selectedCell, globe_tile_lift(w, w->island ? g->selectedTile : -1), (Color){ 235, 203, 139, 90 }, NORD13);
    } else {
        if (g->hoverTile >= 0 && g->hoverTile != g->selectedTile && Vector3DotProduct(Vector3Normalize(w->tiles[g->hoverTile].center), camDir) > cosH)
            draw_tile_outline(w, g->hoverTile, 1.0f, (Color){ 236, 239, 244, 60 }, NORD8);
        if (g->selectedTile >= 0 && Vector3DotProduct(Vector3Normalize(w->tiles[g->selectedTile].center), camDir) > cosH)
            draw_tile_outline(w, g->selectedTile, 1.0f, (Color){ 235, 203, 139, 90 }, NORD13);
    }
    rlDrawRenderBatchActive();
    rlEnableDepthTest();
    EndMode3D();
}

void globe_draw_labels(Globe *g, const World *w, Font font, Font fontBold, float s)
{
    Vector3 camDir = Vector3Normalize(g->camera.position);
    for (int c = 0; c < GLOBE_MAX_CITY_HITS; c++) g->cityHit[c] = (Rectangle){ 0 };
    /* 0 when zoomed all the way in, 1 when all the way out. */
    float zoomT = (g->distance / w->radius - g->minDistK) / (MAX_DIST_K - g->minDistK);

    for (int c = 0; c < w->cityCount; c++) {
        const City *city = &w->cities[c];
        Vector3 p = Vector3Scale(w->tiles[city->tile].center, globe_tile_lift(w, city->tile));
        float facing = Vector3DotProduct(Vector3Normalize(p), camDir);
        float alpha = Clamp((facing - 0.30f) / 0.25f, 0.0f, 1.0f);
        if (!city->capital) alpha *= Clamp((0.62f - zoomT) / 0.18f, 0.0f, 1.0f);
        if (alpha <= 0.01f) continue;

        Vector2 sp = GetWorldToScreen(p, g->camera);
        Color realm = w->realms[city->realm].color;
        /* The dot (and below, the name) can be clicked to pick the town. */
        float hr = 12.0f * s;
        if (c < GLOBE_MAX_CITY_HITS) g->cityHit[c] = (Rectangle){ sp.x - hr, sp.y - hr, 2 * hr, 2 * hr };
        unsigned char a = (unsigned char)(255 * alpha);

        /* Towns are little houses; a capital is a bigger one with its realm's pennant. */
        {
            float k = (city->capital ? 1.45f : 1.0f) * s;
            float bw = 6.0f * k, bh = 5.0f * k, rh = 5.0f * k, o = 1.6f * s;
            Vector2 b = { sp.x, sp.y + 2.0f * k };   /* bottom centre */
            Color ink = { 30, 33, 40, a }, wall = { 236, 230, 214, a }, roof = { 176, 92, 72, a };
            /* outline first, a little larger */
            DrawRectangleRec((Rectangle){ b.x - bw - o, b.y - bh - o, 2 * bw + 2 * o, bh + 2 * o }, ink);
            DrawTriangle((Vector2){ b.x, b.y - bh - rh - 2 * o }, (Vector2){ b.x - bw - 2.2f * o, b.y - bh + o * 0.5f },
                         (Vector2){ b.x + bw + 2.2f * o, b.y - bh + o * 0.5f }, ink);
            DrawRectangleRec((Rectangle){ b.x - bw, b.y - bh, 2 * bw, bh }, wall);
            DrawTriangle((Vector2){ b.x, b.y - bh - rh }, (Vector2){ b.x - bw - o, b.y - bh }, (Vector2){ b.x + bw + o, b.y - bh }, roof);
            DrawRectangleRec((Rectangle){ b.x - 1.2f * k, b.y - 2.8f * k, 2.4f * k, 2.8f * k }, ink);   /* door */
            if (city->capital) {
                Vector2 top = { b.x + bw * 0.55f, b.y - bh - rh - 6.0f * k };
                DrawLineEx((Vector2){ top.x, b.y - bh - rh * 0.4f }, top, 1.4f * s, ink);
                DrawTriangle(top, (Vector2){ top.x, top.y + 3.6f * k }, (Vector2){ top.x + 6.0f * k, top.y + 1.8f * k },
                             (Color){ realm.r, realm.g, realm.b, a });
            }
        }

        if (!g->opts.showLabels) continue;
        Font f = city->capital ? fontBold : font;
        float fs = (city->capital ? 24.0f : 21.0f) * s;
        Vector2 ts = MeasureTextEx(f, city->name, fs, 0.5f);
        Vector2 tp = { sp.x + 11.0f * s, sp.y - ts.y * 0.5f };
        Rectangle box = { tp.x - 5 * s, tp.y - 1 * s, ts.x + 10 * s, ts.y + 2 * s };
        DrawRectangleRounded(box, 0.45f, 6, (Color){ 46, 52, 64, (unsigned char)(170 * alpha) });
        if (c < GLOBE_MAX_CITY_HITS) {   /* dot and name together */
            Rectangle *h = &g->cityHit[c];
            float x1 = fmaxf(h->x + h->width, box.x + box.width), y0 = fminf(h->y, box.y), y1 = fmaxf(h->y + h->height, box.y + box.height);
            *h = (Rectangle){ h->x, y0, x1 - h->x, y1 - y0 };
        }
        DrawTextEx(f, city->name, tp, fs, 0.5f, (Color){ 236, 239, 244, a });
    }
}

/* ------------------------------------------------------------ journeys */

static bool project_facing(Globe *g, Vector3 p, Vector2 *out, float *alpha)
{
    float facing = Vector3DotProduct(Vector3Normalize(p), Vector3Normalize(g->camera.position));
    if (facing < 0.08f) return false;
    *out = GetWorldToScreen(p, g->camera);
    *alpha = Clamp((facing - 0.08f) / 0.2f, 0.0f, 1.0f);
    return true;
}

void globe_draw_sites(Globe *g, const World *w, const unsigned char *state, Font font, float s)
{
    float alt = g->distance / w->radius - 1.0f;
    float k = Clamp(0.05f / fmaxf(alt, 1e-4f), 0.45f, 1.0f) * s;     /* smaller from afar */
    Rectangle screen = { -20, -20, GetScreenWidth() + 40.0f, GetScreenHeight() + 40.0f };
    for (int i = 0; i < w->siteCount && i < 320; i++) {
        g->siteHit[i] = (Rectangle){ 0 };
        if (!state[i]) continue;
        const Site *site = &w->sites[i];
        Vector2 p; float a;
        if (!project_facing(g, Vector3Scale(w->tiles[site->tile].center, globe_tile_lift(w, site->tile)), &p, &a) || !CheckCollisionPointRec(p, screen)) continue;
        bool fresh = state[i] == 1;
        unsigned char al = (unsigned char)((fresh ? 255 : 120) * a);
        Color ink = { 26, 24, 26, al }, fill = !fresh ? (Color){ 120, 116, 112, al } : site->hot ? (Color){ 190, 224, 84, al } : (Color){ 236, 190, 92, al };
        /* A crate, planked: something to dig through. */
        float r = 7.0f * k, o = 1.8f * k;
        DrawRectangleRec((Rectangle){ p.x - r - o, p.y - r - o, 2 * (r + o), 2 * (r + o) }, ink);
        DrawRectangleRec((Rectangle){ p.x - r, p.y - r, 2 * r, 2 * r }, fill);
        DrawLineEx((Vector2){ p.x - r, p.y - r }, (Vector2){ p.x + r, p.y + r }, 1.6f * k, ink);
        DrawLineEx((Vector2){ p.x - r, p.y + r }, (Vector2){ p.x + r, p.y - r }, 1.6f * k, ink);
        float hr = fmaxf(r + 4 * s, 9 * s);
        g->siteHit[i] = (Rectangle){ p.x - hr, p.y - hr, 2 * hr, 2 * hr };
        if (alt > 0.045f || !g->opts.showLabels) continue;
        float fs = 18.0f * s;
        Vector2 ts = MeasureTextEx(font, site->name, fs, 0.5f), tp = { p.x + r + 6 * s, p.y - ts.y * 0.5f };
        DrawRectangleRounded((Rectangle){ tp.x - 4 * s, tp.y, ts.x + 8 * s, ts.y }, 0.4f, 6, (Color){ 46, 52, 64, (unsigned char)(150 * a) });
        DrawTextEx(font, site->name, tp, fs, 0.5f, (Color){ 236, 226, 200, (unsigned char)((fresh ? 255 : 150) * a) });
    }
}

void globe_draw_route(Globe *g, const World *w, const int *tiles, int count, int startIndex, Vector3 from, float s, Color c)
{
    if (!tiles || count < 2 || startIndex >= count - 1) return;
    Vector3 prev = from;
    Vector2 last = { -1e6f, -1e6f };     /* fine hexes from afar: dots keep their distance */
    for (int i = startIndex + 1; i < count; i++) {
        Vector3 next = Vector3Scale(w->tiles[tiles[i]].center, globe_tile_lift(w, tiles[i]));
        for (int k = 0; k < 4; k++) {
            float t = (k + 0.5f) / 4.0f;
            Vector3 mid = Vector3Lerp(prev, next, t);
            Vector3 p = w->island ? mid : Vector3Scale(Vector3Normalize(mid), w->radius * 1.002f);
            Vector2 sp; float a;
            if (!project_facing(g, p, &sp, &a)) continue;
            if (w->island && Vector2Distance(sp, last) < 10.0f * s) continue;
            last = sp;
            DrawCircleV(sp, 4.6f * s, (Color){ 46, 52, 64, (unsigned char)(220 * a) });
            DrawCircleV(sp, 3.0f * s, (Color){ c.r, c.g, c.b, (unsigned char)(255 * a) });
        }
        prev = next;
    }
    /* Destination ring. */
    Vector2 sp; float a;
    if (project_facing(g, w->tiles[tiles[count - 1]].center, &sp, &a)) {
        DrawRing(sp, 8.0f * s, 11.0f * s, 0, 360, 32, (Color){ c.r, c.g, c.b, (unsigned char)(230 * a) });
    }
}

void globe_draw_caravan(Globe *g, const World *w, Vector3 pos, float s)
{
    Vector2 sp; float a;
    if (!project_facing(g, Vector3Scale(Vector3Normalize(pos), w->radius), &sp, &a)) return;
    unsigned char al = (unsigned char)(255 * a);
    /* A small banner: diamond with a dark rim. */
    float r = 10.0f * s;
    Vector2 top = { sp.x, sp.y - r }, right = { sp.x + r, sp.y }, bottom = { sp.x, sp.y + r }, left = { sp.x - r, sp.y };
    float r2 = r + 3 * s;
    DrawTriangle((Vector2){ sp.x, sp.y - r2 }, (Vector2){ sp.x - r2, sp.y }, (Vector2){ sp.x + r2, sp.y }, (Color){ 46, 52, 64, al });
    DrawTriangle((Vector2){ sp.x - r2, sp.y }, (Vector2){ sp.x, sp.y + r2 }, (Vector2){ sp.x + r2, sp.y }, (Color){ 46, 52, 64, al });
    DrawTriangle(top, left, right, (Color){ 235, 203, 139, al });
    DrawTriangle(left, bottom, right, (Color){ 208, 135, 112, al });
}

void globe_draw_traveller(Globe *g, const World *w, const Figure3D *fig, const Animal3D *pack, int packCount,
                          Vector3 pos, Vector3 heading, bool walking, bool pushing, float time, float s)
{
    Vector3 up = Vector3Normalize(pos);
    Vector3 camDir = Vector3Normalize(g->camera.position);
    float camDist = Vector3Length(g->camera.position);
    if (Vector3DotProduct(up, camDir) < w->radius / camDist + 0.002f) return;   /* beyond the horizon */
    Vector3 foot = Vector3Scale(up, fmaxf(w->radius, Vector3Length(pos)));   /* on the relief */
    /* Far larger than life (about a tile tall), and leaning back toward the
     * camera like a cardboard standee: the map is seen from high above, and
     * an upright figure would show little more than its hat. */
    float k = fmaxf(world_tile_spacing(w), w->regional ? 0.00054f * w->radius : 0) / 1.8f;     /* two hexes tall on the finest */
    Vector3 toCam = Vector3Normalize(Vector3Subtract(g->camera.position, foot));
    Vector3 screenUp = Vector3Subtract(up, Vector3Scale(toCam, Vector3DotProduct(up, toCam)));   /* upright on screen */
    if (Vector3LengthSqr(screenUp) < 1e-12f) screenUp = g->camera.up;
    Vector3 stand = Vector3Normalize(Vector3Lerp(up, Vector3Normalize(screenUp), 0.65f));
    Vector2 a = GetWorldToScreen(foot, g->camera), b = GetWorldToScreen(Vector3Add(foot, Vector3Scale(stand, 1.8f * k)), g->camera);
    if (Vector2Distance(a, b) < 20.0f * s) { globe_draw_caravan(g, w, pos, s); return; }

    /* Facing: the heading laid flat across the standee, else the camera. */
    Vector3 fwd = Vector3Subtract(heading, Vector3Scale(stand, Vector3DotProduct(heading, stand)));
    if (Vector3LengthSqr(fwd) < 1e-12f) fwd = Vector3Subtract(toCam, Vector3Scale(stand, Vector3DotProduct(toCam, stand)));
    if (Vector3LengthSqr(fwd) < 1e-12f) fwd = Vector3Perpendicular(stand);
    fwd = Vector3Normalize(fwd);
    Vector3 side = Vector3CrossProduct(stand, fwd);   /* the figure's +x */
    Matrix m = { side.x * k, stand.x * k, fwd.x * k, foot.x,
                 side.y * k, stand.y * k, fwd.y * k, foot.y,
                 side.z * k, stand.z * k, fwd.z * k, foot.z,
                 0, 0, 0, 1 };

    /* Light from above and a little toward the camera, as on the globe. */
    Vector3 camRight = Vector3Normalize(Vector3CrossProduct(Vector3Negate(camDir), g->camera.up));
    figure3d_set_sun(Vector3Add(Vector3Add(Vector3Scale(up, 0.9f), Vector3Scale(camDir, 0.6f)), Vector3Scale(camRight, -0.35f)));
    BeginMode3D(g->camera);
    FigurePose pose = { .time = time, .walk = walking ? 1.0f : 0.0f, .face = figure3d_face(EXPR_PLEASED) };
    if (packCount > 0 && pack[0].wheels) {
        /* Riding: up on the pegs. Pushing or parked: on foot beside the bike. */
        bool riding = walking && !pushing;
        if (riding) pose.walk = 0;
        float beside = pack[0].cab ? pack[0].nose - 0.1f : pack[0].wheels > 2 ? 0.95f : 0.62f;
        if (!(riding && pack[0].cab)) figure3d_draw(fig, MatrixMultiply(riding ? MatrixTranslate(0, 0.38f, -0.12f) : MatrixTranslate(beside, 0, 0.1f), m), pose);
        Matrix park = walking ? MatrixIdentity() : MatrixMultiply(MatrixRotateY(PI / 2), MatrixTranslate(-0.6f, 0, 0));
        figure3d_draw_animal(&pack[0], MatrixMultiply(park, m), time, riding ? 1.0f : walking ? 0.2f : 0.0f);
        float behind = fmaxf(pack[0].length * 0.5f, 1.0f);
        for (int i = 1; i < packCount; i++) {       /* the rest of the convoy, nose to tail; parked, side by side */
            float half = fmaxf(pack[i].length * 0.5f, 1.0f);
            behind += half + 0.5f;
            Matrix at = walking ? MatrixTranslate(0, 0, -behind) : MatrixMultiply(MatrixRotateY(PI / 2), MatrixTranslate(-0.6f, 0, -1.9f * i));
            figure3d_draw_animal(&pack[i], MatrixMultiply(at, m), time, riding ? 1.0f : 0.0f);
            behind += half;
        }
        packCount = 0;
    } else figure3d_draw(fig, m, pose);
    for (int i = 0; i < packCount; i++) {
        /* Walking: in a line behind. Standing: side-on beside you, so they
         * show their profile and packs rather than a face-on blob. */
        Matrix off = walking ? MatrixTranslate(0.35f * ((i & 1) ? -1.0f : 1.0f), 0, -1.35f - 2.0f * i)
                             : MatrixMultiply(MatrixRotateY(PI / 2), MatrixTranslate(-0.9f - 0.75f * i, 0, -0.6f - 1.1f * i));
        figure3d_draw_animal(&pack[i], MatrixMultiply(off, m), time, walking ? 1.0f : 0.0f);
    }
    EndMode3D();
    figure3d_set_sun((Vector3){ 0.45f, 0.8f, 0.55f });
}

void globe_draw_ship(Globe *g, const World *w, Vector3 pos, int slot, bool cog, float s)
{
    Vector2 sp; float a;
    if (!project_facing(g, Vector3Scale(Vector3Normalize(pos), w->radius), &sp, &a)) return;
    unsigned char al = (unsigned char)(255 * a);
    s *= 1.4f;
    if (slot >= 0) {   /* in port: below and to the left of the town's dot, one beside the other */
        sp.x += (-22.0f - 22.0f * slot) * s;
        sp.y += 16.0f * s;
    } else {           /* under sail: centred on the route, a little larger */
        s *= 1.25f;
        sp.y -= 2.0f * s;
    }
    float hw = (cog ? 9.0f : 8.0f) * s, hh = (cog ? 5.0f : 3.5f) * s, rim = 2.0f * s;
    Color dark = { 46, 52, 64, al }, hull = { 163, 120, 84, al }, sail = { 236, 239, 244, al };
    /* Hull: a trapezoid, rim first. */
    Vector2 tl = { sp.x - hw - rim, sp.y - rim }, tr = { sp.x + hw + rim, sp.y - rim };
    Vector2 bl = { sp.x - hw * 0.6f - rim, sp.y + hh + rim }, br = { sp.x + hw * 0.6f + rim, sp.y + hh + rim };
    DrawTriangle(tl, bl, br, dark);
    DrawTriangle(tl, br, tr, dark);
    tl = (Vector2){ sp.x - hw, sp.y }; tr = (Vector2){ sp.x + hw, sp.y };
    bl = (Vector2){ sp.x - hw * 0.6f, sp.y + hh }; br = (Vector2){ sp.x + hw * 0.6f, sp.y + hh };
    DrawTriangle(tl, bl, br, hull);
    DrawTriangle(tl, br, tr, hull);
    if (cog) {   /* one square sail */
        Rectangle r = { sp.x - hw * 0.6f, sp.y - 13.0f * s, hw * 1.2f, 10.0f * s };
        DrawRectangleRec((Rectangle){ r.x - rim, r.y - rim, r.width + 2 * rim, r.height + 2 * rim }, dark);
        DrawRectangleRec(r, sail);
    } else {     /* a barge: a short mast and a small sail */
        Vector2 top = { sp.x, sp.y - 10.0f * s }, l = { sp.x - hw * 0.7f, sp.y - 1.5f * s }, rr = { sp.x + 1.0f * s, sp.y - 1.5f * s };
        DrawTriangle((Vector2){ top.x, top.y - rim * 1.5f }, (Vector2){ l.x - rim * 1.5f, l.y + rim * 0.5f }, (Vector2){ rr.x + rim, rr.y + rim * 0.5f }, dark);
        DrawTriangle(top, l, rr, sail);
    }
}

void globe_select_tile(Globe *g, const World *w, int tile)
{
    g->selectedTile = tile;
    if (w->grid && tile >= 0 && tile < w->tileCount) g->selectedCell = geogrid_locate(w->grid, w->tiles[tile].center);
}

void globe_follow(Globe *g, Vector3 dir, float dt)
{
    if (g->dragging) return;
    Vector3 d = Vector3Normalize(dir);
    float targetYaw = atan2f(d.x, d.z);
    float targetPitch = Clamp(asinf(Clamp(d.y, -1, 1)), -80.0f * DEG2RAD, 80.0f * DEG2RAD);
    float dy = targetYaw - g->yaw;
    while (dy > PI) dy -= 2 * PI;
    while (dy < -PI) dy += 2 * PI;
    /* Gentle near the middle of the view, quicker as you near its edge. */
    float alt = fmaxf(1e-4f, g->distance / Vector3Length(dir) - 1.0f);
    float off = sqrtf(dy * dy * cosf(targetPitch) * cosf(targetPitch) + (targetPitch - g->pitch) * (targetPitch - g->pitch));
    float k = 1.0f - expf(-(1.5f + 9.0f * fminf(1.0f, off / (0.35f * alt))) * dt);
    g->yaw += dy * k;
    g->pitch += (targetPitch - g->pitch) * k;
    g->yawVel = g->pitchVel = 0;
}

/* ------------------------------------------------------------ regions */

/* Is a surface point on the camera's side of the globe? (tilted cameras) */
static bool surface_visible(const Globe *g, Vector3 p, float *alpha)
{
    Vector3 toCam = Vector3Subtract(g->camera.position, p);
    float facing = Vector3DotProduct(Vector3Normalize(p), Vector3Normalize(toCam));
    *alpha = Clamp((facing - 0.03f) / 0.12f, 0.0f, 1.0f);
    return facing > 0.03f;
}

void globe_draw_region(Globe *g, const World *w, Font font, Font fontBold, float s, bool places)
{
    const MapRegion *r = g->region;
    if (!r) return;
    float lift = w->radius * 1.0006f;

    /* Focus box: parallels and meridians, dashed (island maps have their own edge). */
    BeginMode3D(g->camera);
    Color edge = (Color){ 235, 203, 139, 200 };
    const int steps = 96;
    for (int side = 0; side < (w->island ? 0 : 4); side++) {
        for (int k = 0; k < steps; k += 2) {
            float t0 = (float)k / steps, t1 = (float)(k + 1) / steps;
            float la0, lo0, la1, lo1;
            switch (side) {
            case 0: la0 = la1 = r->lat0; lo0 = Lerp(r->lon0, r->lon1, t0); lo1 = Lerp(r->lon0, r->lon1, t1); break;
            case 1: la0 = la1 = r->lat1; lo0 = Lerp(r->lon0, r->lon1, t0); lo1 = Lerp(r->lon0, r->lon1, t1); break;
            case 2: lo0 = lo1 = r->lon0; la0 = Lerp(r->lat0, r->lat1, t0); la1 = Lerp(r->lat0, r->lat1, t1); break;
            default: lo0 = lo1 = r->lon1; la0 = Lerp(r->lat0, r->lat1, t0); la1 = Lerp(r->lat0, r->lat1, t1); break;
            }
            DrawLine3D(Vector3Scale(earth_latlon_to_unit(la0, lo0), lift), Vector3Scale(earth_latlon_to_unit(la1, lo1), lift), edge);
        }
    }
    EndMode3D();

    /* Places: majors always, the rest once zoomed in a little. */
    /* Towns show in the closer half of this map's zoom range (coarse maps
     * can't zoom in as far, so a fixed height would hide them for good). */
    float alt = (g->distance - w->radius) / w->radius;
    float zoomT = (alt - (g->minDistK - 1.0f)) / (REGION_MAX_DIST_K - g->minDistK);
    float minorFade = Clamp((0.55f - zoomT) / 0.15f, 0.0f, 1.0f);
    /* Crowding: a town whose label would overlap one already drawn is left
     * out (great places first, so they always show). */
    enum { MAX_TAKEN = 128 };
    Rectangle taken[MAX_TAKEN];
    int takenCount = 0;
    for (int pass = 0; pass < 2; pass++)
    for (int i = 0; places && i < r->placeCount; i++) {
        if ((r->places[i].kind != PLACE_TOWN) != (pass == 0)) continue;
        const Place *pl = &r->places[i];
        bool big = pl->kind != PLACE_TOWN;
        float vis = big ? 1.0f : minorFade;
        if (vis <= 0.01f) continue;
        Vector3 p = Vector3Scale(earth_latlon_to_unit(pl->lat, pl->lon), w->radius);
        if (w->island) p = Vector3Scale(p, globe_tile_lift(w, world_tile_of_cell(w, geogrid_locate(w->grid, p))));
        float a;
        if (!surface_visible(g, p, &a)) continue;
        a *= vis;
        Vector2 sp = GetWorldToScreen(p, g->camera);
        bool noLabel = false;
        {
            Font lf = big ? fontBold : font;
            float lfs = (big ? 23.0f : 19.0f) * s;
            Vector2 lts = MeasureTextEx(lf, pl->name, lfs, 0.5f);
            Rectangle box = { sp.x - 8 * s, sp.y - lts.y * 0.5f - 2 * s, lts.x + 26 * s, lts.y + 4 * s };
            bool clash = false;
            for (int k = 0; k < takenCount && !clash; k++) clash = CheckCollisionRecs(box, taken[k]);
            if (clash && !big) continue;
            noLabel = clash;        /* a great place keeps its dot */
            if (!clash && takenCount < MAX_TAKEN) taken[takenCount++] = box;
        }
        unsigned char al = (unsigned char)(255 * a);
        Color fill = pl->kind == PLACE_MAJOR ? NORD13 : pl->kind == PLACE_CRATER ? (Color){ 190, 224, 72, 255 } : (pl->kind == PLACE_KONTOR ? NORD8 : NORD6);
        fill.a = al;
        float dot = big ? 6.0f : 4.0f;
        if (pl->kind == PLACE_KONTOR) {   /* trading posts: a square */
            float h = (dot + 2) * s;
            DrawRectangleRec((Rectangle){ sp.x - h, sp.y - h, 2 * h, 2 * h }, (Color){ 46, 52, 64, al });
            DrawRectangleRec((Rectangle){ sp.x - dot * s, sp.y - dot * s, 2 * dot * s, 2 * dot * s }, fill);
        } else {
            DrawCircleV(sp, (dot + 2) * s, (Color){ 46, 52, 64, al });
            DrawCircleV(sp, dot * s, fill);
        }
        if (!g->opts.showLabels || noLabel) continue;
        Font f = big ? fontBold : font;
        float fs = (big ? 23.0f : 19.0f) * s;
        Vector2 ts = MeasureTextEx(f, pl->name, fs, 0.5f);
        Vector2 tp = { sp.x + 10.0f * s, sp.y - ts.y * 0.5f };
        DrawRectangleRounded((Rectangle){ tp.x - 5 * s, tp.y - 1 * s, ts.x + 10 * s, ts.y + 2 * s }, 0.45f, 6,
                             (Color){ 46, 52, 64, (unsigned char)(165 * a) });
        DrawTextEx(f, pl->name, tp, fs, 0.5f, (Color){ 236, 239, 244, al });
    }
}


/* ------------------------------------------------------------ rivers */

typedef struct { Vector3 *p; Vector3 dir; float angle; } RiverCache;
static RiverCache *g_rivers;
static int g_riverCount;

static void river_cache_build(void)
{
    g_riverCount = hydro_river_count();
    g_rivers = calloc(g_riverCount ? g_riverCount : 1, sizeof(RiverCache));
    for (int i = 0; i < g_riverCount; i++) {
        const HydroRiver *r = hydro_river(i);
        RiverCache *c = &g_rivers[i];
        c->p = malloc(sizeof(Vector3) * (r->count ? r->count : 1));
        Vector3 sum = { 0 };
        for (int k = 0; k < r->count; k++) {
            c->p[k] = earth_latlon_to_unit(r->ll[k].y, r->ll[k].x);
            sum = Vector3Add(sum, c->p[k]);
        }
        c->dir = Vector3Normalize(sum);
        float minDot = 1;
        for (int k = 0; k < r->count; k++) minDot = fminf(minDot, Vector3DotProduct(c->dir, c->p[k]));
        c->angle = acosf(Clamp(minDot, -1, 1));
    }
}

/* Catmull-Rom point between b and c (a and d are the neighbours). */
static Vector2 catmull(Vector2 a, Vector2 b, Vector2 c, Vector2 d, float t)
{
    float t2 = t * t, t3 = t2 * t;
    return (Vector2){
        0.5f * (2 * b.x + (-a.x + c.x) * t + (2 * a.x - 5 * b.x + 4 * c.x - d.x) * t2 + (-a.x + 3 * b.x - 3 * c.x + d.x) * t3),
        0.5f * (2 * b.y + (-a.y + c.y) * t + (2 * a.y - 5 * b.y + 4 * c.y - d.y) * t2 + (-a.y + 3 * b.y - 3 * c.y + d.y) * t3) };
}

/* One visible run of a river, already in screen space. */
static void draw_river_run(const Vector2 *pts, const float *wid, int n, float alpha)
{
    if (n < 2) return;
    /* Smooth it: subdivide long segments along a Catmull-Rom curve. */
    static Vector2 *sp; static float *sw; static int cap;
    int need = n * 13 + 1;
    if (need > cap) { cap = need * 2; sp = realloc(sp, sizeof(Vector2) * cap); sw = realloc(sw, sizeof(float) * cap); }
    int m = 0;
    for (int k = 0; k + 1 < n; k++) {
        float len = Vector2Distance(pts[k], pts[k + 1]);
        int sub = (int)Clamp(len / 4.0f, 1, 12);
        Vector2 a = pts[k > 0 ? k - 1 : k], d = pts[k + 2 < n ? k + 2 : k + 1];
        for (int q = 0; q < sub; q++) {
            float t = (float)q / sub;
            sp[m] = sub > 1 ? catmull(a, pts[k], pts[k + 1], d, t) : pts[k];
            sw[m] = Lerp(wid[k], wid[k + 1], t);
            m++;
        }
    }
    sp[m] = pts[n - 1]; sw[m] = wid[n - 1]; m++;

    unsigned char A = (unsigned char)(255 * alpha);
    /* Bank, water, then a soft shine down the middle. */
    for (int pass = 0; pass < 3; pass++) {
        Color c = pass == 0 ? (Color){ 46, 52, 64, (unsigned char)(A * 0.55f) }
                : pass == 1 ? (Color){ 104, 160, 196, A }
                            : (Color){ 200, 228, 238, (unsigned char)(A * 0.5f) };
        for (int k = 0; k + 1 < m; k++) {
            float wv = pass == 0 ? sw[k] + 2.0f : (pass == 1 ? sw[k] : sw[k] * 0.32f);
            if (pass == 2 && sw[k] < 2.6f) continue;
            DrawLineEx(sp[k], sp[k + 1], wv, c);
            if (wv >= 2.5f) DrawPoly(sp[k + 1], 8, wv * 0.5f, 0, c);   /* round-ish joints */
        }
    }
}

void globe_draw_rivers(Globe *g, const World *w, float s)
{
    if (!hydro_loaded()) return;
    if (!g_rivers) river_cache_build();
    Vector3 cam = g->camera.position;
    float d = Vector3Length(cam), r = w->radius;
    Vector3 camDir = Vector3Scale(cam, 1.0f / d);
    Vector3 fwd = Vector3Normalize(Vector3Subtract(g->camera.target, cam));
    float horizon = acosf(Clamp(r / d, -1.0f, 1.0f));
    float pxPerUnit = (float)GetScreenHeight() / (2.0f * tanf(g->camera.fovy * 0.5f * DEG2RAD));
    float kmPerUnit = 6371.0f / r;
    /* Streams fade in as you zoom; the great rivers always show. */
    float alt = (g->distance - r) / r;
    float zoomT = (alt - (g->minDistK - 1.0f)) / ((g->region ? REGION_MAX_DIST_K : MAX_DIST_K) - g->minDistK);

    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    static Vector2 *pts; static float *wid; static int cap;
    for (int i = 0; i < g_riverCount; i++) {
        const HydroRiver *hr = hydro_river(i);
        const RiverCache *c = &g_rivers[i];
        float a = acosf(Clamp(Vector3DotProduct(c->dir, camDir), -1, 1));
        if (a - c->angle > horizon) continue;
        float alpha = hr->weight >= 0.5f ? 1.0f : Clamp((0.75f - zoomT) / 0.25f + (hr->weight - 0.2f) * 2.0f, 0.0f, 1.0f);
        if (alpha <= 0.02f) continue;
        float widthKm = 0.9f + 3.4f * hr->weight;        /* drawn wider than life so they read */
        if (hr->count + 2 > cap) { cap = hr->count * 2 + 4; pts = realloc(pts, sizeof(Vector2) * cap); wid = realloc(wid, sizeof(float) * cap); }
        int n = 0;
        Vector2 prevOff = { 0 };
        bool havePrevOff = false;
        for (int k = 0; k < hr->count; k++) {
            Vector3 p = Vector3Scale(c->p[k], r);
            Vector3 toP = Vector3Subtract(p, cam);
            float dist = Vector3Length(toP);
            bool vis = Vector3DotProduct(toP, fwd) > 0 && Vector3DotProduct(c->p[k], Vector3Scale(toP, -1.0f / dist)) > 0.01f;
            if (vis && w->island) vis = world_tile_of_cell(w, geogrid_locate(w->grid, c->p[k])) >= 0;   /* not off the map */
            if (!vis) { draw_river_run(pts, wid, n, alpha); n = 0; continue; }
            Vector2 sp = GetWorldToScreen(p, g->camera);
            bool on = sp.x > -60 && sp.y > -60 && sp.x < sw + 60 && sp.y < sh + 60;
            if (!on) {
                /* Off screen: end the run here (keeping this point so the line reaches the edge). */
                if (n > 0) { pts[n] = sp; wid[n] = wid[n - 1]; n++; draw_river_run(pts, wid, n, alpha); }
                n = 0;
                prevOff = sp; havePrevOff = true;
                continue;
            }
            if (n == 0 && havePrevOff) { pts[0] = prevOff; wid[0] = 1; n = 1; }   /* enter from the edge */
            havePrevOff = false;
            float wv = Clamp(widthKm / kmPerUnit * pxPerUnit / dist, 0.8f, 9.0f * s);
            if (n > 0 && k + 1 < hr->count && Vector2Distance(sp, pts[n - 1]) < fmaxf(4.0f, 2.4f * wv)) continue;   /* wide lines: fewer, smoother bends */
            if (n == 1 && wid[0] == 1) wid[0] = wv;
            pts[n] = sp;
            wid[n] = wv;
            n++;
        }
        draw_river_run(pts, wid, n, alpha);
    }
}

/* ------------------------------------------------------------ roads */

/* A road as a smoothed dashed line: a dark verge, then tan dashes. */
static void draw_road_run(const Vector2 *pts, int n, float width, float alpha)
{
    if (n < 2) return;
    static Vector2 *sp; static int cap;
    int need = n * 9 + 1;
    if (need > cap) { cap = need * 2; sp = realloc(sp, sizeof(Vector2) * cap); }
    int m = 0;
    for (int k = 0; k + 1 < n; k++) {
        Vector2 a = pts[k > 0 ? k - 1 : k], d = pts[k + 2 < n ? k + 2 : k + 1];
        int sub = (int)Clamp(Vector2Distance(pts[k], pts[k + 1]) / 5.0f, 1, 8);
        for (int q = 0; q < sub; q++) sp[m++] = sub > 1 ? catmull(a, pts[k], pts[k + 1], d, (float)q / sub) : pts[k];
    }
    sp[m++] = pts[n - 1];
    unsigned char A = (unsigned char)(255 * alpha);
    Color verge = { 46, 52, 64, (unsigned char)(A * 0.6f) }, dash = { 222, 190, 140, A };
    for (int k = 0; k + 1 < m; k++) DrawLineEx(sp[k], sp[k + 1], width + 2.0f, verge);
    float dashLen = 7.0f * width, run = 0;
    for (int k = 0; k + 1 < m; k++) {
        float len = Vector2Distance(sp[k], sp[k + 1]);
        if (fmodf(run, dashLen * 1.6f) < dashLen) DrawLineEx(sp[k], sp[k + 1], width, dash);
        run += len;
    }
}

void globe_draw_roads(Globe *g, const World *w, float s)
{
    if (!w->roadPathCount) return;
    Vector3 cam = g->camera.position;
    Vector3 fwd = Vector3Normalize(Vector3Subtract(g->camera.target, cam));
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    float width = fmaxf(2.0f, 3.4f * s);
    static Vector2 *pts; static int cap;
    for (int i = 0; i < w->roadPathCount; i++) {
        const WorldRoad *r = &w->roadPaths[i];
        if (r->count + 1 > cap) { cap = r->count * 2 + 2; pts = realloc(pts, sizeof(Vector2) * cap); }
        int n = 0;
        for (int k = 0; k < r->count; k++) {
            Vector3 p = w->tiles[r->tiles[k]].center;
            Vector3 toP = Vector3Subtract(p, cam);
            float dist = Vector3Length(toP);
            bool vis = Vector3DotProduct(toP, fwd) > 0 && Vector3DotProduct(Vector3Normalize(p), Vector3Scale(toP, -1.0f / dist)) > 0.01f;
            Vector2 q = vis ? GetWorldToScreen(p, g->camera) : (Vector2){ 0 };
            if (!vis || q.x < -200 || q.y < -200 || q.x > sw + 200 || q.y > sh + 200) { draw_road_run(pts, n, width, 0.9f); n = 0; continue; }
            pts[n++] = q;
        }
        draw_road_run(pts, n, width, 0.9f);
    }
}

/* A trade route on screen: a faint smoothed line and dots running along it
 * at a steady pace, so the goods' direction shows. */
static void draw_trade_run(const Vector2 *pts, int n, float width, Color col, float phase)
{
    if (n < 2) return;
    static Vector2 *sp; static int cap;
    int need = n * 9 + 1;
    if (need > cap) { cap = need * 2; sp = realloc(sp, sizeof(Vector2) * cap); }
    int m = 0;
    for (int k = 0; k + 1 < n; k++) {
        Vector2 a = pts[k > 0 ? k - 1 : k], d = pts[k + 2 < n ? k + 2 : k + 1];
        int sub = (int)Clamp(Vector2Distance(pts[k], pts[k + 1]) / 5.0f, 1, 8);
        for (int q = 0; q < sub; q++) sp[m++] = sub > 1 ? catmull(a, pts[k], pts[k + 1], d, (float)q / sub) : pts[k];
    }
    sp[m++] = pts[n - 1];
    Color line = col; line.a = (unsigned char)(col.a * 0.45f);
    for (int k = 0; k + 1 < m; k++) DrawLineEx(sp[k], sp[k + 1], width, line);
    float gap = 34.0f + 6.0f * width, run = 0;
    float off = fmodf(phase, gap);
    for (int k = 0; k + 1 < m; k++) {
        float len = Vector2Distance(sp[k], sp[k + 1]);
        /* dots at run positions where (pos - off) is a multiple of gap */
        float first = ceilf((run - off) / gap) * gap + off;
        for (float p = first; p < run + len; p += gap) {
            float f = (p - run) / (len > 0 ? len : 1);
            Vector2 at = Vector2Lerp(sp[k], sp[k + 1], f);
            DrawCircleV(at, width * 0.9f + 1.5f, (Color){ 46, 52, 64, (unsigned char)(col.a * 0.7f) });
            DrawCircleV(at, width * 0.9f, col);
        }
        run += len;
    }
}

void globe_draw_trade(Globe *g, const World *w, float s, float time)
{
    if (!g->opts.showTrade || !w->linkCount) return;
    enum { SHOW = 14 };
    int top[SHOW]; float traffic[SHOW]; int nTop = 0;
    for (int i = 0; i < w->linkCount; i++) {
        float t = shipping_link_traffic(w, i);
        if (t < SHIPPING_NEWS_D * 0.5f || !w->links[i].count) continue;
        int k = nTop < SHOW ? nTop++ : SHOW;
        while (k > 0 && traffic[k - 1] < t) { if (k < SHOW) { top[k] = top[k - 1]; traffic[k] = traffic[k - 1]; } k--; }
        if (k < SHOW) { top[k] = i; traffic[k] = t; }
    }
    if (!nTop) return;
    Vector3 cam = g->camera.position;
    Vector3 fwd = Vector3Normalize(Vector3Subtract(g->camera.target, cam));
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    static Vector2 *pts; static int cap;
    for (int j = 0; j < nTop; j++) {
        const TradeLink *l = &w->links[top[j]];
        /* Which way the goods mostly go: the net of every good's flow. */
        float net = 0;
        for (int gd = 0; gd < GOOD_COUNT; gd++) net += w->linkFlow[(size_t)top[j] * GOOD_COUNT + gd];
        bool forward = net >= 0;
        if (l->count + 1 > cap) { cap = l->count * 2 + 2; pts = realloc(pts, sizeof(Vector2) * cap); }
        float k = traffic[j] / traffic[0];
        float width = fmaxf(1.5f, (1.5f + 2.5f * k) * s);
        Color col = l->sea ? (Color){ 136, 192, 208, (unsigned char)(150 + 100 * k) } : (Color){ 235, 203, 139, (unsigned char)(150 + 100 * k) };
        float phase = time * 22.0f * s;
        int n = 0;
        for (int q = 0; q < l->count; q++) {
            int tile = l->tiles[forward ? q : l->count - 1 - q];
            Vector3 p = w->tiles[tile].center;
            Vector3 toP = Vector3Subtract(p, cam);
            float dist = Vector3Length(toP);
            bool vis = Vector3DotProduct(toP, fwd) > 0 && Vector3DotProduct(Vector3Normalize(p), Vector3Scale(toP, -1.0f / dist)) > 0.01f;
            Vector2 sc = vis ? GetWorldToScreen(p, g->camera) : (Vector2){ 0 };
            if (!vis || sc.x < -200 || sc.y < -200 || sc.x > sw + 200 || sc.y > sh + 200) { draw_trade_run(pts, n, width, col, phase); n = 0; continue; }
            pts[n++] = sc;
        }
        draw_trade_run(pts, n, width, col, phase);
    }
}
