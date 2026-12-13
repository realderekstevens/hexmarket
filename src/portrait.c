/* portrait.c - pixel art trader portraits, drawn in code.
 *
 * Every part is a shape filled into a pixel mask (ellipses, rounded boxes,
 * triangles, thick lines), then painted onto a layer with the goods icons'
 * look: a dark outline around it, a one-pixel highlight on its top-left edge
 * and a two-pixel shadow on its bottom-right. Some parts get a dithered
 * pattern (fur, mail, turban folds). */
#include "portrait.h"
#include "world.h"

#include <math.h>
#include <string.h>

#define W PORTRAIT_W
#define H PORTRAIT_H
#define HX 70          /* head centre */
#define HY 46
#define FIGURE_CACHE 16
#define THUMB_CACHE  40
#define THUMB        PORTRAIT_THUMB

typedef struct Layer { Color px[H][W]; } Layer;

typedef struct Figure {
    bool valid;
    int npc;
    unsigned used;
    Layer back, front;       /* face goes between them */
    Color skin, hair;
    float rx, ry;            /* head radii */
} Figure;

typedef struct Thumb { bool valid; int npc; unsigned used; Texture2D tex; UiImage img; } Thumb;

static Figure g_fig[FIGURE_CACHE];
static Thumb g_thumb[THUMB_CACHE];
static Layer g_backdrop[R_COUNT];
static bool g_backdropDone[R_COUNT];
static Layer g_out, g_tmp;
static Texture2D g_frameTex;
static UiImage g_frameImage;
static struct { int npc, e, dx, dy; } g_last = { -1, 0, 0, 0 };
static unsigned g_clock;

/* ------------------------------------------------------------ palettes */

static const Color SKIN[LOOK_SKINS] = {
    { 241, 206, 180, 255 }, { 226, 180, 145, 255 }, { 200, 148, 106, 255 },
    { 168, 116,  80, 255 }, { 130,  86,  58, 255 }, {  98,  64,  44, 255 },
};
static const Color HAIR[6] = {
    { 40, 34, 36, 255 }, { 84, 56, 40, 255 }, { 128, 88, 56, 255 }, { 160, 76, 44, 255 }, { 214, 178, 106, 255 }, { 168, 168, 172, 255 },
};
static const Color CLOTH[PROF_COUNT] = {
    [PROF_MERCHANT]     = {  70, 110, 170, 255 },
    [PROF_BLACKSMITH]   = {  86,  80,  76, 255 },
    [PROF_WEAVER]       = { 170,  80, 130, 255 },
    [PROF_FARMER]       = { 160, 140,  90, 255 },
    [PROF_INNKEEPER]    = { 150,  92,  56, 255 },
    [PROF_APOTHECARY]   = {  80, 140, 100, 255 },
    [PROF_PRIEST]       = {  58,  52,  56, 255 },
    [PROF_SCRIBE]       = {  64,  84, 120, 255 },
    [PROF_SOLDIER]      = { 150, 155, 165, 255 },
    [PROF_JEWELLER]     = { 120,  70, 150, 255 },
    [PROF_HORSE_TRADER] = { 124,  96,  66, 255 },
};
static const Color REALM_TINT[R_COUNT] = {
    { 191, 97, 106, 255 }, { 94, 129, 172, 255 }, { 235, 203, 139, 255 }, { 143, 188, 187, 255 }, { 180, 142, 173, 255 },
    { 208, 135, 112, 255 }, { 136, 192, 208, 255 }, { 214, 170, 100, 255 }, { 163, 190, 140, 255 }, { 210, 120, 140, 255 },
};
static const Color C_GOLD = { 236, 196, 92, 255 }, C_LINEN = { 228, 222, 206, 255 }, C_STEEL = { 168, 176, 188, 255 };

static uint32_t hsh(uint32_t seed, uint32_t salt)
{
    uint32_t x = seed ^ (salt * 0x9E3779B9u);
    x ^= x >> 16; x *= 0x7FEB352Du;
    x ^= x >> 15; x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

static Color pick(const Color *pal, int n, uint32_t seed, uint32_t salt) { return pal[hsh(seed, salt) % (uint32_t)n]; }
static Color shade(Color c, float f) { return ColorBrightness(c, f); }

/* ------------------------------------------------------------ masks */

static uint8_t M[H][W];
static uint8_t g_ink = 1;     /* 1 adds to the mask, 0 cuts out of it */

static void m_clear(void) { memset(M, 0, sizeof M); g_ink = 1; }
static bool m_at(int x, int y) { return x >= 0 && y >= 0 && x < W && y < H && M[y][x]; }
static void m_set(int x, int y) { if (x >= 0 && y >= 0 && x < W && y < H) M[y][x] = g_ink; }

static void m_ellipse(float cx, float cy, float rx, float ry)
{
    for (int y = (int)floorf(cy - ry - 1); y <= (int)ceilf(cy + ry + 1); y++)
        for (int x = (int)floorf(cx - rx - 1); x <= (int)ceilf(cx + rx + 1); x++) {
            float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry;
            if (dx * dx + dy * dy <= 1.0f) m_set(x, y);
        }
}

static void m_rrect(float x0, float y0, float w, float h, float r)
{
    for (int y = (int)floorf(y0); y < (int)ceilf(y0 + h); y++)
        for (int x = (int)floorf(x0); x < (int)ceilf(x0 + w); x++) {
            float px = x + 0.5f, py = y + 0.5f;
            if (px < x0 || px > x0 + w || py < y0 || py > y0 + h) continue;
            float cx = fminf(fmaxf(px, x0 + r), x0 + w - r), cy = fminf(fmaxf(py, y0 + r), y0 + h - r);
            if ((px - cx) * (px - cx) + (py - cy) * (py - cy) <= r * r) m_set(x, y);
        }
}

static void m_rect(float x, float y, float w, float h) { m_rrect(x, y, w, h, 0); }

static float edge(Vector2 a, Vector2 b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); }

static void m_tri(Vector2 a, Vector2 b, Vector2 c)
{
    int x0 = (int)floorf(fminf(a.x, fminf(b.x, c.x))), x1 = (int)ceilf(fmaxf(a.x, fmaxf(b.x, c.x)));
    int y0 = (int)floorf(fminf(a.y, fminf(b.y, c.y))), y1 = (int)ceilf(fmaxf(a.y, fmaxf(b.y, c.y)));
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float e0 = edge(a, b, px, py), e1 = edge(b, c, px, py), e2 = edge(c, a, px, py);
            if ((e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0)) m_set(x, y);
        }
}

static void m_line(float x0, float y0, float x1, float y1, float r)
{
    float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    for (int y = (int)floorf(fminf(y0, y1) - r - 1); y <= (int)ceilf(fmaxf(y0, y1) + r + 1); y++)
        for (int x = (int)floorf(fminf(x0, x1) - r - 1); x <= (int)ceilf(fmaxf(x0, x1) + r + 1); x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float t = len2 > 0 ? fminf(fmaxf(((px - x0) * dx + (py - y0) * dy) / len2, 0), 1) : 0;
            float ex = x0 + t * dx - px, ey = y0 + t * dy - py;
            if (ex * ex + ey * ey <= r * r) m_set(x, y);
        }
}

static void m_clip_below(int y) { for (int j = y < 0 ? 0 : y; j < H; j++) memset(M[j], 0, W); }

/* ------------------------------------------------------------ painting */

enum { P_OUTLINE = 1, P_SHADE = 2 };
typedef bool (*Pattern)(int x, int y);

static Color outline_of(Color c) { return (Color){ (uint8_t)(c.r * 0.28f + 14), (uint8_t)(c.g * 0.28f + 12), (uint8_t)(c.b * 0.28f + 18), 255 }; }

static void paint_ex(Layer *L, Color base, int flags, Pattern pat, Color alt)
{
    if (flags & P_OUTLINE) {
        Color ol = outline_of(base);
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                if (!M[y][x] && (m_at(x - 1, y) || m_at(x + 1, y) || m_at(x, y - 1) || m_at(x, y + 1))) L->px[y][x] = ol;
    }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            if (!M[y][x]) continue;
            Color c = pat && pat(x, y) ? alt : base;
            if (flags & P_SHADE) {
                if (!m_at(x + 1, y + 2) || !m_at(x + 2, y + 1)) c = shade(c, -0.22f);
                else if (!m_at(x - 1, y - 1)) c = shade(c, 0.16f);
            }
            L->px[y][x] = c;
        }
}

static void paint(Layer *L, Color base, int flags) { paint_ex(L, base, flags, NULL, base); }

static void dot(Layer *L, int x, int y, Color c) { if (x >= 0 && y >= 0 && x < W && y < H) L->px[y][x] = c; }

static bool pat_checker(int x, int y) { return ((x + y) & 1) != 0; }
static bool pat_fur(int x, int y) { return ((x * 3 + (y / 2) * 5) % 4) == 0; }
static bool pat_folds(int x, int y) { return ((x + 2 * y) % 5) == 0; }
static bool pat_stripes(int x, int y) { (void)y; return ((x / 10) & 1) != 0; }

/* ------------------------------------------------------------ backdrop */

static int skyline_style(int realm)
{
    switch (realm) {
    case R_ENGLAND: case R_FRANCE: case R_HRE: return 0;   /* gables and spires */
    case R_ITALY: case R_BYZANTIUM: return 1;               /* towers and domes */
    case R_MAMLUK: case R_ILKHANATE: return 2;              /* domes and minarets */
    case R_HORDE: case R_CHAGATAI: return 3;                /* tents */
    default: return 4;                                      /* tiered roofs */
    }
}

static void build_backdrop(Layer *L, int realm)
{
    static const int BAYER[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    Color rc = REALM_TINT[realm];
    Color top = ColorLerp((Color){ 46, 52, 64, 255 }, rc, 0.30f), low = ColorLerp((Color){ 76, 86, 106, 255 }, rc, 0.55f);
    const int steps = 6;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float level = (float)y / (H - 1) * (steps - 1);
            int s = (int)level;
            if ((level - s) * 16 > BAYER[(y & 3) * 4 + (x & 3)] && s < steps - 1) s++;
            L->px[y][x] = ColorLerp(top, low, (float)s / (steps - 1));
        }
    /* sun */
    m_clear();
    m_ellipse(26, 30, 5, 5);
    paint(L, ColorLerp(low, (Color){ 250, 240, 210, 255 }, 0.7f), 0);

    Color far = ColorLerp((Color){ 52, 58, 72, 255 }, rc, 0.22f), near = ColorLerp((Color){ 38, 42, 54, 255 }, rc, 0.14f);
    int style = skyline_style(realm);
    for (int layer = 0; layer < 2; layer++) {
        m_clear();
        float base = layer ? 82 : 74;
        for (int i = 0; i < 13; i++) {
            float x = -4 + i * 12 + (layer ? 6 : 0);
            float w = 9 + (i * 7 % 5), h = 9 + (i * 9 % 13) + layer * 3;
            switch (style) {
            case 0:
                m_rect(x, base - h, w, h + 40);
                m_tri((Vector2){ x - 1, base - h }, (Vector2){ x + w / 2, base - h - 6 }, (Vector2){ x + w + 1, base - h });
                if (i % 3 == 1) m_tri((Vector2){ x + w / 2 - 1.5f, base - h - 4 }, (Vector2){ x + w / 2, base - h - 17 }, (Vector2){ x + w / 2 + 1.5f, base - h - 4 });
                break;
            case 1:
                m_rect(x, base - h, w, h + 40);
                if (i % 2) m_ellipse(x + w / 2, base - h, w / 2, w / 2.2f);
                else {
                    m_rect(x + w * 0.25f, base - h - 7, w * 0.5f, 7);
                    m_rect(x + w * 0.25f - 1, base - h - 9, 2, 2);
                    m_rect(x + w * 0.75f - 1, base - h - 9, 2, 2);
                }
                break;
            case 2:
                m_rect(x, base - h * 0.7f, w, h + 40);
                m_ellipse(x + w / 2, base - h * 0.7f, w * 0.5f, w * 0.45f);
                if (i % 3 == 0) {
                    m_rect(x + w + 1, base - h - 10, 2, h + 50);
                    m_tri((Vector2){ x + w + 0.5f, base - h - 10 }, (Vector2){ x + w + 2, base - h - 14 }, (Vector2){ x + w + 3.5f, base - h - 10 });
                }
                break;
            case 3:
                m_ellipse(x + w / 2, base, w * 0.6f, w * 0.55f);
                m_rect(x - w * 0.1f, base, w * 1.2f, 40);
                m_rect(x + w / 2 - 0.5f, base - w * 0.55f - 3, 1, 3);
                break;
            default:
                m_rect(x + 1, base - h, w - 2, h + 40);
                for (int k = 0; k < 2; k++) {
                    float yy = base - h + k * 5;
                    m_tri((Vector2){ x - 2, yy }, (Vector2){ x + w / 2, yy - 4 }, (Vector2){ x + w + 2, yy });
                }
                break;
            }
        }
        paint(L, layer ? near : far, layer ? P_SHADE : 0);
        if (layer)      /* a few lit windows */
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++)
                    if (M[y][x] && x % 4 == 1 && y % 5 == 2 && m_at(x, y - 3) && hsh((uint32_t)(x * 131 + y), (uint32_t)realm) % 3 == 0)
                        dot(L, x, y, (Color){ 214, 176, 104, 255 });
    }
    /* market awning */
    m_clear();
    m_rect(0, 0, W, 6);
    for (int i = 0; i < 15; i++) m_ellipse(i * 10 + 5, 6, 5, 3);
    paint_ex(L, shade(rc, -0.15f), P_OUTLINE | P_SHADE, pat_stripes, C_LINEN);
}

static Layer *backdrop_for(int realm)
{
    if (realm < 0 || realm >= R_COUNT) realm = 0;
    if (!g_backdropDone[realm]) { build_backdrop(&g_backdrop[realm], realm); g_backdropDone[realm] = true; }
    return &g_backdrop[realm];
}

/* ------------------------------------------------------------ figure */

static void clothing_details(Layer *B, int prof, Color cloth)
{
    switch (prof) {
    case PROF_MERCHANT:
        m_clear();
        m_rrect(HX - 15, HY + 18, 30, 6, 3);
        paint_ex(B, (Color){ 128, 96, 64, 255 }, P_OUTLINE | P_SHADE, pat_fur, (Color){ 96, 70, 48, 255 });
        for (int i = -5; i <= 5; i++) dot(B, HX + i * 2 - (i > 0), HY + 27 + i * i / 6, C_GOLD);
        break;
    case PROF_BLACKSMITH: case PROF_INNKEEPER:
        m_clear();
        m_rrect(HX - 12, HY + 31, 24, 40, 3);
        m_line(HX - 10, HY + 32, HX - 16, HY + 22, 0.8f);
        m_line(HX + 9, HY + 32, HX + 15, HY + 22, 0.8f);
        paint(B, prof == PROF_INNKEEPER ? C_LINEN : (Color){ 104, 70, 46, 255 }, P_OUTLINE | P_SHADE);
        break;
    case PROF_WEAVER:
        m_clear();
        m_rect(HX - 33, HY + 40, 66, 3);
        paint(B, C_GOLD, P_OUTLINE);
        break;
    case PROF_FARMER: case PROF_HORSE_TRADER:
        m_clear();
        m_line(HX - 22, HY + 24, HX + 16, HY + 60, 1.2f);
        paint(B, shade(cloth, -0.45f), 0);
        break;
    case PROF_APOTHECARY:
        m_clear();
        m_rrect(HX + 16, HY + 34, 6, 9, 2);
        paint(B, (Color){ 150, 200, 140, 255 }, P_OUTLINE | P_SHADE);
        m_clear();
        m_rect(HX + 17.5f, HY + 32, 3, 2);
        paint(B, (Color){ 150, 110, 70, 255 }, P_OUTLINE);
        break;
    case PROF_PRIEST:
        m_clear();
        m_rect(HX - 5, HY + 21, 10, 2);
        paint(B, C_LINEN, P_OUTLINE);
        m_clear();
        m_rect(HX - 1, HY + 32, 2, 9);
        m_rect(HX - 3, HY + 34, 6, 2);
        paint(B, C_GOLD, P_OUTLINE);
        break;
    case PROF_SCRIBE:
        m_clear();
        m_line(HX + 20, HY + 46, HX + 26, HY + 28, 0.7f);
        m_tri((Vector2){ HX + 23, HY + 33 }, (Vector2){ HX + 28, HY + 22 }, (Vector2){ HX + 29, HY + 31 });
        paint(B, (Color){ 236, 232, 224, 255 }, P_OUTLINE | P_SHADE);
        break;
    case PROF_SOLDIER:
        m_clear();
        m_rrect(HX - 16, HY + 25, 32, 40, 4);
        paint(B, C_LINEN, P_OUTLINE | P_SHADE);
        m_clear();
        m_rect(HX - 2, HY + 29, 4, 22);
        m_rect(HX - 9, HY + 35, 18, 4);
        paint(B, (Color){ 176, 52, 52, 255 }, 0);
        break;
    case PROF_JEWELLER:
        for (int i = -5; i <= 5; i++) dot(B, HX + i * 2 - (i > 0), HY + 25 + i * i / 6, C_GOLD);
        m_clear();
        m_ellipse(HX, HY + 30, 2.5f, 2.5f);
        paint(B, (Color){ 200, 50, 70, 255 }, P_OUTLINE | P_SHADE);
        break;
    default: break;
    }
}

static const Color CAPS[] = { { 160, 52, 62, 255 }, { 62, 92, 146, 255 }, { 72, 116, 72, 255 }, { 70, 64, 74, 255 } };
static const Color HOODS[] = { { 120, 98, 72, 255 }, { 96, 108, 82, 255 }, { 132, 64, 54, 255 }, { 74, 86, 120, 255 } };
static const Color TURBANS[] = { { 238, 234, 224, 255 }, { 74, 96, 160, 255 }, { 226, 176, 84, 255 }, { 96, 146, 104, 255 } };
static const Color FELTS[] = { { 160, 52, 52, 255 }, { 62, 84, 136, 255 }, { 74, 116, 84, 255 } };

PortraitColors portrait_colors(const Npc *n)
{
    PortraitParts p = portrait_parts(n);
    uint32_t s = n->seed;
    PortraitColors c = {
        .skin = SKIN[p.skin % LOOK_SKINS],
        .hair = HAIR[p.hairColor % 6],
        .cloth = shade(CLOTH[p.clothing % PROF_COUNT], ((int)(hsh(s, 20) % 5) - 2) * 0.05f),
        .realm = REALM_TINT[p.backdrop % R_COUNT],
        .gold = C_GOLD, .linen = C_LINEN, .steel = C_STEEL,
    };
    switch (p.headwear) {
    case HW_COIF:    c.hat = C_LINEN; break;
    case HW_HOOD:    c.hat = p.clothing == PROF_PRIEST ? (Color){ 62, 56, 58, 255 } : pick(HOODS, 4, s, 21); break;
    case HW_CAP:     c.hat = pick(CAPS, 4, s, 22); break;
    case HW_TURBAN:  c.hat = pick(TURBANS, 4, s, 23); break;
    case HW_FUR_HAT: c.hat = pick(FELTS, 3, s, 25); break;
    case HW_HELM:    c.hat = C_STEEL; break;
    default:         c.hat = c.hair; break;
    }
    return c;
}

static void build_figure(Figure *f, const Npc *n)
{
    static const struct { float rx, ry; bool squareJaw; } HEADS[LOOK_HEADS] = {
        { 13, 16, false }, { 14, 16, true }, { 12.5f, 17, false }, { 14.5f, 16, true }, { 13, 17.5f, false }, { 13.5f, 15, false },
    };

    PortraitParts p = portrait_parts(n);
    uint32_t s = n->seed;
    float rx = HEADS[p.head % LOOK_HEADS].rx, ry = HEADS[p.head % LOOK_HEADS].ry, T = HY - ry;
    Color skin = SKIN[p.skin % LOOK_SKINS], hair = HAIR[p.hairColor % 6];
    Color cloth = shade(CLOTH[p.clothing % PROF_COUNT], ((int)(hsh(s, 20) % 5) - 2) * 0.05f);
    Layer *B = &f->back, *F = &f->front;
    memset(B, 0, sizeof *B);
    memset(F, 0, sizeof *F);
    f->skin = skin;
    f->hair = hair;
    f->rx = rx;
    f->ry = ry;

    int hw = p.headwear;
    bool coversAll = hw == HW_HOOD || hw == HW_TURBAN || hw == HW_HELM;
    bool hideFront = coversAll || hw == HW_COIF;
    bool longHair = p.hair == 5 || p.hair == 6;

    /* Behind the head: hair, or a mail coif under a helm */
    if (hw == HW_HELM) {
        m_clear();
        m_ellipse(HX, HY + 2, rx + 3, ry + 4);
        paint_ex(B, C_STEEL, P_OUTLINE | P_SHADE, pat_checker, shade(C_STEEL, -0.25f));
    } else if (!coversAll && p.hair != 8 && p.hair != 9) {
        m_clear();
        if (!hideFront) m_ellipse(HX, HY - 2, rx + 1.5f, ry + 0.5f);
        if (longHair) m_rrect(HX - rx - 3, HY - ry + 4, 2 * rx + 6, ry + 20, 6);
        if (p.hair == 7 && !hideFront) m_ellipse(HX + rx - 1, T + 3, 4.5f, 4.5f);
        paint(B, hair, P_OUTLINE | P_SHADE);
    }

    /* Body and clothes */
    m_clear();
    m_rrect(HX - 33, HY + 21, 66, 44, 11);
    if (p.clothing == PROF_SOLDIER) paint_ex(B, C_STEEL, P_OUTLINE | P_SHADE, pat_checker, shade(C_STEEL, -0.25f));
    else paint(B, cloth, P_OUTLINE | P_SHADE);
    bool highCollar = p.clothing == PROF_PRIEST || p.clothing == PROF_SOLDIER;
    m_clear();
    m_rect(HX - 5, HY + 9, 10, highCollar ? 13 : 15);
    paint(B, shade(skin, -0.15f), P_OUTLINE);
    if (!highCollar) {
        m_clear();
        m_tri((Vector2){ HX - 7, HY + 21 }, (Vector2){ HX + 7, HY + 21 }, (Vector2){ HX, HY + 30 });
        paint(B, shade(skin, -0.15f), P_OUTLINE);
    }
    clothing_details(B, p.clothing, cloth);

    /* Head and ears */
    m_clear();
    m_ellipse(HX, HY, rx, ry);
    if (HEADS[p.head % LOOK_HEADS].squareJaw) m_rrect(HX - rx + 1.5f, HY, 2 * rx - 3, ry - 0.5f, 4);
    m_ellipse(HX - rx, HY + 1, 2.5f, 3.5f);
    m_ellipse(HX + rx, HY + 1, 2.5f, 3.5f);
    paint(B, skin, P_OUTLINE | P_SHADE);
    Color skinDark = shade(skin, -0.22f);
    dot(B, HX, HY + 3, skinDark);       /* nose */
    dot(B, HX, HY + 4, skinDark);
    dot(B, HX - 1, HY + 5, skinDark);
    dot(B, (int)(HX - rx), HY + 1, skinDark);   /* ears */
    dot(B, (int)(HX + rx) - 1, HY + 1, skinDark);

    /* In front: hair */
    if (!hideFront && p.hair != 9) {
        m_clear();
        switch (p.hair) {
        case 0: case 5:         /* short, or long and parted */
            m_ellipse(HX, T + 4, rx + 1, 7);
            m_clip_below(HY - 7);
            break;
        case 1:                 /* side part */
            m_ellipse(HX - 3, T + 5, rx, 8);
            m_ellipse(HX + 4, T + 3, rx - 3, 5);
            m_clip_below(HY - 6);
            break;
        case 2: case 6:         /* bowl cut, or long with a fringe */
            m_ellipse(HX, T + 7, rx + 2, 10);
            m_clip_below(HY - 5);
            m_rect(HX - rx - 2, HY - 8, 4, 12);
            m_rect(HX + rx - 2, HY - 8, 4, 12);
            break;
        case 3:                 /* curls */
            m_ellipse(HX, T + 4, rx - 1, 5);
            for (int i = 0; i < 7; i++) {
                float a = 3.14159f * (0.08f + 0.84f * i / 6.0f);
                m_ellipse(HX - cosf(a) * (rx - 1), T + 5 - sinf(a) * 4, 3.5f, 3.5f);
            }
            m_clip_below(HY - 7);
            break;
        case 4: case 7:         /* swept back, or tied back */
            m_ellipse(HX + 2, T + 4, rx + 1, 7);
            m_clip_below(HY - 8);
            break;
        case 8:                 /* tonsure: only the sides */
            m_rrect(HX - rx - 1.5f, HY - 9, 5, 9, 2);
            m_rrect(HX + rx - 3.5f, HY - 9, 5, 9, 2);
            break;
        }
        paint(F, hair, P_OUTLINE | P_SHADE);
    }

    /* In front: headwear */
    switch (hw) {
    case HW_COIF:
        m_clear();
        m_ellipse(HX, HY - 2, rx + 2, ry + 1);
        m_clip_below(HY + 4);
        g_ink = 0;
        m_ellipse(HX, HY + 5, rx - 1.5f, ry - 3.5f);
        g_ink = 1;
        m_line(HX - rx + 0.5f, HY + 3, HX - 4, HY + ry + 1, 0.9f);
        m_line(HX + rx - 0.5f, HY + 3, HX + 4, HY + ry + 1, 0.9f);
        paint(F, C_LINEN, P_OUTLINE | P_SHADE);
        break;
    case HW_HOOD: {
        Color c = p.clothing == PROF_PRIEST ? (Color){ 62, 56, 58, 255 } : pick(HOODS, 4, s, 21);
        m_clear();
        m_ellipse(HX, HY - 1, rx + 6, ry + 5);
        m_rrect(HX - 27, HY + 13, 54, 17, 8);
        g_ink = 0;
        m_ellipse(HX, HY + 2, rx - 1, ry - 1.5f);
        g_ink = 1;
        paint(F, c, P_OUTLINE | P_SHADE);
    } break;
    case HW_CAP: {
        Color c = pick(CAPS, 4, s, 22);
        m_clear();
        m_ellipse(HX, T - 1, rx - 1, 5.5f);
        m_clip_below((int)T + 2);
        paint(F, c, P_OUTLINE | P_SHADE);
        m_clear();
        m_ellipse(HX + 1, T + 2, rx + 5, 4.5f);
        paint(F, shade(c, -0.1f), P_OUTLINE | P_SHADE);
    } break;
    case HW_TURBAN: {
        Color c = pick(TURBANS, 4, s, 23);
        m_clear();
        m_ellipse(HX, T + 2, rx + 4, 8);
        m_ellipse(HX, T - 5, rx - 1, 8);
        m_ellipse(HX + 2, T - 10, rx - 6, 5);
        m_clip_below(HY - 6);
        paint_ex(F, c, P_OUTLINE | P_SHADE, pat_folds, shade(c, -0.3f));
        if (hsh(s, 24) % 2) {   /* a jewel */
            m_clear();
            m_ellipse(HX, T + 3, 1.6f, 1.6f);
            paint(F, (Color){ 200, 50, 70, 255 }, P_OUTLINE);
        }
    } break;
    case HW_FUR_HAT: {
        m_clear();
        m_rrect(HX - rx + 2, T - 9, 2 * rx - 4, 13, 4);
        paint(F, pick(FELTS, 3, s, 25), P_OUTLINE | P_SHADE);
        m_clear();
        m_rrect(HX - rx - 2, T + 1, 2 * rx + 4, 7, 3);
        paint_ex(F, (Color){ 128, 98, 70, 255 }, P_OUTLINE | P_SHADE, pat_fur, (Color){ 92, 68, 48, 255 });
    } break;
    case HW_HELM:
        m_clear();
        m_tri((Vector2){ HX, T - 9 }, (Vector2){ HX - rx - 1, T + 7 }, (Vector2){ HX + rx + 1, T + 7 });
        m_ellipse(HX, T + 5, rx + 1, 7);
        m_clip_below((int)T + 9);
        paint(F, C_STEEL, P_OUTLINE | P_SHADE);
        m_clear();
        m_rect(HX - rx - 2, T + 7, 2 * rx + 4, 3);
        m_rect(HX - 1, T + 9, 2, 9);
        paint(F, shade(C_STEEL, -0.2f), P_OUTLINE | P_SHADE);
        break;
    default: break;
    }
}

static Figure *figure_for(const struct World *w, int npc)
{
    Figure *lru = &g_fig[0];
    for (int i = 0; i < FIGURE_CACHE; i++) {
        if (g_fig[i].valid && g_fig[i].npc == npc) { g_fig[i].used = ++g_clock; return &g_fig[i]; }
        if (lru->valid && (!g_fig[i].valid || g_fig[i].used < lru->used)) lru = &g_fig[i];
    }
    build_figure(lru, &w->npcs[npc]);
    lru->valid = true;
    lru->npc = npc;
    lru->used = ++g_clock;
    return lru;
}

/* ------------------------------------------------------------ face */

static void draw_face(Layer *L, const Figure *f, Expression e, int dx, int dy)
{
    int ex = f->rx >= 14 ? 6 : 5, ey = HY - 1, my = HY + 8, cx = HX;
    Color ink = { 34, 28, 30, 255 }, white = { 242, 238, 230, 255 };
    Color lip = ColorLerp(shade(f->skin, -0.35f), (Color){ 140, 60, 60, 255 }, 0.4f);
    Color brow = shade(f->hair, -0.25f);
#define D(x, y, c) dot(L, (x) + dx, (y) + dy, (c))
#define ROW(x0, x1, y, c) for (int _x = (x0); _x <= (x1); _x++) D(_x, (y), (c))

    /* Eyes: x is the eye's centre pixel, mirrored about the head's centre. */
    for (int side = 0; side < 2; side++) {
        int x = side == 0 ? cx - ex : cx + ex - 1;
        if (e == EXPR_SMILING) { D(x - 1, ey + 1, ink); D(x, ey, ink); D(x + 1, ey + 1, ink); continue; }
        if (e == EXPR_TURNED_AWAY) { ROW(x - 1, x + 1, ey + 1, ink); continue; }
        bool narrow = e == EXPR_STERN || e == EXPR_ANGRY;
        if (!narrow) ROW(x - 1, x + 1, ey, white);
        ROW(x - 1, x + 1, ey + 1, white);
        if (e == EXPR_THINKING) D(x + 1, ey, ink);     /* looking up and aside */
        else { if (!narrow) D(x, ey, ink); D(x, ey + 1, ink); }
    }

    /* Brows: inner and outer heights, positive = lower. */
    for (int side = 0; side < 2; side++) {
        int in = 0, out = 0;
        switch (e) {
        case EXPR_ANGRY: in = 1; out = -1; break;
        case EXPR_STERN: in = 1; out = 0; break;
        case EXPR_PLEASED: case EXPR_SMILING: in = -1; out = -1; break;
        case EXPR_DOUBTFUL: if (side == 1) { in = -1; out = -2; } break;
        case EXPR_THINKING: if (side == 0) { in = -1; out = -2; } break;
        default: break;
        }
        for (int k = 0; k < 4; k++) {
            int x = side == 0 ? cx - ex + 1 - k : cx + ex - 2 + k;
            int y = ey - 2 + (int)lroundf(in + (out - in) * k / 3.0f);
            D(x, y, brow);
        }
    }

    /* Mouth */
    switch (e) {
    case EXPR_PLEASED:
        ROW(cx - 2, cx + 1, my, lip);
        D(cx - 3, my - 1, lip); D(cx + 2, my - 1, lip);
        break;
    case EXPR_SMILING: {
        Color blush = ColorLerp(f->skin, (Color){ 224, 110, 110, 255 }, 0.4f);
        for (int y = my - 1; y <= my + 1; y++) ROW(cx - 3, cx + 2, y, ((Color){ 84, 34, 38, 255 }));
        ROW(cx - 2, cx + 1, my - 1, white);
        ROW(cx - ex - 1, cx - ex, ey + 4, blush);
        ROW(cx + ex - 1, cx + ex, ey + 4, blush);
    } break;
    case EXPR_STERN:
        ROW(cx - 2, cx + 1, my, ColorLerp(lip, ink, 0.4f));
        break;
    case EXPR_ANGRY:
        ROW(cx - 2, cx + 1, my, ColorLerp(lip, ink, 0.4f));
        D(cx - 3, my + 1, lip); D(cx + 2, my + 1, lip);
        break;
    case EXPR_DOUBTFUL:
        D(cx - 2, my + 1, lip); D(cx - 1, my, lip); D(cx, my, lip); D(cx + 1, my - 1, lip); D(cx + 2, my - 1, lip);
        break;
    case EXPR_THINKING:
        ROW(cx, cx + 2, my, lip);
        break;
    default:
        ROW(cx - 2, cx + 1, my, lip);
        break;
    }
#undef ROW
#undef D
}

/* ------------------------------------------------------------ composing */

/* Copies the opaque pixels of src over dst, moved by (dx, dy). Rows past the
 * bottom repeat the last row, so a hop doesn't open a gap under the body. */
static void over(Layer *dst, const Layer *src, int dx, int dy)
{
    for (int y = 0; y < H; y++) {
        int sy = y - dy;
        if (sy < 0) continue;
        if (sy > H - 1) sy = H - 1;
        for (int x = 0; x < W; x++) {
            int sx = x - dx;
            if (sx < 0 || sx >= W) continue;
            Color c = src->px[sy][sx];
            if (c.a) dst->px[y][x] = c;
        }
    }
}

static void compose(Layer *out, const Figure *f, int realm, Expression e, int dx, int dy)
{
    *out = *backdrop_for(realm);
    over(out, &f->back, dx, dy);
    draw_face(out, f, e, dx, dy);
    over(out, &f->front, dx, dy);
}

static Texture2D texture_of(void *pixels, int w, int h)
{
    Image img = { pixels, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    Texture2D t = LoadTextureFromImage(img);
    SetTextureFilter(t, TEXTURE_FILTER_POINT);
    return t;
}

void portrait_init(void)
{
    memset(&g_out, 0, sizeof g_out);
    g_frameTex = texture_of(g_out.px, W, H);
    g_frameImage = (UiImage){ g_frameTex, { 0, 0, W, H } };
    g_last.npc = -1;
}

void portrait_shutdown(void)
{
    for (int i = 0; i < THUMB_CACHE; i++) if (g_thumb[i].tex.id) UnloadTexture(g_thumb[i].tex);
    if (g_frameTex.id) UnloadTexture(g_frameTex);
    memset(g_thumb, 0, sizeof g_thumb);
    for (int i = 0; i < FIGURE_CACHE; i++) g_fig[i].valid = false;
    memset(g_backdropDone, 0, sizeof g_backdropDone);
    g_frameTex = (Texture2D){ 0 };
    g_last.npc = -1;
}

const UiImage *portrait_frame(const struct World *w, int npcIndex, Expression e, float react)
{
    int dx = 0, dy = 0;
    if (react >= 0 && react < 0.36f) {
        bool bad = e == EXPR_ANGRY || e == EXPR_STERN || e == EXPR_DOUBTFUL || e == EXPR_TURNED_AWAY;
        if (bad) dx = ((int)(react / 0.06f) % 2) ? 1 : -1;     /* head shake */
        else dy = react < 0.18f ? -2 : -1;                     /* a little hop */
    }
    if (g_last.npc == npcIndex && g_last.e == (int)e && g_last.dx == dx && g_last.dy == dy) return &g_frameImage;
    Figure *f = figure_for(w, npcIndex);
    compose(&g_out, f, w->npcs[npcIndex].look, e, dx, dy);
    UpdateTexture(g_frameTex, g_out.px);
    g_last.npc = npcIndex;
    g_last.e = (int)e;
    g_last.dx = dx;
    g_last.dy = dy;
    return &g_frameImage;
}

const UiImage *portrait_thumb(const struct World *w, int npcIndex)
{
    Thumb *t = &g_thumb[0];
    for (int i = 0; i < THUMB_CACHE; i++) {
        if (g_thumb[i].valid && g_thumb[i].npc == npcIndex) { g_thumb[i].used = ++g_clock; return &g_thumb[i].img; }
        if (t->valid && (!g_thumb[i].valid || g_thumb[i].used < t->used)) t = &g_thumb[i];
    }
    Figure *f = figure_for(w, npcIndex);
    compose(&g_tmp, f, w->npcs[npcIndex].look, EXPR_NEUTRAL, 0, 0);
    static Color crop[THUMB * THUMB];
    int x0 = HX - THUMB / 2, y0 = HY - 24;
    for (int y = 0; y < THUMB; y++)
        for (int x = 0; x < THUMB; x++) crop[y * THUMB + x] = g_tmp.px[y0 + y][x0 + x];
    if (!t->tex.id) t->tex = texture_of(crop, THUMB, THUMB);
    else UpdateTexture(t->tex, crop);
    t->img = (UiImage){ t->tex, { 0, 0, THUMB, THUMB } };
    t->valid = true;
    t->npc = npcIndex;
    t->used = ++g_clock;
    return &t->img;
}
