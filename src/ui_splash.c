/* ui_splash.c - startup intro: one short scene for each library the game is
 * built with (raylib, Clay, raygui), each drawn *with* that library, then the
 * Hexmarket wordmark. Click, Space or Enter skips a scene; Esc skips them all. */
#include "ui.h"
#include "ui_internal.h"
#include "figure3d.h"
#include "world.h"

#include "raygui.h"
#include "raymath.h"

#include <math.h>

#define SCENE_SECONDS 2.6f
#define LAST_SECONDS  3.4f
#define SCENES        4

static float ease_out(float t) { t = Clamp(t, 0, 1); return 1 - (1 - t) * (1 - t) * (1 - t); }

/* Fade in over the first 0.3 s and out over the last 0.35 s of a scene. */
static float scene_alpha(float t, float len) { return Clamp(fminf(t / 0.3f, (len - t) / 0.35f), 0, 1); }

static void text_centered(int font, const char *text, float y, float size, float spacing, Color c)
{
    Vector2 sz = MeasureTextEx(ui_fonts[font], text, size, spacing);
    DrawTextEx(ui_fonts[font], text, (Vector2){ roundf((GetScreenWidth() - sz.x) / 2), roundf(y) }, size, spacing, c);
}

static void caption(float s, float a, const char *kicker, const char *line, float y)
{
    text_centered(FONT_BOLD, kicker, y, 15 * s, 4 * s, Fade(NORD8, a));
    text_centered(FONT_REGULAR, line, y + 28 * s, 19 * s, 0, Fade(NORD4, a * 0.8f));
}

/* --- raylib: the square logo, drawn edge by edge, then the letters. */
static void scene_raylib(float t, float s)
{
    float a = scene_alpha(t, SCENE_SECONDS);
    float size = 240 * s, th = 15 * s;
    float x = (GetScreenWidth() - size) / 2, y = (GetScreenHeight() - size) / 2 - 40 * s;
    float e1 = ease_out(t / 0.5f), e2 = ease_out((t - 0.45f) / 0.5f);
    Color ink = Fade(NORD6, a);
    DrawRectangleRec((Rectangle){ x, y, size * e1, th }, ink);                          /* top */
    DrawRectangleRec((Rectangle){ x, y, th, size * e1 }, ink);                          /* left */
    if (e2 > 0) {
        DrawRectangleRec((Rectangle){ x + size - th, y, th, size * e2 }, ink);         /* right */
        DrawRectangleRec((Rectangle){ x, y + size - th, size * e2, th }, ink);         /* bottom */
    }
    int letters = (int)Clamp((t - 0.95f) / 0.09f, 0, 6);
    if (letters > 0) {
        char word[7] = "raylib";
        word[letters] = 0;
        float fs = 52 * s;
        Vector2 full = MeasureTextEx(ui_fonts[FONT_BOLD], "raylib", fs, 1 * s);
        DrawTextEx(ui_fonts[FONT_BOLD], word, (Vector2){ x + size - th - 14 * s - full.x, y + size - th - 8 * s - full.y },
                   fs, 1 * s, ink);
    }
    float ca = a * Clamp((t - 0.3f) / 0.4f, 0, 1);
    caption(s, ca, "RENDERED WITH", "raylib: windows, 3D, input and drawing", y + size + 40 * s);
}

/* --- Clay: a little app window whose layout assembles itself. */
static void scene_clay(float t, float s)
{
    float a = scene_alpha(t, SCENE_SECONDS);
    unsigned char A = (unsigned char)(255 * a);
    float grow = ease_out(t / 0.7f);
    float side = 190 * ease_out((t - 0.25f) / 0.6f);
    int cards = (int)Clamp((t - 0.45f) / 0.12f, 0, 6);
    Color accents[6] = { NORD8, NORD13, NORD14, NORD15, NORD12, NORD9 };

    Clay_SetLayoutDimensions((Clay_Dimensions){ GetScreenWidth() / s, GetScreenHeight() / s });
    Clay_BeginLayout();
    CLAY({ .id = CLAY_ID("SplashRoot"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 26,
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER }, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        CLAY({ .id = CLAY_ID("SplashWindow"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(300 + 420 * grow), CLAY_SIZING_FIXED(150 + 230 * grow) },
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cca(NORD0, A), .cornerRadius = CLAY_CORNER_RADIUS(14),
               .border = { .color = cca(NORD3, A), .width = CLAY_BORDER_OUTSIDE(1) },
               .clip = { .horizontal = true, .vertical = true } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(44) }, .padding = { 18, 18, 0, 0 }, .childGap = 8,
                               .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                   .backgroundColor = cca(NORD1, A) }) {
                for (int i = 0; i < 3; i++)
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(12), CLAY_SIZING_FIXED(12) } },
                           .backgroundColor = cca(i == 0 ? NORD11 : (i == 1 ? NORD13 : NORD14), A), .cornerRadius = CLAY_CORNER_RADIUS(6) }) {}
                CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(1) } } }) {}
                CLAY_TEXT(CLAY_STRING("clay"), CLAY_TEXT_CONFIG({ .fontId = FONT_BOLD, .fontSize = 17, .letterSpacing = 2,
                                                                  .textColor = cca(NORD6, A), .wrapMode = CLAY_TEXT_WRAP_NONE }));
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(16), .childGap = 16 } }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(side), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(12), .childGap = 10,
                                   .layoutDirection = CLAY_TOP_TO_BOTTOM },
                       .backgroundColor = cca(NORD1, A), .cornerRadius = CLAY_CORNER_RADIUS(10), .clip = { .horizontal = true } }) {
                    for (int i = 0; i < 4; i++)
                        CLAY({ .layout = { .sizing = { CLAY_SIZING_PERCENT(i == 0 ? 0.9f : 0.6f + 0.1f * i), CLAY_SIZING_FIXED(14) } },
                               .backgroundColor = cca(i == 0 ? NORD8 : NORD3, A), .cornerRadius = CLAY_CORNER_RADIUS(4) }) {}
                }
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 14, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    for (int row = 0; row < 2; row++)
                        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 14 } }) {
                            for (int col = 0; col < 3; col++) {
                                int k = row * 3 + col;
                                if (k >= cards) { CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } } }) {} continue; }
                                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(12), .childGap = 8,
                                                   .layoutDirection = CLAY_TOP_TO_BOTTOM },
                                       .backgroundColor = cca(NORD2, A), .cornerRadius = CLAY_CORNER_RADIUS(10) }) {
                                    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(28), CLAY_SIZING_FIXED(6) } },
                                           .backgroundColor = cca(accents[k], A), .cornerRadius = CLAY_CORNER_RADIUS(3) }) {}
                                    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(10) } },
                                           .backgroundColor = cca(NORD3, A), .cornerRadius = CLAY_CORNER_RADIUS(3) }) {}
                                    CLAY({ .layout = { .sizing = { CLAY_SIZING_PERCENT(0.6f), CLAY_SIZING_FIXED(10) } },
                                           .backgroundColor = cca(NORD3, A), .cornerRadius = CLAY_CORNER_RADIUS(3) }) {}
                                }
                            }
                        }
                }
            }
        }
        CLAY({ .layout = { .childGap = 10, .childAlignment = { .x = CLAY_ALIGN_X_CENTER }, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
            CLAY_TEXT(CLAY_STRING("LAID OUT WITH"), CLAY_TEXT_CONFIG({ .fontId = FONT_BOLD, .fontSize = 13, .letterSpacing = 4,
                                                                       .textColor = cca(NORD8, A), .wrapMode = CLAY_TEXT_WRAP_NONE }));
            CLAY_TEXT(CLAY_STRING("Clay: flexbox-style UI layout in one C header"),
                      CLAY_TEXT_CONFIG({ .fontId = FONT_REGULAR, .fontSize = 16, .textColor = cca(NORD4, (unsigned char)(A * 0.8f)), .wrapMode = CLAY_TEXT_WRAP_NONE }));
        }
    }
    ui_render_commands(Clay_EndLayout(), s);
}

/* --- raygui: real controls, animating by themselves (input locked). */
static void scene_raygui(float t, float s)
{
    float a = scene_alpha(t, SCENE_SECONDS);
    ui_apply_raygui_style(s);
    GuiSetAlpha(a);
    GuiLock();
    float w = 620 * s, h = 280 * s;
    float x = (GetScreenWidth() - w) / 2, y = (GetScreenHeight() - h) / 2 - 40 * s;
    float open = ease_out(t / 0.45f);
    Rectangle box = { x + w * (1 - open) / 2, y + h * (1 - open) / 2, w * open, h * open };
    GuiSetStyle(DEFAULT, TEXT_SIZE, (int)(18 * s));
    GuiWindowBox(box, "raygui");
    if (open > 0.98f) {
        float px = x + 30 * s, py = y + 60 * s, cw = w - 60 * s, rh = 40 * s, gap = 14 * s;
        float slide = 0.5f + 0.45f * sinf(t * 2.6f);
        float fill = Clamp((t - 0.4f) / 1.6f, 0, 1) * 100;
        bool check = fmodf(t, 1.0f) > 0.5f;
        int terrain = ((int)(t * 2.2f)) % 3;
        GuiSetStyle(SLIDER, TEXT_PADDING, (int)(10 * s));
        GuiSlider((Rectangle){ px + 110 * s, py, cw - 220 * s, rh * 0.6f }, "Price", TextFormat("%d d", (int)(slide * 120)), &slide, 0, 1);
        GuiProgressBar((Rectangle){ px + 110 * s, py + rh + gap, cw - 220 * s, rh * 0.6f }, "Cargo", TextFormat("%d%%", (int)fill), &fill, 0, 100);
        GuiToggleGroup((Rectangle){ px, py + 2 * (rh + gap), (cw - 2 * 4 * s) / 3, rh }, "Plains;Forest;Hills", &terrain);
        GuiCheckBox((Rectangle){ px, py + 3 * (rh + gap) + 8 * s, 24 * s, 24 * s }, "Market day", &check);
        GuiButton((Rectangle){ px + cw - 180 * s, py + 3 * (rh + gap), 180 * s, rh }, "Trade");
    }
    GuiUnlock();
    GuiSetAlpha(1.0f);
    caption(s, a * Clamp((t - 0.3f) / 0.4f, 0, 1), "CONTROLS BY", "raygui: immediate-mode widgets for raylib", y + h + 40 * s);
}

/* --- Hexmarket wordmark, over your trader on the road (3D). */
static void scene_title(App *app, float t, float s)
{
    float a = scene_alpha(t, LAST_SECONDS);
    const World *w = &app->world;
    if (app->settings.traders3d) {
        figure3d_intro(w, t, a);
        /* Shade the sky so the wordmark reads. */
        int sw = GetScreenWidth(), sh = GetScreenHeight();
        DrawRectangleGradientV(0, 0, sw, (int)(sh * 0.55f), Fade(THEME_SPACE, 0.92f), Fade(THEME_SPACE, 0.0f));
    }
    float rise = (1 - ease_out(t / 0.8f)) * 24 * s;
    float cy = app->settings.traders3d ? GetScreenHeight() * 0.24f : GetScreenHeight() / 2.0f;
    float bar = 80 * s * ease_out((t - 0.1f) / 0.6f);
    int year = w->def && w->def->startYear ? w->def->startYear : 1300;
    DrawRectangleRounded((Rectangle){ (GetScreenWidth() - bar) / 2, cy - 78 * s, bar, 6 * s }, 1, 6, Fade(NORD8, a));
    text_centered(FONT_BOLD, "HEXMARKET", cy - 50 * s + rise, 84 * s, 14 * s, Fade(NORD6, a));
    text_centered(FONT_REGULAR, TextFormat("A merchant's road, Anno %d", year), cy + 52 * s + rise, 22 * s, 1 * s, Fade(NORD4, a * 0.85f));
}

bool ui_splash(App *app, float t)
{
    float s = app->uiScale;
    int scene = (int)fminf(t / SCENE_SECONDS, SCENES - 1);   /* the last runs its own length */
    float lt = t - scene * SCENE_SECONDS;
    if (scene == SCENES - 1 && lt >= LAST_SECONDS) return true;
    switch (scene) {
    case 0: scene_raylib(lt, s); break;
    case 1: scene_clay(lt, s); break;
    case 2: scene_raygui(lt, s); break;
    default: scene_title(app, lt, s); break;
    }
    /* Progress pips and a hint. */
    for (int i = 0; i < SCENES; i++) {
        float px = GetScreenWidth() / 2.0f + (i - (SCENES - 1) / 2.0f) * 22 * s;
        DrawCircleV((Vector2){ px, GetScreenHeight() - 46 * s }, (i == scene ? 4.5f : 3.0f) * s, i == scene ? NORD8 : Fade(NORD3, 0.9f));
    }
    text_centered(FONT_REGULAR, "Click to skip · Esc to skip all", GetScreenHeight() - 30 * s, 13 * s, 0, Fade(NORD4, 0.35f));
    return false;
}

float ui_splash_skip(float t)
{
    int scene = (int)(t / SCENE_SECONDS);
    if (scene >= SCENES - 1) return 1e9f;   /* the last: done */
    return (scene + 1) * SCENE_SECONDS;
}
