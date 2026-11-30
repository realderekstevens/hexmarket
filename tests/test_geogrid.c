/* test_geogrid.c - the implicit grid covers the sphere exactly once. */
#include "geogrid.h"
#include "raymath.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { long long x, y, z; } Key;
static int key_cmp(const void *a, const void *b)
{
    const Key *p = a, *q = b;
    if (p->x != q->x) return p->x < q->x ? -1 : 1;
    if (p->y != q->y) return p->y < q->y ? -1 : 1;
    if (p->z != q->z) return p->z < q->z ? -1 : 1;
    return 0;
}

int main(void)
{
    Quaternion rot = { -0.277617f, -0.425228f, 0.684979f, 0.522412f };
    for (int level = 1; level <= 5; level++) {
        GeoGrid g;
        geogrid_init(&g, level, rot);
        int N = g.N;
        long long cells = 0, pentagons = 0, corners = 0;
        Key *keys = malloc(sizeof(Key) * (size_t)(geogrid_cell_count(&g) * 6));
        for (int f = 0; f < 20; f++)
            for (int i = 0; i <= N; i++)
                for (int j = 0; i + j <= N; j++) {
                    if (!geogrid_owns(&g, f, i, j)) continue;
                    cells++;
                    Vector3 c[6];
                    int n = geogrid_corners(&g, (GeoCell){ f, i, j }, c);
                    if (n == 5) pentagons++;
                    for (int k = 0; k < n; k++)
                        keys[corners++] = (Key){ llroundf(c[k].x * 2e5f), llroundf(c[k].y * 2e5f), llroundf(c[k].z * 2e5f) };
                    GeoCell back = geogrid_locate(&g, geogrid_pos(&g, f, i, j));
                    CHECK(geogrid_same(back, (GeoCell){ f, i, j }), "L%d locate (%d,%d,%d) -> (%d,%d,%d)", level, f, i, j, back.f, back.i, back.j);
                }
        CHECK(cells == geogrid_cell_count(&g), "L%d cells %lld vs %lld", level, cells, (long long)geogrid_cell_count(&g));
        CHECK(pentagons == 12, "L%d pentagons %lld", level, pentagons);
        /* Every outline corner is shared by exactly 3 tiles: no gaps or
         * overlaps. Corners match within a few millionths (float rounding). */
        qsort(keys, corners, sizeof(Key), key_cmp);
        char *used = calloc(corners, 1);
        long long unique = 0, bad = 0;
        for (long long a = 0; a < corners; a++) {
            if (used[a]) continue;
            int count = 0;
            for (long long b = a; b < corners && keys[b].x - keys[a].x <= 2; b++) {
                if (used[b] || llabs(keys[b].y - keys[a].y) > 2 || llabs(keys[b].z - keys[a].z) > 2) continue;
                used[b] = 1;
                count++;
            }
            unique++;
            if (count != 3) bad++;
        }
        free(used);
        CHECK(unique == 20LL * N * N && bad == 0, "L%d corners: %lld unique (want %lld), %lld not shared by 3", level, unique, 20LL * N * N, bad);
        free(keys);
    }
    /* Big levels: counts and spot checks of locate. */
    for (int level = 10; level <= 12; level++) {
        GeoGrid g;
        geogrid_init(&g, level, rot);
        unsigned s = 1;
        int miss = 0;
        for (int k = 0; k < 20000; k++) {
            s = s * 1664525u + 1013904223u; int f = s % 20;
            s = s * 1664525u + 1013904223u; int i = s % (g.N + 1);
            s = s * 1664525u + 1013904223u; int j = s % (g.N + 1 - i);
            if (!geogrid_owns(&g, f, i, j)) continue;
            if (!geogrid_same(geogrid_locate(&g, geogrid_pos(&g, f, i, j)), (GeoCell){ f, i, j })) miss++;
        }
        CHECK(miss == 0, "L%d locate misses %d", level, miss);
        printf("  level %d: %lld tiles\n", level, (long long)geogrid_cell_count(&g));
    }
    printf(failures ? "%d check(s) failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
