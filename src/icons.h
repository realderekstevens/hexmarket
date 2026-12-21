/* icons.h - goods icons and the goods tile used by the trading screen.
 *
 * Icons live in one atlas: a cell of ICON_CELL px per good, ICON_COLUMNS per
 * row, in GoodId order. If assets/goods.png exists it is used as is (that is
 * where the real art goes); otherwise a placeholder atlas is generated at
 * startup: a tile coloured by the good's category with its initials. */
#ifndef ICONS_H
#define ICONS_H

#include <stdbool.h>
#include "ui_internal.h"

#define ICON_CELL    128
#define ICON_COLUMNS 8

void icons_init(void);      /* after the window and fonts exist */
void icons_shutdown(void);

const UiImage *icon_image(int good);
/* Bulky goods (pack animals, timber) take a 2x2 tile; everything else 1x1. */
int icon_tile_cells(int good);

/* A goods tile: the icon with a count badge in the corner. cell is the size
 * of a 1x1 tile in layout units (a 2x2 tile also spans one gap). state tints
 * the frame: 0 normal, 1 hovered, 2 selected, 3 refused. count <= 0 hides the
 * badge. */
enum { TILE_NORMAL, TILE_HOVER, TILE_SELECTED, TILE_REFUSED };
void ui_good_tile(Clay_ElementId id, int good, int count, float cell, float gap, int state);
/* Same, framed in the tier's colour (TIER_COMMON: plain). */
void ui_good_tile_tier(Clay_ElementId id, int good, int tier, int count, float cell, float gap, int state);
Color tier_color(int tier);

#endif
