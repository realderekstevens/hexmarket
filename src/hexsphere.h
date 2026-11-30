#ifndef HEXSPHERE_H
#define HEXSPHERE_H

#include "raylib.h"   // for the Vector3 / Color structs only - no linking against libraylib required

#define MAX_SUBDIVISIONS 10   /* 10,485,762 tiles */
#define MAX_TILE_CORNERS 6

typedef struct {
    Vector3 *verts;
    int vertCount;
    int vertCap;

    int *indices;      // triangle list, 3 indices per face
    int indexCount;
    int indexCap;
} SphereMesh;

typedef struct {
    int id;                          // == source vertex index, doubles as the DB primary key
    Vector3 center;                  // on-sphere position
    Vector3 corners[MAX_TILE_CORNERS];
    int cornerCount;                 // 5 (pentagon, always exactly 12 of these) or 6 (hexagon)
    int neighbors[MAX_TILE_CORNERS]; // adjacent tile ids, same count as cornerCount
    Color color;
} Tile;

// Build a geodesic sphere at the given subdivision level (0 = plain icosahedron).
SphereMesh BuildSphereMesh(int subdivisions, float radius);
void SM_Free(SphereMesh *sm);

// Build the dual (hex/pentagon tiles) from a SphereMesh. Caller frees the
// returned array with free(). outPentagonCount will always come out as 12.
Tile *BuildTiles(SphereMesh *sm, float radius, int *outTileCount, int *outPentagonCount);

#endif // HEXSPHERE_H
