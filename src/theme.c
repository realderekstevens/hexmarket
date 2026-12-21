/* theme.c - the palettes behind theme.h's colour roles. */
#include "theme.h"

#define HEX(v) { (unsigned char)((v) >> 16), (unsigned char)((v) >> 8), (unsigned char)(v), 255 }

static const struct { const char *name; unsigned c[16]; unsigned space; } PALETTES[PALETTE_COUNT] = {
    /* Nord: Polar Night, Snow Storm, Frost, Aurora. */
    { "Nord", { 0x2E3440, 0x3B4252, 0x434C5E, 0x4C566A, 0xD8DEE9, 0xE5E9F0, 0xECEFF4,
                0x8FBCBB, 0x88C0D0, 0x81A1C1, 0x5E81AC,
                0xBF616A, 0xD08770, 0xEBCB8B, 0xA3BE8C, 0xB48EAD }, 0x1D2129 },
    /* buckbreaker.com colour modes: panel, panel-2, select, rule, text, -, head,
     * accent-2, accent, accent-2, dim, down, -, -, up, -. */
    { "Blue", { 0x152530, 0x1B2D40, 0x243D56, 0x304860, 0xD6E2EE, 0xE4EFF7, 0xF2FCFF,
                0x6FB8E3, 0x8BC9EB, 0x6FB8E3, 0x4D86B0,
                0xE8938F, 0xE3A877, 0xE8CF8E, 0x7FCF9F, 0xB9A3D6 }, 0x0C151A },
    { "Green", { 0x0D1C17, 0x12271F, 0x1C3D30, 0x2A5242, 0xCFE8DC, 0xDCF4E8, 0xE9FFF4,
                 0x5FCF9A, 0x7FE0B0, 0x5FCF9A, 0x3F7F62,
                 0xE8938F, 0xE3A877, 0xE8CF8E, 0xB8F0D4, 0xB9A3D6 }, 0x07110E },
    { "Black", { 0x0E1215, 0x151B1F, 0x22303A, 0x2A343A, 0xD9E1E6, 0xE6EAEC, 0xFFFFFF,
                 0x8CCBE8, 0xA9DCF5, 0x8CCBE8, 0x4F6A7A,
                 0xE8938F, 0xE3A877, 0xE8CF8E, 0x7FCF9F, 0xB9A3D6 }, 0x050708 },
};

Theme theme;
static int g_current = -1;

void theme_set(int palette)
{
    if (palette < 0 || palette >= PALETTE_COUNT) palette = PALETTE_NORD;
    for (int i = 0; i < 16; i++) {
        unsigned v = PALETTES[palette].c[i];
        theme.c[i] = (Color)HEX(v);
    }
    unsigned s = PALETTES[palette].space;
    theme.space = (Color)HEX(s);
    g_current = palette;
}

int theme_current(void) { return g_current < 0 ? PALETTE_NORD : g_current; }

const char *theme_name(int palette)
{
    return palette >= 0 && palette < PALETTE_COUNT ? PALETTES[palette].name : PALETTES[0].name;
}

/* Nord from the first frame, before settings load. */
__attribute__((constructor)) static void theme_init(void) { theme_set(PALETTE_NORD); }
