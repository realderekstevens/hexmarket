/* theme.h - UI palettes. Nord (https://www.nordtheme.com) is the default; the
 * others are the Blue / Green / Black colour modes of buckbreaker.com. The
 * NORD0..NORD15 names stay as colour roles, read from the palette in use:
 *   0 panel, 1 raised panel, 2 selected, 3 rule/edge,
 *   4..6 text (body .. headings), 7..10 accents (8 = main accent, 10 = muted),
 *   11 red/dear, 12 orange, 13 yellow/gold, 14 green/cheap, 15 purple. */
#ifndef THEME_H
#define THEME_H

#include "raylib.h"

typedef enum { PALETTE_NORD, PALETTE_BLUE, PALETTE_GREEN, PALETTE_BLACK, PALETTE_COUNT } PaletteId;

typedef struct Theme {
    Color c[16];
    Color space;      /* behind the globe and the title screens */
} Theme;

extern Theme theme;

void theme_set(int palette);           /* out-of-range ids fall back to Nord */
int theme_current(void);
const char *theme_name(int palette);

#define NORD0  (theme.c[0])
#define NORD1  (theme.c[1])
#define NORD2  (theme.c[2])
#define NORD3  (theme.c[3])
#define NORD4  (theme.c[4])
#define NORD5  (theme.c[5])
#define NORD6  (theme.c[6])
#define NORD7  (theme.c[7])
#define NORD8  (theme.c[8])
#define NORD9  (theme.c[9])
#define NORD10 (theme.c[10])
#define NORD11 (theme.c[11])
#define NORD12 (theme.c[12])
#define NORD13 (theme.c[13])
#define NORD14 (theme.c[14])
#define NORD15 (theme.c[15])

#define THEME_SPACE        (theme.space)
/* Panel fill at ~88% so the globe glows through faintly. */
#define THEME_PANEL        ((Color){ NORD0.r, NORD0.g, NORD0.b, 225 })
#define THEME_PANEL_RAISED ((Color){ NORD1.r, NORD1.g, NORD1.b, 235 })
#define THEME_PANEL_EDGE   NORD3

/* Reference resolution the UI is designed at; it scales from here. */
#define UI_REF_WIDTH  1920.0f
#define UI_REF_HEIGHT 1080.0f

#endif
