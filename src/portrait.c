/* portrait.c - placeholder portrait art and its caches. */
#include "portrait.h"
#include "world.h"
#include "rlgl.h"

#include <math.h>
#include <string.h>

#define FIGURE_CACHE 16
#define THUMB_CACHE  40
#define THUMB_SIZE   128

typedef struct CacheSlot { int npc; RenderTexture2D rt; unsigned used; } CacheSlot;

static CacheSlot g_figures[FIGURE_CACHE], g_thumbs[THUMB_CACHE];
static RenderTexture2D g_backdrops[R_COUNT];
static bool g_backdropDone[R_COUNT];
static RenderTexture2D g_frame;
static UiImage g_frameImage, g_thumbImages[THUMB_CACHE];
static unsigned g_clock;

/* ------------------------------------------------------------ palettes */

static const Color SKIN[LOOK_SKINS] = {
    { 241, 212, 190, 255 }, { 226, 186, 152, 255 }, { 198, 150, 110, 255 },
    { 168, 118,  82, 255 }, { 128,  86,  58, 255 }, {  96,  64,  44, 255 },
};
static const Color HAIR[6] = {
    { 35, 30, 30, 255 }, { 70, 48, 36, 255 }, { 110, 78, 52, 255 }, { 140, 70, 40, 255 }, { 196, 166, 108, 255 }, { 150, 150, 152, 255 },
};
/* Clothing colour per profession. */
static const Color CLOTH[PROF_COUNT] = {
    [PROF_MERCHANT]     = {  94, 129, 172, 255 },
    [PROF_BLACKSMITH]   = {  90,  80,  72, 255 },
    [PROF_WEAVER]       = { 163,  92, 128, 255 },
    [PROF_FARMER]       = { 150, 135,  90, 255 },
    [PROF_INNKEEPER]    = { 140,  90,  60, 255 },
    [PROF_APOTHECARY]   = {  96, 140, 110, 255 },
    [PROF_PRIEST]       = {  70,  64,  60, 255 },
    [PROF_SCRIBE]       = {  60,  80, 110, 255 },
    [PROF_SOLDIER]      = { 150,  60,  60, 255 },
    [PROF_JEWELLER]     = { 120,  70, 140, 255 },
    [PROF_HORSE_TRADER] = { 120,  96,  70, 255 },
};
static const struct { int rx, ry; } HEADS[LOOK_HEADS] = { { 82, 104 }, { 90, 100 }, { 78, 110 }, { 94, 106 }, { 86, 112 }, { 80, 98 } };

#define HX 420.0f      /* head centre */
#define HY 268.0f

static Color shade(Color c, float f) { return ColorBrightness(c, f); }

/* raylib draws a triangle only with its corners counter-clockwise; draw
 * both windings so the corner order never matters. */
static void tri(Vector2 a, Vector2 b, Vector2 c, Color col)
{
    DrawTriangle(a, b, c, col);
    DrawTriangle(a, c, b, col);
}

/* ------------------------------------------------------------ backdrop */

/* Skyline styles: 0 spires, 1 towers and domes, 2 domes and minarets, 3 tents, 4 tiered roofs. */
static int skyline_style(int realm)
{
    switch (realm) {
    case R_ENGLAND: case R_FRANCE: case R_HRE: return 0;
    case R_ITALY: case R_BYZANTIUM: return 1;
    case R_MAMLUK: case R_ILKHANATE: return 2;
    case R_HORDE: case R_CHAGATAI: return 3;
    default: return 4;
    }
}

static void draw_backdrop(int realm)
{
    Color rc = (Color){ 136, 192, 208, 255 };
    static const Color REALM_TINT[R_COUNT] = {
        { 191, 97, 106, 255 }, { 94, 129, 172, 255 }, { 235, 203, 139, 255 }, { 143, 188, 187, 255 }, { 180, 142, 173, 255 },
        { 208, 135, 112, 255 }, { 136, 192, 208, 255 }, { 214, 170, 100, 255 }, { 163, 190, 140, 255 }, { 210, 120, 140, 255 },
    };
    if (realm >= 0 && realm < R_COUNT) rc = REALM_TINT[realm];
    Color sky = ColorLerp((Color){ 46, 52, 64, 255 }, rc, 0.35f), skyLow = ColorLerp((Color){ 59, 66, 82, 255 }, rc, 0.55f);
    DrawRectangleGradientV(0, 0, PORTRAIT_W, PORTRAIT_H, sky, skyLow);
    Color far = ColorLerp((Color){ 46, 52, 64, 255 }, rc, 0.20f), near = ColorLerp((Color){ 36, 41, 51, 255 }, rc, 0.12f);
    int style = skyline_style(realm);
    for (int layer = 0; layer < 2; layer++) {
        Color c = layer ? near : far;
        float base = layer ? 470 : 430;
        for (int i = 0; i < 13; i++) {
            float x = -20 + i * 70 + (layer ? 35 : 0);
            float w = 50 + (i * 37 % 23), h = 60 + (i * 53 % 70) + layer * 20;
            switch (style) {
            case 0:   /* gabled houses and spires */
                DrawRectangle((int)x, (int)(base - h), (int)w, (int)h + 200, c);
                tri((Vector2){ x - 4, base - h }, (Vector2){ x + w / 2, base - h - 40 }, (Vector2){ x + w + 4, base - h }, c);
                if (i % 3 == 1) tri((Vector2){ x + w / 2 - 8, base - h - 30 }, (Vector2){ x + w / 2, base - h - 120 }, (Vector2){ x + w / 2 + 8, base - h - 30 }, c);
                break;
            case 1:   /* square towers and domes */
                DrawRectangle((int)x, (int)(base - h), (int)w, (int)h + 200, c);
                if (i % 2) DrawCircleSector((Vector2){ x + w / 2, base - h }, w / 2, 180, 360, 16, c);
                else DrawRectangle((int)(x + w * 0.3f), (int)(base - h - 50), (int)(w * 0.4f), 50, c);
                break;
            case 2:   /* domes and minarets */
                DrawRectangle((int)x, (int)(base - h * 0.7f), (int)w, (int)h + 200, c);
                DrawCircleSector((Vector2){ x + w / 2, base - h * 0.7f }, w * 0.45f, 180, 360, 16, c);
                if (i % 3 == 0) {
                    DrawRectangle((int)(x + w + 4), (int)(base - h - 70), 10, (int)h + 270, c);
                    tri((Vector2){ x + w + 2, base - h - 70 }, (Vector2){ x + w + 9, base - h - 95 }, (Vector2){ x + w + 16, base - h - 70 }, c);
                }
                break;
            case 3:   /* tents */
                DrawCircleSector((Vector2){ x + w / 2, base }, w * 0.6f, 180, 360, 16, c);
                DrawRectangle((int)(x - w * 0.1f), (int)base, (int)(w * 1.2f), 200, c);
                break;
            default:  /* tiered roofs */
                DrawRectangle((int)(x + 6), (int)(base - h), (int)(w - 12), (int)h + 200, c);
                for (int k = 0; k < 2; k++) {
                    float y = base - h + k * 30;
                    tri((Vector2){ x - 10, y }, (Vector2){ x + w / 2, y - 22 }, (Vector2){ x + w + 10, y }, c);
                }
                break;
            }
        }
    }
}

/* ------------------------------------------------------------ figure */

static void draw_body(const PortraitParts *p, Color skin)
{
    Color cloth = CLOTH[p->clothing % PROF_COUNT];
    DrawRectangle((int)(HX - 34), (int)(HY + 70), 68, 90, shade(skin, -0.12f));                       /* neck */
    DrawRectangleRounded((Rectangle){ HX - 210, HY + 130, 420, 330 }, 0.45f, 16, cloth);                    /* shoulders */
    tri((Vector2){ HX - 46, HY + 128 }, (Vector2){ HX, HY + 205 }, (Vector2){ HX + 46, HY + 128 }, shade(skin, -0.12f));  /* neckline */
    DrawRectangleRoundedLinesEx((Rectangle){ HX - 210, HY + 130, 420, 330 }, 0.45f, 16, 4, shade(cloth, -0.35f));
    switch (p->clothing) {      /* a prop or detail per profession */
    case PROF_BLACKSMITH: case PROF_INNKEEPER:
        DrawRectangleRounded((Rectangle){ HX - 80, HY + 215, 160, 260 }, 0.2f, 8, p->clothing == PROF_INNKEEPER ? (Color){ 225, 220, 205, 255 } : (Color){ 70, 52, 40, 255 });
        break;
    case PROF_SCRIBE:
        DrawLineEx((Vector2){ HX + 80, HY + 270 }, (Vector2){ HX + 150, HY + 160 }, 6, (Color){ 230, 228, 220, 255 });
        tri((Vector2){ HX + 145, HY + 150 }, (Vector2){ HX + 142, HY + 185 }, (Vector2){ HX + 170, HY + 140 }, (Color){ 230, 228, 220, 255 });
        break;
    case PROF_JEWELLER: case PROF_MERCHANT:
        for (int i = 0; i < 9; i++) DrawCircle((int)(HX - 64 + i * 16), (int)(HY + 200 + 20 * sinf(i * 0.39f)), 6, (Color){ 235, 203, 139, 255 });
        break;
    case PROF_APOTHECARY:
        DrawRectangleRounded((Rectangle){ HX + 100, HY + 220, 34, 54 }, 0.4f, 6, (Color){ 163, 190, 140, 230 });
        break;
    case PROF_WEAVER:
        DrawRectangle((int)(HX - 210), (int)(HY + 250), 420, 26, (Color){ 235, 203, 139, 255 });
        break;
    case PROF_SOLDIER:
        DrawRectangleRounded((Rectangle){ HX - 70, HY + 205, 140, 260 }, 0.1f, 6, (Color){ 230, 225, 210, 255 });
        DrawRectangle((int)(HX - 10), (int)(HY + 215), 20, 120, (Color){ 191, 97, 106, 255 });
        DrawRectangle((int)(HX - 50), (int)(HY + 255), 100, 20, (Color){ 191, 97, 106, 255 });
        break;
    case PROF_HORSE_TRADER: case PROF_FARMER:
        DrawLineEx((Vector2){ HX - 160, HY + 160 }, (Vector2){ HX + 120, HY + 420 }, 10, shade(cloth, -0.4f));
        break;
    default: break;
    }
}

static void draw_hair_back(const PortraitParts *p, Color hair, float rx, float ry)
{
    if (p->headwear == HW_HOOD || p->headwear == HW_TURBAN || p->headwear == HW_HELM) return;
    int style = p->hair;
    if (style == 9) return;                                  /* bald */
    DrawEllipse((int)HX, (int)(HY - 12), rx + 10, ry + 6, hair);
    if (style >= 6)                                          /* long hair to the shoulders */
        DrawRectangleRounded((Rectangle){ HX - rx - 12, HY - 20, (rx + 12) * 2, ry + 90 }, 0.5f, 10, hair);
}

static void draw_hair_front(const PortraitParts *p, Color hair, float rx, float ry)
{
    if (p->headwear == HW_HOOD || p->headwear == HW_TURBAN || p->headwear == HW_HELM || p->headwear == HW_COIF) return;
    int style = p->hair;
    if (style == 9) return;   /* bald */
    float top = HY - ry;
    switch (style % 5) {
    case 0: DrawEllipse((int)HX, (int)(top + 26), rx * 0.92f, 34, hair); break;                       /* straight fringe */
    case 1: DrawEllipse((int)(HX - rx * 0.3f), (int)(top + 28), rx * 0.75f, 36, hair); break;          /* side part */
    case 2: DrawEllipse((int)HX, (int)(top + 16), rx * 0.85f, 24, hair); break;                       /* short crop */
    case 3:                                                                                         /* curls */
        for (int i = 0; i < 7; i++) DrawCircle((int)(HX - rx * 0.8f + i * rx * 0.27f), (int)(top + 22 + (i % 2) * 8), 22, hair);
        break;
    default: DrawEllipse((int)(HX + rx * 0.25f), (int)(top + 30), rx * 0.8f, 40, hair); break;          /* swept */
    }
}

static void draw_headwear_back(const PortraitParts *p, float rx, float ry)
{
    if (p->headwear == HW_HOOD) {
        Color c = p->clothing == PROF_PRIEST ? (Color){ 70, 64, 60, 255 } : (Color){ 110, 92, 70, 255 };
        DrawEllipse((int)HX, (int)(HY + 4), rx + 46, ry + 44, c);
        DrawRectangleRounded((Rectangle){ HX - rx - 60, HY + 40, (rx + 60) * 2, 150 }, 0.5f, 10, c);
    }
}

static void draw_headwear_front(const PortraitParts *p, float rx, float ry)
{
    float top = HY - ry;
    switch (p->headwear) {
    case HW_COIF:
        DrawEllipse((int)HX, (int)(top + 34), rx + 6, 52, (Color){ 232, 228, 216, 255 });
        DrawLineEx((Vector2){ HX - rx, HY }, (Vector2){ HX - rx * 0.6f, HY + ry * 0.9f }, 6, (Color){ 232, 228, 216, 255 });
        DrawLineEx((Vector2){ HX + rx, HY }, (Vector2){ HX + rx * 0.6f, HY + ry * 0.9f }, 6, (Color){ 232, 228, 216, 255 });
        break;
    case HW_HOOD: {
        Color c = p->clothing == PROF_PRIEST ? (Color){ 70, 64, 60, 255 } : (Color){ 110, 92, 70, 255 };
        DrawRing((Vector2){ HX, HY + 6 }, rx + 8, rx + 30, 180, 360, 24, c);
        DrawEllipse((int)HX, (int)(top + 10), rx + 20, 30, c);
    } break;
    case HW_CAP:
        DrawEllipse((int)HX, (int)(top + 14), rx + 22, 26, (Color){ 120, 50, 60, 255 });
        DrawEllipse((int)HX, (int)(top + 4), rx * 0.8f, 28, (Color){ 140, 60, 70, 255 });
        break;
    case HW_TURBAN:
        DrawEllipse((int)HX, (int)(top - 6), rx + 18, 58, (Color){ 236, 232, 222, 255 });
        for (int i = 0; i < 3; i++)
            DrawLineEx((Vector2){ HX - rx - 10 + i * 8, top + 30 - i * 26 }, (Vector2){ HX + rx + 10 - i * 8, top + 4 - i * 26 }, 7, (Color){ 210, 204, 190, 255 });
        break;
    case HW_FUR_HAT:
        DrawRectangleRounded((Rectangle){ HX - rx * 0.75f, top - 50, rx * 1.5f, 70 }, 0.4f, 8, (Color){ 150, 50, 50, 255 });
        DrawRectangleRounded((Rectangle){ HX - rx - 12, top + 4, (rx + 12) * 2, 40 }, 0.8f, 10, (Color){ 120, 96, 72, 255 });
        break;
    case HW_HELM:
        tri((Vector2){ HX - rx - 8, top + 46 }, (Vector2){ HX, top - 50 }, (Vector2){ HX + rx + 8, top + 46 }, (Color){ 160, 168, 178, 255 });
        DrawRectangle((int)(HX - rx - 10), (int)(top + 36), (int)(rx * 2 + 20), 16, (Color){ 130, 138, 150, 255 });
        DrawRectangle((int)(HX - 6), (int)(top + 46), 12, 70, (Color){ 130, 138, 150, 255 });
        break;
    default: break;
    }
}

static void draw_figure(const PortraitParts *p)
{
    Color skin = SKIN[p->skin % LOOK_SKINS], hair = HAIR[p->hairColor % 6];
    float rx = (float)HEADS[p->head % LOOK_HEADS].rx, ry = (float)HEADS[p->head % LOOK_HEADS].ry;
    draw_headwear_back(p, rx, ry);
    draw_hair_back(p, hair, rx, ry);
    draw_body(p, skin);
    DrawCircle((int)(HX - rx + 4), (int)(HY + 6), 16, shade(skin, -0.06f));   /* ears */
    DrawCircle((int)(HX + rx - 4), (int)(HY + 6), 16, shade(skin, -0.06f));
    DrawEllipse((int)HX, (int)HY, rx, ry, skin);
    DrawEllipse((int)HX, (int)(HY + ry * 0.12f), 10, 18, shade(skin, -0.10f));  /* nose */
    draw_hair_front(p, hair, rx, ry);
    draw_headwear_front(p, rx, ry);
}

/* ------------------------------------------------------------ face */

/* A parabola from x0 to x1 at y, bulging by depth (positive = down). */
static void curve(float x0, float x1, float y, float depth, float thick, Color c)
{
    Vector2 prev = { x0, y };
    for (int i = 1; i <= 12; i++) {
        float t = i / 12.0f, u = t * 2 - 1;
        Vector2 pt = { x0 + (x1 - x0) * t, y + depth * (1 - u * u) };
        DrawLineEx(prev, pt, thick, c);
        prev = pt;
    }
}

static void draw_face(const PortraitParts *p, Expression e)
{
    float rx = (float)HEADS[p->head % LOOK_HEADS].rx, ry = (float)HEADS[p->head % LOOK_HEADS].ry;
    Color skin = SKIN[p->skin % LOOK_SKINS];
    Color ink = (Color){ 40, 34, 32, 255 }, white = (Color){ 245, 242, 236, 255 };
    Color lip = ColorLerp(shade(skin, -0.35f), (Color){ 150, 70, 70, 255 }, 0.35f);
    float ey = HY - ry * 0.06f, ex = rx * 0.38f, my = HY + ry * 0.50f, mw = rx * 0.36f;
    float look = e == EXPR_THINKING ? 5.0f : 0.0f;

    /* Eyes */
    for (int s = -1; s <= 1; s += 2) {
        float x = HX + s * ex;
        if (e == EXPR_TURNED_AWAY) { curve(x - 14, x + 14, ey, 4, 4, ink); continue; }
        float open = e == EXPR_SMILING ? 6.0f : (e == EXPR_STERN || e == EXPR_ANGRY ? 7.0f : 10.0f);
        DrawEllipse((int)x, (int)ey, 15, open, white);
        DrawCircle((int)(x + look), (int)ey, open > 7 ? 6 : 5, ink);
    }
    /* Brows: inner and outer heights per expression (negative = higher). */
    float in = -22, out = -22;
    switch (e) {
    case EXPR_ANGRY: in = -10; out = -30; break;
    case EXPR_STERN: in = -14; out = -20; break;
    case EXPR_DOUBTFUL: in = -26; out = -24; break;
    case EXPR_PLEASED: case EXPR_SMILING: in = -26; out = -24; break;
    case EXPR_TURNED_AWAY: in = -16; out = -20; break;
    default: break;
    }
    Color hair = HAIR[p->hairColor % 6];
    for (int s = -1; s <= 1; s += 2) {
        float x = HX + s * ex;
        float o = out, i = in;
        if (e == EXPR_DOUBTFUL && s > 0) { o = -36; i = -30; }   /* one brow up */
        if (e == EXPR_THINKING && s < 0) { o = -34; i = -32; }
        DrawLineEx((Vector2){ x - s * 18, ey + i }, (Vector2){ x + s * 20, ey + o }, 7, shade(hair, 0.05f));   /* inner end, outer end */
    }
    /* Mouth */
    switch (e) {
    case EXPR_SMILING:
        DrawEllipse((int)HX, (int)(my + 4), mw, 16, lip);
        DrawEllipse((int)HX, (int)(my - 2), mw, 9, skin);
        break;
    case EXPR_PLEASED: curve(HX - mw, HX + mw, my, 10, 6, lip); break;
    case EXPR_ANGRY: curve(HX - mw, HX + mw, my + 8, -12, 7, lip); break;
    case EXPR_STERN: case EXPR_TURNED_AWAY: curve(HX - mw * 0.8f, HX + mw * 0.8f, my + 4, -5, 6, lip); break;
    case EXPR_DOUBTFUL: DrawLineEx((Vector2){ HX - mw * 0.8f, my + 6 }, (Vector2){ HX + mw * 0.8f, my - 2 }, 6, lip); break;
    case EXPR_THINKING: DrawLineEx((Vector2){ HX - mw * 0.3f, my + 2 }, (Vector2){ HX + mw * 0.7f, my + 2 }, 6, lip); break;
    default: curve(HX - mw * 0.8f, HX + mw * 0.8f, my, 3, 6, lip); break;
    }
}

/* ------------------------------------------------------------ caches */

static CacheSlot *cache_get(CacheSlot *slots, int count, int npc, int w, int h, bool *fresh)
{
    CacheSlot *lru = &slots[0];
    for (int i = 0; i < count; i++) {
        if (slots[i].rt.id && slots[i].npc == npc) { slots[i].used = ++g_clock; *fresh = false; return &slots[i]; }
        if (!slots[i].rt.id || slots[i].used < lru->used) lru = &slots[i];
    }
    if (!lru->rt.id) { lru->rt = LoadRenderTexture(w, h); SetTextureFilter(lru->rt.texture, TEXTURE_FILTER_BILINEAR); }
    lru->npc = npc;
    lru->used = ++g_clock;
    *fresh = true;
    return lru;
}

static RenderTexture2D *figure_for(const struct World *w, int npc)
{
    bool fresh;
    CacheSlot *s = cache_get(g_figures, FIGURE_CACHE, npc, PORTRAIT_W, PORTRAIT_H, &fresh);
    if (fresh) {
        PortraitParts p = portrait_parts(&w->npcs[npc]);
        BeginTextureMode(s->rt);
        ClearBackground(BLANK);
        draw_figure(&p);
        EndTextureMode();
    }
    return &s->rt;
}

static RenderTexture2D *backdrop_for(int realm)
{
    if (realm < 0 || realm >= R_COUNT) realm = 0;
    if (!g_backdropDone[realm]) {
        g_backdrops[realm] = LoadRenderTexture(PORTRAIT_W, PORTRAIT_H);
        SetTextureFilter(g_backdrops[realm].texture, TEXTURE_FILTER_BILINEAR);
        BeginTextureMode(g_backdrops[realm]);
        draw_backdrop(realm);
        EndTextureMode();
        g_backdropDone[realm] = true;
    }
    return &g_backdrops[realm];
}

/* Render textures are stored upside down: draw them with a flipped source. */
static void blit(RenderTexture2D *rt, float x, float y)
{
    DrawTextureRec(rt->texture, (Rectangle){ 0, 0, (float)rt->texture.width, -(float)rt->texture.height }, (Vector2){ x, y }, WHITE);
}

void portrait_init(void)
{
    g_frame = LoadRenderTexture(PORTRAIT_W, PORTRAIT_H);
    SetTextureFilter(g_frame.texture, TEXTURE_FILTER_BILINEAR);
    g_frameImage = (UiImage){ g_frame.texture, { 0, 0, PORTRAIT_W, -PORTRAIT_H } };
}

void portrait_shutdown(void)
{
    for (int i = 0; i < FIGURE_CACHE; i++) if (g_figures[i].rt.id) UnloadRenderTexture(g_figures[i].rt);
    for (int i = 0; i < THUMB_CACHE; i++) if (g_thumbs[i].rt.id) UnloadRenderTexture(g_thumbs[i].rt);
    for (int r = 0; r < R_COUNT; r++) if (g_backdropDone[r]) UnloadRenderTexture(g_backdrops[r]);
    if (g_frame.id) UnloadRenderTexture(g_frame);
    memset(g_figures, 0, sizeof g_figures);
    memset(g_thumbs, 0, sizeof g_thumbs);
    memset(g_backdropDone, 0, sizeof g_backdropDone);
}

const UiImage *portrait_frame(const struct World *w, int npcIndex, Expression e, float react)
{
    const Npc *n = &w->npcs[npcIndex];
    PortraitParts p = portrait_parts(n);
    RenderTexture2D *fig = figure_for(w, npcIndex), *bg = backdrop_for(n->realm);
    /* A reaction plays as a short hop (good news) or a head shake (bad). */
    float dx = 0, dy = 0;
    if (react >= 0 && react < 0.3f) {
        float k = sinf(react / 0.3f * 3.14159265f);
        bool bad = e == EXPR_ANGRY || e == EXPR_STERN || e == EXPR_DOUBTFUL || e == EXPR_TURNED_AWAY;
        if (bad) dx = 8 * sinf(react / 0.3f * 3.14159265f * 4) * (1 - react / 0.3f);
        else dy = -12 * k;
    }
    BeginTextureMode(g_frame);
    ClearBackground(BLANK);
    blit(bg, 0, 0);
    rlPushMatrix();
    rlTranslatef(dx, dy, 0);
    blit(fig, 0, 0);
    draw_face(&p, e);
    rlPopMatrix();
    EndTextureMode();
    return &g_frameImage;
}

const UiImage *portrait_thumb(const struct World *w, int npcIndex)
{
    bool fresh;
    CacheSlot *s = cache_get(g_thumbs, THUMB_CACHE, npcIndex, THUMB_SIZE, THUMB_SIZE, &fresh);
    int slot = (int)(s - g_thumbs);
    if (fresh) {
        const Npc *n = &w->npcs[npcIndex];
        PortraitParts p = portrait_parts(n);
        RenderTexture2D *fig = figure_for(w, npcIndex), *bg = backdrop_for(n->realm);
        /* Head and shoulders: a 330 px square around the head, scaled down. */
        Camera2D cam = { .offset = { THUMB_SIZE / 2.0f, THUMB_SIZE / 2.0f }, .target = { HX, HY + 50 }, .zoom = THUMB_SIZE / 330.0f };
        BeginTextureMode(s->rt);
        ClearBackground(BLANK);
        BeginMode2D(cam);
        blit(bg, 0, 0);
        blit(fig, 0, 0);
        draw_face(&p, EXPR_NEUTRAL);
        EndMode2D();
        EndTextureMode();
    }
    g_thumbImages[slot] = (UiImage){ s->rt.texture, { 0, 0, THUMB_SIZE, -THUMB_SIZE } };
    return &g_thumbImages[slot];
}
