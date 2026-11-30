/* geogrid.h - an implicit geodesic hex grid: no per-tile storage.
 *
 * The sphere is an icosahedron whose 20 faces are each cut into a triangular
 * lattice with N = 2^level segments per edge. Every lattice point is the
 * centre of one tile; its neighbours are the 6 surrounding lattice points (5
 * at the 12 icosahedron corners, which become the pentagons). A tile is named
 * by (face, i, j): the lattice point A + i/N (B - A) + j/N (C - A) of face
 * (A, B, C), pushed out onto the sphere.
 *
 * Points on a face edge or corner are shared by several faces; each is
 * "owned" by exactly one of them so every tile is counted once. Lattice
 * coordinates one step past an edge are mapped into the neighbouring face,
 * so tiles along the edges come out exact. Tile count: 10 N^2 + 2. */
#ifndef GEOGRID_H
#define GEOGRID_H

#include <stdbool.h>
#include <stdint.h>
#include "raylib.h"

typedef struct GeoCell { int f, i, j; } GeoCell;

typedef struct GeoGrid {
    int level;
    int N;
    Vector3 v[12];          /* icosahedron corners (unit, rotated) */
    int face[20][3];        /* corner indices of each face */
    int adj[20][3];         /* face across the edge opposite local corner k */
    int opp[20][3];         /* that face's corner not on the shared edge */
    Vector3 center[20];     /* unit face centres, for locating */
} GeoGrid;

void    geogrid_init(GeoGrid *g, int level, Quaternion rotation);
int64_t geogrid_cell_count(const GeoGrid *g);

/* Unit position of lattice point (i, j) of face f; i, j may step one past
 * the face's edges. */
Vector3 geogrid_pos(const GeoGrid *g, int f, int i, int j);
bool    geogrid_owns(const GeoGrid *g, int f, int i, int j);
/* Tile outline (unit vectors, in order); returns 6, or 5 for a pentagon. */
int     geogrid_corners(const GeoGrid *g, GeoCell c, Vector3 out[6]);
/* Nearest tile to a direction, in its owner's coordinates. */
GeoCell geogrid_locate(const GeoGrid *g, Vector3 dir);
bool    geogrid_same(GeoCell a, GeoCell b);

#endif
