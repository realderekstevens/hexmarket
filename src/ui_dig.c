/* ui_dig.c - the dig window: a board of rubble hexes, the hours left, and
 * what has turned up. The rules are in dig.c. */
#include "ui_dig.h"
#include "ui_internal.h"
#include "icons.h"
#include "scavenge.h"
#include "sfx.h"

#include <math.h>

extern bool test_click_mode;            /* scripted clicks, for screenshots (main.c) */
extern Vector2 test_click_pos;
extern int test_click_state;

static double g_opened[DIG_CELLS];      /* when each hex was cleared, for the dust */
static uint32_t g_shown;                /* which dig those belong to */

static uint32_t scatter(uint32_t a, uint32_t b)
{
    uint32_t x = a * 2654435761u ^ (b + 1) * 40503u;
    x = (x ^ (x >> 15)) * 0x846CA68Bu;
    return x ^ (x >> 13);
}

/* The rubble's colour by what the place was. */
static Color rubble_color(SiteKind k)
{
    switch (k) {
    case SITE_DUMP: case SITE_JUNKYARD: case SITE_GARAGE: return (Color){ 126, 82, 56, 255 };
    case SITE_FARMHOUSE: case SITE_OIL_CAMP:              return (Color){ 132, 104, 68, 255 };
    case SITE_WAREHOUSE: case SITE_SUBSTATION: case SITE_GAS_STATION: return (Color){ 104, 92, 84, 255 };
    case SITE_CLINIC: case SITE_HOSPITAL: case SITE_ARMORY: return (Color){ 98, 104, 88, 255 };
    default:                                              return (Color){ 122, 88, 70, 255 };
    }
}

void ui_dig_layout(App *app)
{
    const Dig *d = &app->dig;
    const Site *site = &app->world.sites[app->haulSite];
    static bool done;
    if (done || IsKeyPressed(KEY_ESCAPE)) { done = false; app_finish_dig(app); return; }
    float sw = GetScreenWidth() / app->uiScale, sh = GetScreenHeight() / app->uiScale, cardW = fminf(1120, sw - 40);
    bool over = dig_over(d);
    float side = fminf(cardW - 48 - 300 - 24, sh - 330);
    CLAY({ .id = CLAY_ID("DigShade"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20 },
           .layout = { .sizing = { CLAY_SIZING_FIXED(sw), CLAY_SIZING_FIXED(sh) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = { 14, 13, 14, 150 } }) {
        CLAY({ .id = CLAY_ID("DigCard"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(cardW), CLAY_SIZING_FIT(0, sh - 40) }, .padding = CLAY_PADDING_ALL(24), .childGap = 16,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(14),
               .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 16, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY({ .layout = { .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    CLAY_TEXT(ui_str(site->name), ui_text(FONT_BOLD, 26, NORD6));
                    CLAY_TEXT(d->found >= d->piles ? CLAY_STRING("That's everything. The place is yours to sweep.")
                              : over ? CLAY_STRING("Too dark to go on. The pale ones got away.")
                              : ui_fmt("%d find%s still under the rubble.", d->piles - d->found, d->piles - d->found == 1 ? "" : "s"),
                              ui_text(FONT_REGULAR, 16, dim(NORD4, 180)));
                }
                ui_spacer();
                CLAY({ .layout = { .childGap = 8, .childAlignment = { .x = CLAY_ALIGN_X_RIGHT }, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    CLAY_TEXT(ui_fmt("%d hour%s of light", d->hours, d->hours == 1 ? "" : "s"), ui_text(FONT_BOLD, 18, d->hours > 3 ? NORD13 : NORD12));
                    CLAY({ .layout = { .childGap = 4 } }) {
                        for (int h = 0; h < d->day; h++)
                            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(16), CLAY_SIZING_FIXED(10) } },
                                   .backgroundColor = cc(h < d->hours ? (d->hours > 3 ? NORD13 : NORD12) : NORD2), .cornerRadius = CLAY_CORNER_RADIUS(3) }) {}
                    }
                }
            }
            ui_divider();
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 24 } }) {
                CLAY({ .id = CLAY_ID("DigBoard"),
                       .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(side) } },
                       .backgroundColor = cc((Color){ 34, 31, 32, 255 }), .cornerRadius = CLAY_CORNER_RADIUS(12) }) {}
                CLAY({ .id = CLAY_ID("DigFound"),
                       .layout = { .sizing = { CLAY_SIZING_FIXED(300), CLAY_SIZING_FIXED(side) }, .childGap = 8, .layoutDirection = CLAY_TOP_TO_BOTTOM },
                       .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
                    ui_section_title("TURNED UP");
                    if (!d->found) CLAY_TEXT(CLAY_STRING("Nothing yet. The number on a cleared hex is how many finds are still buried right beside it."),
                                             ui_text_wrap(FONT_REGULAR, 16, dim(NORD4, 180)));
                    for (int g = 0; g < GOOD_COUNT; g++)
                        for (int t = TIER_COUNT - 1; t >= 0; t--) {
                            int n = inv_tier(&app->haul, g, t);
                            if (n <= 0) continue;
                            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 10, 12, 5, 5 }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                                   .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(8),
                                   .border = { .color = cc(t ? tier_color(t) : NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
                                CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(34), CLAY_SIZING_FIXED(34) } }, .image = { .imageData = (void *)icon_image(g) } }) {}
                                CLAY_TEXT(ui_fmt("%d x %s", n, GOODS[g].name), ui_text(FONT_MEDIUM, 15, t ? tier_color(t) : NORD6));
                            }
                        }
                }
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 16, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) } } })
                    CLAY_TEXT(over ? CLAY_STRING("") : d->day > DIG_HOURS ? CLAY_STRING("Rubble takes an hour, a grey slab two. Your hand tools are saving you time.")
                                                  : CLAY_STRING("Rubble takes an hour, a grey slab two. Hand tools in your pack would save you time."),
                              ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 150)));
                ui_control("DigDone", 0, CTRL_BUTTON, over ? "Load up" : "Call it a day", &done, 200, 44, false);
            }
        }
    }
}

static Vector2 on_ring(Vector2 c, float r, float turns) { return (Vector2){ c.x + cosf(turns * 2 * PI) * r, c.y + sinf(turns * 2 * PI) * r }; }

/* Rubble on a hex: broken bricks, or a slab with a crack and bent rods. */
static void draw_rubble(Vector2 c, float r, uint32_t seed, Color base, bool slab)
{
    if (slab) {
        Color top = { 140, 138, 134, 255 };
        float a = (float)(scatter(seed, 1) % 100) / 100.0f;
        for (int k = 0; k < 2; k++) DrawLineEx(on_ring(c, r * 0.35f, a + 0.1f * (float)k), on_ring(c, r * 0.8f, a + 0.03f + 0.07f * (float)k), r * 0.05f, (Color){ 118, 66, 42, 255 });
        DrawPoly((Vector2){ c.x, c.y + r * 0.07f }, 5, r * 0.6f, a * 360, ColorBrightness(top, -0.4f));
        DrawPoly(c, 5, r * 0.6f, a * 360, top);
        Vector2 m = on_ring(c, r * 0.12f, a + 0.6f);
        DrawLineEx(on_ring(c, r * 0.5f, a + 0.3f), m, r * 0.035f, ColorBrightness(top, -0.5f));
        DrawLineEx(m, on_ring(c, r * 0.46f, a + 0.85f), r * 0.035f, ColorBrightness(top, -0.5f));
        return;
    }
    for (uint32_t k = 0; k < 9; k++) {
        uint32_t h = scatter(seed, k + 2);
        Vector2 at = on_ring(c, r * (0.12f + 0.055f * (float)k), (float)(h % 997) / 997.0f);
        float len = r * (0.18f + 0.02f * (float)(h >> 10 & 7)), turn = (float)(h >> 14 & 255) * 1.4f;
        Color b = ColorBrightness(base, 0.16f - 0.05f * (float)(h >> 22 & 7));
        DrawRectanglePro((Rectangle){ at.x, at.y + r * 0.035f, len, len * 0.6f }, (Vector2){ len / 2, len * 0.3f }, turn, ColorBrightness(b, -0.45f));
        DrawRectanglePro((Rectangle){ at.x, at.y, len, len * 0.6f }, (Vector2){ len / 2, len * 0.3f }, turn, b);
    }
}

void ui_dig_overlay(App *app)
{
    if (!app->digOpen) return;
    Clay_ElementData e = Clay_GetElementData(CLAY_ID("DigBoard"));
    if (!e.found) return;
    Dig *d = &app->dig;
    const Site *site = &app->world.sites[app->haulSite];
    float s = app->uiScale, bw = e.boundingBox.width * s, bh = e.boundingBox.height * s;
    float rad = fminf(bw / (sqrtf(3) * 7 + 0.6f), bh / 11.6f);
    Vector2 mid = { e.boundingBox.x * s + bw / 2, e.boundingBox.y * s + bh / 2 }, m = test_click_mode ? test_click_pos : GetMousePosition();
    bool press = test_click_mode ? test_click_state == 1 : IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    uint32_t seed = site->seed ^ (uint32_t)app->player.day;
    double now = GetTime();
    if (seed != g_shown) { g_shown = seed; for (int i = 0; i < DIG_CELLS; i++) g_opened[i] = -10; }
    Vector2 at[DIG_CELLS];
    int under = -1;
    for (int i = 0; i < DIG_CELLS; i++) {
        const DigCell *c = &d->cells[i];
        at[i] = (Vector2){ mid.x + rad * sqrtf(3) * ((float)c->q + (float)c->r * 0.5f), mid.y + rad * 1.5f * (float)c->r };
        if (CheckCollisionPointPoly(m, (Vector2[]){ { at[i].x, at[i].y - rad }, { at[i].x + rad * 0.866f, at[i].y - rad / 2 }, { at[i].x + rad * 0.866f, at[i].y + rad / 2 },
                                                    { at[i].x, at[i].y + rad }, { at[i].x - rad * 0.866f, at[i].y + rad / 2 }, { at[i].x - rad * 0.866f, at[i].y - rad / 2 } }, 6)) under = i;
    }
    bool over = dig_over(d);
    if (under >= 0 && !over && !d->cells[under].open && press) {
        const DigCell *c = &d->cells[under];
        if (dig_clear(d, under, &app->haul)) {
            g_opened[under] = now;
            if (c->good < 0) sfx_play(c->cost > 1 ? SFX_METAL : SFX_WOOD, 0.5f, 0.8f);
            else {
                sfx_play_good(c->good, 0.9f, 1.0f);
                if (c->tier >= TIER_EPIC) sfx_play(SFX_CHIME, 0.7f, 1.0f);
            }
            over = dig_over(d);
        } else sfx_play(SFX_REFUSE, 0.6f, 1.0f);
    }

    Color base = rubble_color(site->kind);
    for (int i = 0; i < DIG_CELLS; i++) {
        const DigCell *c = &d->cells[i];
        float r = rad * 0.95f;
        if (!c->open) {
            bool hot = i == under && !over, can = c->cost <= d->hours;
            Color lid = ColorBrightness(base, hot && can ? -0.15f : over ? -0.62f : -0.38f);
            DrawPoly((Vector2){ at[i].x, at[i].y + rad * 0.07f }, 6, r, 30, ColorBrightness(lid, -0.45f));
            DrawPoly(at[i], 6, r, 30, lid);
            if (!over) draw_rubble(at[i], r, scatter(seed, (uint32_t)i), base, c->cost > 1);
            else if (c->good >= 0) {    /* what you missed */
                const UiImage *img = icon_image(c->good);
                DrawTexturePro(img->tex, img->src, (Rectangle){ at[i].x, at[i].y, rad, rad }, (Vector2){ rad / 2, rad / 2 }, 0, dim(WHITE, 90));
            }
            if (hot) DrawPolyLinesEx(at[i], 6, r, 30, 2.5f * s, can ? NORD13 : NORD11);
            continue;
        }
        DrawPoly(at[i], 6, r, 30, (Color){ 20, 18, 19, 255 });
        DrawPoly((Vector2){ at[i].x, at[i].y + rad * 0.05f }, 6, r * 0.93f, 30, (Color){ 46, 40, 38, 255 });
        float age = (float)(now - g_opened[i]), pop = age < 0.25f ? 1.25f - age : 1.0f;
        int near = dig_beside(d, i);
        Vector2 num = at[i];
        float fs = rad * 0.85f;
        if (c->good >= 0) {
            const UiImage *img = icon_image(c->good);
            float side = rad * 1.15f * pop;
            if (c->tier) DrawPolyLinesEx(at[i], 6, r * 0.93f, 30, 3 * s, tier_color(c->tier));
            DrawTexturePro(img->tex, img->src, (Rectangle){ at[i].x, at[i].y - rad * 0.12f, side, side }, (Vector2){ side / 2, side / 2 }, 0, WHITE);
            num = (Vector2){ at[i].x + rad * 0.45f, at[i].y + rad * 0.42f };
            fs = rad * 0.5f;
        }
        if (near && !over) {
            const Color HEAT[] = { NORD4, NORD13, NORD12, NORD11 };
            const char *t = TextFormat("%d", near);
            Vector2 z = MeasureTextEx(ui_fonts[FONT_BOLD], t, fs, 0);
            if (c->good >= 0) DrawCircleV(num, fs * 0.55f, (Color){ 24, 22, 23, 230 });
            DrawTextEx(ui_fonts[FONT_BOLD], t, (Vector2){ num.x - z.x / 2, num.y - z.y / 2 }, fs, 0, HEAT[(near > 4 ? 4 : near) - 1]);
        } else if (c->good < 0) DrawCircleV(at[i], rad * 0.07f, dim(NORD4, 60));
        if (age < 0.45f)    /* dust */
            for (uint32_t k = 0; k < 8; k++)
                DrawCircleV(on_ring(at[i], rad * (0.3f + age * 1.6f), (float)k / 8 + (float)(scatter(seed, k) % 10) * 0.01f), rad * 0.12f * (1 - age), dim(base, (unsigned char)(170 * (1 - age / 0.45f))));
    }
    if (under >= 0 && !over && !d->cells[under].open) {
        const char *t = d->cells[under].cost > d->hours ? "Not enough light left" : d->cells[under].cost > 1 ? "2 hours" : "1 hour";
        float fs = 15 * UI_TEXT_SCALE * s;
        Vector2 z = MeasureTextEx(ui_fonts[FONT_MEDIUM], t, fs, 0), p = { m.x + 16 * s, m.y + 14 * s };
        DrawRectangleRounded((Rectangle){ p.x, p.y, z.x + 16 * s, z.y + 8 * s }, 0.3f, 6, dim(NORD0, 235));
        DrawTextEx(ui_fonts[FONT_MEDIUM], t, (Vector2){ p.x + 8 * s, p.y + 4 * s }, fs, 0, d->cells[under].cost > d->hours ? NORD11 : NORD6);
    }
}
