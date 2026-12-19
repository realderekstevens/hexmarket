/* The house: a narrow Florentine house near the Mercato Vecchio, c.1400.
 * Ground floor: the bottega open to the street under a stone arch, with the
 * storeroom (magazzino) behind. Upper floor: the sala with its hearth, and the
 * scrittoio at the back where the ledger and the strongbox are kept. */
#include "house.h"
#include <stdlib.h>
#include <string.h>

#define W   6.4f    /* inside width */
#define D   12.0f   /* inside depth */
#define T   0.4f    /* wall thickness */
#define F1  4.0f    /* underside of the upper floor */
#define F2  4.3f    /* upper floor level */
#define TOP 7.6f    /* upper ceiling */
#define PART1 7.5f  /* ground floor partition (front face) */
#define PART2 8.2f  /* upper floor partition (front face) */

/* The stair climbs along the left wall towards the back. */
#define STAIR_W  1.1f
#define STAIR_Z0 2.4f
#define STEPS    17
#define TREAD    0.28f
#define STAIR_Z1 (STAIR_Z0 + STEPS * TREAD)

static void add(House *h, float x0, float y0, float z0, float x1, float y1, float z1, int mat, bool solid)
{
    if (h->count == h->cap) {
        h->cap = h->cap ? h->cap * 2 : 256;
        h->boxes = realloc(h->boxes, sizeof(HouseBox) * h->cap);
    }
    h->boxes[h->count++] = (HouseBox){ { x0, y0, z0 }, { x1, y1, z1 }, mat, solid };
}

#define BOX(...)  add(h, __VA_ARGS__, true)
#define DECO(...) add(h, __VA_ARGS__, false)

typedef struct Hole { float u0, u1, v0, v1; } Hole;

/* A wall in a plane with rectangular holes, split into boxes. alongX: the wall
 * runs along x (u = x) at depth c0..c1 in z; otherwise along z (u = z) at
 * c0..c1 in x. v is height. */
static void wall(House *h, bool alongX, float u0, float u1, float v0, float v1, float c0, float c1,
                 const Hole *holes, int n, int mat)
{
    float us[2 + 2 * 8], vs[2 + 2 * 8];
    int nu = 0, nv = 0;
    us[nu++] = u0; us[nu++] = u1; vs[nv++] = v0; vs[nv++] = v1;
    for (int i = 0; i < n; i++) {
        us[nu++] = holes[i].u0; us[nu++] = holes[i].u1;
        vs[nv++] = holes[i].v0; vs[nv++] = holes[i].v1;
    }
    /* sort and dedupe */
    for (int i = 1; i < nu; i++) for (int j = i; j > 0 && us[j] < us[j - 1]; j--) { float t = us[j]; us[j] = us[j - 1]; us[j - 1] = t; }
    for (int i = 1; i < nv; i++) for (int j = i; j > 0 && vs[j] < vs[j - 1]; j--) { float t = vs[j]; vs[j] = vs[j - 1]; vs[j - 1] = t; }
    for (int j = 0; j + 1 < nv; j++) {
        float va = vs[j], vb = vs[j + 1];
        if (vb - va < 1e-4f) continue;
        float runStart = 0; bool inRun = false;
        for (int i = 0; i + 1 < nu; i++) {
            float ua = us[i], ub = us[i + 1];
            if (ub - ua < 1e-4f) continue;
            float mu = (ua + ub) / 2, mv = (va + vb) / 2;
            bool hole = false;
            for (int k = 0; k < n; k++)
                if (mu > holes[k].u0 && mu < holes[k].u1 && mv > holes[k].v0 && mv < holes[k].v1) hole = true;
            if (!hole && !inRun) { runStart = ua; inRun = true; }
            if (hole && inRun) {
                if (alongX) BOX(runStart, va, c0, ua, vb, c1, mat);
                else        BOX(c0, va, runStart, c1, vb, ua, mat);
                inRun = false;
            }
        }
        if (inRun) {
            if (alongX) BOX(runStart, va, c0, u1, vb, c1, mat);
            else        BOX(c0, va, runStart, c1, vb, u1, mat);
        }
    }
}

/* Open shelving against a wall: two uprights and boards. Along z at x0..x1
 * (depth) from z0 to z1, or along x when alongX. */
static void slot(House *h, float x, float y, float z, float yaw, float clear, SlotArea area)
{
    if (h->slotCount < HOUSE_MAX_SLOTS) h->slots[h->slotCount++] = (HouseSlot){ { x, y, z }, yaw, clear, area };
}

#define FACE_PX  1.5707963f    /* front towards +x */
#define FACE_NX -1.5707963f
#define FACE_NZ  3.1415927f

/* With yaw set, every board gets slots about every 0.45 m, facing yaw. */
static void shelves_slots(House *h, bool alongX, float a0, float a1, float d0, float d1, float y0, float height,
                          int boards, float yaw, int area)
{
    float t = 0.05f;
    for (int s = 0; s < 2; s++) {
        float p = s ? a1 - t : a0;
        if (alongX) BOX(p, y0, d0, p + t, y0 + height, d1, MAT_WOOD);
        else        BOX(d0, y0, p, d1, y0 + height, p + t, MAT_WOOD);
    }
    for (int b = 0; b < boards; b++) {
        float y = y0 + 0.3f + b * (height - 0.35f) / (boards - 1);
        if (alongX) BOX(a0, y, d0, a1, y + 0.04f, d1, MAT_WOOD);
        else        BOX(d0, y, a0, d1, y + 0.04f, a1, MAT_WOOD);
        if (area < 0) continue;
        float gap = (height - 0.35f) / (boards - 1) - 0.04f;
        float clear = b == boards - 1 ? 0.5f : gap;
        int n = (int)((a1 - a0 - 0.1f) / 0.45f);
        float step = (a1 - a0) / n;
        for (int i = 0; i < n; i++) {
            float a = a0 + step * (i + 0.5f), d = (d0 + d1) / 2;
            if (alongX) slot(h, a, y + 0.04f, d, yaw, clear, area);
            else        slot(h, d, y + 0.04f, a, yaw, clear, area);
        }
    }
}

static void shelves(House *h, bool alongX, float a0, float a1, float d0, float d1, float y0, float height, int boards)
{
    shelves_slots(h, alongX, a0, a1, d0, d1, y0, height, boards, 0, -1);
}

static void table(House *h, float x0, float z0, float x1, float z1, float y0, float top)
{
    float l = 0.07f;
    BOX(x0, y0 + top - 0.06f, z0, x1, y0 + top, z1, MAT_WOOD);
    BOX(x0 + 0.05f, y0, z0 + 0.05f, x0 + 0.05f + l, y0 + top - 0.06f, z0 + 0.05f + l, MAT_BEAM);
    BOX(x1 - 0.05f - l, y0, z0 + 0.05f, x1 - 0.05f, y0 + top - 0.06f, z0 + 0.05f + l, MAT_BEAM);
    BOX(x0 + 0.05f, y0, z1 - 0.05f - l, x0 + 0.05f + l, y0 + top - 0.06f, z1 - 0.05f, MAT_BEAM);
    BOX(x1 - 0.05f - l, y0, z1 - 0.05f - l, x1 - 0.05f, y0 + top - 0.06f, z1 - 0.05f, MAT_BEAM);
}

/* A candle on a surface at (x, y, z); returns the flame position. */
static Vector3 candle(House *h, float x, float y, float z, float height)
{
    DECO(x - 0.05f, y, z - 0.05f, x + 0.05f, y + 0.02f, z + 0.05f, MAT_IRON);   /* drip tray */
    DECO(x - 0.025f, y + 0.02f, z - 0.025f, x + 0.025f, y + 0.02f + height, z + 0.025f, MAT_WAX);
    return (Vector3){ x, y + 0.02f + height + 0.035f, z };
}

static void light(House *h, Vector3 pos, Vector3 color, float radius, Vector3 min, Vector3 max, float flicker, bool flame)
{
    if (h->lightCount >= HOUSE_MAX_LIGHTS) return;
    h->lights[h->lightCount++] = (HouseLight){ pos, color, min, max, radius, flicker, flame };
}

void house_build(House *h)
{
    memset(h, 0, sizeof *h);
    h->floor2 = F2;

    /* ---- shell */
    BOX(-T, -0.3f, -T, W + T, 0, D + T, MAT_COTTO);                     /* ground floor */
    BOX(-T, TOP, -T, W + T, TOP + 0.3f, D + T, MAT_WOOD);               /* upper ceiling */
    BOX(-T, 0, -T, 0, TOP, D + T, MAT_PLASTER);                         /* left wall */
    BOX(W, 0, -T, W + T, TOP, D + T, MAT_PLASTER);                      /* right wall */
    Hole front[] = { { 1.6f, 5.2f, 0, 3.0f }, { 1.4f, 2.4f, 5.2f, 6.8f }, { 4.0f, 5.0f, 5.2f, 6.8f } };
    wall(h, true, -T, W + T, 0, TOP, -T, 0, front, 3, MAT_PLASTER);
    Hole back[] = { { 2.8f, 3.8f, 2.2f, 3.2f }, { 3.0f, 4.2f, 5.4f, 6.8f } };
    wall(h, true, -T, W + T, 0, TOP, D, D + T, back, 2, MAT_PLASTER);

    /* upper floor, with the stairwell left open */
    BOX(STAIR_W, F1, 0, W, F2, D, MAT_WOOD);
    BOX(0, F1, 0, STAIR_W, F2, 2.2f, MAT_WOOD);
    BOX(0, F1, STAIR_Z1, STAIR_W, F2, D, MAT_WOOD);

    /* partitions */
    Hole door1[] = { { 3.8f, 4.9f, 0, 2.3f } };
    wall(h, true, 0, W, 0, F1, PART1, PART1 + 0.2f, door1, 1, MAT_PLASTER);
    Hole door2[] = { { 4.4f, 5.4f, F2, 6.6f } };
    wall(h, true, 0, W, F2, TOP, PART2, PART2 + 0.15f, door2, 1, MAT_PLASTER);
    BOX(3.7f, 2.3f, PART1 - 0.04f, 5.0f, 2.45f, PART1 + 0.24f, MAT_STONE);   /* door lintels */
    BOX(4.3f, 6.6f, PART2 - 0.04f, 5.5f, 6.72f, PART2 + 0.19f, MAT_STONE);

    /* the stone arch onto the street, the window frames and sills */
    BOX(1.42f, 0, -0.48f, 1.6f, 3.0f, 0.04f, MAT_STONE);
    BOX(5.2f, 0, -0.48f, 5.38f, 3.0f, 0.04f, MAT_STONE);
    BOX(1.42f, 3.0f, -0.48f, 5.38f, 3.3f, 0.04f, MAT_STONE);
    BOX(1.6f, -0.02f, -0.46f, 5.2f, 0.02f, 0.02f, MAT_STONE);                 /* threshold */
    add(h, 1.6f, 0, -0.75f, 5.2f, 3.0f, -0.55f, MAT_NONE, true);             /* you stay home */
    float wins[][4] = { { 1.4f, 2.4f, 5.2f, -1 }, { 4.0f, 5.0f, 5.2f, -1 } };
    for (int i = 0; i < 2; i++) {
        BOX(wins[i][0] - 0.06f, wins[i][2] - 0.08f, -0.46f, wins[i][1] + 0.06f, wins[i][2], 0.08f, MAT_STONE);
        BOX(wins[i][0] - 0.06f, 6.8f, -0.46f, wins[i][1] + 0.06f, 6.9f, 0.04f, MAT_STONE);
    }
    BOX(2.74f, 2.12f, D - 0.08f, 3.86f, 2.2f, D + T, MAT_STONE);
    BOX(2.94f, 5.32f, D - 0.08f, 4.26f, 5.4f, D + T, MAT_STONE);
    /* iron bars on the storeroom window */
    for (int i = 1; i < 4; i++) DECO(2.8f + i * 0.25f - 0.012f, 2.2f, D + 0.15f, 2.8f + i * 0.25f + 0.012f, 3.2f, D + 0.18f, MAT_IRON);

    /* ceiling beams; under the upper floor they stop at the stairwell */
    for (float z = 0.55f; z < D; z += 0.9f) {
        bool well = z > 2.2f && z < STAIR_Z1;
        DECO(well ? STAIR_W : 0, F1 - 0.26f, z - 0.11f, W, F1, z + 0.11f, MAT_BEAM);
        DECO(0, TOP - 0.24f, z - 0.11f, W, TOP, z + 0.11f, MAT_BEAM);
    }
    DECO(STAIR_W - 0.05f, F1 - 0.3f, 2.2f, STAIR_W + 0.1f, F1, STAIR_Z1, MAT_BEAM);   /* trimmer */

    /* ---- the stair */
    float rise = F2 / STEPS;
    for (int i = 0; i < STEPS; i++) {
        float z0 = STAIR_Z0 + i * TREAD, top = (i + 1) * rise;
        BOX(0, 0, z0, STAIR_W, top, z0 + TREAD, MAT_WOOD);
        BOX(STAIR_W, top - 0.04f, z0, STAIR_W + 0.06f, top + 0.92f, z0 + TREAD, MAT_BEAM);   /* balustrade */
    }
    BOX(STAIR_W, 0, STAIR_Z0 - 0.08f, STAIR_W + 0.08f, 1.0f, STAIR_Z0, MAT_BEAM);           /* newel post */
    /* the railing round the stairwell upstairs */
    BOX(STAIR_W, F2, 2.2f, STAIR_W + 0.06f, F2 + 0.95f, STAIR_Z1 - 0.3f, MAT_BEAM);
    BOX(0, F2, 2.2f, STAIR_W, F2 + 0.95f, 2.26f, MAT_BEAM);

    /* ---- the bottega */
    BOX(2.2f, 0, 5.4f, 5.6f, 1.0f, 6.1f, MAT_WOOD);                          /* counter */
    BOX(2.15f, 1.0f, 5.34f, 5.65f, 1.06f, 6.16f, MAT_STONE);
    shelves_slots(h, false, 0.8f, 2.8f, W - 0.45f, W, 0, 2.4f, 4, FACE_NX, AREA_SHOP);   /* along the right wall */
    shelves_slots(h, false, 3.2f, 5.2f, W - 0.45f, W, 0, 2.4f, 4, FACE_NX, AREA_SHOP);
    shelves_slots(h, true, 1.4f, 3.6f, PART1 - 0.42f, PART1, 0, 2.2f, 4, FACE_NZ, AREA_SHOP);   /* behind the counter */
    shelves_slots(h, true, 5.1f, 6.3f, PART1 - 0.42f, PART1, 0, 2.2f, 4, FACE_NZ, AREA_SHOP);
    table(h, 2.6f, 2.8f, 4.1f, 3.8f, 0, 0.86f);
    Vector3 counterFlame = candle(h, 5.1f, 1.06f, 5.85f, 0.16f);
    for (int i = 0; i < 5; i++) slot(h, 2.55f + i * 0.45f, 1.06f, 5.75f, FACE_NZ, 0.6f, AREA_COUNTER);
    for (int i = 0; i < 6; i++) slot(h, 2.95f + (i % 3) * 0.4f, 0.86f, 3.05f + (i / 3) * 0.5f, FACE_NZ, 0.6f, AREA_SHOP);   /* the table */

    /* ---- the storeroom */
    BOX(0.25f, 0, 8.6f, 1.05f, 0.7f, 9.4f, MAT_WOOD);
    BOX(0.25f, 0, 9.5f, 1.05f, 0.7f, 10.3f, MAT_WOOD);
    BOX(0.35f, 0.7f, 8.8f, 0.95f, 1.2f, 9.3f, MAT_WOOD);
    BOX(4.9f, 0, 10.6f, 6.2f, 0.85f, 11.8f, MAT_WOOD);
    shelves_slots(h, false, 8.0f, 10.0f, W - 0.5f, W, 0, 2.6f, 5, FACE_NX, AREA_STORE);
    for (int i = 0; i < 6; i++) slot(h, 1.55f + i * 0.5f, 0, D - 0.35f, FACE_NZ, 1.0f, AREA_STORE);   /* along the back wall */
    for (int i = 0; i < 3; i++) slot(h, 1.55f + i * 0.5f, 0, PART1 + 0.55f, 0, 1.0f, AREA_STORE);    /* and the front */
    slot(h, 0.65f, 0.7f, 9.9f, FACE_PX, 0.6f, AREA_STORE);      /* on the crates */
    slot(h, 0.65f, 1.2f, 9.05f, FACE_PX, 0.6f, AREA_STORE);
    slot(h, 5.25f, 0.85f, 11.2f, FACE_NX, 0.6f, AREA_STORE);
    slot(h, 5.85f, 0.85f, 11.2f, FACE_NX, 0.6f, AREA_STORE);
    DECO(0, 2.0f, 9.96f, 0.16f, 2.04f, 10.04f, MAT_IRON);                     /* sconce */
    Vector3 storeFlame = candle(h, 0.12f, 2.04f, 10.0f, 0.14f);

    /* ---- the sala upstairs */
    BOX(5.65f, F2, 3.6f, W, F2 + 0.12f, 5.6f, MAT_STONE);                     /* hearth */
    BOX(5.6f, F2, 3.6f, W, 5.6f, 3.76f, MAT_STONE);
    BOX(5.6f, F2, 5.44f, W, 5.6f, 5.6f, MAT_STONE);
    BOX(5.45f, 5.6f, 3.5f, W, 5.85f, 5.7f, MAT_STONE);                        /* hood */
    BOX(5.8f, 5.85f, 3.7f, W, TOP, 5.5f, MAT_PLASTER);
    DECO(5.85f, F2 + 0.12f, 4.2f, 6.25f, F2 + 0.22f, 5.0f, MAT_BEAM);         /* logs */
    BOX(3.4f, F2, 0.2f, 5.4f, F2 + 0.5f, 2.2f, MAT_WOOD);                     /* bed */
    BOX(3.4f, F2 + 0.5f, 0.25f, 5.35f, F2 + 0.68f, 2.15f, MAT_FACADE);
    BOX(3.4f, F2, 0.15f, 5.4f, F2 + 1.3f, 0.25f, MAT_WOOD);                   /* headboard */
    BOX(3.6f, F2, 2.3f, 5.2f, F2 + 0.55f, 2.8f, MAT_WOOD);                    /* cassone */
    table(h, 2.0f, 4.5f, 3.4f, 5.4f, F2, 0.8f);
    BOX(2.0f, F2, 5.65f, 3.4f, F2 + 0.45f, 5.95f, MAT_WOOD);                  /* bench */

    /* ---- the scrittoio */
    table(h, 2.6f, 11.1f, 4.6f, 11.9f, F2, 0.78f);
    DECO(3.2f, F2 + 0.78f, 11.3f, 3.75f, F2 + 0.84f, 11.68f, MAT_BEAM);       /* the ledger */
    BOX(3.3f, F2, 10.4f, 3.8f, F2 + 0.46f, 10.9f, MAT_WOOD);                  /* stool */
    BOX(0.3f, F2, 10.8f, 1.3f, F2 + 0.55f, 11.6f, MAT_WOOD);                  /* strongbox */
    h->strongbox = (BoundingBox){ { 0.3f, F2, 10.8f }, { 1.3f, F2 + 0.6f, 11.6f } };
    h->ledger = (BoundingBox){ { 3.2f, F2 + 0.7f, 11.3f }, { 3.75f, F2 + 0.9f, 11.68f } };
    for (int i = 0; i < 3; i++)
        DECO(0.28f + i * 0.45f, F2, 10.78f, 0.34f + i * 0.45f, F2 + 0.57f, 11.62f, MAT_IRON);
    shelves(h, false, 8.8f, 10.4f, 0, 0.35f, F2, 2.2f, 4);
    Vector3 deskFlame = candle(h, 2.95f, F2 + 0.78f, 11.7f, 0.14f);

    /* ---- outside: the street and the house across it, the courtyard behind */
    BOX(-14, -0.3f, -4.4f, 20, 0, -T, MAT_STONE);
    BOX(-14, 0, -4.8f, 20, 14, -4.4f, MAT_FACADE);
    for (int i = -3; i < 6; i++) {          /* windows and doors across the street */
        float x = i * 3.4f + 0.6f;
        DECO(x, 4.8f, -4.42f, x + 1.0f, 6.4f, -4.38f, MAT_BEAM);
        DECO(x, 8.4f, -4.42f, x + 1.0f, 9.8f, -4.38f, MAT_BEAM);
        if (i % 2) DECO(x - 0.4f, 0, -4.42f, x + 1.4f, 2.8f, -4.36f, MAT_BEAM);
        DECO(x - 0.1f, 4.7f, -4.44f, x + 1.1f, 4.8f, -4.3f, MAT_STONE);
    }
    BOX(-T, -0.3f, D + T, W + T, 0, 16, MAT_COTTO);
    BOX(-4, 0, 16, 10, 10, 16.4f, MAT_FACADE);

    /* ---- lights, each kept to its room */
    /* bounds sit inside the walls and floors, never on a face, or the face
     * would flicker in and out of the light */
    Vector3 shop0 = { -0.2f, -0.5f, -1.0f }, shop1 = { W + 0.2f, F1 + 0.1f, PART1 + 0.1f };
    Vector3 store0 = { -0.2f, -0.5f, PART1 + 0.1f }, store1 = { W + 0.2f, F1 + 0.1f, D + 0.5f };
    Vector3 sala0 = { -0.2f, F1 + 0.15f, -1.0f }, sala1 = { W + 0.2f, TOP + 0.1f, PART2 + 0.07f };
    Vector3 desk0 = { -0.2f, F1 + 0.15f, PART2 + 0.07f }, desk1 = { W + 0.2f, TOP + 0.1f, D + 0.5f };
    light(h, (Vector3){ 3.4f, 2.4f, 0.2f }, (Vector3){ 6.0f, 5.5f, 4.7f }, 11, shop0, shop1, 0, false);   /* the open arch */
    light(h, (Vector3){ 3.4f, 0.6f, 1.4f }, (Vector3){ 1.0f, 0.92f, 0.8f }, 6, shop0, shop1, 0, false);
    light(h, counterFlame, (Vector3){ 1.7f, 0.9f, 0.42f }, 5, shop0, shop1, 1, true);
    light(h, (Vector3){ 3.3f, 2.7f, D - 0.3f }, (Vector3){ 0.9f, 0.95f, 1.1f }, 7, store0, store1, 0, false);
    light(h, storeFlame, (Vector3){ 1.4f, 0.74f, 0.34f }, 4.5f, store0, store1, 1, true);
    light(h, (Vector3){ 1.9f, 6.0f, 0.35f }, (Vector3){ 2.6f, 2.45f, 2.2f }, 8, sala0, sala1, 0, false);
    light(h, (Vector3){ 4.5f, 6.0f, 0.35f }, (Vector3){ 2.6f, 2.45f, 2.2f }, 8, sala0, sala1, 0, false);
    light(h, (Vector3){ 6.0f, F2 + 0.45f, 4.6f }, (Vector3){ 3.2f, 1.35f, 0.45f }, 6.5f, sala0, sala1, 1, false);   /* hearth */
    light(h, (Vector3){ 3.6f, 6.1f, D - 0.3f }, (Vector3){ 1.5f, 1.5f, 1.65f }, 7, desk0, desk1, 0, false);
    light(h, deskFlame, (Vector3){ 1.6f, 0.85f, 0.4f }, 4.5f, desk0, desk1, 1, true);

    h->spawn = (Vector3){ 4.3f, 0, 6.6f };
    h->spawnYaw = 3.14159f;   /* looking out at the street */
}

void house_free(House *h)
{
    free(h->boxes);
    memset(h, 0, sizeof *h);
}

const char *house_room(const House *h, Vector3 p)
{
    if (p.x < STAIR_W && p.z > STAIR_Z0 && p.z < STAIR_Z1 && p.y > 0.2f && p.y < F2 - 0.2f) return "The stair";
    if (p.y < F1 - 0.5f) return p.z < PART1 ? "The bottega" : "The storeroom";
    return p.z < PART2 ? "The sala" : "The scrittoio";
}
