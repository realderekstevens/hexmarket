/* ui_pack.c - the pack on screen: the grid with its goods, dragging them
 * about and turning them, and the Pack window. The finds window shows the
 * same grid beside what's on the ground. */
#include "ui_pack.h"
#include "icons.h"
#include "sfx.h"
#include "rlgl.h"
#include "raymath.h"

#include <math.h>
#include <string.h>

static struct { bool active; int item; bool turned; int gx, gy; } g_drag;   /* gx, gy: the cell of it you hold */
static float g_cell = 56;

static Clay_ElementId bin_id(int b) { return Clay_GetElementIdWithIndex(CLAY_STRING("PackBin"), (uint32_t)b); }

void ui_pack_grid(App *app, float maxW, float maxH)
{
    const Pack *p = &app->player.pack;
    /* One cell size for all, so everything shows: bins side by side, wrapping. */
    float cell = 64;
    for (; cell > 14; cell -= 1) {
        float x = 0, y = 0, rowH = 0;
        bool fits = true;
        for (int b = 0; b < p->binCount; b++) {
            float w = p->bins[b].w * cell, h = p->bins[b].h * cell;
            if (w > maxW) fits = false;
            if (x > 0 && x + w > maxW) { y += rowH + 12; x = 0; rowH = 0; }
            x += w + 12;
            rowH = fmaxf(rowH, h);
        }
        if (fits && y + rowH <= maxH) break;
    }
    g_cell = cell;
    CLAY({ .layout = { .childGap = 12, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        for (int b = 0; b < p->binCount; ) {
            CLAY({ .layout = { .childGap = 12 } }) {
                float x = 0;
                for (; b < p->binCount && (x == 0 || x + p->bins[b].w * cell <= maxW); b++) {
                    CLAY({ .id = bin_id(b),
                           .layout = { .sizing = { CLAY_SIZING_FIXED(p->bins[b].w * cell), CLAY_SIZING_FIXED(p->bins[b].h * cell) } },
                           .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(6) }) {}
                    x += p->bins[b].w * cell + 12;
                }
            }
        }
    }
}

static Rectangle bin_rect(int b, float s)
{
    Clay_ElementData d = Clay_GetElementData(bin_id(b));
    if (!d.found) return (Rectangle){ 0 };
    return (Rectangle){ d.boundingBox.x * s, d.boundingBox.y * s, d.boundingBox.width * s, d.boundingBox.height * s };
}

static void draw_stack(const PackItem *it, Rectangle r, float s, Color edge, unsigned char a)
{
    DrawRectangleRounded(r, 0.12f, 6, dim(NORD2, a));
    DrawRectangleRoundedLinesEx(r, 0.12f, 6, (it->tier ? 2.4f : 1.4f) * s, dim(edge, a));
    const UiImage *img = icon_image(it->good);
    float side = fminf(fminf(r.width, r.height) * 1.12f, fmaxf(r.width, r.height)) - 4 * s;
    Vector2 c = { r.x + r.width / 2, r.y + r.height / 2 };
    DrawTexturePro(img->tex, img->src, (Rectangle){ c.x, c.y, side, side }, (Vector2){ side / 2, side / 2 }, it->turned ? 90 : 0, dim(WHITE, a));
    if (it->n > 1) {
        const char *t = TextFormat("%d", it->n);
        float fs = 14 * UI_TEXT_SCALE * s;
        Vector2 m = MeasureTextEx(ui_fonts[FONT_BOLD], t, fs, 0);
        Rectangle b = { r.x + r.width - m.x - 9 * s, r.y + r.height - m.y - 3 * s, m.x + 7 * s, m.y + 1 * s };
        DrawRectangleRounded(b, 0.4f, 6, dim(NORD0, 225));
        DrawTextEx(ui_fonts[FONT_BOLD], t, (Vector2){ b.x + 3.5f * s, b.y }, fs, 0, NORD6);
    }
}

/* What the pack lets go of goes on the ground, or is left behind for good. */
static void drop_out(App *app, PackItem it)
{
    inv_take_tier(&app->player.inv, it.good, it.tier, it.n);
    if (app->haulOpen) inv_add_tier(&app->haul, it.good, it.tier, it.n);
    else app_log(app, "You leave %d x %s by the road.", it.n, TextToLower(GOODS[it.good].name));
    pack_sync(&app->player.pack, &app->player.inv);
    sfx_play_good(it.good, 0.7f, 0.9f);
}

void ui_pack_overlay(App *app)
{
    if (!app->packOpen && !app->haulOpen) { g_drag.active = false; return; }
    Pack *p = &app->player.pack;
    float s = app->uiScale, cell = g_cell * s;
    Vector2 m = GetMousePosition();
    int hb = -1, hx = 0, hy = 0;
    for (int b = 0; b < p->binCount; b++) {
        Rectangle r = bin_rect(b, s);
        for (int x = 0; x <= p->bins[b].w; x++) DrawLineEx((Vector2){ r.x + x * cell, r.y }, (Vector2){ r.x + x * cell, r.y + r.height }, 1, dim(NORD3, 150));
        for (int y = 0; y <= p->bins[b].h; y++) DrawLineEx((Vector2){ r.x, r.y + y * cell }, (Vector2){ r.x + r.width, r.y + y * cell }, 1, dim(NORD3, 150));
        if (r.width > 0 && CheckCollisionPointRec(m, r)) { hb = b; hx = (int)((m.x - r.x) / cell); hy = (int)((m.y - r.y) / cell); }
    }
    if (g_drag.active && g_drag.item >= p->count) g_drag.active = false;
    int under = hb >= 0 ? pack_at(p, hb, hx, hy) : -1;

    if (!g_drag.active && under >= 0 && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        const PackItem *it = &p->items[under];
        g_drag.active = true; g_drag.item = under; g_drag.turned = it->turned; g_drag.gx = hx - it->x; g_drag.gy = hy - it->y;
    }
    bool turn = IsKeyPressed(KEY_R) || IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
    if (g_drag.active && turn) { g_drag.turned = !g_drag.turned; int t = g_drag.gx; g_drag.gx = g_drag.gy; g_drag.gy = t; }
    else if (!g_drag.active && under >= 0 && turn) {    /* in place, if there's room */
        PackItem it = p->items[under];
        sfx_play(pack_move(p, under, it.bin, it.x, it.y, !it.turned) ? SFX_CLOTH : SFX_REFUSE, 0.6f, 1.0f);
    }

    for (int i = 0; i < p->count; i++) {
        const PackItem *it = &p->items[i];
        Rectangle r = bin_rect(it->bin, s);
        int w, h;
        pack_item_size(it, &w, &h);
        Rectangle q = { r.x + it->x * cell + 2 * s, r.y + it->y * cell + 2 * s, w * cell - 4 * s, h * cell - 4 * s };
        bool held = g_drag.active && g_drag.item == i;
        draw_stack(it, q, s, i == under && !g_drag.active ? NORD8 : it->tier ? tier_color(it->tier) : dim(NORD4, 90), held ? 60 : 255);
    }

    if (g_drag.active) {
        PackItem it = p->items[g_drag.item];
        it.turned = g_drag.turned;
        int w, h, x = hx - g_drag.gx, y = hy - g_drag.gy;
        pack_item_size(&it, &w, &h);
        const char *card = app->haulOpen ? "Haul" : "PackCard";
        Clay_ElementData cd = Clay_GetElementData(Clay_GetElementId(ui_str(card)));
        bool out = cd.found && !CheckCollisionPointRec(m, (Rectangle){ cd.boundingBox.x * s, cd.boundingBox.y * s, cd.boundingBox.width * s, cd.boundingBox.height * s });
        if (app->haulOpen && !out) out = ui_hovered(CLAY_ID("HaulGround"));
        if (hb >= 0) {
            Rectangle r = bin_rect(hb, s);
            int on = pack_at(p, hb, hx, hy);
            bool ok = pack_free(p, g_drag.item, hb, x, y, it.turned) ||
                      (on >= 0 && on != g_drag.item && p->items[on].good == it.good && p->items[on].tier == it.tier);
            DrawRectangleRec((Rectangle){ r.x + x * cell, r.y + y * cell, w * cell, h * cell }, dim(ok ? NORD14 : NORD11, 80));
        }
        Rectangle q = { m.x - (g_drag.gx + 0.5f) * cell, m.y - (g_drag.gy + 0.5f) * cell, w * cell - 4 * s, h * cell - 4 * s };
        draw_stack(&it, q, s, out ? NORD11 : NORD8, 235);
        if (out) DrawTextEx(ui_fonts[FONT_BOLD], app->haulOpen ? "Put it down" : "Leave it behind", (Vector2){ q.x, q.y - 24 * s }, 18 * s, 0, NORD6);
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            g_drag.active = false;
            if (out) drop_out(app, it);
            else if (hb >= 0) {
                int on = pack_at(p, hb, hx, hy);
                bool onto = on >= 0 && on != g_drag.item && p->items[on].good == it.good && p->items[on].tier == it.tier;
                bool ok = onto ? pack_move(p, g_drag.item, hb, hx, hy, it.turned) : pack_move(p, g_drag.item, hb, x, y, it.turned);
                if (ok) sfx_play_good(it.good, 0.6f, 1.0f); else sfx_play(SFX_REFUSE, 0.6f, 1.0f);
            }
        }
    } else if (under >= 0) {    /* what is it? */
        const PackItem *it = &p->items[under];
        const char *t = TextFormat("%s%s%s  ·  %.4g lb  ·  about %d d", it->tier ? tier_name(it->tier) : "", it->tier ? " " : "", GOODS[it->good].name,
                                   GOODS[it->good].weight * it->n, tier_price(GOODS[it->good].value, it->tier) * it->n);
        float fs = 17 * s;
        Vector2 z = MeasureTextEx(ui_fonts[FONT_MEDIUM], t, fs, 0), at = { fminf(m.x + 14 * s, GetScreenWidth() - z.x - 20 * s), m.y + 20 * s };
        DrawRectangleRounded((Rectangle){ at.x - 9 * s, at.y - 5 * s, z.x + 18 * s, z.y + 10 * s }, 0.3f, 6, dim(NORD0, 240));
        DrawTextEx(ui_fonts[FONT_MEDIUM], t, at, fs, 0, it->tier ? tier_color(it->tier) : NORD6);
    }
}

void ui_pack_layout(App *app)
{
    static bool tidy;
    if (tidy) { tidy = false; sfx_play(pack_tidy(&app->player.pack) ? SFX_SACK : SFX_REFUSE, 0.7f, 1.0f); }
    if (IsKeyPressed(KEY_ESCAPE)) { app->packOpen = false; return; }
    float sw = GetScreenWidth() / app->uiScale, sh = GetScreenHeight() / app->uiScale;
    const Inventory *inv = &app->player.inv;
    int used, cells = pack_cells(&app->player.pack, &used);
    CLAY({ .id = CLAY_ID("PackShade"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20 },
           .layout = { .sizing = { CLAY_SIZING_FIXED(sw), CLAY_SIZING_FIXED(sh) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = { 14, 13, 14, 150 } }) {
        CLAY({ .id = CLAY_ID("PackCard"),
               .layout = { .sizing = { CLAY_SIZING_FIT(520), CLAY_SIZING_FIT(0) }, .padding = CLAY_PADDING_ALL(24), .childGap = 16, .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(14),
               .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY_TEXT(CLAY_STRING("Your pack"), ui_text(FONT_BOLD, 26, NORD6));
                ui_spacer();
                ui_control("PackTidy", 0, CTRL_BUTTON, "Tidy up", &tidy, 110, 40, false);
                ui_control("PackClose", 0, CTRL_TOGGLE, "Close", &app->packOpen, 110, 40, false);
            }
            ui_pack_grid(app, sw - 140, sh - 260);
            CLAY_TEXT(ui_fmt("%.0f of %d lb  ·  %d of %d squares", inv_weight(inv), inv_capacity(inv), used, cells),
                      ui_text(FONT_MEDIUM, 16, inv_weight(inv) > inv_capacity(inv) ? NORD11 : NORD4));
            CLAY_TEXT(CLAY_STRING("Drag to move. Right-click or R turns it. Drag it off the edge to leave it behind."), ui_text(FONT_REGULAR, 14, dim(NORD4, 140)));
        }
    }
}
