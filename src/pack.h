/* pack.h - where the goods go: a grid per vehicle, and goods with a shape.
 *
 * The inventory says what you carry; the pack says how it's stowed. After any
 * change pack_sync brings the two back together: new goods top up stacks,
 * then take free room, and only if that fails is everything repacked. */
#ifndef PACK_H
#define PACK_H

#include <stdbool.h>
#include <stdint.h>
#include "goods.h"

#define PACK_MAX_BINS 6
#define PACK_MAX_ITEMS 1400
#define PACK_MAX_W 24
#define PACK_MAX_H 14

typedef struct PackItem {
    int16_t good, n;        /* n units in one stack */
    int8_t tier, bin, x, y;
    bool turned;            /* a quarter turn */
} PackItem;

typedef struct Pack {
    int binCount;
    struct { int8_t w, h; } bins[PACK_MAX_BINS];
    int count;
    PackItem items[PACK_MAX_ITEMS];
} Pack;

/* Cells a good takes up and how many share them. False for goods that take
 * no room (money, animals and vehicles). */
bool pack_shape(int good, int *w, int *h, int *stack);
void pack_item_size(const PackItem *it, int *w, int *h);     /* as it lies */

/* Stow exactly what the inventory holds. False if it can't all go in; the
 * pack is then left as it was. */
bool pack_sync(Pack *p, const Inventory *inv);
/* Could it be stowed? */
bool pack_would_hold(const Pack *p, const Inventory *inv);

/* The stack covering a cell, or -1. */
int  pack_at(const Pack *p, int bin, int x, int y);
/* Room for item i there, lying that way? Ignores itself. */
bool pack_free(const Pack *p, int i, int bin, int x, int y, bool turned);
/* Moves stack i, or tops up the stack of the same thing that lies there. */
bool pack_move(Pack *p, int i, int bin, int x, int y, bool turned);
/* Everything from scratch, biggest first. */
bool pack_tidy(Pack *p);
int  pack_cells(const Pack *p, int *used);      /* total cells, and how many are taken */

#endif
