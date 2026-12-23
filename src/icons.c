/* icons.c - goods icon atlas and the goods tile widget.
 *
 * Each good's icon is assets/goods/<name>.png, the good's name in lower case
 * with underscores ("Salted herring" -> salted_herring.png). Small pixel art
 * is scaled up by a whole number so it stays crisp. A good with no file gets
 * a generated placeholder, so art can arrive one good at a time.
 * tools/import_goods_icons.sh builds the current set. */
#include "icons.h"
#include "goods.h"
#include "rlgl.h"

#include <math.h>

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static Texture2D g_atlas;
static UiImage g_icons[GOOD_COUNT + 1];     /* the last is loose rounds, the wasteland's small change */

/* Placeholder colour for a good: the first matching category wins, so a
 * luxury spice reads as a spice. Muted so the badges and text stay legible. */
static Color category_color(int g)
{
    static const struct { Tag tag; Color c; } ORDER[] = {
        { TAG_COIN,      { 120, 110,  80, 255 } },
        { TAG_ANIMAL,    { 140, 105,  80, 255 } },
        { TAG_TIMBER,    { 120,  90,  60, 255 } },
        { TAG_SPICE,     { 190, 110,  80, 255 } },  /* nord12-ish */
        { TAG_DYE,       {  94, 129, 172, 255 } },  /* nord10 */
        { TAG_GEM,       { 110, 160, 175, 255 } },
        { TAG_FUR,       { 130, 110,  95, 255 } },
        { TAG_CLOTH,     { 129, 161, 193, 255 } },  /* nord9 */
        { TAG_WEAPON,    { 175,  90,  98, 255 } },
        { TAG_ARMOR,     { 175,  90,  98, 255 } },
        { TAG_CAR_PART,  { 150, 105,  75, 255 } },
        { TAG_ELECTRONICS, { 90, 150, 120, 255 } },
        { TAG_FUEL,      { 180,  80,  70, 255 } },
        { TAG_METAL,     { 120, 130, 145, 255 } },
        { TAG_DRINK,     { 160, 120, 155, 255 } },  /* nord15-ish */
        { TAG_FOOD,      { 140, 165, 120, 255 } },  /* nord14-ish */
        { TAG_CERAMIC,   { 150, 160, 180, 255 } },
        { TAG_BOOK,      { 165, 145, 110, 255 } },
        { TAG_RELIGIOUS, { 200, 170, 100, 255 } },
        { TAG_MEDICINE,  { 120, 165, 140, 255 } },
    };
    for (size_t i = 0; i < sizeof ORDER / sizeof ORDER[0]; i++)
        if (good_has_tag(g, ORDER[i].tag)) return ORDER[i].c;
    return (Color){ 110, 120, 135, 255 };
}

/* Up to two letters: the first letters of the first two words, or the first
 * two letters of a one-word name ("Salted herring" -> SH, "Grain" -> Gr). */
static void initials(int g, char out[3])
{
    const char *name = GOODS[g].name;
    const char *space = strchr(name, ' ');
    out[0] = name[0];
    if (space && space[1]) out[1] = (char)toupper((unsigned char)space[1]);
    else out[1] = name[1];
    out[2] = 0;
}

static void draw_placeholder(int g, Rectangle cell)
{
    const Color cCopper = { 184, 115, 51, 255 }, cSilver = { 192, 197, 206, 255 }, cGold = { 235, 203, 139, 255 };
    Rectangle r = { cell.x + 6, cell.y + 6, cell.width - 12, cell.height - 12 };
    Font f = ui_fonts[FONT_BOLD];
    char txt[3];
    initials(g, txt);
    if (good_is_coin(g)) {
        /* Coins: a disc in the metal's colour. */
        Vector2 c = { cell.x + cell.width / 2, cell.y + cell.height / 2 };
        Color metal = g == GOOD_PENNY ? cCopper : (g == GOOD_DUCAT || g == GOOD_RHENISH_GULDEN ? cGold : cSilver);
        DrawCircleV(c, cell.width * 0.40f, metal);
        DrawCircleLinesV(c, cell.width * 0.33f, ColorAlpha(BLACK, 0.25f));
        const char *mark = g == GOOD_PENNY ? "d" : (g == GOOD_GROAT ? "gr" : (g == GOOD_DUCAT ? "du" : txt));
        Vector2 m = MeasureTextEx(f, mark, 44, 0);
        DrawTextEx(f, mark, (Vector2){ c.x - m.x / 2, c.y - m.y / 2 }, 44, 0, ColorAlpha(BLACK, 0.55f));
        return;
    }
    Color base = category_color(g);
    DrawRectangleRounded(r, 0.22f, 10, base);
    DrawRectangleRoundedLinesEx(r, 0.22f, 10, 4, ColorBrightness(base, -0.35f));
    Vector2 m = MeasureTextEx(f, txt, 58, 0);
    DrawTextEx(f, txt, (Vector2){ cell.x + (cell.width - m.x) / 2, cell.y + (cell.height - m.y) / 2 }, 58, 0, ColorAlpha(WHITE, 0.92f));
}

/* "Salted herring" -> "goods/salted_herring.png" */
static void icon_file(int g, char *out, int len)
{
    char key[64];
    int k = 0;
    for (const char *c = GOODS[g].name; *c && k < (int)sizeof key - 1; c++)
        key[k++] = *c == ' ' ? '_' : (char)tolower((unsigned char)*c);
    key[k] = 0;
    snprintf(out, (size_t)len, "goods/%s.png", key);
}

/* Draws the art into the cell, scaled by the largest whole number that fits
 * (or down to fit, for big art), centred. False if there's no file. */
static bool draw_art_file(const char *file, Rectangle cell);

static bool draw_art(int g, Rectangle cell)
{
    char file[96];
    icon_file(g, file, sizeof file);
    if (draw_art_file(file, cell)) return true;
    /* A realm's coin without art of its own: the silver groat's or gold
     * ducat's art, with the coin's initials stamped in the corner. */
    if (good_is_coin(g) && g >= COIN_COUNT) {
        icon_file(g == GOOD_RHENISH_GULDEN ? GOOD_DUCAT : GOOD_GROAT, file, sizeof file);
        if (!draw_art_file(file, cell)) return false;
        char txt[3];
        initials(g, txt);
        Font f = ui_fonts[FONT_BOLD];
        Vector2 m = MeasureTextEx(f, txt, 30, 0);
        Rectangle tag = { cell.x + cell.width - m.x - 22, cell.y + 8, m.x + 14, m.y + 2 };
        DrawRectangleRounded(tag, 0.4f, 6, (Color){ 46, 52, 64, 230 });
        DrawTextEx(f, txt, (Vector2){ tag.x + 7, tag.y + 1 }, 30, 0, (Color){ 236, 239, 244, 255 });
        return true;
    }
    return false;
}

static bool draw_art_file(const char *file, Rectangle cell)
{
    Texture2D t = ui_load_texture(file);
    if (!t.id) return false;
    SetTextureFilter(t, TEXTURE_FILTER_POINT);
    float room = cell.width - 12, big = (float)(t.width > t.height ? t.width : t.height);
    float scale = big <= room ? floorf(room / big) : room / big;
    if (scale > 1) SetTextureFilter(t, TEXTURE_FILTER_POINT); else SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    float w = t.width * scale, h = t.height * scale;
    DrawTexturePro(t, (Rectangle){ 0, 0, (float)t.width, (float)t.height },
                   (Rectangle){ cell.x + (cell.width - w) / 2, cell.y + (cell.height - h) / 2, w, h }, (Vector2){ 0 }, 0, WHITE);
    rlDrawRenderBatchActive();   /* draw before the texture goes */
    UnloadTexture(t);
    return true;
}

void icons_init(void)
{
    {
        int rows = (GOOD_COUNT + 1 + ICON_COLUMNS - 1) / ICON_COLUMNS;
        RenderTexture2D rt = LoadRenderTexture(ICON_COLUMNS * ICON_CELL, rows * ICON_CELL);
        BeginTextureMode(rt);
        ClearBackground(BLANK);
        for (int g = 0; g < GOOD_COUNT; g++) {
            Rectangle cell = { (float)(g % ICON_COLUMNS * ICON_CELL), (float)(g / ICON_COLUMNS * ICON_CELL), ICON_CELL, ICON_CELL };
            if (!draw_art(g, cell)) draw_placeholder(g, cell);
        }
        Rectangle rounds = { (float)(GOOD_COUNT % ICON_COLUMNS * ICON_CELL), (float)(GOOD_COUNT / ICON_COLUMNS * ICON_CELL), ICON_CELL, ICON_CELL };
        if (!draw_art_file("goods/loose_rounds.png", rounds)) draw_placeholder(GOOD_PENNY, rounds);
        EndTextureMode();
        /* Render textures come out upside down; copy into a normal texture
         * (with mipmaps, since tiles are drawn at about half size). */
        Image img = LoadImageFromTexture(rt.texture);
        ImageFlipVertical(&img);
        g_atlas = LoadTextureFromImage(img);
        UnloadImage(img);
        UnloadRenderTexture(rt);
        GenTextureMipmaps(&g_atlas);
        SetTextureFilter(g_atlas, TEXTURE_FILTER_TRILINEAR);
    }
    for (int g = 0; g <= GOOD_COUNT; g++)
        g_icons[g] = (UiImage){ g_atlas, { (float)(g % ICON_COLUMNS * ICON_CELL), (float)(g / ICON_COLUMNS * ICON_CELL), ICON_CELL, ICON_CELL } };
}

void icons_shutdown(void)
{
    if (g_atlas.id) UnloadTexture(g_atlas);
    g_atlas = (Texture2D){ 0 };
}

const UiImage *icon_image(int good) { return &g_icons[good == GOOD_PENNY && GOODS[good].name[0] == 'L' ? GOOD_COUNT : good]; }

int icon_tile_cells(int good)
{
    return (good_has_tag(good, TAG_ANIMAL) || good_has_tag(good, TAG_VEHICLE) || good_has_tag(good, TAG_TIMBER)) ? 2 : 1;
}

/* MMO-style tier colours: the same in every palette, so they read at a glance. */
Color tier_color(int tier)
{
    static const Color C[TIER_COUNT] = { { 200, 204, 212, 255 }, { 76, 155, 255, 255 }, { 176, 103, 245, 255 },
                                         { 255, 154, 46, 255 }, { 255, 77, 109, 255 } };
    return tier >= 0 && tier < TIER_COUNT ? C[tier] : C[0];
}

void ui_good_tile(Clay_ElementId id, int good, int count, float cell, float gap, int state)
{
    ui_good_tile_tier(id, good, TIER_COMMON, count, cell, gap, state);
}

void ui_good_tile_tier(Clay_ElementId id, int good, int tier, int count, float cell, float gap, int state)
{
    int n = icon_tile_cells(good);
    float size = cell * n + gap * (n - 1);
    Color FRAME[] = { NORD3, NORD8, NORD8, { 191, 97, 106, 255 } };
    Color bg = state == TILE_SELECTED ? dim(NORD10, 90) : (state == TILE_HOVER ? NORD2 : NORD1);
    if (state == TILE_REFUSED) bg = dim((Color){ 191, 97, 106, 255 }, 60);
    Color frame = FRAME[state];
    int width = state == TILE_NORMAL ? 1 : 2;
    if (tier > 0 && state != TILE_REFUSED) {   /* the tier's colour on the frame and a wash behind the icon */
        Color tc = tier_color(tier);
        frame = state == TILE_NORMAL ? tc : ColorBrightness(tc, 0.35f);
        width = tier >= TIER_LEGENDARY ? 3 : 2;
        bg = ColorLerp(bg, tc, state == TILE_HOVER ? 0.30f : 0.18f);
    }
    CLAY({ .id = id,
           .layout = { .sizing = { CLAY_SIZING_FIXED(size), CLAY_SIZING_FIXED(size) }, .padding = CLAY_PADDING_ALL(3) },
           .backgroundColor = cc(bg), .cornerRadius = CLAY_CORNER_RADIUS(8),
           .border = { .color = cc(frame), .width = CLAY_BORDER_OUTSIDE(width) } }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) },
                           .childAlignment = { .x = CLAY_ALIGN_X_RIGHT, .y = CLAY_ALIGN_Y_BOTTOM } },
               .image = { .imageData = (void *)icon_image(good) } }) {
            if (count > 0) {
                CLAY({ .layout = { .padding = { 5, 5, 0, 0 } }, .backgroundColor = cca(NORD0, 225), .cornerRadius = CLAY_CORNER_RADIUS(5) }) {
                    CLAY_TEXT(ui_fmt("%d", count), ui_text(FONT_BOLD, n > 1 ? 15 : 13, NORD6));
                }
            }
        }
    }
}
