/* dig.h - digging through a site by hand: a board of rubble hexes with the
 * day's finds buried under some of them, and only so many hours of light.
 *
 * Clearing a hex shows how many finds are still buried right beside it. Loose
 * rubble takes an hour, a slab two. No drawing here (see ui_dig.c). */
#ifndef DIG_H
#define DIG_H

#include <stdbool.h>
#include <stdint.h>
#include "player.h"

#define DIG_RADIUS 3
#define DIG_CELLS 37
#define DIG_HOURS 12
#define DIG_TOOL_HOURS 2        /* more, with hand tools along */
#define DIG_MAX_PILES 12

typedef struct DigCell {
    int8_t q, r;                /* axial, the middle is 0, 0 */
    uint8_t cost;               /* hours to clear */
    bool open;
    int16_t good;               /* what's under it, or -1 */
    uint8_t tier;
    int16_t n;
} DigCell;

typedef struct Dig {
    DigCell cells[DIG_CELLS];
    int hours, day;             /* left, and what you started with */
    int piles, found;
} Dig;

/* Buries the haul. One empty hex beside a find is already clear. */
void dig_start(Dig *d, const Inventory *haul, uint32_t seed, int hours);
/* Clears hex i. What was under it (if anything) goes into *found. False, and
 * nothing happens, if it's clear already or there isn't the time. */
bool dig_clear(Dig *d, int i, Inventory *found);
int  dig_beside(const Dig *d, int i);       /* finds still buried next to hex i */
bool dig_adjacent(const Dig *d, int a, int b);
bool dig_over(const Dig *d);                /* out of light, or nothing left */

#endif
