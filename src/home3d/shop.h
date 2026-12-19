/* Merchant Dude Tycoon: lots of goods standing in the house, and the one you
 * are carrying. */
#pragma once
#include "raylib.h"
#include "house.h"
#include <stdbool.h>

typedef struct Lot {
    int good;     /* index into WARES */
    int cls;      /* CLASS_FINE, CLASS_GOOD, CLASS_COMMON */
    int qty;      /* in the good's unit */
    int slot;     /* index into house->slots, or -1 while carried */
} Lot;

#define SHOP_MAX_LOTS 160

typedef struct Shop {
    Lot lots[SHOP_MAX_LOTS];
    int count;
    int carried;              /* lot in your hands, or -1 */
    int lookLot, lookSlot;    /* what the crosshair is on this frame, or -1 */
    int slotLot[HOUSE_MAX_SLOTS];   /* lot standing on each slot, or -1 */
} Shop;

/* What the scene shader needs to draw a lot. */
typedef struct ShopGfx {
    Shader shader;
    int locTexScale;
} ShopGfx;

void shop_init(Shop *s, const House *h);   /* the opening stock */
void shop_gfx_load(void);
void shop_gfx_unload(void);

/* Aims along the ray (reach in metres, house surfaces block it). Sets lookLot
 * or, while carrying, lookSlot. Returns the distance to the nearest thing hit. */
void shop_aim(Shop *s, const House *h, Ray ray, float reach);
/* Takes up what you look at, or sets down what you carry. True if it did. */
bool shop_use(Shop *s);

void shop_draw(const Shop *s, const House *h, ShopGfx gfx);
/* Draws the carried lot and your hands in front of the camera. */
void shop_draw_held(const Shop *s, Camera3D cam, ShopGfx gfx, float bob);
/* A faint box where the carried lot would go. */
void shop_draw_target(const Shop *s, const House *h);

/* Value of a lot at the counter, in denari. */
long shop_lot_value(const Lot *l);
const char *shop_container_name(int container);

/* Nearest hit of the ray on the house itself (blocks sight), or reach. */
float house_ray(const House *h, Ray ray, float reach);
