/*******************************************************************************************
*
*   hexsphere.c - icosahedron -> geodesic subdivision -> dual hex/pentagon tiles
*
*   Pure geometry, no rendering. Shared between the game (raylib_3d_hexagon_sphere.c)
*   and the world seeder (seed_world.c) so both compute the exact same tile ids and
*   neighbor lists from the same subdivision level.
*
********************************************************************************************/

#include "hexsphere.h"
#ifndef RAYMATH_STATIC_INLINE
#define RAYMATH_STATIC_INLINE
#endif
#include "raymath.h"
#include <stdlib.h>
#include <math.h>

// ============================================================================
// SphereMesh: growable vertex/index buffers
// ============================================================================

static void SM_Init(SphereMesh *sm)
{
    sm->vertCap = 64; sm->vertCount = 0;
    sm->verts = (Vector3 *)malloc(sizeof(Vector3) * sm->vertCap);

    sm->indexCap = 64; sm->indexCount = 0;
    sm->indices = (int *)malloc(sizeof(int) * sm->indexCap);
}

void SM_Free(SphereMesh *sm)
{
    free(sm->verts); sm->verts = NULL;
    free(sm->indices); sm->indices = NULL;
    sm->vertCount = sm->vertCap = sm->indexCount = sm->indexCap = 0;
}

static int SM_AddVertex(SphereMesh *sm, Vector3 v)
{
    if (sm->vertCount >= sm->vertCap)
    {
        sm->vertCap *= 2;
        sm->verts = (Vector3 *)realloc(sm->verts, sizeof(Vector3) * sm->vertCap);
    }
    sm->verts[sm->vertCount] = v;
    return sm->vertCount++;
}

static void SM_AddTriangle(SphereMesh *sm, int a, int b, int c)
{
    while (sm->indexCount + 3 > sm->indexCap)
    {
        sm->indexCap *= 2;
        sm->indices = (int *)realloc(sm->indices, sizeof(int) * sm->indexCap);
    }
    sm->indices[sm->indexCount++] = a;
    sm->indices[sm->indexCount++] = b;
    sm->indices[sm->indexCount++] = c;
}

static void GetFaceVerts(SphereMesh *sm, int faceIdx, int *a, int *b, int *c)
{
    *a = sm->indices[faceIdx * 3 + 0];
    *b = sm->indices[faceIdx * 3 + 1];
    *c = sm->indices[faceIdx * 3 + 2];
}

// ============================================================================
// Midpoint cache - ensures shared edges reuse the same subdivided vertex
//
// Open-addressing hash table, NOT a linear scan: with a linear scan (the
// original implementation), every single edge lookup during a subdivision
// pass costs O(cache size so far), making the whole pass O(edges^2) - which
// is exactly why generation time exploded ~16x per subdivision level
// instead of the ~4x tile-count growth you'd expect (measured: 0.15s at
// level 5, 2.3s at level 6, 37s at level 7). This hash table makes lookup
// and insert O(1) average instead, so a whole pass is O(edges).
// ============================================================================

typedef struct { long long key; int midIndex; int used; } MidpointEntry;
typedef struct { MidpointEntry *entries; int count; int cap; } MidpointCache; // cap always a power of 2

static unsigned long long MC_Hash(long long key)
{
    // 64-bit mix (splitmix64 finalizer) - fast, good avalanche for sequential-ish edge keys
    unsigned long long x = (unsigned long long)key;
    x ^= x >> 33; x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return x;
}

static void MC_Init(MidpointCache *mc, int expectedEntries)
{
    int cap = 64;
    while (cap < expectedEntries * 2) cap *= 2; // keep load factor <= 0.5, sized upfront so growth is rare
    mc->cap = cap;
    mc->count = 0;
    mc->entries = (MidpointEntry *)calloc(mc->cap, sizeof(MidpointEntry)); // used=0 via zero-init
}

static void MC_Free(MidpointCache *mc) { free(mc->entries); mc->entries = NULL; }
static long long MC_MakeKey(int a, int b) { int lo = (a < b) ? a : b, hi = (a < b) ? b : a; return ((long long)lo << 32) | (unsigned int)hi; }

static int MC_Find(MidpointCache *mc, long long key)
{
    unsigned long long h = MC_Hash(key) & (unsigned long long)(mc->cap - 1);
    for (int probes = 0; probes < mc->cap; probes++)
    {
        MidpointEntry *e = &mc->entries[h];
        if (!e->used) return -1;
        if (e->key == key) return e->midIndex;
        h = (h + 1) & (unsigned long long)(mc->cap - 1);
    }
    return -1;
}

static void MC_RawInsert(MidpointEntry *entries, int cap, long long key, int midIndex)
{
    unsigned long long h = MC_Hash(key) & (unsigned long long)(cap - 1);
    while (entries[h].used) h = (h + 1) & (unsigned long long)(cap - 1);
    entries[h].used = 1;
    entries[h].key = key;
    entries[h].midIndex = midIndex;
}

static void MC_Add(MidpointCache *mc, long long key, int midIndex)
{
    if (mc->count * 2 >= mc->cap) // load factor >= 0.5 - grow and rehash
    {
        int newCap = mc->cap * 2;
        MidpointEntry *newEntries = (MidpointEntry *)calloc(newCap, sizeof(MidpointEntry));
        for (int i = 0; i < mc->cap; i++)
        {
            if (mc->entries[i].used) MC_RawInsert(newEntries, newCap, mc->entries[i].key, mc->entries[i].midIndex);
        }
        free(mc->entries);
        mc->entries = newEntries;
        mc->cap = newCap;
    }
    MC_RawInsert(mc->entries, mc->cap, key, midIndex);
    mc->count++;
}

static int GetMidpoint(SphereMesh *sm, MidpointCache *mc, int a, int b, float radius)
{
    long long key = MC_MakeKey(a, b);
    int existing = MC_Find(mc, key);
    if (existing >= 0) return existing;
    Vector3 mid = Vector3Scale(Vector3Add(sm->verts[a], sm->verts[b]), 0.5f);
    mid = Vector3Scale(Vector3Normalize(mid), radius);
    int newIndex = SM_AddVertex(sm, mid);
    MC_Add(mc, key, newIndex);
    return newIndex;
}

// ============================================================================
// STAGE 1: base icosahedron
// ============================================================================

static void GenerateIcosahedron(SphereMesh *sm, float radius)
{
    float t = (1.0f + sqrtf(5.0f)) / 2.0f;
    Vector3 raw[12] = {
        {-1,  t,  0}, { 1,  t,  0}, {-1, -t,  0}, { 1, -t,  0},
        { 0, -1,  t}, { 0,  1,  t}, { 0, -1, -t}, { 0,  1, -t},
        { t,  0, -1}, { t,  0,  1}, {-t,  0, -1}, {-t,  0,  1}
    };
    for (int i = 0; i < 12; i++) SM_AddVertex(sm, Vector3Scale(Vector3Normalize(raw[i]), radius));

    int faces[20][3] = {
        {0,11,5}, {0,5,1}, {0,1,7}, {0,7,10}, {0,10,11},
        {1,5,9}, {5,11,4}, {11,10,2}, {10,7,6}, {7,1,8},
        {3,9,4}, {3,4,2}, {3,2,6}, {3,6,8}, {3,8,9},
        {4,9,5}, {2,4,11}, {6,2,10}, {8,6,7}, {9,8,1}
    };
    for (int i = 0; i < 20; i++) SM_AddTriangle(sm, faces[i][0], faces[i][1], faces[i][2]);
}

// ============================================================================
// STAGE 2: recursive subdivision
// ============================================================================

static void SubdivideOnce(SphereMesh *sm, float radius)
{
    SphereMesh next;
    SM_Init(&next);
    for (int i = 0; i < sm->vertCount; i++) SM_AddVertex(&next, sm->verts[i]);

    MidpointCache mc;
    // Upper bound on unique edges this pass: at most indexCount lookups
    // happen (3 per face), each either a cache hit or a new insert -
    // sizing for that avoids any table growth in the common case.
    MC_Init(&mc, sm->indexCount);

    for (int i = 0; i < sm->indexCount; i += 3)
    {
        int a = sm->indices[i], b = sm->indices[i + 1], c = sm->indices[i + 2];
        int ab = GetMidpoint(&next, &mc, a, b, radius);
        int bc = GetMidpoint(&next, &mc, b, c, radius);
        int ca = GetMidpoint(&next, &mc, c, a, radius);
        SM_AddTriangle(&next, a, ab, ca);
        SM_AddTriangle(&next, b, bc, ab);
        SM_AddTriangle(&next, c, ca, bc);
        SM_AddTriangle(&next, ab, bc, ca);
    }

    MC_Free(&mc);
    SM_Free(sm);
    *sm = next;
}

SphereMesh BuildSphereMesh(int subdivisions, float radius)
{
    SphereMesh sm;
    SM_Init(&sm);
    GenerateIcosahedron(&sm, radius);
    for (int i = 0; i < subdivisions; i++) SubdivideOnce(&sm, radius);
    return sm;
}

// ============================================================================
// STAGE 3: dual polyhedron -> hex/pentagon tiles
// ============================================================================


static int NextVertexInFace(SphereMesh *sm, int faceIdx, int v)
{
    int a, b, c; GetFaceVerts(sm, faceIdx, &a, &b, &c);
    if (v == a) return b;
    if (v == b) return c;
    if (v == c) return a;
    return -1;
}

static int PrevVertexInFace(SphereMesh *sm, int faceIdx, int v)
{
    int a, b, c; GetFaceVerts(sm, faceIdx, &a, &b, &c);
    if (v == a) return c;
    if (v == b) return a;
    if (v == c) return b;
    return -1;
}

Tile *BuildTiles(SphereMesh *sm, float radius, int *outTileCount, int *outPentagonCount)
{
    int faceCount = sm->indexCount / 3;

    Vector3 *faceCentroids = (Vector3 *)malloc(sizeof(Vector3) * faceCount);
    for (int f = 0; f < faceCount; f++)
    {
        int a, b, c; GetFaceVerts(sm, f, &a, &b, &c);
        Vector3 sum = Vector3Add(Vector3Add(sm->verts[a], sm->verts[b]), sm->verts[c]);
        faceCentroids[f] = Vector3Scale(sum, 1.0f / 3.0f);
    }

    /* Faces around each vertex: at most 6 (5 at the 12 pentagons). Flat
     * arrays instead of one allocation per vertex, which matters at 10M+. */
    int *adjF = (int *)malloc(sizeof(int) * (size_t)sm->vertCount * MAX_TILE_CORNERS);
    unsigned char *adjN = (unsigned char *)calloc(sm->vertCount, 1);
    for (int f = 0; f < faceCount; f++)
    {
        int a, b, c; GetFaceVerts(sm, f, &a, &b, &c);
        int vs[3] = { a, b, c };
        for (int k = 0; k < 3; k++)
        {
            int v = vs[k];
            if (adjN[v] < MAX_TILE_CORNERS) adjF[(size_t)v * MAX_TILE_CORNERS + adjN[v]++] = f;
        }
    }

    Tile *tiles = (Tile *)malloc(sizeof(Tile) * sm->vertCount);
    int pentagonCount = 0;

    for (int v = 0; v < sm->vertCount; v++)
    {
        Tile *tile = &tiles[v];
        tile->id = v;
        tile->center = sm->verts[v];
        tile->cornerCount = 0;

        int adjCount = adjN[v];
        const int *adjFaces = &adjF[(size_t)v * MAX_TILE_CORNERS];
        if (adjCount == 0) continue;

        int startFace = adjFaces[0];
        int currentFace = startFace;
        int currentNext = NextVertexInFace(sm, currentFace, v);
        int safety = adjCount + 2;

        while (safety-- > 0 && tile->cornerCount < MAX_TILE_CORNERS)
        {
            Vector3 corner = Vector3Scale(Vector3Normalize(faceCentroids[currentFace]), radius);
            tile->corners[tile->cornerCount] = corner;
            tile->neighbors[tile->cornerCount] = currentNext;
            tile->cornerCount++;

            int nextFace = -1;
            for (int i = 0; i < adjCount; i++)
            {
                int f = adjFaces[i];
                if (f == currentFace) continue;
                if (PrevVertexInFace(sm, f, v) == currentNext) { nextFace = f; break; }
            }
            if (nextFace == -1 || nextFace == startFace) break;

            currentFace = nextFace;
            currentNext = NextVertexInFace(sm, currentFace, v);
        }

        bool isPentagon = (tile->cornerCount == 5);
        if (isPentagon) pentagonCount++;

        tile->color = isPentagon ? (Color){ 214, 158, 62, 255 }
                                  : (Color){ 70, 120, 150, 255 };
    }

    free(adjF);
    free(adjN);
    free(faceCentroids);

    *outTileCount = sm->vertCount;
    *outPentagonCount = pentagonCount;
    return tiles;
}
