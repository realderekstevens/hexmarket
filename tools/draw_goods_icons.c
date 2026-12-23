/* draw_goods_icons.c - draws the goods that the CC0 icon set has no picture
 * for, as 34x34 pixel art in that set's style: a black outline, a flat base
 * colour, a highlight band along the top-left and a shadow band along the
 * bottom-right.
 *
 * Usage: draw_goods_icons <assets/goods directory>
 * Writes grain.png, cane_sugar.png, ... Replace any of them with your own
 * art at any time; the game loads whatever PNG is there. */
#include "raylib.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define N 34

static Color px[N][N];
static unsigned char M[N][N];
static unsigned char g_ink = 1;

static void clear_canvas(void) { memset(px, 0, sizeof px); }
static void m_clear(void) { memset(M, 0, sizeof M); g_ink = 1; }
static int m_at(int x, int y) { return x >= 0 && y >= 0 && x < N && y < N && M[y][x]; }
static void m_set(int x, int y) { if (x >= 0 && y >= 0 && x < N && y < N) M[y][x] = g_ink; }

static void m_ellipse(float cx, float cy, float rx, float ry)
{
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry;
            if (dx * dx + dy * dy <= 1.0f) m_set(x, y);
        }
}

static void m_rrect(float x0, float y0, float w, float h, float r)
{
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float qx = x + 0.5f, qy = y + 0.5f;
            if (qx < x0 || qx > x0 + w || qy < y0 || qy > y0 + h) continue;
            float cx = fminf(fmaxf(qx, x0 + r), x0 + w - r), cy = fminf(fmaxf(qy, y0 + r), y0 + h - r);
            if ((qx - cx) * (qx - cx) + (qy - cy) * (qy - cy) <= r * r) m_set(x, y);
        }
}

static float edge(Vector2 a, Vector2 b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); }

static void m_tri(float ax, float ay, float bx, float by, float cx, float cy)
{
    Vector2 a = { ax, ay }, b = { bx, by }, c = { cx, cy };
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float qx = x + 0.5f, qy = y + 0.5f;
            float e0 = edge(a, b, qx, qy), e1 = edge(b, c, qx, qy), e2 = edge(c, a, qx, qy);
            if ((e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0)) m_set(x, y);
        }
}

static void m_line(float x0, float y0, float x1, float y1, float r)
{
    float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float qx = x + 0.5f, qy = y + 0.5f;
            float t = len2 > 0 ? fminf(fmaxf(((qx - x0) * dx + (qy - y0) * dy) / len2, 0), 1) : 0;
            float ex = x0 + t * dx - qx, ey = y0 + t * dy - qy;
            if (ex * ex + ey * ey <= r * r) m_set(x, y);
        }
}

/* Paints the mask: black outline, then the fill with a highlight band
 * `band` pixels deep on the top-left edge and a shadow band on the
 * bottom-right. band 0 = flat. */
static void paint(Color base, int band, int outline)
{
    Color hi = ColorBrightness(base, 0.20f), lo = ColorBrightness(base, -0.22f);
    if (outline)
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++)
                if (!M[y][x] && (m_at(x - 1, y) || m_at(x + 1, y) || m_at(x, y - 1) || m_at(x, y + 1))) px[y][x] = BLACK;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            if (!M[y][x]) continue;
            Color c = base;
            if (band > 0) {
                int shadow = 0, light = 0;
                for (int k = 1; k <= band; k++) {
                    if (!m_at(x + k, y + k) || !m_at(x, y + k + 1)) shadow = 1;
                    if (!m_at(x - k, y - k) || !m_at(x, y - k - 1)) light = 1;
                }
                if (shadow) c = lo;
                else if (light) c = hi;
            }
            px[y][x] = c;
        }
}

static void dot(int x, int y, Color c) { if (x >= 0 && y >= 0 && x < N && y < N) px[y][x] = c; }
static Color rgb(int r, int g, int b) { return (Color){ (unsigned char)r, (unsigned char)g, (unsigned char)b, 255 }; }

/* ------------------------------------------------------------ the goods */

static void grain(void)
{
    Color wheat = rgb(226, 186, 92);
    for (int i = -1; i <= 1; i++) {             /* ears poking out of the sack */
        m_clear();
        m_line(17 + i * 4, 12, 17 + i * 7, 3, 0.7f);
        m_ellipse(17 + i * 7.5f, 4, 2, 3);
        paint(wheat, 1, 1);
    }
    m_clear();
    m_ellipse(17, 22, 11, 9.5f);
    m_rrect(11, 11, 12, 8, 3);
    paint(rgb(196, 164, 112), 2, 1);
    m_clear();
    m_rrect(11, 14, 12, 3, 1);
    paint(rgb(120, 82, 52), 1, 1);
    for (int y = 20; y < 30; y += 3) dot(14 + (y % 2), y, rgb(170, 138, 90));
    for (int y = 21; y < 30; y += 3) dot(21, y, rgb(170, 138, 90));
}

static void cane_sugar(void)
{
    m_clear();
    m_tri(17, 3, 8, 27, 26, 27);
    m_ellipse(17, 27, 9, 3);
    paint(rgb(240, 236, 228), 2, 1);
    m_clear();
    m_rrect(7, 22, 20, 8, 3);
    paint(rgb(70, 104, 176), 2, 1);
    m_clear();
    m_rrect(7, 21, 20, 2, 1);
    paint(rgb(200, 170, 90), 0, 1);
}

static void cinnamon(void)
{
    for (int i = -1; i <= 1; i++) {
        float o = i * 5.0f;
        m_clear();
        m_line(7 + o, 25 - o * 0.2f + 2, 25 + o * 0.6f, 7 + o + 2, 2.4f);
        paint(rgb(168, 96, 54), 1, 1);
        m_clear();
        m_ellipse(25 + o * 0.6f, 7 + o + 2, 2.2f, 2.2f);
        paint(rgb(124, 66, 36), 0, 1);
        dot((int)(25 + o * 0.6f), (int)(7 + o + 2), rgb(190, 120, 72));
    }
    m_clear();
    m_line(12, 12, 21, 23, 1.0f);
    paint(rgb(224, 210, 170), 0, 1);
}

static void saffron(void)
{
    m_clear();
    m_line(17, 18, 16, 31, 1.0f);
    m_ellipse(12, 27, 4, 1.6f);
    paint(rgb(96, 150, 80), 1, 1);
    Color petal = rgb(156, 96, 196);
    m_clear(); m_ellipse(11, 12, 4.5f, 7); paint(petal, 1, 1);
    m_clear(); m_ellipse(23, 12, 4.5f, 7); paint(petal, 1, 1);
    m_clear(); m_ellipse(17, 11, 5, 8.5f); paint(ColorBrightness(petal, 0.1f), 2, 1);
    for (int i = -1; i <= 1; i++) {             /* the red stigmas */
        m_clear();
        m_line(17, 15, 17 + i * 4, 4, 0.6f);
        paint(rgb(214, 54, 40), 0, 1);
    }
}

static void frankincense(void)
{
    static const float TEARS[][3] = { { 10, 26, 4 }, { 17, 27, 4.5f }, { 24, 26, 4 }, { 13, 21, 3.6f }, { 21, 21, 3.8f }, { 17, 16, 3.4f } };
    for (int i = 0; i < 6; i++) {
        m_clear();
        m_ellipse(TEARS[i][0], TEARS[i][1], TEARS[i][2], TEARS[i][2] * 0.8f);
        paint(i % 2 ? rgb(236, 206, 128) : rgb(222, 188, 104), 1, 1);
        dot((int)TEARS[i][0] - 1, (int)TEARS[i][1] - 1, rgb(252, 240, 200));
    }
    for (int y = 3; y < 12; y++) dot(17 + (int)lroundf(2 * sinf(y * 0.9f)), y, rgb(190, 196, 206));   /* smoke */
}

static void raw_wool(void)
{
    static const float PUFFS[][3] = { { 10, 20, 6 }, { 17, 15, 7 }, { 24, 20, 6 }, { 13, 25, 5.5f }, { 21, 25, 5.5f } };
    m_clear();
    for (int i = 0; i < 5; i++) m_ellipse(PUFFS[i][0], PUFFS[i][1], PUFFS[i][2], PUFFS[i][2]);
    paint(rgb(232, 224, 204), 2, 1);
    static const int CURLS[][2] = { { 12, 18 }, { 18, 13 }, { 22, 19 }, { 15, 23 }, { 20, 25 }, { 25, 22 }, { 9, 22 } };
    for (int i = 0; i < 7; i++) { dot(CURLS[i][0], CURLS[i][1], rgb(196, 186, 162)); dot(CURLS[i][0] + 1, CURLS[i][1] + 1, rgb(196, 186, 162)); }
}

static void cotton(void)
{
    m_clear();
    m_line(17, 22, 18, 32, 1.0f);
    paint(rgb(110, 80, 52), 0, 1);
    m_clear();
    m_tri(8, 26, 17, 18, 26, 26);
    m_tri(11, 16, 17, 24, 23, 16);
    paint(rgb(120, 86, 56), 1, 1);
    static const float PUFFS[][3] = { { 11, 15, 5.5f }, { 23, 15, 5.5f }, { 17, 10, 6 }, { 17, 19, 5.5f } };
    for (int i = 0; i < 4; i++) {
        m_clear();
        m_ellipse(PUFFS[i][0], PUFFS[i][1], PUFFS[i][2], PUFFS[i][2]);
        paint(rgb(244, 242, 236), 2, 1);
    }
}

static void timber(void)
{
    static const float LOGS[][2] = { { 10, 24 }, { 24, 24 }, { 17, 12 } };
    for (int i = 0; i < 3; i++) {
        float x = LOGS[i][0], y = LOGS[i][1];
        m_clear();
        m_ellipse(x, y, 7, 7);
        paint(rgb(112, 74, 44), 1, 1);
        m_clear();
        m_ellipse(x, y, 5, 5);
        paint(rgb(212, 170, 112), 0, 0);
        m_clear();
        g_ink = 1;
        for (int yy = 0; yy < N; yy++)
            for (int xx = 0; xx < N; xx++) {
                float d = hypotf(xx + 0.5f - x, yy + 0.5f - y);
                if (d > 2.4f && d < 3.3f) dot(xx, yy, rgb(176, 132, 82));
            }
        dot((int)x, (int)y, rgb(150, 108, 64));
    }
}

static void porcelain(void)
{
    Color white = rgb(238, 240, 246), blue = rgb(46, 80, 168);
    m_clear();
    m_ellipse(17, 21, 10, 9);
    m_rrect(12, 4, 10, 12, 2);
    m_rrect(10, 3, 14, 3, 1);
    m_rrect(12, 27, 10, 4, 1);
    paint(white, 2, 1);
    for (int x = 9; x <= 25; x++) { dot(x, 18, blue); if (x % 3 == 0) { dot(x, 21, blue); dot(x, 22, blue); } dot(x, 25, blue); }
    for (int x = 13; x <= 21; x++) dot(x, 8, blue);
    for (int x = 13; x <= 21; x += 2) dot(x, 11, blue);
}

static void candles(void)
{
    Color wax = rgb(236, 206, 120);
    struct { float x, top; } C[] = { { 12, 11 }, { 21, 6 } };
    for (int i = 0; i < 2; i++) {
        m_clear();
        m_rrect(C[i].x - 4, C[i].top, 8, 30 - C[i].top, 1);
        paint(wax, 1, 1);
        m_clear();
        m_ellipse(C[i].x, C[i].top - 3.5f, 2.2f, 3.4f);
        paint(rgb(250, 170, 60), 0, 1);
        dot((int)C[i].x, (int)(C[i].top - 3), rgb(255, 236, 150));
        dot((int)C[i].x, (int)C[i].top - 1, rgb(40, 32, 30));                 /* wick */
        dot((int)C[i].x + 2, (int)C[i].top + 1, ColorBrightness(wax, 0.3f));  /* a drip */
        dot((int)C[i].x + 2, (int)C[i].top + 2, ColorBrightness(wax, 0.3f));
    }
    m_clear();
    m_rrect(6, 29, 22, 3, 1);
    paint(rgb(150, 110, 70), 0, 1);
}

static void packhorse(void)
{
    Color coat = rgb(146, 92, 56), mane = rgb(54, 36, 28);
    m_clear();
    m_line(9, 26, 9, 31, 1.2f); m_line(13, 26, 13, 31, 1.2f);        /* legs */
    m_line(22, 26, 22, 31, 1.2f); m_line(26, 26, 26, 31, 1.2f);
    m_ellipse(17, 21, 11, 6);                                       /* body */
    m_line(25, 18, 29, 9, 3);                                       /* neck */
    m_rrect(27, 6, 6, 5, 2);                                        /* head */
    paint(coat, 1, 1);
    m_clear();
    m_line(26, 14, 28, 6, 1);                                       /* mane */
    m_line(6, 19, 3, 27, 1.2f);                                     /* tail */
    paint(mane, 0, 1);
    dot(30, 7, BLACK);                                              /* eye */
    m_clear();
    m_rrect(8, 12, 7, 9, 2);                                        /* packs */
    m_rrect(17, 12, 7, 9, 2);
    paint(rgb(186, 150, 96), 1, 1);
    m_clear();
    m_rrect(6, 14, 20, 2, 1);
    paint(rgb(110, 76, 46), 0, 1);
}

static void camel(void)
{
    Color coat = rgb(206, 166, 106);
    m_clear();
    m_line(10, 25, 10, 32, 1.1f); m_line(13, 25, 13, 32, 1.1f);
    m_line(21, 25, 21, 32, 1.1f); m_line(24, 25, 24, 32, 1.1f);
    m_ellipse(17, 21, 10, 5.5f);                                    /* body */
    m_ellipse(16, 15, 6, 6);                                        /* hump */
    m_line(25, 21, 28, 11, 1.8f);                                   /* neck */
    m_rrect(26, 8, 7, 4, 2);                                        /* head */
    paint(coat, 1, 1);
    m_clear();
    m_line(7, 19, 5, 25, 0.8f);                                     /* tail */
    paint(rgb(150, 110, 64), 0, 1);
    dot(29, 9, BLACK);
    m_clear();                                                      /* a saddle blanket */
    m_rrect(11, 10, 10, 4, 1);
    paint(rgb(176, 56, 56), 0, 1);
}


/* ------------------------------------------------------------ Hanse goods */

static void stockfish(void)
{
    Color fish = rgb(198, 182, 150);
    for (int i = 0; i < 2; i++) {               /* split, dried cod hung by the tail */
        float x = 11 + i * 12;
        m_clear();
        m_tri(x - 3.5f, 4, x + 3.5f, 4, x, 9);
        m_ellipse(x, 19, 4.6f, 11);
        paint(i ? ColorBrightness(fish, -0.08f) : fish, 1, 1);
        for (int y = 12; y < 28; y += 2) dot((int)x, y, rgb(150, 130, 100));
        dot((int)x - 2, 25, rgb(120, 104, 84));
    }
    m_clear();
    m_rrect(3, 3, 28, 2.6f, 1);
    paint(rgb(120, 82, 52), 0, 1);
}

static void wax(void)
{
    Color w = rgb(226, 182, 66);
    m_clear();
    m_rrect(5, 13, 24, 13, 4);
    m_ellipse(17, 14, 12, 5);
    paint(ColorBrightness(w, -0.12f), 1, 1);
    m_clear();
    m_ellipse(17, 14, 11, 4.4f);
    paint(w, 1, 0);
    m_clear();                                  /* the town's seal pressed in */
    m_ellipse(17, 14, 4, 1.8f);
    paint(rgb(176, 124, 40), 0, 0);
    dot(17, 14, rgb(236, 206, 110));
}

static void pitch(void)
{
    Color wood = rgb(124, 82, 48);
    m_clear();
    m_rrect(7, 7, 20, 24, 7);
    paint(wood, 2, 1);
    for (int x = 11; x < 25; x += 4) for (int y = 9; y < 29; y++) dot(x, y, ColorBrightness(wood, -0.25f));
    for (int k = 0; k < 2; k++) {               /* iron hoops */
        m_clear();
        m_rrect(6.5f, 12 + k * 10, 21, 2.2f, 1);
        paint(rgb(70, 66, 70), 0, 1);
    }
    m_clear();                                  /* the open head, brimming with tar */
    m_ellipse(17, 7, 9, 3);
    m_rrect(11, 7, 2.4f, 6, 1);
    m_rrect(21, 7, 2.4f, 4, 1);
    paint(rgb(28, 24, 24), 0, 1);
    dot(15, 6, rgb(90, 84, 80)); dot(16, 6, rgb(90, 84, 80));
}

static void beer(void)
{
    Color wood = rgb(176, 124, 66);
    m_clear();
    m_line(24, 14, 29, 16, 1.4f);
    m_line(29, 16, 28, 25, 1.4f);
    m_line(28, 25, 24, 26, 1.4f);
    paint(ColorBrightness(wood, -0.2f), 0, 1);
    m_clear();
    m_rrect(8, 10, 17, 21, 2);
    paint(wood, 2, 1);
    for (int x = 12; x < 23; x += 4) for (int y = 12; y < 30; y++) dot(x, y, ColorBrightness(wood, -0.18f));
    for (int k = 0; k < 2; k++) {
        m_clear();
        m_rrect(7.5f, 13 + k * 12, 18, 2, 1);
        paint(rgb(86, 80, 84), 0, 1);
    }
    static const float FOAM[][3] = { { 11, 9, 3.4f }, { 16.5f, 7.5f, 4 }, { 22, 9, 3.4f } };
    m_clear();
    for (int i = 0; i < 3; i++) m_ellipse(FOAM[i][0], FOAM[i][1], FOAM[i][2], FOAM[i][2] * 0.85f);
    paint(rgb(246, 238, 214), 1, 1);
}

static void flax(void)
{
    Color stalk = rgb(204, 186, 118);
    m_clear();                                  /* a sheaf of stalks, tied, outlined as one */
    for (int i = -3; i <= 3; i++) m_line(17 + i * 1.1f, 31, 17 + i * 2.6f, 8, 0.8f);
    paint(stalk, 0, 1);
    for (int i = -3; i <= 3; i += 2)            /* darker stalks between the light ones */
        for (int y = 9; y < 31; y++) {
            float f = (31.0f - y) / 23.0f;
            dot((int)lroundf(17 + (i + 1) * (1.1f + 1.5f * f) - 0.5f), y, ColorBrightness(stalk, -0.22f));
        }
    for (int i = -3; i <= 3; i += 2) {          /* little blue flowers */
        m_clear();
        m_ellipse(17 + i * 2.8f, 6 - (i == -1 || i == 1) * 2, 2.2f, 2.2f);
        paint(rgb(104, 140, 214), 0, 1);
        dot((int)(17 + i * 2.8f), 6 - (i == -1 || i == 1) * 2, rgb(236, 230, 170));
    }
    m_clear();
    m_rrect(12, 19, 10, 3, 1);
    paint(rgb(120, 82, 52), 0, 1);
}

static void tin(void)
{
    Color metal = rgb(178, 188, 202);
    static const float BARS[][2] = { { 10, 25 }, { 24, 25 }, { 17, 16 } };
    for (int i = 0; i < 3; i++) {               /* cast ingots, stacked */
        float x = BARS[i][0], y = BARS[i][1];
        m_clear();
        m_tri(x - 8, y + 4, x + 8, y + 4, x + 5.5f, y - 4);
        m_tri(x - 8, y + 4, x + 5.5f, y - 4, x - 5.5f, y - 4);
        paint(metal, 1, 1);
        m_clear();
        m_rrect(x - 5, y - 4, 10, 2, 0.5f);
        paint(ColorBrightness(metal, 0.25f), 0, 0);
        dot((int)x - 2, (int)y + 1, rgb(140, 150, 166));
        dot((int)x + 1, (int)y + 1, rgb(140, 150, 166));
    }
}

/* ------------------------------------------------------------ the wasteland */

#define E(x, y, rx, ry, c, b) do { m_clear(); m_ellipse(x, y, rx, ry); paint(c, b, 1); } while (0)
#define B(x, y, w, h, r, c, b) do { m_clear(); m_rrect(x, y, w, h, r); paint(c, b, 1); } while (0)
#define FLAT(x, y, w, h, c) do { m_clear(); m_rrect(x, y, w, h, 0.5f); paint(c, 0, 0); } while (0)
#define L(x0, y0, x1, y1, r, c) do { m_clear(); m_line(x0, y0, x1, y1, r); paint(c, 1, 1); } while (0)
#define STEEL rgb(150, 156, 166)
#define DARK rgb(58, 58, 64)
#define RUST rgb(172, 96, 58)
#define COPPER rgb(208, 122, 66)
#define BRASS rgb(222, 178, 84)

static void loose_rounds(void)
{
    for (int i = 0; i < 3; i++) {
        float x = 8 + i * 9, y = 8 + (i == 1 ? -3 : 0);
        E(x, y + 3, 2.6f, 5, COPPER, 1);
        B(x - 3, y + 5, 6, 15, 1, BRASS, 1);
        B(x - 3.5f, y + 19, 7, 2.5f, 0.5f, BRASS, 0);
    }
}
static void batteries(void)
{
    for (int i = 0; i < 2; i++) {
        float x = 7 + i * 12, y = 7 + i * 2;
        B(x + 2, y - 3, 4, 4, 1, STEEL, 0);
        B(x, y, 8, 22, 1.5f, DARK, 1);
        FLAT(x, y + 2, 8, 6, COPPER);
    }
}
static void silver_dollars(void)
{
    E(21, 21, 9.5f, 9.5f, STEEL, 2);
    E(13, 13, 10, 10, rgb(196, 202, 212), 2);
    m_clear(); m_tri(13, 7, 10, 18, 16, 18); m_tri(6, 11, 20, 11, 13, 16); paint(rgb(128, 134, 146), 0, 0);   /* a lone star */
}
static void scrap_metal(void)
{
    B(4, 19, 26, 10, 1, RUST, 2);
    m_clear(); m_tri(6, 20, 14, 5, 20, 20); paint(STEEL, 2, 1);
    L(17, 21, 28, 7, 2, rgb(124, 84, 62));
    E(23, 21, 5, 5, STEEL, 1); E(23, 21, 1.6f, 1.6f, DARK, 0);
}
static void copper_wire(void)
{
    E(17, 17, 13, 13, COPPER, 2); E(17, 17, 10, 10, rgb(178, 98, 50), 1); E(17, 17, 7, 7, COPPER, 1);
    m_clear(); m_ellipse(17, 17, 4, 4); paint(BLACK, 0, 0);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) if (M[y][x]) px[y][x] = BLANK;
    L(26, 26, 31, 30, 1.2f, COPPER);
}
static void circuit_boards(void)
{
    B(4, 6, 26, 22, 1, rgb(54, 128, 84), 1);
    B(12, 12, 9, 9, 0.5f, DARK, 1);
    for (int i = 0; i < 4; i++) { FLAT(6, 9 + i * 4.5f, 4, 1.2f, BRASS); FLAT(24, 9 + i * 4.5f, 4, 1.2f, BRASS); FLAT(7 + i * 6, 25, 2, 2, BRASS); }
}
static void solar_panels(void)
{
    L(17, 22, 17, 31, 1.4f, STEEL);
    B(2, 6, 30, 18, 1, STEEL, 0);
    for (int i = 0; i < 4; i++) for (int j = 0; j < 2; j++) FLAT(3.5f + i * 7, 7.5f + j * 8, 6, 7, rgb(46, 84, 150));
    for (int i = 0; i < 4; i++) dot(5 + i * 7, 9, rgb(150, 190, 236));
}
static void alternators(void)
{
    E(17, 18, 13, 12, STEEL, 2);
    for (int i = 0; i < 4; i++) FLAT(8 + i * 5, 12, 2, 12, DARK);
    E(17, 18, 5, 5, rgb(110, 114, 124), 1); E(17, 18, 1.8f, 1.8f, DARK, 0);
    B(3, 3, 7, 6, 1, STEEL, 1); B(24, 3, 7, 6, 1, STEEL, 1);
}
static void radiators(void)
{
    B(3, 6, 28, 23, 1, STEEL, 1); FLAT(6, 10, 22, 15, DARK);
    for (int i = 0; i < 6; i++) FLAT(7 + i * 3.6f, 10, 1.6f, 15, rgb(120, 126, 136));
    B(14, 2, 7, 4, 1, RUST, 1);
}
static void spark_plugs(void)
{
    for (int i = 0; i < 2; i++) {
        float x = 11 + i * 12;
        B(x - 1.5f, 2, 3, 4, 1, STEEL, 0); B(x - 3, 6, 6, 10, 1.5f, rgb(236, 232, 222), 1);
        B(x - 5, 16, 10, 5, 0.5f, STEEL, 1); B(x - 3, 21, 6, 7, 0.5f, rgb(120, 126, 136), 1); L(x - 1, 30, x + 2, 30, 0.8f, STEEL);
    }
}
static void carburetors(void)
{
    B(8, 14, 18, 14, 2, rgb(168, 160, 142), 2); E(17, 9, 10, 5.5f, STEEL, 1); E(17, 9, 6, 2.8f, DARK, 0);
    B(2, 18, 6, 5, 1, BRASS, 1); L(26, 17, 31, 24, 1.3f, STEEL); E(17, 21, 3, 3, BRASS, 1);
}
static void tires(void)
{
    E(17, 17, 14, 14, DARK, 2);
    for (int i = 0; i < 16; i++) dot((int)(17 + 12.4f * cosf(i * 0.3927f)), (int)(17 + 12.4f * sinf(i * 0.3927f)), rgb(104, 104, 112));
    E(17, 17, 7.5f, 7.5f, STEEL, 1); E(17, 17, 2.4f, 2.4f, DARK, 0);
}
static void steering_wheels(void)
{
    Color c = rgb(92, 62, 48);
    m_clear(); m_ellipse(17, 17, 14, 14); paint(c, 2, 1);
    m_clear(); m_ellipse(17, 17, 9.5f, 9.5f); paint(BLACK, 0, 0);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) if (M[y][x]) { float dx = x + 0.5f - 17, dy = y + 0.5f - 17; if (dx * dx + dy * dy < 72) px[y][x] = BLANK; }
    L(8, 16, 26, 16, 1.6f, STEEL); L(17, 17, 17, 26, 1.6f, STEEL); E(17, 17, 4, 4, c, 1);
}
static void hand_tools(void)
{
    L(8, 27, 24, 9, 2.2f, STEEL); E(25, 8, 5, 5, STEEL, 1); FLAT(25, 3, 4, 5, BLACK);
    L(10, 9, 17, 16, 1.2f, STEEL); L(19, 19, 27, 28, 2.8f, rgb(190, 62, 50));
}
static void duct_tape(void)
{
    E(17, 17, 14, 13, rgb(166, 170, 178), 2); E(17, 17, 7.5f, 7, rgb(182, 146, 100), 1);
    m_clear(); m_ellipse(17, 17, 5.2f, 4.8f); for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) if (M[y][x]) px[y][x] = BLANK;
    B(24, 24, 8, 5, 0.5f, rgb(166, 170, 178), 1);
}
static void gasoline(void)
{
    L(9, 5, 19, 5, 1.6f, rgb(150, 44, 38)); L(24, 8, 30, 3, 1.8f, BRASS);
    B(5, 8, 22, 23, 2, rgb(200, 60, 48), 2);
    m_clear(); m_line(10, 14, 22, 26, 1); m_line(22, 14, 10, 26, 1); paint(rgb(150, 44, 38), 0, 0);
}
static void canned_food(void)
{
    B(7, 6, 20, 24, 3, STEEL, 2); FLAT(7, 11, 20, 13, rgb(196, 74, 58)); FLAT(7, 16, 20, 3, rgb(238, 226, 196)); E(17, 6, 10, 3, rgb(196, 200, 208), 1);
}
static void corn(void)
{
    E(17, 14, 5.5f, 12, rgb(240, 200, 76), 1);
    for (int y = 5; y < 24; y += 3) for (int x = 14; x < 22; x += 3) dot(x, y, rgb(196, 150, 44));
    m_clear(); m_tri(17, 32, 6, 14, 14, 24); m_tri(17, 32, 28, 14, 20, 24); m_ellipse(17, 27, 6, 5); paint(rgb(112, 150, 72), 1, 1);
}
static void clean_water(void)
{
    B(13, 2, 8, 5, 1, rgb(70, 120, 190), 1); B(8, 8, 18, 23, 4, rgb(150, 204, 232), 2); FLAT(8, 16, 18, 7, rgb(240, 246, 250));
    m_clear(); m_ellipse(17, 20.5f, 2, 2); m_tri(17, 16, 15, 20, 19, 20); paint(rgb(70, 120, 190), 0, 0);
}
static void whiskey(void)
{
    B(14, 2, 6, 5, 1, rgb(122, 82, 50), 1); B(14, 7, 6, 6, 0.5f, rgb(196, 124, 52), 0); B(8, 12, 18, 19, 3, rgb(204, 128, 50), 2);
    FLAT(10, 18, 14, 8, rgb(238, 226, 196)); FLAT(12, 20, 10, 1, DARK); FLAT(13, 23, 8, 1, DARK);
}
static void coffee(void)
{
    B(6, 9, 22, 22, 2, rgb(120, 52, 44), 2); E(17, 9, 11, 3.4f, STEEL, 1); E(17, 20, 6, 7, rgb(238, 226, 196), 0);
    m_clear(); m_ellipse(17, 20, 3.2f, 4.6f); paint(rgb(84, 54, 38), 0, 0); m_clear(); m_line(16, 16, 18, 24, 0.6f); paint(rgb(180, 130, 96), 0, 0);
}
static void antibiotics(void)
{
    B(9, 3, 16, 6, 1, rgb(240, 240, 240), 1); B(8, 9, 18, 22, 2.5f, rgb(226, 130, 48), 2); FLAT(8, 14, 18, 11, rgb(244, 240, 232));
    FLAT(15.5f, 15.5f, 3, 8, rgb(204, 56, 56)); FLAT(13, 18, 8, 3, rgb(204, 56, 56));
}
static void iodine_pills(void)
{
    B(3, 8, 28, 19, 2, rgb(198, 204, 212), 1);
    for (int i = 0; i < 3; i++) for (int j = 0; j < 2; j++) E(9 + i * 8, 13.5f + j * 8, 2.8f, 2.8f, rgb(232, 210, 74), 1);
}
static void seed_packets(void)
{
    B(12, 3, 17, 24, 1, rgb(120, 156, 84), 1); B(5, 6, 18, 25, 1, rgb(236, 222, 184), 1); FLAT(5, 8, 18, 4, rgb(112, 150, 72));
    L(14, 28, 14, 19, 0.8f, rgb(84, 122, 56)); E(11, 19, 3, 2, rgb(112, 150, 72), 0); E(17, 17, 3, 2, rgb(112, 150, 72), 0);
}
static void blue_jeans(void)
{
    Color d = rgb(66, 96, 150);
    m_clear(); m_rrect(8, 3, 18, 10, 1); m_tri(8, 10, 5, 31, 16, 12); m_tri(5, 31, 14, 31, 16, 11); m_tri(26, 10, 29, 31, 18, 12); m_tri(29, 31, 20, 31, 18, 11); paint(d, 1, 1);
    FLAT(8, 3, 18, 2.5f, rgb(48, 72, 118)); dot(17, 4, BRASS); dot(11, 8, BRASS); dot(23, 8, BRASS);
}
static void leather_jackets(void)
{
    Color c = rgb(92, 62, 46);
    L(8, 10, 4, 25, 3, c); L(26, 10, 30, 25, 3, c); B(8, 5, 18, 25, 3, c, 2);
    m_clear(); m_tri(12, 5, 22, 5, 17, 13); paint(rgb(226, 214, 190), 0, 1); L(17, 14, 17, 28, 0.6f, STEEL);
}
static void hunting_rifles(void)
{
    L(12, 20, 31, 4, 1.1f, DARK); L(4, 29, 17, 17, 2.8f, rgb(140, 88, 50)); L(13, 12, 22, 5, 1.4f, STEEL); L(15, 21, 17, 24, 0.8f, DARK);
}
static void paperbacks(void)
{
    B(4, 23, 25, 7, 1, rgb(70, 110, 150), 1); B(6, 15, 24, 7, 1, rgb(190, 84, 62), 1); B(3, 7, 24, 7, 1, rgb(212, 172, 84), 1);
    for (int i = 0; i < 3; i++) FLAT(24 - (i == 0) + (i == 1) * 2, 8.5f + i * 8, 3, 4, rgb(238, 226, 196));
}
static void repair_manuals(void)
{
    B(6, 3, 22, 28, 1, rgb(58, 92, 132), 2); FLAT(6, 3, 4, 28, rgb(40, 66, 98)); FLAT(12, 7, 14, 5, rgb(238, 226, 196));
    E(19, 21, 5.5f, 5.5f, STEEL, 1); E(19, 21, 2, 2, rgb(58, 92, 132), 0);
}
static void guitars(void)
{
    L(19, 15, 28, 5, 1.4f, rgb(110, 70, 42)); B(26, 1, 6, 6, 1, rgb(80, 52, 34), 1);
    m_clear(); m_ellipse(11, 23, 8.5f, 8); m_ellipse(17, 17, 6, 6); paint(rgb(206, 134, 66), 2, 1); E(14, 20, 2.8f, 2.8f, DARK, 0); L(8, 24, 11, 27, 0.7f, DARK);
}
static void dirt_bike(void)
{
    for (int i = 0; i < 2; i++) { E(7 + i * 20, 24, 6.2f, 6.2f, DARK, 1); E(7 + i * 20, 24, 3, 3, STEEL, 0); }
    L(7, 24, 15, 16, 1.2f, STEEL); L(27, 24, 22, 9, 1.2f, STEEL); B(12, 18, 9, 7, 1.5f, rgb(120, 126, 136), 1);
    m_clear(); m_rrect(13, 11, 10, 6, 2); paint(rgb(214, 88, 44), 1, 1); L(4, 13, 13, 13, 1.4f, DARK); L(20, 7, 25, 8, 1, DARK);
}

static const struct { const char *file; void (*draw)(void); } ICONS[] = {
    { "grain", grain }, { "cane_sugar", cane_sugar }, { "cinnamon", cinnamon }, { "saffron", saffron },
    { "frankincense", frankincense }, { "raw_wool", raw_wool }, { "cotton", cotton }, { "timber", timber },
    { "porcelain", porcelain }, { "beeswax_candles", candles }, { "packhorse", packhorse }, { "camel", camel },
    { "stockfish", stockfish }, { "wax", wax }, { "pitch_and_tar", pitch }, { "beer", beer }, { "flax", flax }, { "tin", tin },
    { "loose_rounds", loose_rounds }, { "batteries", batteries }, { "silver_dollars", silver_dollars }, { "scrap_metal", scrap_metal },
    { "copper_wire", copper_wire }, { "circuit_boards", circuit_boards }, { "solar_panels", solar_panels }, { "alternators", alternators },
    { "radiators", radiators }, { "spark_plugs", spark_plugs }, { "carburetors", carburetors }, { "tires", tires },
    { "steering_wheels", steering_wheels }, { "hand_tools", hand_tools }, { "duct_tape", duct_tape }, { "gasoline", gasoline },
    { "canned_food", canned_food }, { "corn", corn }, { "clean_water", clean_water }, { "whiskey", whiskey },
    { "coffee", coffee }, { "antibiotics", antibiotics }, { "iodine_pills", iodine_pills }, { "seed_packets", seed_packets },
    { "blue_jeans", blue_jeans }, { "leather_jackets", leather_jackets }, { "hunting_rifles", hunting_rifles }, { "paperbacks", paperbacks },
    { "repair_manuals", repair_manuals }, { "guitars", guitars }, { "dirt_bike", dirt_bike },
};

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s <assets/goods directory>\n", argv[0]); return 1; }
    SetTraceLogLevel(LOG_WARNING);
    for (size_t i = 0; i < sizeof ICONS / sizeof ICONS[0]; i++) {
        clear_canvas();
        ICONS[i].draw();
        Image img = { px, N, N, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
        char path[1024];
        snprintf(path, sizeof path, "%s/%s.png", argv[1], ICONS[i].file);
        if (!ExportImage(img, path)) { fprintf(stderr, "could not write %s\n", path); return 1; }
    }
    printf("wrote %zu icons to %s\n", sizeof ICONS / sizeof ICONS[0], argv[1]);
    return 0;
}
