/* geogrid.c - implicit geodesic hex grid maths. */
#include "geogrid.h"
#include "raymath.h"

#include <math.h>
#include <string.h>

static const int ICO_FACES[20][3] = {
    {0,11,5}, {0,5,1}, {0,1,7}, {0,7,10}, {0,10,11},
    {1,5,9}, {5,11,4}, {11,10,2}, {10,7,6}, {7,1,8},
    {3,9,4}, {3,4,2}, {3,2,6}, {3,6,8}, {3,8,9},
    {4,9,5}, {2,4,11}, {6,2,10}, {8,6,7}, {9,8,1}
};

typedef struct { double x, y, z; } D3;
static D3 d3(Vector3 v) { return (D3){ v.x, v.y, v.z }; }
static D3 d3_comb(D3 a, double wa, D3 b, double wb, D3 c, double wc)
{
    return (D3){ a.x * wa + b.x * wb + c.x * wc, a.y * wa + b.y * wb + c.y * wc, a.z * wa + b.z * wb + c.z * wc };
}
static Vector3 d3_unit(D3 p)
{
    double l = sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
    return (Vector3){ (float)(p.x / l), (float)(p.y / l), (float)(p.z / l) };
}

void geogrid_init(GeoGrid *g, int level, Quaternion rotation)
{
    memset(g, 0, sizeof(*g));
    g->level = level;
    g->N = 1 << level;
    float t = (1.0f + sqrtf(5.0f)) / 2.0f;
    Vector3 raw[12] = {
        {-1,  t,  0}, { 1,  t,  0}, {-1, -t,  0}, { 1, -t,  0},
        { 0, -1,  t}, { 0,  1,  t}, { 0, -1, -t}, { 0,  1, -t},
        { t,  0, -1}, { t,  0,  1}, {-t,  0, -1}, {-t,  0,  1}
    };
    for (int i = 0; i < 12; i++) g->v[i] = Vector3RotateByQuaternion(Vector3Normalize(raw[i]), rotation);
    memcpy(g->face, ICO_FACES, sizeof(ICO_FACES));
    for (int f = 0; f < 20; f++) {
        g->center[f] = Vector3Normalize(Vector3Add(Vector3Add(g->v[g->face[f][0]], g->v[g->face[f][1]]), g->v[g->face[f][2]]));
        for (int k = 0; k < 3; k++) {
            int p = g->face[f][(k + 1) % 3], q = g->face[f][(k + 2) % 3];
            for (int h = 0; h < 20; h++) {
                if (h == f) continue;
                int hasP = -1, hasQ = -1;
                for (int m = 0; m < 3; m++) { if (g->face[h][m] == p) hasP = m; if (g->face[h][m] == q) hasQ = m; }
                if (hasP < 0 || hasQ < 0) continue;
                g->adj[f][k] = h;
                g->opp[f][k] = g->face[h][3 - hasP - hasQ];
            }
        }
    }
}

int64_t geogrid_cell_count(const GeoGrid *g) { return 10LL * g->N * g->N + 2; }

Vector3 geogrid_pos(const GeoGrid *g, int f, int i, int j)
{
    double b = (double)i / g->N, c = (double)j / g->N, a = 1.0 - b - c;
    D3 A = d3(g->v[g->face[f][0]]), B = d3(g->v[g->face[f][1]]), C = d3(g->v[g->face[f][2]]);
    /* One step past an edge: the unfolded neighbour face's lattice. With D
     * the neighbour's far corner, D = B + C - A in the unfolded plane, so
     * aA + bB + cC = (-a) D + (a + b) B + (a + c) C. */
    if (a < 0) return d3_unit(d3_comb(d3(g->v[g->opp[f][0]]), -a, B, a + b, C, a + c));
    if (b < 0) return d3_unit(d3_comb(A, a + b, d3(g->v[g->opp[f][1]]), -b, C, c + b));
    if (c < 0) return d3_unit(d3_comb(A, a + c, B, b + c, d3(g->v[g->opp[f][2]]), -c));
    return d3_unit(d3_comb(A, a, B, b, C, c));
}

/* Which local corner (0..2) of face f is lattice point (i, j), or -1. */
static int corner_of(const GeoGrid *g, int i, int j)
{
    if (i == 0 && j == 0) return 0;
    if (i == g->N && j == 0) return 1;
    if (i == 0 && j == g->N) return 2;
    return -1;
}

static int min_face_with_vertex(const GeoGrid *g, int vid)
{
    for (int f = 0; f < 20; f++)
        for (int m = 0; m < 3; m++)
            if (g->face[f][m] == vid) return f;
    return -1;
}

bool geogrid_owns(const GeoGrid *g, int f, int i, int j)
{
    int N = g->N;
    if (i < 0 || j < 0 || i + j > N) return false;
    int k = corner_of(g, i, j);
    if (k >= 0) return min_face_with_vertex(g, g->face[f][k]) == f;
    int edge = -1;                       /* local corner opposite the edge */
    if (j == 0) edge = 2;
    else if (i == 0) edge = 1;
    else if (i + j == N) edge = 0;
    if (edge < 0) return true;
    return f < g->adj[f][edge];
}

int geogrid_corners(const GeoGrid *g, GeoCell c, Vector3 out[6])
{
    int k = corner_of(g, c.i, c.j);
    if (k < 0) {
        static const int DI[6] = { 1, 0, -1, -1, 0, 1 }, DJ[6] = { 0, 1, 1, 0, -1, -1 };
        Vector3 v = geogrid_pos(g, c.f, c.i, c.j), n[6];
        for (int m = 0; m < 6; m++) n[m] = geogrid_pos(g, c.f, c.i + DI[m], c.j + DJ[m]);
        for (int m = 0; m < 6; m++) out[m] = Vector3Normalize(Vector3Add(Vector3Add(v, n[m]), n[(m + 1) % 6]));
        return 6;
    }
    /* Pentagon: one corner per face around the icosahedron vertex. */
    int vid = g->face[c.f][k];
    Vector3 V = g->v[vid], pts[5];
    int n = 0;
    for (int f = 0; f < 20 && n < 5; f++) {
        int m = -1;
        for (int q = 0; q < 3; q++) if (g->face[f][q] == vid) m = q;
        if (m < 0) continue;
        D3 P = d3(V), Q1 = d3(g->v[g->face[f][(m + 1) % 3]]), Q2 = d3(g->v[g->face[f][(m + 2) % 3]]);
        double s = 1.0 / g->N;
        Vector3 p1 = d3_unit(d3_comb(P, 1 - s, Q1, s, Q2, 0)), p2 = d3_unit(d3_comb(P, 1 - s, Q1, 0, Q2, s));
        pts[n++] = Vector3Normalize(Vector3Add(Vector3Add(V, p1), p2));
    }
    /* Order around the vertex. */
    Vector3 ref = Vector3Normalize(Vector3Subtract(pts[0], Vector3Scale(V, Vector3DotProduct(pts[0], V))));
    Vector3 ref2 = Vector3CrossProduct(V, ref);
    float ang[5];
    for (int q = 0; q < 5; q++) {
        Vector3 d = Vector3Subtract(pts[q], Vector3Scale(V, Vector3DotProduct(pts[q], V)));
        ang[q] = atan2f(Vector3DotProduct(d, ref2), Vector3DotProduct(d, ref));
    }
    for (int a = 0; a < 5; a++)
        for (int b = a + 1; b < 5; b++)
            if (ang[b] < ang[a]) { float t = ang[a]; ang[a] = ang[b]; ang[b] = t; Vector3 tv = pts[a]; pts[a] = pts[b]; pts[b] = tv; }
    for (int q = 0; q < 5; q++) out[q] = pts[q];
    return 5;
}

/* Re-express a boundary point in the coordinates of the face that owns it. */
static GeoCell canonical(const GeoGrid *g, GeoCell c)
{
    if (geogrid_owns(g, c.f, c.i, c.j)) return c;
    int N = g->N;
    /* Barycentric weights over corner ids, then read them off another face. */
    int ids[3] = { g->face[c.f][0], g->face[c.f][1], g->face[c.f][2] };
    int wts[3] = { N - c.i - c.j, c.i, c.j };
    for (int f = 0; f < 20; f++) {
        if (f == c.f) continue;
        int wi = 0, wj = 0;
        bool ok = true;
        for (int m = 0; m < 3; m++) {
            if (!wts[m]) continue;
            int at = -1;
            for (int q = 0; q < 3; q++) if (g->face[f][q] == ids[m]) at = q;
            if (at < 0) { ok = false; break; }
            if (at == 1) wi = wts[m];
            if (at == 2) wj = wts[m];
        }
        if (ok && geogrid_owns(g, f, wi, wj)) return (GeoCell){ f, wi, wj };
    }
    return c;
}

GeoCell geogrid_locate(const GeoGrid *g, Vector3 dir)
{
    Vector3 d = Vector3Normalize(dir);
    int f = 0;
    float best = -2;
    for (int q = 0; q < 20; q++) {
        float dot = Vector3DotProduct(d, g->center[q]);
        if (dot > best) { best = dot; f = q; }
    }
    /* Planar barycentric coordinates where the ray meets the face plane;
     * the lattice is linear in that plane, so they map straight to (i, j). */
    D3 A = d3(g->v[g->face[f][0]]), B = d3(g->v[g->face[f][1]]), C = d3(g->v[g->face[f][2]]), D = d3(d);
    D3 e1 = { B.x - A.x, B.y - A.y, B.z - A.z }, e2 = { C.x - A.x, C.y - A.y, C.z - A.z };
    D3 n = { e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x };
    double t = (A.x * n.x + A.y * n.y + A.z * n.z) / (D.x * n.x + D.y * n.y + D.z * n.z);
    D3 p = { D.x * t - A.x, D.y * t - A.y, D.z * t - A.z };
    double d00 = e1.x * e1.x + e1.y * e1.y + e1.z * e1.z, d01 = e1.x * e2.x + e1.y * e2.y + e1.z * e2.z;
    double d11 = e2.x * e2.x + e2.y * e2.y + e2.z * e2.z;
    double d20 = p.x * e1.x + p.y * e1.y + p.z * e1.z, d21 = p.x * e2.x + p.y * e2.y + p.z * e2.z;
    double den = d00 * d11 - d01 * d01;
    double u = (d11 * d20 - d01 * d21) / den * g->N, w = (d00 * d21 - d01 * d20) / den * g->N;

    /* Nearest of the 4 lattice points around (u, w), measured in the
     * lattice itself (basis vectors at 60 degrees), which stays exact at
     * levels where float dot products can no longer tell neighbours apart. */
    int i0 = (int)floor(u), j0 = (int)floor(w);
    GeoCell bestCell = { f, 0, 0 };
    double bestD = 1e30;
    for (int di = 0; di <= 1; di++)
        for (int dj = 0; dj <= 1; dj++) {
            int i = i0 + di, j = j0 + dj;
            if (i < 0) i = 0;
            if (j < 0) j = 0;
            if (i + j > g->N) { int over = i + j - g->N; if (i >= over) i -= over; else j -= over; }
            double du = u - i, dw = w - j;
            double dist = du * du + dw * dw + du * dw;
            if (dist < bestD) { bestD = dist; bestCell = (GeoCell){ f, i, j }; }
        }
    return canonical(g, bestCell);
}

bool geogrid_same(GeoCell a, GeoCell b) { return a.f == b.f && a.i == b.i && a.j == b.j; }
