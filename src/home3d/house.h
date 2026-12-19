/* Merchant Dude Tycoon: the house on the Mercato Vecchio, built from boxes.
 * Everything here is in metres: x across the house (0 = the stair wall),
 * y up (0 = the shop floor), z back from the street (0 = the shop front). */
#pragma once
#include "raylib.h"
#include <stdbool.h>

typedef enum HouseMat {
    MAT_PLASTER,   /* lime plaster walls */
    MAT_COTTO,     /* terracotta floor tiles */
    MAT_WOOD,      /* planks, furniture */
    MAT_BEAM,      /* dark oak beams */
    MAT_STONE,     /* pietra serena: frames, counter top, hearth */
    MAT_IRON,      /* straps, sconces */
    MAT_WAX,       /* candles */
    MAT_FACADE,    /* ochre plaster across the street */
    MAT_COUNT,
    MAT_NONE = -1  /* invisible: blocks walking only */
} HouseMat;

typedef struct HouseBox {
    Vector3 min, max;
    int mat;
    bool solid;    /* blocks the player and can be stood on */
} HouseBox;

/* A light that only reaches the room it is in (min..max): with no shadow
 * maps this keeps candles from shining through floors and walls. */
typedef struct HouseLight {
    Vector3 pos, color, min, max;
    float radius;
    float flicker;  /* 0 steady daylight, 1 a candle */
    bool flame;     /* draw a flame at pos */
} HouseLight;

#define HOUSE_MAX_LIGHTS 16
#define HOUSE_MAX_SLOTS 160

/* Where a lot of goods can stand: shelf boards, the counter, the shop table,
 * the storeroom floor. Customers only see what is in the shop. */
typedef enum SlotArea { AREA_SHOP, AREA_COUNTER, AREA_STORE } SlotArea;

typedef struct HouseSlot {
    Vector3 pos;     /* centre of the surface the lot stands on */
    float yaw;       /* the lot's front faces this way (radians about y; 0 = +z) */
    float clear;     /* headroom above the surface */
    SlotArea area;
} HouseSlot;

typedef struct House {
    HouseBox *boxes;
    int count, cap;
    HouseLight lights[HOUSE_MAX_LIGHTS];
    int lightCount;
    HouseSlot slots[HOUSE_MAX_SLOTS];
    int slotCount;
    BoundingBox strongbox, ledger;   /* things you can use */
    Vector3 spawn;
    float spawnYaw;
    float floor2;      /* upper floor level */
} House;

void house_build(House *h);
void house_free(House *h);
/* The name of the room at a point, for the HUD. */
const char *house_room(const House *h, Vector3 p);
