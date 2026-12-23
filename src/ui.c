/* ui.c - Nord-themed HUD: Clay layout + renderer, raygui controls. */
#include "figure3d.h"
#include "mint.h"
#include "works.h"
#include "people.h"
#include "coins.h"
#include "vessel.h"
#include "ui.h"
#include "ui_internal.h"
#include "sfx.h"
#include "ui_pack.h"
#include "ui_dig.h"
#include "ui_home.h"
#include "ui_fleet.h"
#include "collection.h"
#include "workshop.h"
#include "supply.h"
#include "icons.h"
#include "portrait.h"

#include "raygui.h"
#include "raymath.h"
#include "law.h"
#include "earth.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Font ui_fonts[FONT_COUNT];
float ui_textScale = 1.18f;
static void *g_clayMemory;

/* Per-frame scratch for formatted strings; Clay keeps pointers until render. */
static char g_strBuf[32768];
static int g_strUsed;

/* raygui controls declared during layout, drawn after Clay renders. */
typedef struct { Clay_ElementId id; ControlKind kind; const char *label; bool *value; bool disabled; int layer; } Control;
static Control g_controls[96];
static int g_controlCount;

static bool g_leftPressed, g_rightPressed;
static int g_layer;       /* 0 = HUD, 1 = modal; only the top layer's controls draw */

/* ------------------------------------------------------------- helpers */

Clay_String ui_fmt(const char *f, ...)
{
    char *dst = g_strBuf + g_strUsed;
    int room = (int)sizeof(g_strBuf) - g_strUsed;
    if (room <= 1) return (Clay_String){ .length = 0, .chars = "" };
    va_list ap;
    va_start(ap, f);
    int n = vsnprintf(dst, room, f, ap);
    va_end(ap);
    if (n < 0) n = 0;
    if (n >= room) n = room - 1;
    g_strUsed += n + 1;
    return (Clay_String){ .isStaticallyAllocated = false, .length = n, .chars = dst };
}

Clay_String ui_str(const char *s) { return (Clay_String){ .length = (int32_t)strlen(s), .chars = s }; }

/* "2,500" (static text, for building longer strings). */
static const char *ui_thousands_text(int v)
{
    static char buf[4][24]; static int k;
    char *b = buf[k++ & 3];
    if (v >= 1000) snprintf(b, 24, "%d,%03d", v / 1000, v % 1000); else snprintf(b, 24, "%d", v);
    return b;
}

Clay_String ui_thousands(int v, const char *suffix)
{
    char raw[32], out[48];
    snprintf(raw, sizeof(raw), "%d", abs(v));
    int len = (int)strlen(raw), o = 0;
    if (v < 0) out[o++] = '-';
    for (int i = 0; i < len; i++) {
        out[o++] = raw[i];
        if ((len - i - 1) % 3 == 0 && i != len - 1) out[o++] = ',';
    }
    out[o] = 0;
    return ui_fmt("%s%s", out, suffix);
}

Clay_TextElementConfig *ui_text(int font, int size, Color col)
{
    return CLAY_TEXT_CONFIG({ .fontId = (uint16_t)font, .fontSize = (uint16_t)size, .textColor = cc(col),
                              .wrapMode = CLAY_TEXT_WRAP_NONE });
}

Clay_TextElementConfig *ui_text_wrap(int font, int size, Color col)
{
    uint16_t lh = (uint16_t)(size * UI_TEXT_SCALE * 1.4f + 0.5f);
    return CLAY_TEXT_CONFIG({ .fontId = (uint16_t)font, .fontSize = (uint16_t)size, .lineHeight = lh, .textColor = cc(col) });
}

void ui_section_title(const char *t)
{
    CLAY_TEXT(ui_str(t), CLAY_TEXT_CONFIG({ .fontId = FONT_BOLD, .fontSize = 13, .letterSpacing = 2, .textColor = cc(NORD9) }));
}

void ui_divider(void)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1) } }, .backgroundColor = cc(NORD2) }) {}
}

void ui_spacer(void)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } } }) {}
}

bool ui_hovered(Clay_ElementId id) { return Clay_PointerOver(id); }
bool ui_clicked(Clay_ElementId id) { return g_leftPressed && Clay_PointerOver(id); }
bool ui_right_clicked(Clay_ElementId id) { return g_rightPressed && Clay_PointerOver(id); }

static Clay_Dimensions measure_text(Clay_StringSlice text, Clay_TextElementConfig *config, void *userData)
{
    (void)userData;
    char tmp[512];
    int n = text.length < 511 ? text.length : 511;
    memcpy(tmp, text.chars, n);
    tmp[n] = 0;
    float fs = config->fontSize * UI_TEXT_SCALE;
    Vector2 sz = MeasureTextEx(ui_fonts[config->fontId], tmp, fs, (float)config->letterSpacing);
    return (Clay_Dimensions){ sz.x, fs * 1.25f };
}

static void clay_error(Clay_ErrorData e)
{
    TraceLog(LOG_WARNING, "Clay: %.*s", e.errorText.length, e.errorText.chars);
}

static Font load_font(const char *file)
{
    char path[1024];
    snprintf(path, sizeof(path), "%sassets/fonts/%s", GetApplicationDirectory(), file);
    if (!FileExists(path)) snprintf(path, sizeof(path), "%s/fonts/%s", ASSETS_DIR, file);

    /* ASCII plus a few typographic extras used in the HUD. */
    int count = 0;
    int *cps = LoadCodepoints(" !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`"
                              "abcdefghijklmnopqrstuvwxyz{|}~°·—–×äöüÄÖÜßéèàâêôçåÅøØæ›", &count);
    Font f = LoadFontEx(path, 64, cps, count);
    UnloadCodepoints(cps);
    GenTextureMipmaps(&f.texture);
    SetTextureFilter(f.texture, TEXTURE_FILTER_TRILINEAR);
    return f;
}

UiImage ui_image(Texture2D tex)
{
    return (UiImage){ tex, (Rectangle){ 0, 0, (float)tex.width, (float)tex.height } };
}

Texture2D ui_load_texture(const char *file)
{
    char path[1024];
    snprintf(path, sizeof(path), "%sassets/%s", GetApplicationDirectory(), file);
    if (!FileExists(path)) snprintf(path, sizeof(path), "%s/%s", ASSETS_DIR, file);
    if (!FileExists(path)) return (Texture2D){ 0 };
    Texture2D t = LoadTexture(path);
    GenTextureMipmaps(&t);
    SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    return t;
}

/* ------------------------------------------------------------- raygui */

static int hexc(Color c) { return ColorToInt(c); }

void ui_apply_raygui_style(float s)
{
    GuiSetFont(ui_fonts[FONT_MEDIUM]);
    GuiSetStyle(DEFAULT, TEXT_SIZE, (int)roundf(20 * s));
    GuiSetStyle(DEFAULT, TEXT_SPACING, 0);
    GuiSetStyle(DEFAULT, BORDER_WIDTH, s >= 1.5f ? 2 : 1);

    GuiSetStyle(DEFAULT, BORDER_COLOR_NORMAL, hexc(NORD3));
    GuiSetStyle(DEFAULT, BASE_COLOR_NORMAL, hexc(NORD1));
    GuiSetStyle(DEFAULT, TEXT_COLOR_NORMAL, hexc(NORD4));
    GuiSetStyle(DEFAULT, BORDER_COLOR_FOCUSED, hexc(NORD8));
    GuiSetStyle(DEFAULT, BASE_COLOR_FOCUSED, hexc(NORD2));
    GuiSetStyle(DEFAULT, TEXT_COLOR_FOCUSED, hexc(NORD6));
    GuiSetStyle(DEFAULT, BORDER_COLOR_PRESSED, hexc(NORD8));
    GuiSetStyle(DEFAULT, BASE_COLOR_PRESSED, hexc(NORD10));
    GuiSetStyle(DEFAULT, TEXT_COLOR_PRESSED, hexc(NORD6));
    GuiSetStyle(DEFAULT, BORDER_COLOR_DISABLED, hexc(NORD2));
    GuiSetStyle(DEFAULT, BASE_COLOR_DISABLED, hexc(NORD1));
    GuiSetStyle(DEFAULT, TEXT_COLOR_DISABLED, hexc(NORD3));
    GuiSetStyle(DEFAULT, BACKGROUND_COLOR, hexc(NORD0));
    GuiSetStyle(DEFAULT, LINE_COLOR, hexc(NORD3));

    GuiSetStyle(CHECKBOX, TEXT_PADDING, (int)roundf(10 * s));
    GuiSetStyle(CHECKBOX, CHECK_PADDING, (int)roundf(4 * s));
    GuiSetStyle(CHECKBOX, TEXT_COLOR_PRESSED, hexc(NORD8));
    GuiSetStyle(CHECKBOX, BASE_COLOR_PRESSED, hexc(NORD8));
}

void ui_control(const char *idLabel, int index, ControlKind kind, const char *label, bool *value, float w, float h, bool disabled)
{
    if (g_controlCount >= (int)(sizeof(g_controls) / sizeof(g_controls[0]))) return;
    Clay_ElementId id = Clay_GetElementIdWithIndex(ui_str(idLabel), (uint32_t)index);
    CLAY({ .id = id, .layout = { .sizing = { w > 0 ? CLAY_SIZING_FIXED(w) : CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(h) } } }) {}
    g_controls[g_controlCount++] = (Control){ id, kind, label, value, disabled, g_layer };
}

static void draw_controls(float s, int topLayer)
{
    for (int i = 0; i < g_controlCount; i++) {
        Control *c = &g_controls[i];
        if (c->layer != topLayer) continue;
        Clay_ElementData d = Clay_GetElementData(c->id);
        if (!d.found) continue;
        Rectangle r = { d.boundingBox.x * s, d.boundingBox.y * s, d.boundingBox.width * s, d.boundingBox.height * s };
        if (c->disabled) GuiDisable();
        switch (c->kind) {
        case CTRL_CHECKBOX: {
            float box = 22 * s;
            GuiCheckBox((Rectangle){ r.x, r.y + (r.height - box) * 0.5f, box, box }, c->label, c->value);
        } break;
        case CTRL_TOGGLE:
            GuiToggle(r, c->label, c->value);
            break;
        case CTRL_BUTTON:
            if (GuiButton(r, c->label) && !c->disabled) *c->value = true;
            break;
        }
        GuiEnable();
    }
}

/* ------------------------------------------------------------- renderer */

static Color to_color(Clay_Color c)
{
    return (Color){ (unsigned char)c.r, (unsigned char)c.g, (unsigned char)c.b, (unsigned char)c.a };
}

/* Render commands at or above this z-index are held back and drawn after
 * the raygui controls (tooltips over buttons). */
#define UI_Z_OVER_CONTROLS 30
static int g_zMin = -32768, g_zMax = 32767;

void ui_render_commands(Clay_RenderCommandArray cmds, float s)
{
    char tmp[1024];
    for (int i = 0; i < cmds.length; i++) {
        Clay_RenderCommand *cmd = Clay_RenderCommandArray_Get(&cmds, i);
        if (cmd->zIndex < g_zMin || cmd->zIndex > g_zMax) continue;
        Clay_BoundingBox b = cmd->boundingBox;
        Rectangle r = { roundf(b.x * s), roundf(b.y * s), roundf(b.width * s), roundf(b.height * s) };
        switch (cmd->commandType) {
        case CLAY_RENDER_COMMAND_TYPE_RECTANGLE: {
            Clay_RectangleRenderData *d = &cmd->renderData.rectangle;
            float rad = d->cornerRadius.topLeft * s;
            if (rad > 0) DrawRectangleRounded(r, fminf(1.0f, 2 * rad / fminf(r.width, r.height)), 12, to_color(d->backgroundColor));
            else DrawRectangleRec(r, to_color(d->backgroundColor));
        } break;
        case CLAY_RENDER_COMMAND_TYPE_BORDER: {
            Clay_BorderRenderData *d = &cmd->renderData.border;
            float rad = d->cornerRadius.topLeft * s;
            float thick = fmaxf(1.0f, roundf(d->width.top * s));
            if (rad > 0) DrawRectangleRoundedLinesEx(r, fminf(1.0f, 2 * rad / fminf(r.width, r.height)), 12, thick, to_color(d->color));
            else DrawRectangleLinesEx(r, thick, to_color(d->color));
        } break;
        case CLAY_RENDER_COMMAND_TYPE_TEXT: {
            Clay_TextRenderData *d = &cmd->renderData.text;
            int n = d->stringContents.length < 1023 ? d->stringContents.length : 1023;
            memcpy(tmp, d->stringContents.chars, n);
            tmp[n] = 0;
            float fs = d->fontSize * UI_TEXT_SCALE * s;
            DrawTextEx(ui_fonts[d->fontId], tmp, (Vector2){ r.x, roundf(r.y + fs * 0.1f) }, fs, d->letterSpacing * s, to_color(d->textColor));
        } break;
        case CLAY_RENDER_COMMAND_TYPE_IMAGE: {
            Clay_ImageRenderData *d = &cmd->renderData.image;
            const UiImage *img = d->imageData;
            if (!img || !img->tex.id) break;
            Clay_Color t = d->backgroundColor;
            Color tint = (t.r || t.g || t.b || t.a) ? to_color(t) : WHITE;
            DrawTexturePro(img->tex, img->src, r, (Vector2){ 0, 0 }, 0, tint);
        } break;
        case CLAY_RENDER_COMMAND_TYPE_SCISSOR_START:
            BeginScissorMode((int)r.x, (int)r.y, (int)r.width, (int)r.height);
            break;
        case CLAY_RENDER_COMMAND_TYPE_SCISSOR_END:
            EndScissorMode();
            break;
        default: break;
        }
    }
}

/* ------------------------------------------------------------- HUD pieces */

static void stat_chip(const char *label, Clay_String value, Color valueColor)
{
    CLAY({ .layout = { .padding = { 14, 14, 7, 7 }, .childGap = 8, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(8) }) {
        CLAY_TEXT(ui_str(label), ui_text(FONT_REGULAR, 15, dim(NORD4, 150)));
        CLAY_TEXT(value, ui_text(FONT_BOLD, 18, valueColor));
    }
}

static void info_row(const char *label, Clay_String value, Color swatch, bool hasSwatch)
{
    if (value.length > 30) {   /* long values go under the label and wrap */
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
            CLAY_TEXT(ui_str(label), ui_text(FONT_REGULAR, 16, dim(NORD4, 150)));
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 8, .padding = { 12, 0, 0, 0 } } }) {
                if (hasSwatch) {
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(12), CLAY_SIZING_FIXED(12) } },
                           .backgroundColor = cc(swatch), .cornerRadius = CLAY_CORNER_RADIUS(3) }) {}
                }
                CLAY_TEXT(value, ui_text_wrap(FONT_MEDIUM, 16, NORD6));
            }
        }
        return;
    }
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
        CLAY_TEXT(ui_str(label), ui_text(FONT_REGULAR, 16, dim(NORD4, 150)));
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) } } }) {}
        if (hasSwatch) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(12), CLAY_SIZING_FIXED(12) } },
                   .backgroundColor = cc(swatch), .cornerRadius = CLAY_CORNER_RADIUS(3) }) {}
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(8), CLAY_SIZING_FIXED(1) } } }) {}
        }
        CLAY_TEXT(value, ui_text(FONT_MEDIUM, 16, NORD6));
    }
}

/* Colours of the classes in the townsfolk bar (people.h's PopClass order). */
static Color pop_class_color(int cls)
{
    const Color C[POP_CLASS_COUNT] = { NORD15, NORD13, NORD8, NORD14, NORD12, NORD11 };
    return cls >= 0 && cls < POP_CLASS_COUNT ? C[cls] : NORD4;
}

static Color mood_color(float content)
{
    return content >= 215 ? NORD14 : content >= 195 ? NORD4 : content >= 160 ? NORD12 : NORD11;
}

/* The town's people: a bar of its classes (hover one for how they're doing),
 * their mood, and who is going hungry. Only towns with townspeople. */
static void people_panel(App *app, int ci)
{
    const World *w = &app->world;
    PeopleSummary ps;
    if (!people_summary(w, ci, &ps) || ps.total <= 0) return;
    int hover = -1;
    CLAY({ .id = CLAY_ID("PopBar"), .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(12) }, .childGap = 2 },
           .cornerRadius = CLAY_CORNER_RADIUS(3) }) {
        for (int k = 0; k < POP_CLASS_COUNT; k++) {
            if (!ps.count[k]) continue;
            Clay_ElementId id = CLAY_IDI("PopSeg", k);
            bool over = Clay_PointerOver(id);
            if (over) hover = k;
            CLAY({ .id = id, .layout = { .sizing = { CLAY_SIZING_PERCENT((float)ps.count[k] / (float)ps.total * 0.97f), CLAY_SIZING_GROW(0) } },
                   .backgroundColor = cc(over ? pop_class_color(k) : dim(pop_class_color(k), 190)), .cornerRadius = CLAY_CORNER_RADIUS(2) }) {}
        }
    }
    info_row("Townsfolk", ui_fmt("%s", people_mood_name(ps.contentAll)), mood_color(ps.contentAll), true);
    int worst = people_worst_class(&ps);
    if (ps.hungryTotal * 200 >= ps.total && worst >= 0)   /* half a percent or more */
        info_row("Going hungry", ui_fmt("%s, mostly %s", ui_thousands_text(ps.hungryTotal), pop_class_name(worst)), NORD11, true);
    if (hover < 0) return;
    Clay_ElementData bar = Clay_GetElementData(CLAY_ID("PopBar")), panel = Clay_GetElementData(CLAY_ID("TownPanel"));
    float barY = bar.found && panel.found ? bar.boundingBox.y - panel.boundingBox.y - 20 : 0;
    /* What hovering a class shows: beside the town panel, level with the bar. */
    char name[24];
    snprintf(name, sizeof name, "%s", pop_class_name(hover));
    name[0] = (char)(name[0] - 'a' + 'A');
    CLAY({ .id = CLAY_ID("PopTip"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID, .parentId = CLAY_ID("TownPanel").id,
                         .attachPoints = { .element = CLAY_ATTACH_POINT_LEFT_TOP, .parent = CLAY_ATTACH_POINT_RIGHT_TOP },
                         .offset = { 12, barY }, .zIndex = 30, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH },
           .layout = { .sizing = { CLAY_SIZING_FIXED(290), CLAY_SIZING_FIT(0) }, .padding = { 14, 14, 10, 10 }, .childGap = 6,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = cc(THEME_PANEL_RAISED), .cornerRadius = CLAY_CORNER_RADIUS(8),
           .border = { .color = cc(pop_class_color(hover)), .width = CLAY_BORDER_OUTSIDE(1) } }) {
        CLAY_TEXT(ui_fmt("%s · %s", name, ui_thousands_text(ps.count[hover])), ui_text(FONT_BOLD, 16, pop_class_color(hover)));
        info_row("Mood", ui_fmt("%s", people_mood_name(ps.content[hover])), mood_color(ps.content[hover]), true);
        static const char *const TIER[NEED_TIER_COUNT] = { "Food and drink", "Cloth, fuel, wine", "Luxuries" };
        for (int t = 0; t < NEED_TIER_COUNT; t++) {
            if (people_need_k(hover, t) <= 0) continue;
            float f = ps.met[hover][t] / 255.0f;
            const char *how = f >= 0.97f ? "plenty" : f >= 0.85f ? "enough" : f >= 0.6f ? "short" : "going without";
            info_row(TIER[t], ui_str(how), f >= 0.85f ? NORD14 : f >= 0.6f ? NORD12 : NORD11, true);
        }
        if (ps.hungry[hover]) info_row("Going hungry", ui_thousands(ps.hungry[hover], ""), BLANK, false);
        if (hover == POP_LABORERS && ps.atWorks) info_row("At the works", ui_thousands(ps.atWorks, ""), BLANK, false);
    }
}

static Clay_String fmt_lat(float v) { return ui_fmt("%.1f° %c", fabsf(v), v >= 0 ? 'N' : 'S'); }
static Clay_String fmt_lon(float v) { return ui_fmt("%.1f° %c", fabsf(v), v >= 0 ? 'E' : 'W'); }

static void top_bar(App *app)
{
    const World *w = &app->world;
    const Inventory *inv = &app->player.inv;
    CLAY({ .id = CLAY_ID("TopBar"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(66) }, .padding = { 22, 14, 0, 0 }, .childGap = 14,
                       .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
           PANEL_STYLE }) {
        CLAY({ .layout = { .childGap = 12, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(26) } },
                   .backgroundColor = cc(NORD8), .cornerRadius = CLAY_CORNER_RADIUS(3) }) {}
            bool roomy = app->viewOnly || GetScreenWidth() / app->uiScale > 1650;    /* a narrow window needs the room */
            if (roomy) CLAY_TEXT(CLAY_STRING("HEXMARKET"), CLAY_TEXT_CONFIG({ .fontId = FONT_BOLD, .fontSize = 22, .letterSpacing = 4, .textColor = cc(NORD6) }));
            if (roomy)
                CLAY_TEXT(ui_str(w->name), ui_text(FONT_REGULAR, 16, dim(NORD4, 140)));
        }
        ui_spacer();

        if (app->viewOnly) {
            stat_chip("Tiles", ui_thousands(w->island ? w->tileCount : (int)w->cellCount, ""), NORD8);
            if (w->island) stat_chip("Level", ui_fmt("%d", w->subdivisions), NORD6);
            else if (w->grid) stat_chip("Detail", ui_fmt("L%d of %d%s", app->globe.streamLevel, w->subdivisions,
                                                    app->globe.streamPending ? " · loading" : ""), app->globe.streamPending ? NORD13 : NORD6);
            else stat_chip("Level", ui_fmt("%d", w->subdivisions), NORD6);
            stat_chip("FPS", ui_fmt("%d", GetFPS()), GetFPS() >= 50 ? NORD14 : (GetFPS() >= 25 ? NORD13 : NORD11));
            if (w->grid && !w->island) stat_chip("Drawn", ui_fmt("%d blocks · %.1fM tris", app->globe.chunksDrawn, app->globe.trianglesDrawn / 1e6f), NORD4);
            else stat_chip("Drawn", ui_fmt("%d/%d chunks · %.1fM tris", app->globe.chunksDrawn, app->globe.chunkCount,
                                      app->globe.trianglesDrawn / 1e6f), NORD4);
            ui_control("DetailsToggle", 0, CTRL_TOGGLE, "Details", &app->sidePanelOpen, 116, 40, false);
        } else {
        int city = app_player_city(app);
        bool atSea = app->journey.active && app->journey.ship >= 0;
        if (GetScreenWidth() / app->uiScale > 1650 || !world_is_wasteland(w)) stat_chip("Location", ui_str(city >= 0 ? w->cities[city].name : (atSea ? "At sea" : app->journey.pushing ? "Pushing" : world_is_wasteland(w) && app->journey.active ? "Riding" : "On the road")), NORD8);
        stat_chip("Purse", ui_thousands(purse_worth(w, coin_place(w, app->player.tile), inv), " d"), NORD13);
        if (app->settings.showFps) stat_chip("FPS", ui_fmt("%d", GetFPS()), GetFPS() >= 50 ? NORD14 : NORD13);
        char date[24];
        world_date_text(w, app->player.day, false, date, sizeof date);
        if (date[0]) stat_chip("Date", ui_fmt("%s · %.3s", date, weekday_name(world_weekday(app->player.day))), NORD6);
        else stat_chip("Day", ui_fmt("%d · %.3s", app->player.day, weekday_name(world_weekday(app->player.day))), NORD6);
        if (world_is_wasteland(w)) {
            int cans = inv->count[GOOD_GASOLINE];
            stat_chip("Gas", cans ? ui_fmt("%.1f + %d", app->player.fuel, cans) : ui_fmt("%.1f / %.0f", app->player.fuel, fleet_tank(&app->player)),
                      app->player.fuel < 0.2f * fleet_tank(&app->player) ? NORD11 : app->player.fuel < 0.4f * fleet_tank(&app->player) ? NORD13 : NORD14);
        }
        stat_chip("Load", ui_fmt("%.0f / %d", inv_weight(inv), inv_capacity(inv)), NORD14);
        if (app->player.shipCount) stat_chip("Ships", ui_fmt("%d", app->player.shipCount), NORD9);
        bool tight = GetScreenWidth() / app->uiScale <= 1650;
        if (world_is_wasteland(w)) ui_control("PackToggle", 0, CTRL_TOGGLE, "Pack", &app->packOpen, tight ? 72 : 100, 40, false);
        if (world_is_wasteland(w) && !app->journey.active) ui_control("FleetToggle", 0, CTRL_TOGGLE, "Vehicle", &app->fleetOpen, tight ? 86 : 110, 40, false);
        ui_control("CollectionToggle", 0, CTRL_TOGGLE, "Collection", &app->collectionOpen, tight && world_is_wasteland(w) ? 108 : 130, 40, false);
        if (w->def && (w->def->moneyStock > 0 || w->def->roadCount || world_is_wasteland(w)))
            ui_control("RealmsToggle", 0, CTRL_TOGGLE, world_is_wasteland(&app->world) ? "Factions" : "Realms", &app->realmsOpen, tight && world_is_wasteland(w) ? 92 : 116, 40, false);
        ui_control("DetailsToggle", 0, CTRL_TOGGLE, "Details", &app->sidePanelOpen, tight && world_is_wasteland(w) ? 84 : 116, 40, false);
        }
    }
}

static void legend_row(Color c, bool square, const char *label)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 12, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(14), CLAY_SIZING_FIXED(14) } },
               .backgroundColor = cc(c), .cornerRadius = CLAY_CORNER_RADIUS(square ? 2 : 7),
               .border = { .color = cc(NORD0), .width = CLAY_BORDER_OUTSIDE(2) } }) {}
        CLAY_TEXT(ui_str(label), ui_text_wrap(FONT_MEDIUM, 16, NORD6));
    }
}

/* Side panel for streamed maps: tiles are computed, not stored. */
static void side_panel_grid(App *app)
{
    const World *w = &app->world;
    CLAY({ .id = CLAY_ID("SidePanel"),
           .layout = { .sizing = { CLAY_SIZING_FIXED(420), CLAY_SIZING_FIT(0) }, .padding = CLAY_PADDING_ALL(22), .childGap = 14,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() },
           PANEL_STYLE }) {
        const MapRegion *rg = app->globe.region;
        if (app->globe.selectedTile < 0 && rg) {
            ui_section_title("REGION");
            CLAY_TEXT(ui_str(rg->name), ui_text(FONT_BOLD, 30, NORD6));
            CLAY_TEXT(ui_str(rg->about), ui_text_wrap(FONT_REGULAR, 16, NORD4));
            ui_divider();
            legend_row(NORD13, false, rg->majorLabel);
            if (rg->kontorLabel) legend_row(NORD8, true, rg->kontorLabel);
            legend_row(NORD6, false, "Other towns (zoom in)");
            if (w->skin) legend_row(world_terrain_color(w, TERRAIN_HOT_ZONE), false, "Craters and hot zones");
            CLAY_TEXT(CLAY_STRING("Click any tile to inspect it."), ui_text_wrap(FONT_REGULAR, 15, dim(NORD4, 160)));
        } else if (app->globe.selectedTile < 0) {
            ui_section_title("NOTHING SELECTED");
            CLAY_TEXT(CLAY_STRING("Click any tile to inspect it. Detail streams in as you zoom: the top bar shows the level being drawn."),
                      ui_text_wrap(FONT_REGULAR, 16, NORD4));
        } else {
            GeoCell c = app->globe.selectedCell;
            float lat, lon, elev, precip;
            Terrain t = world_terrain_at(geogrid_pos(w->grid, c.f, c.i, c.j), 63.43f / w->grid->N, 0, &lat, &lon, &elev, &precip);
            int stored = world_tile_of_cell(w, c);
            if (stored >= 0) t = w->terrain[stored];      /* the map's own land, where it keeps tiles */
            Vector3 corners[6];
            int n = geogrid_corners(w->grid, c, corners);
            ui_section_title("TILE");
            CLAY_TEXT(ui_str(world_terrain_name(w, t)), ui_text(FONT_BOLD, 30, NORD6));
            ui_divider();
            info_row("Terrain", ui_str(world_terrain_name(w, t)), world_terrain_color(w, t), true);
            info_row("Latitude", fmt_lat(lat), BLANK, false);
            info_row("Longitude", fmt_lon(lon), BLANK, false);
            if (terrain_is_water(t)) info_row("Depth", ui_thousands((int)roundf(-elev), " m"), BLANK, false);
            else info_row("Elevation", ui_thousands((int)roundf(elev), " m"), BLANK, false);
            info_row("Rainfall", precip >= 0 ? ui_thousands((int)roundf(precip), " mm/yr") : CLAY_STRING("—"), BLANK, false);
            ui_divider();
            info_row("Grid address", ui_fmt("face %d, %d / %d", c.f, c.i, c.j), BLANK, false);
            info_row("Shape", ui_str(n == 5 ? "pentagon (one of 12)" : "hexagon"), BLANK, false);
            info_row("Tile width", ui_fmt("~%.1f km", world_tile_spacing(w) * 6371.0f), BLANK, false);
        }
    }
}

/* Voyages to the selected town aboard each ship lying where you are. */
static void voyage_section(App *app, int t)
{
    const World *w = &app->world;
    const Player *p = &app->player;
    const Journey *j = &app->journey;
    static bool sail[MAX_SHIPS];
    for (int i = 0; i < MAX_SHIPS; i++) if (sail[i]) { sail[i] = false; app_start_voyage(app, i); return; }
    int docked = 0;
    for (int i = 0; i < p->shipCount; i++) docked += p->ships[i].tile == p->tile;
    if (!docked || j->planTarget != t) return;
    ui_divider();
    ui_section_title("BY SHIP");
    for (int i = 0; i < p->shipCount; i++) {
        const Ship *s = &p->ships[i];
        if (s->tile != p->tile) continue;
        if (!j->shipPlanOk[i]) {
            CLAY_TEXT(ui_fmt("The %s %s can't reach %s.", TextToLower(VESSELS[s->type].name), ship_name(s), w->cities[w->city[t]].name),
                      ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 150)));
            continue;
        }
        VoyageCost c = voyage_cost(p, i, &j->shipPlan[i]);
        SailCheck why = voyage_check(p, i, &j->shipPlan[i]);
        Customs cu = app_customs(app, t, i);
        bool cleared = cu.banned < 0 && inv_purse(&p->inv) >= c.wages + c.owed + c.provisions + cu.duty;
        char cuText[200];
        law_customs_text(w, w->cities[w->city[p->tile]].realm, cu, cuText, sizeof cuText);
        int days = (int)ceilf(c.days);
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 2, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                CLAY_TEXT(ui_fmt("%s %s · %d day%s, arrive day %d", VESSELS[s->type].name, ship_name(s), days, days == 1 ? "" : "s",
                                 p->day + (int)roundf(c.days)), ui_text(FONT_BOLD, 15, NORD8));
                CLAY_TEXT(c.owed ? ui_fmt("Crew %d d + %d d owed · provisions %d d", c.wages, c.owed, c.provisions)
                                 : ui_fmt("Crew %d d · provisions %d d", c.wages, c.provisions),
                          ui_text(FONT_REGULAR, 14, dim(NORD4, 170)));
            }
            ui_control("SailShip", i, CTRL_BUTTON, "Sail", &sail[i], 72, 36, why != SAIL_OK || !cleared);
        }
        if (cuText[0]) CLAY_TEXT(ui_fmt("%s", cuText), ui_text_wrap(FONT_MEDIUM, 14, cu.banned >= 0 ? NORD11 : NORD12));
        if (why != SAIL_OK) CLAY_TEXT(ui_str(voyage_check_text(why)), ui_text_wrap(FONT_REGULAR, 13, dim(NORD12, 220)));
    }
}

/* The town's shipyard and your ships lying in its port. */
static void shipyard_section(App *app, int ci)
{
    const World *w = &app->world;
    const Player *p = &app->player;
    const City *c = &w->cities[ci];
    static bool buy[VESSEL_COUNT], sell[MAX_SHIPS], cargo[MAX_SHIPS];
    for (int v = 0; v < VESSEL_COUNT; v++) if (buy[v]) { buy[v] = false; app_buy_ship(app, ci, v); return; }
    for (int i = 0; i < MAX_SHIPS; i++) if (sell[i]) { sell[i] = false; app_sell_ship(app, i); return; }
    for (int i = 0; i < MAX_SHIPS; i++) if (cargo[i]) { cargo[i] = false; app_open_cargo(app, i); return; }

    int docked = 0;
    for (int i = 0; i < p->shipCount; i++) docked += p->ships[i].tile == c->tile;
    if (!c->yard && !docked) return;
    ui_divider();
    if (c->yard) {
        ui_section_title("SHIPYARD");
        for (int v = 0; v < VESSEL_COUNT; v++) {
            if (!(c->yard & VESSELS[v].yard)) continue;
            ShipBuy why = ship_can_buy(w, p, ci, (VesselType)v);
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 2, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    CLAY_TEXT(ui_fmt("%s · %s", VESSELS[v].name, ui_thousands(VESSELS[v].price, " d").chars), ui_text(FONT_BOLD, 16, NORD6));
                    CLAY_TEXT(ui_fmt("Hold %d · crew %d d a day", VESSELS[v].hold, VESSELS[v].wage), ui_text(FONT_REGULAR, 14, dim(NORD4, 170)));
                }
                ui_control("BuyShip", v, CTRL_BUTTON, "Buy", &buy[v], 72, 36, why != BUY_OK);
            }
            if (why != BUY_OK && why != BUY_NOT_HERE)
                CLAY_TEXT(ui_str(ship_buy_text(why)), ui_text_wrap(FONT_REGULAR, 13, dim(NORD12, 220)));
        }
    }
    if (docked) {
        ui_section_title("YOUR SHIPS IN PORT");
        for (int i = 0; i < p->shipCount; i++) {
            const Ship *s = &p->ships[i];
            if (s->tile != c->tile) continue;
            int owed = ship_wages_owed(s, p->day);
            bool empty = inv_weight(&s->hold) <= 0;
            for (int g = 0; g < GOOD_COUNT && empty; g++) empty = s->hold.count[g] == 0;
            bool canSell = c->yard && p->tile == s->tile && owed == 0 && empty;
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 2, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                CLAY_TEXT(ui_fmt("%s %s", VESSELS[s->type].name, ship_name(s)), ui_text(FONT_BOLD, 16, NORD9));
                CLAY_TEXT(owed ? ui_fmt("Hold %.0f / %d · wages owed %d d", inv_weight(&s->hold), VESSELS[s->type].hold, owed)
                               : ui_fmt("Hold %.0f / %d · crew paid", inv_weight(&s->hold), VESSELS[s->type].hold),
                          ui_text(FONT_REGULAR, 14, owed ? NORD12 : dim(NORD4, 170)));
            }
            if (p->tile == s->tile && !app->journey.active) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10 } }) {
                    ui_control("CargoShip", i, CTRL_BUTTON, "Cargo", &cargo[i], 0, 36, false);
                    if (c->yard)
                        ui_control("SellShip", i, CTRL_BUTTON, ui_fmt("Sell %s", ui_thousands(ship_sale_price(s), " d").chars).chars, &sell[i], 150, 36, !canSell);
                }
            }
        }
        CLAY_TEXT(p->tile == c->tile ? CLAY_STRING("Select another town to plan a voyage. Crews are paid whenever you're in port.")
                                     : CLAY_STRING("Waiting for you. Wages build up until you come back."),
                  ui_text_wrap(FONT_REGULAR, 13, dim(NORD4, 130)));
    }
}

/* The town's facts as rows: people, traders, coin, works, wants, seasons. */
static void town_rows(App *app, int ci)
{
    const World *w = &app->world;
    int present = 0;
    for (int i = 0; i < w->cities[ci].npcCount; i++)
        present += npc_present(w, &w->npcs[w->cities[ci].firstNpc + i], app->player.day);
    if (w->cities[ci].population > 0) {
        int pop = w->cities[ci].population;
        info_row("Population", ui_thousands(pop, " people"), BLANK, false);
    }
    people_panel(app, ci);
    info_row("Traders today", ui_fmt("%d of %d", present, w->cities[ci].npcCount), BLANK, false);
    for (int ni = 0; ni < w->npcCount; ni++) {
        const Npc *tn = &w->npcs[ni];
        if (!tn->traveller || !npc_trading_in(w, tn, ci, app->player.day)) continue;
        int left, next;
        npc_city_on(w, tn, app->player.day, &left, &next);
        info_row("Visiting", ui_fmt("%s, %d more day%s", tn->name, left, left == 1 ? "" : "s"), NORD15, true);
    }
    char banned[96];
    law_banned_text(w, w->cities[ci].realm, banned, sizeof banned);
    if (banned[0]) info_row("Banned here", ui_fmt("%s", banned), NORD11, true);
    int toMarket = city_days_to_market(w, ci, app->player.day);
    info_row("Market day", toMarket == 0 ? ui_fmt("today (%s)", weekday_name(w->cities[ci].marketDay))
                                         : ui_fmt("%s, in %d day%s", weekday_name(w->cities[ci].marketDay), toMarket, toMarket == 1 ? "" : "s"),
             BLANK, false);
    /* The realm's coin and how far its prices have risen; the mines that ship here. */
    int realmCoin = coin_of_realm(w, w->cities[ci].realm);
    if (realmCoin >= 0) {
        int idx = mint_index(w, w->cities[ci].realm);
        info_row("Coin", ui_fmt("%s, %d d", GOODS[realmCoin].name, coin_worth(w, ci, realmCoin)), BLANK, false);
        if (w->def && w->def->moneyStock > 0)
            info_row("Prices", ui_fmt("%d (%d = 100)", idx, w->def->startYear), idx > 100 ? NORD12 : BLANK, idx > 100);
    }
    for (int mi = 0; w->def && mi < w->def->mineCount; mi++) {
        const MineDef *md = &w->def->mines[mi];
        if (mine_city(w, md) != ci) continue;
        info_row(good_is_coin(md->good) ? "Silver mine" : "Mine", good_is_coin(md->good) ? ui_fmt("%s, to the mint", md->name) : ui_str(md->name), NORD8, true);
    }
    for (int wi = 0; w->def && wi < w->def->workCount; wi++) {   /* what is made here */
        const WorkDef *wk = &w->def->works[wi];
        if (work_city(w, wk) != ci) continue;
        float yr = work_year(w, (int)(wk - w->def->works));
        const char *year = yr >= 1.1f ? " · fine year" : yr <= 0.9f ? " · poor year" : "";
        info_row(wk->mine ? "Mine" : "Works", ui_fmt("%s · %s %s%s", wk->name, ui_thousands_text(wk->workers), wk->rural ? "up country" : "at work", year),
                 yr <= 0.9f ? NORD12 : NORD14, true);
    }
    if (w->cities[ci].population > 0) {   /* what the town wants, and what it has to spare */
        int dear[2], cheap[2], nc;
        int nd = town_extremes(w, ci, dear, cheap, 2, &nc);
        if (nd) info_row("In demand", nd > 1 ? ui_fmt("%s, %s", GOODS[dear[0]].name, GOODS[dear[1]].name) : ui_str(GOODS[dear[0]].name), NORD12, true);
        if (nc) info_row("Surplus", nc > 1 ? ui_fmt("%s, %s", GOODS[cheap[0]].name, GOODS[cheap[1]].name) : ui_str(GOODS[cheap[0]].name), NORD14, true);
    }
    for (int ei = 0; w->def && ei < w->def->exportCount; ei++) {   /* what may leave the realm */
        const ExportDef *ed = &w->def->exports[ei];
        if (ed->realm != w->cities[ci].realm) continue;
        info_row(ed->dutyPct == LAW_EXPORT_BANNED ? "No export" : "Export duty",
                 ed->dutyPct == LAW_EXPORT_BANNED ? ui_str(GOODS[ed->good].name) : ui_fmt("%s, %d%%", GOODS[ed->good].name, ed->dutyPct),
                 ed->dutyPct == LAW_EXPORT_BANNED ? NORD11 : NORD12, true);
    }
    for (int mi = 0; w->def && mi < w->def->mineCount; mi++)   /* shut mines say so */
        if (mine_city(w, &w->def->mines[mi]) == ci && !mine_open(w, mi))
            info_row("Shut", ui_fmt("%s, by the %s", w->def->mines[mi].name, w->realms[w->cities[ci].realm].name), NORD11, true);
    if (w->cities[ci].kontor && w->def && w->def->kontorPct)
        info_row("Hanse Kontor", ui_fmt("%d%% better terms for you", w->def->kontorPct), NORD8, true);
    /* Goods that follow the year here. */
    int doy = world_day_of_year(w, app->player.day);
    for (int si = 0; doy && w->def && si < w->def->seasonCount; si++) {
        const SeasonDef *sd = &w->def->seasons[si];
        if (strcmp(sd->city, w->cities[ci].name)) continue;
        char from[16], to[16];
        world_doy_text(sd->from, from, sizeof from);
        world_doy_text(sd->to, to, sizeof to);
        bool in = world_in_season(sd, doy);
        if (town_work(w, ci, sd->good))   /* the works carry the season */
            info_row(GOODS[sd->good].name, in ? ui_fmt("in season to %s (works busy)", to)
                                              : ui_fmt("season %s to %s (works quiet)", from, to),
                     in ? NORD14 : NORD12, true);
        else info_row(GOODS[sd->good].name, in ? ui_fmt("in season to %s (%+d%%)", to, sd->inPct)
                                               : ui_fmt("season %s to %s (now %+d%%)", from, to, sd->outPct),
                      in ? NORD14 : NORD12, true);
    }
}

/* The town's details, in their own panel on the left: its people, market,
 * coin, works and seasons. Scrolls when it's taller than the screen. */
static void town_panel(App *app)
{
    const World *w = &app->world;
    int t = app->globe.selectedTile;
    int ci = t >= 0 && t < w->tileCount ? w->city[t] : -1;
    if (ci < 0 || app->viewOnly) return;
    CLAY({ .id = CLAY_ID("TownPanel"),
           .layout = { .sizing = { CLAY_SIZING_FIXED(400), CLAY_SIZING_FIT(0) }, .padding = CLAY_PADDING_ALL(22), .childGap = 14,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() },
           PANEL_STYLE }) {
        ui_section_title("TOWN");
        CLAY_TEXT(ui_str(w->cities[ci].name), ui_text(FONT_BOLD, 24, NORD6));
        ui_divider();
        town_rows(app, ci);
    }
}

static void fill_button(App *app, int ci, const char *id, float width, bool *hit)
{
    float gallons;
    int cost = ride_fill_cost(&app->world, &app->player, ci, &gallons);
    bool full = app->player.fuel > fleet_tank(&app->player) - 0.05f;
    ui_control(id, 0, CTRL_BUTTON, full ? "Tank's full" : cost <= 0 ? "No money for gas" : ui_fmt("Buy %.1f gal of gas (%d d)", gallons, cost).chars,
               hit, width, width > 0 ? 40 : 44, full || cost <= 0);
}

/* A ride across the wasteland: how long, how much gas, whether you'll be
 * pushing, and the way through the hot zones when there is a quicker one. */
static void ride_section(App *app, int t, bool *travel, bool *hot)
{
    const World *w = &app->world;
    const Player *p = &app->player;
    const Journey *j = &app->journey;
    int perDay = fleet_upkeep(p), purse = inv_purse(&p->inv);
    Customs cu = app_customs(app, t, -1);
    char cuText[200];
    int here = app_player_city(app);
    law_customs_text(w, here >= 0 ? w->cities[here].realm : -1, cu, cuText, sizeof cuText);
    bool stopped = cu.banned >= 0 || purse < cu.duty;
    const char *stop = cu.banned >= 0 ? "Customs won't let you pass" : "Can't pay the customs duty";
    if (j->planOk) {
        RidePlan r = ride_plan(w, p, &j->plan);
        float have = p->fuel + p->inv.count[GOOD_GASOLINE] * RIDE_CAN;
        info_row("Ride", ui_fmt("%s, %.0f miles", travel_days_text(r.days), r.miles), BLANK, false);
        if (fleet_rolling(p) > 0) info_row("Gas", ui_fmt("%.1f of your %.1f gal", r.gas, have), r.pushed ? NORD11 : NORD14, true);
        if (r.cans) info_row("From cans", ui_fmt("%d", r.cans), BLANK, false);
        int tolls = travel_route_tolls(w, &j->plan);
        if (tolls > 0) info_row("Road tolls", ui_fmt("%d d", tolls), BLANK, false);
        info_row("Food and beds", ui_fmt("%d d", travel_provisions(r.days, perDay)), BLANK, false);
        if (r.pushed)
            CLAY_TEXT(fleet_rolling(p) > 0 ? ui_fmt("You'll run dry and push the last %.0f miles (in red). Buy gas or carry cans.", r.pushMiles)
                                                       : CLAY_STRING("You have nothing to drive. It's a long walk."), ui_text_wrap(FONT_MEDIUM, 15, NORD12));
        if (tolls + travel_provisions(r.days, perDay) + cu.duty > purse)
            CLAY_TEXT(CLAY_STRING("You can't cover all of that. You'll arrive broke and hungry."), ui_text_wrap(FONT_MEDIUM, 15, NORD12));
        if (cuText[0]) CLAY_TEXT(ui_fmt("%s", cuText), ui_text_wrap(FONT_MEDIUM, 14, cu.banned >= 0 ? NORD11 : NORD12));
        ui_control("TravelHere", 0, CTRL_BUTTON, stopped ? stop : r.pushed ? "Go anyway" : fleet_truck(p) ? "Drive here" : "Ride here", travel, 0, 44, stopped);
    }
    if (j->hotOk) {
        RidePlan r = ride_plan(w, p, &j->hotPlan);
        int have = p->inv.count[GOOD_IODINE];
        if (!j->planOk) info_row("Gas", ui_fmt("%.1f gal%s", r.gas, r.pushed ? ", then push" : ""), r.pushed ? NORD11 : NORD14, true);
        CLAY_TEXT(ui_fmt(w->terrain[t] == TERRAIN_HOT_ZONE ? "In the green, there and back out: %s, %.0f hot miles. Takes %d box%s of iodine pills; you have %d." : "Through the green: %s, %.0f hot miles. Takes %d box%s of iodine pills; you have %d.", travel_days_text(r.days), r.hotMiles, r.iodine, r.iodine == 1 ? "" : "es", have),
                  ui_text_wrap(FONT_MEDIUM, 15, NORD14));
        ui_control("TravelHot", 0, CTRL_BUTTON, stopped ? stop : have < r.iodine ? "Not enough iodine pills" : w->terrain[t] == TERRAIN_HOT_ZONE ? "Ride into the green" : "Cut through the green", hot, 0, 44,
                   stopped || have < r.iodine);
    }
}

/* A scavenging site: what it is, what's left, and the search. */
static void site_section(App *app, int i, bool here, bool *search, bool *dig)
{
    const World *w = &app->world;
    const Player *p = &app->player;
    const Site *s = &w->sites[i];
    char hint[160];
    site_hint(s, hint, sizeof hint);
    CLAY_TEXT(ui_fmt("%s", hint), ui_text_wrap(FONT_REGULAR, 15, NORD4));
    int left = scavenge_left(w, p, i, p->day);
    if (left > 0) info_row("Good for", ui_fmt("%d search%s", left, left == 1 ? "" : "es"), NORD14, true);
    else {
        int in = scavenge_ready_day(w, p, i) - p->day;
        info_row("Picked clean", ui_fmt("try in %d days", in), dim(NORD4, 120), true);
    }
    if (here && !app->journey.active) {
        if (left > 0) ui_control("DigSite", 0, CTRL_BUTTON, "Dig by hand (a day)", dig, 0, 44, false);
        ui_control("SearchSite", 0, CTRL_BUTTON, left > 0 ? "Quick search (a day)" : "Nothing left to find", search, 0, 44, left <= 0);
    }
}

static void take_find(App *app, int g, int t, int n)
{
    int k = scavenge_take(&app->player.inv, &app->haul, g, t, n);
    pack_sync(&app->player.pack, &app->player.inv);
    if (k > 0) sfx_play_good(g, 0.8f, 1.0f);
    else sfx_play(SFX_REFUSE, 0.7f, 1.0f);
}

/* The finds laid out after a search: click to pack them. */
static void haul_layout(App *app)
{
    const World *w = &app->world;
    Inventory *pack = &app->player.inv, *haul = &app->haul;
    static bool all, leave;
    if (all) { all = false; if (scavenge_take_all(pack, haul)) sfx_play(SFX_SACK, 0.8f, 1.0f); else sfx_play(SFX_REFUSE, 0.7f, 1.0f); }
    if (leave || IsKeyPressed(KEY_ESCAPE)) { leave = false; app_close_haul(app); return; }
    float sw = GetScreenWidth() / app->uiScale, sh = GetScreenHeight() / app->uiScale, cardW = fminf(1080, sw - 40);
    int kinds = 0, worth = inv_goods_value(haul);
    CLAY({ .id = CLAY_ID("HaulShade"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20 },
           .layout = { .sizing = { CLAY_SIZING_FIXED(sw), CLAY_SIZING_FIXED(sh) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = { 14, 13, 14, 150 } }) {
        CLAY({ .id = CLAY_ID("Haul"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(cardW), CLAY_SIZING_FIT(0, sh - 40) }, .padding = CLAY_PADDING_ALL(24), .childGap = 16,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(14),
               .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            CLAY({ .layout = { .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                CLAY_TEXT(ui_str(w->sites[app->haulSite].name), ui_text(FONT_BOLD, 26, NORD6));
                int left = scavenge_left(w, &app->player, app->haulSite, app->player.day);
                CLAY_TEXT(left > 0 ? ui_fmt("A day's work. There's enough here for %d more.", left) : CLAY_STRING("A day's work, and that's the last of it."),
                          ui_text(FONT_REGULAR, 16, dim(NORD4, 180)));
            }
            ui_divider();
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 24 } }) {
            CLAY({ .id = CLAY_ID("HaulGround"),
                   .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(330) }, .childGap = 10, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                ui_section_title("ON THE GROUND");
                for (int g = 0; g < GOOD_COUNT; g++)
                    for (int t = TIER_COUNT - 1; t >= 0; t--) {
                        int n = inv_tier(haul, g, t);
                        if (n <= 0) continue;
                        kinds++;
                        Clay_ElementId id = Clay_GetElementIdWithIndex(CLAY_STRING("Find"), (uint32_t)(g * TIER_COUNT + t));
                        bool hov = ui_hovered(id);
                        if (hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) take_find(app, g, t, IsKeyDown(KEY_LEFT_SHIFT) ? n : 1);
                        CLAY({ .id = id,
                               .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 12, 16, 8, 8 }, .childGap = 14, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                               .backgroundColor = cc(hov ? NORD2 : NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10),
                               .border = { .color = cc(t ? tier_color(t) : NORD3), .width = CLAY_BORDER_OUTSIDE(t >= TIER_EPIC ? 2 : 1) } }) {
                            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(48), CLAY_SIZING_FIXED(48) } }, .image = { .imageData = (void *)icon_image(g) } }) {}
                            CLAY({ .layout = { .childGap = 2, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                                CLAY_TEXT(ui_fmt("%d x %s", n, GOODS[g].name), ui_text(FONT_BOLD, 17, NORD6));
                                if (t) CLAY_TEXT(ui_str(tier_name(t)), ui_text(FONT_MEDIUM, 14, tier_color(t)));
                            }
                            ui_spacer();
                            CLAY({ .layout = { .childGap = 2, .childAlignment = { .x = CLAY_ALIGN_X_RIGHT }, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                                CLAY_TEXT(ui_fmt("about %d d", tier_price(GOODS[g].value, t)), ui_text(FONT_MEDIUM, 16, NORD13));
                                CLAY_TEXT(ui_fmt("%.4g lb each", GOODS[g].weight), ui_text(FONT_REGULAR, 14, dim(NORD4, 170)));
                            }
                        }
                    }
                if (!kinds) CLAY_TEXT(CLAY_STRING("Everything's packed."), ui_text(FONT_REGULAR, 16, dim(NORD4, 170)));
            }
            CLAY({ .layout = { .childGap = 10, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                ui_section_title("YOUR PACK");
                ui_pack_grid(app, cardW * 0.5f, sh - 360);
            }
            }
            info_row("Your load", ui_fmt("%.0f of %d lb", inv_weight(pack), inv_capacity(pack)), inv_weight(pack) <= inv_capacity(pack) ? NORD14 : NORD11, true);
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 12, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY_TEXT(kinds ? CLAY_STRING("Click a find to pack it, Shift-click for all. Right-click turns things.") : CLAY_STRING(""), ui_text(FONT_REGULAR, 14, dim(NORD4, 140)));
                ui_spacer();
                if (kinds) ui_control("HaulAll", 0, CTRL_BUTTON, "Take what fits", &all, 180, 44, false);
                ui_control("HaulLeave", 0, CTRL_BUTTON, kinds ? ui_fmt("Leave the rest (%d d)", worth).chars : "Done", &leave, 220, 44, false);
            }
        }
    }
}

static void side_panel(App *app)
{
    const World *w = &app->world;
    int t = app->globe.selectedTile;
    static bool enterMarket, doTravel, doRest, doHot, doFill, doSearch, doDig;
    if (doSearch) { doSearch = false; app_search_site(app); }
    if (doDig) { doDig = false; app_dig_site(app); }
    if (doFill) { doFill = false; app_fill_tank(app); }
    if (doHot) { doHot = false; app_start_hot_journey(app); }
    if (doRest) {
        doRest = false;
        app_rest_day(app);
    }
    if (doTravel) {
        doTravel = false;
        app_start_journey(app);
    }
    if (enterMarket) {
        enterMarket = false;
        if (t >= 0 && w->city[t] >= 0) app_open_market(app, w->city[t]);
    }

    CLAY({ .id = CLAY_ID("SidePanel"),
           .layout = { .sizing = { CLAY_SIZING_FIXED(420), CLAY_SIZING_FIT(0) }, .padding = CLAY_PADDING_ALL(22), .childGap = 14,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() },
           PANEL_STYLE }) {
        if (t < 0) {
            ui_section_title("NOTHING SELECTED");
            CLAY_TEXT(app->viewOnly ? CLAY_STRING("Click any tile to inspect it. Scroll all the way in to see individual hexes.")
                                    : CLAY_STRING("Click any tile on the globe to inspect it. Cities are marked with dots; realm capitals have a ring."),
                      CLAY_TEXT_CONFIG({ .fontId = FONT_REGULAR, .fontSize = 16, .lineHeight = 28, .textColor = cc(NORD4) }));
        } else {
            int ci = w->city[t];
            int realm = w->realm[t];
            int site = !app->viewOnly && ci < 0 ? scavenge_site_at(w, t) : -1;
            if (site >= 0 && !app->player.sites[site].seen) site = -1;
            ui_section_title(site >= 0 ? ui_fmt("%s", TextToUpper(site_kind_name(w->sites[site].kind))).chars : ci >= 0 ? (w->cities[ci].capital ? (world_is_wasteland(w) ? "FACTION SEAT" : "CAPITAL CITY") : world_is_wasteland(w) ? "TOWN" : "CITY") : "TERRAIN");
            CLAY_TEXT(ui_str(site >= 0 ? w->sites[site].name : ci >= 0 ? w->cities[ci].name : world_terrain_name(w, w->terrain[t])), ui_text(FONT_BOLD, 30, NORD6));
            if (realm >= 0) {
                CLAY({ .layout = { .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10) } },
                           .backgroundColor = cc(w->realms[realm].color), .cornerRadius = CLAY_CORNER_RADIUS(5) }) {}
                    CLAY_TEXT(ui_str(w->realms[realm].name), ui_text(FONT_MEDIUM, 17, w->realms[realm].color));
                }
            } else if (!terrain_is_water(w->terrain[t])) {
                CLAY_TEXT(CLAY_STRING("Unclaimed lands"), ui_text(FONT_MEDIUM, 17, dim(NORD4, 150)));
            } else {
                CLAY_TEXT(CLAY_STRING("Open water"), ui_text(FONT_MEDIUM, 17, NORD9));
            }
            ui_divider();
            info_row("Terrain", ui_str(world_terrain_name(w, w->terrain[t])), world_terrain_color(w, w->terrain[t]), true);
            if (w->road && w->road[t]) {   /* which road (the first that passes) */
                const char *rn = NULL;
                for (int ri = 0; ri < w->roadPathCount && !rn; ri++)
                    for (int k = 0; k < w->roadPaths[ri].count; k++) if (w->roadPaths[ri].tiles[k] == t) { rn = w->def->roads[w->roadPaths[ri].road].name; break; }
                if (rn) {
                    float cond = w->roadCond ? w->roadCond[t] : 1.0f;
                    const char *state = travel_road_state_name(travel_road_state(cond));
                    info_row("Road", ui_fmt("%s, %s", rn, state), (Color){ 222, 190, 140, 255 }, true);
                    int r = w->realm[t];
                    if (r >= 0 && w->def && r < w->def->realmCount)
                        info_row("Toll", ui_fmt("%d d per 10 tiles (%s)", w->def->realms[r].toll, w->realms[r].name), BLANK, false);
                }
            }
            if (!w->road && world_is_wasteland(w) && !app->viewOnly && w->terrain[t] == TERRAIN_HIGHWAY && realm >= 0)
                info_row("Toll", ui_fmt("%d d per 40 miles", w->def->realms[realm].toll), BLANK, false);
            if (app->viewOnly) {   /* survey data is for exploring; trading keeps the panel short */
                info_row("Latitude", fmt_lat(w->lat[t]), BLANK, false);
                info_row("Longitude", fmt_lon(w->lon[t]), BLANK, false);
                if (terrain_is_water(w->terrain[t]))
                    info_row("Depth", ui_thousands((int)roundf(-w->elevation[t]), " m"), BLANK, false);
                else
                    info_row("Elevation", ui_thousands((int)roundf(w->elevation[t]), " m"), BLANK, false);
                info_row("Rainfall", w->precip[t] >= 0 ? ui_thousands((int)roundf(w->precip[t]), " mm/yr") : CLAY_STRING("—"), BLANK, false);
            }

            const Journey *j = &app->journey;
            bool here = app->player.tile == t;
            if (site >= 0) site_section(app, site, here, &doSearch, &doDig);
            ui_divider();
            if (app->viewOnly) {
                info_row("Tile", ui_fmt("#%s%s", ui_thousands(t, "").chars, w->tiles[t].cornerCount == 5 ? " (pentagon)" : ""), BLANK, false);
                info_row("Tile width", ui_fmt("~%.1f km", world_tile_spacing(w) * 6371.0f), BLANK, false);
                CLAY_TEXT(CLAY_STRING("Explore-only test map: no cities or trading."), ui_text_wrap(FONT_REGULAR, 15, dim(NORD4, 160)));
            } else if (j->active) {
                if (j->ship >= 0 && j->ship < app->player.shipCount)
                    CLAY_TEXT(ui_fmt("Aboard the %s, %.0f of %.0f days at sea.", ship_name(&app->player.ships[j->ship]), j->daysSpent, ceilf(j->trip.days)),
                              ui_text(FONT_MEDIUM, 16, NORD13));
                else
                    CLAY_TEXT(ui_fmt("On the road, %.0f of %.0f days travelled.", j->daysSpent, j->trip.days),
                              ui_text(FONT_MEDIUM, 16, NORD13));
            } else if (here) {
                CLAY_TEXT(ui_str(world_is_wasteland(&app->world) ? "You're here." : "Your caravan is here."), ui_text(FONT_MEDIUM, 16, NORD13));
            } else if ((j->planOk || j->hotOk) && j->planTarget == t && world_is_wasteland(w)) {
                ride_section(app, t, &doTravel, &doHot);
            } else if (j->planOk && j->planTarget == t) {
                info_row("Journey", ui_fmt("%s", travel_days_text(j->plan.days)), BLANK, false);
                info_row("Distance", ui_fmt("%d tiles", j->plan.count - 1), BLANK, false);
                info_row("Arrive", ui_fmt("day %d", app->player.day + (int)roundf(j->plan.days)), BLANK, false);
                int perDay = fleet_upkeep(&app->player);
                int cost = travel_provisions(j->plan.days, perDay);
                bool afford = inv_purse(&app->player.inv) >= cost;
                info_row("Provisions", ui_fmt("%d d (%d d/day)", cost, perDay), BLANK, false);
                int tolls = travel_route_tolls(w, &j->plan);
                if (tolls > 0) info_row("Road tolls", ui_fmt("%d d", tolls), (Color){ 222, 190, 140, 255 }, true);
                cost += tolls;
                Customs cu = app_customs(app, t, -1);
                char cuText[200];
                int from = app_player_city(app) >= 0 ? w->cities[app_player_city(app)].realm : -1;
                law_customs_text(w, from, cu, cuText, sizeof cuText);
                if (cuText[0]) CLAY_TEXT(ui_fmt("%s", cuText), ui_text_wrap(FONT_MEDIUM, 14, cu.banned >= 0 ? NORD11 : NORD12));
                afford = inv_purse(&app->player.inv) >= cost + cu.duty;
                ui_control("TravelHere", 0, CTRL_BUTTON, cu.banned >= 0 ? "Customs won't let you pass" : afford ? "Travel here" : "Not enough coin for the journey",
                           &doTravel, 0, 44, !afford || cu.banned >= 0);
            } else {
                CLAY_TEXT(ui_str(w->abroad && w->abroad[t] && !fleet_truck(&app->player) ? "Over the state line. They only let traders with a truck across." : world_is_wasteland(w) ? "No way to get there. Water and craters are out of bounds." : "No caravan route reaches this tile."), ui_text_wrap(FONT_MEDIUM, 16, dim(NORD11, 230)));
            }
            if (here && ci >= 0 && !j->active && !app->viewOnly && world_is_wasteland(w)) fill_button(app, ci, "SideFill", 0, &doFill);
            if (here && !j->active && !app->viewOnly) {
                int cost = fleet_upkeep(&app->player);
                ui_control("RestDay", 0, CTRL_BUTTON, ui_fmt("Rest a day (%d d)", cost).chars, &doRest, 0, 44,
                           inv_purse(&app->player.inv) < cost && !world_is_wasteland(w));
            }
            if (ci >= 0 && !app->viewOnly)
                ui_control("TownOpen", 0, CTRL_TOGGLE, "Look around town", &app->townOpen, 0, 44, false);
            if (ci >= 0 && !app->viewOnly)
                ui_control("EnterMarket", 0, CTRL_BUTTON, here && !j->active ? "Enter market" : "Market (travel here first)",
                           &enterMarket, 0, 44, !here || j->active);
            if (here && ci >= 0 && !j->active && !app->viewOnly && ci == base_city(w))
                ui_control("SideHome", 0, CTRL_TOGGLE, app->player.base.level ? ui_fmt("Your %s", TextToLower(BASES[app->player.base.level].name)).chars : "Find a lockup to buy", &app->homeOpen, 0, 44, false);
            if (ci >= 0 && !app->viewOnly && !here && !j->active) voyage_section(app, t);
            if (ci >= 0 && !app->viewOnly) shipyard_section(app, ci);
        }
    }
}

static void map_card(App *app)
{
    CLAY({ .id = CLAY_ID("MapCard"),
           .layout = { .sizing = { CLAY_SIZING_FIXED(330), CLAY_SIZING_FIT(0) }, .padding = { 20, 20, 18, 18 }, .childGap = 8,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           PANEL_STYLE }) {
        ui_section_title("MAP");
        if (!app->viewOnly) {
            ui_control("CbBorders", 0, CTRL_CHECKBOX, world_is_wasteland(&app->world) ? "Faction borders" : "Realm borders", &app->globe.opts.showBorders, 0, 34, false);
            ui_control("CbRealm", 0, CTRL_CHECKBOX, world_is_wasteland(&app->world) ? "Faction colours" : "Realm colours", &app->globe.opts.showRealmTint, 0, 34, false);
            ui_control("CbLabels", 0, CTRL_CHECKBOX, "City names", &app->globe.opts.showLabels, 0, 34, false);
            if (app->world.linkCount) ui_control("CbTrade", 0, CTRL_CHECKBOX, "Trade routes", &app->globe.opts.showTrade, 0, 34, false);
        }
        ui_control("CbGrid", 0, CTRL_CHECKBOX, "Hex grid", &app->globe.opts.showGrid, 0, 34, false);
        ui_divider();
        CLAY_TEXT(CLAY_STRING("Drag to rotate · Scroll to zoom\nClick to inspect · F11 fullscreen"),
                  CLAY_TEXT_CONFIG({ .fontId = FONT_REGULAR, .fontSize = 14, .lineHeight = 25, .textColor = cca(NORD4, 130) }));
    }
}

static void log_panel(App *app)
{
    CLAY({ .id = CLAY_ID("LogPanel"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0, 760), CLAY_SIZING_FIT(0) }, .padding = { 20, 14, 14, 14 }, .childGap = 6,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           PANEL_STYLE }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            ui_section_title("LOG");
            ui_spacer();
            ui_control("LogToggle", 0, CTRL_TOGGLE, app->logOpen ? "Hide" : "Show", &app->logOpen, 80, 32, false);
        }
        int shown = app->logOpen ? 5 : 1;
        for (int i = 0; i < shown && i < app->log.count && i < LOG_LINES; i++) {
            int idx = (app->log.count - 1 - i) % LOG_LINES;
            Color col = (i == 0) ? NORD6 : dim(NORD4, (unsigned char)(200 - i * 30));
            CLAY_TEXT(ui_str(app->log.lines[idx]), ui_text_wrap(FONT_REGULAR, 16, col));
        }
    }
}

static void tooltip(App *app)
{
    const World *w = &app->world;
    int t = app->globe.hoverTile;
    if (t < 0 || app->globe.dragging || app->market.open) return;
    Vector2 m = GetMousePosition();
    float s = app->uiScale;
    if (w->grid && (app->viewOnly || !w->regional)) {
        GeoCell c = app->globe.hoverCell;
        Terrain tt = world_terrain_at(geogrid_pos(w->grid, c.f, c.i, c.j), 63.43f / w->grid->N, 0, NULL, NULL, NULL, NULL);
        int stored = world_tile_of_cell(w, c);
        if (stored >= 0) tt = w->terrain[stored];
        CLAY({ .id = CLAY_ID("Tooltip"),
               .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .offset = { m.x / s + 18, m.y / s + 20 }, .zIndex = 10,
                             .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH },
               .layout = { .padding = { 12, 12, 8, 8 }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
               .backgroundColor = cc(THEME_PANEL_RAISED), .cornerRadius = CLAY_CORNER_RADIUS(8),
               .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10) } },
                   .backgroundColor = cc(world_terrain_color(w, tt)), .cornerRadius = CLAY_CORNER_RADIUS(2) }) {}
            CLAY_TEXT(ui_str(world_terrain_name(w, tt)), ui_text(FONT_REGULAR, 15, NORD6));
        }
        return;
    }
    int ci = w->city[t];
    CLAY({ .id = CLAY_ID("Tooltip"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .offset = { m.x / s + 18, m.y / s + 20 }, .zIndex = 10,
                         .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH },
           .layout = { .padding = { 12, 12, 8, 8 }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = cc(THEME_PANEL_RAISED), .cornerRadius = CLAY_CORNER_RADIUS(8),
           .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10) } },
               .backgroundColor = cc(world_terrain_color(w, w->terrain[t])), .cornerRadius = CLAY_CORNER_RADIUS(2) }) {}
        if (ci >= 0) CLAY_TEXT(ui_str(w->cities[ci].name), ui_text(FONT_BOLD, 16, NORD6));
        CLAY_TEXT(ui_str(world_terrain_name(w, w->terrain[t])), ui_text(FONT_REGULAR, 15, ci >= 0 ? dim(NORD4, 170) : NORD6));
    }
}

/* ------------------------------------------------------------- public */

void ui_init(App *app)
{
    ui_fonts[FONT_REGULAR] = load_font("NotoSans-Regular.ttf");
    ui_fonts[FONT_MEDIUM]  = load_font("NotoSans-Medium.ttf");
    ui_fonts[FONT_BOLD]    = load_font("NotoSans-Bold.ttf");
    app->fontRegular = ui_fonts[FONT_REGULAR];
    app->fontMedium = ui_fonts[FONT_MEDIUM];
    app->fontBold = ui_fonts[FONT_BOLD];

    uint32_t mem = Clay_MinMemorySize();
    g_clayMemory = malloc(mem);
    Clay_Arena arena = Clay_CreateArenaWithCapacityAndMemory(mem, g_clayMemory);
    Clay_Initialize(arena, (Clay_Dimensions){ UI_REF_WIDTH, UI_REF_HEIGHT }, (Clay_ErrorHandler){ clay_error, NULL });
    Clay_SetMeasureTextFunction(measure_text, NULL);
    icons_init();
    portrait_init();
    figure3d_init();
}

void ui_shutdown(void)
{
    icons_shutdown();
    portrait_shutdown();
    figure3d_shutdown();
    for (int i = 0; i < FONT_COUNT; i++) UnloadFont(ui_fonts[i]);
    free(g_clayMemory);
}

/* ------------------------------------------------------------- title */

static void title_layout(App *app)
{
    typedef enum { MA_CONTINUE, MA_NEW, MA_EXPLORE, MA_MAPS, MA_OPTIONS, MA_QUIT } MenuAction;
    typedef struct { const char *label; Clay_String sub; MenuAction act; } MenuItem;
    static int pending = -1, sel = 0;
    static Vector2 lastMouse;

    /* Act at the start of the next frame, never in the middle of a layout. */
    if (pending >= 0) {
        MenuAction a = (MenuAction)pending;
        pending = -1;
        switch (a) {
        case MA_CONTINUE: app_continue_game(app); return;
        case MA_NEW:      app->screen = SCREEN_NEWGAME; return;
        case MA_EXPLORE:  app_explore(app); return;
        case MA_MAPS:     app->screen = SCREEN_MAPS; return;
        case MA_OPTIONS:  app_open_options(app); return;
        case MA_QUIT:     app->quit = true; return;
        }
    }

    const MapDef *m = &MAPS[app->mapSelected];
    MenuItem items[6];
    int n = 0;
    if (app_map_playable(app->mapSelected)) {
        if (app->hasSave) items[n++] = (MenuItem){ "Continue", ui_str(app->saveSummary), MA_CONTINUE };
        items[n++] = (MenuItem){ "New game", CLAY_STRING("The Hanse, medieval Earth, or Texas after the bombs"), MA_NEW };
    } else {
        items[n++] = (MenuItem){ "Explore", app->mapLoaded == app->mapSelected ? CLAY_STRING("Fly over the map") : CLAY_STRING("Build the map and fly over it"), MA_EXPLORE };
    }
    items[n++] = (MenuItem){ "Choose map", CLAY_STRING("The trading game, regions and stress tests"), MA_MAPS };
    items[n++] = (MenuItem){ "Options", CLAY_STRING("Detail, text size, fullscreen"), MA_OPTIONS };
    items[n++] = (MenuItem){ "Quit", CLAY_STRING("Your game is saved"), MA_QUIT };

    /* Keyboard: up/down to choose, Enter to go. The mouse takes over when it moves. */
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) sel = (sel + 1) % n;
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) sel = (sel + n - 1) % n;
    if (sel >= n) sel = 0;
    Vector2 mouse = GetMousePosition();
    bool mouseMoved = Vector2Distance(mouse, lastMouse) > 0.5f;
    lastMouse = mouse;
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE)) pending = items[sel].act;

    float sh = GetScreenHeight() / app->uiScale;
    CLAY({ .id = CLAY_ID("TitleRoot"), .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } } }) {
        CLAY({ .id = CLAY_ID("TitleColumn"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(620), CLAY_SIZING_FIXED(sh) }, .padding = { 72, 40, 48, 40 }, .childGap = 10,
                           .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
            CLAY({ .layout = { .childGap = 12, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(36), CLAY_SIZING_FIXED(4) } }, .backgroundColor = cc(NORD8), .cornerRadius = CLAY_CORNER_RADIUS(2) }) {}
                bool waste = m->world == &WORLD_WASTELAND;
                CLAY_TEXT(waste ? CLAY_STRING("TEXAS, AFTER THE BOMBS") : m->world ? CLAY_STRING("ANNO 1400") : CLAY_STRING("ANNO 1300"), CLAY_TEXT_CONFIG({ .fontId = FONT_BOLD, .fontSize = 14, .letterSpacing = 4, .textColor = cc(NORD8), .wrapMode = CLAY_TEXT_WRAP_NONE }));
            }
            CLAY_TEXT(CLAY_STRING("HEXMARKET"), CLAY_TEXT_CONFIG({ .fontId = FONT_BOLD, .fontSize = 68, .letterSpacing = 10,
                                                                   .textColor = cc(NORD6), .wrapMode = CLAY_TEXT_WRAP_NONE }));
            CLAY_TEXT(m->world == &WORLD_WASTELAND ? CLAY_STRING("You have a dirt bike, a pack and a good eye for junk. Ride the broken highways, haggle for scrap and parts, and keep out of the green.")
                      : m->world ? CLAY_STRING("A merchant of the Hanse. Buy where goods are cheap, sail the Baltic and the North Sea, and sell to traders who each want something different.")
                               : CLAY_STRING("A merchant's road across the medieval world. Buy where goods are cheap, cross steppe and sea, and sell to traders who each want something different."),
                      CLAY_TEXT_CONFIG({ .fontId = FONT_REGULAR, .fontSize = 17, .lineHeight = 30, .textColor = cca(NORD4, 205) }));
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(14) } } }) {}

            /* The map in play: click to change it. */
            Clay_ElementId mapId = CLAY_ID("TitleMap");
            bool mapHover = ui_hovered(mapId);
            CLAY({ .id = mapId,
                   .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 18, 16, 14, 14 }, .childGap = 14,
                               .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                   .backgroundColor = cca(mapHover ? NORD2 : NORD1, 225), .cornerRadius = CLAY_CORNER_RADIUS(12),
                   .border = { .color = cca(NORD8, mapHover ? 200 : 60), .width = CLAY_BORDER_OUTSIDE(1) } }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    ui_section_title(app_map_playable(app->mapSelected) ? "TRADING MAP" : (m->region ? "REGION" : "STRESS TEST"));
                    CLAY_TEXT(ui_str(m->name), ui_text(FONT_BOLD, 19, NORD6));
                    CLAY_TEXT(ui_str(m->blurb), ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 180)));
                }
                CLAY_TEXT(CLAY_STRING("Change ›"), ui_text(FONT_MEDIUM, 15, mapHover ? NORD8 : dim(NORD4, 170)));
            }
            if (ui_clicked(mapId)) pending = MA_MAPS;
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(10) } } }) {}

            for (int i = 0; i < n; i++) {
                Clay_ElementId id = Clay_GetElementIdWithIndex(CLAY_STRING("TitleItem"), (uint32_t)i);
                if (mouseMoved && ui_hovered(id)) sel = i;
                bool on = sel == i;
                CLAY({ .id = id,
                       .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 0, 16, 10, 10 }, .childGap = 16,
                                   .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                       .backgroundColor = cca(NORD1, on ? 215 : 0), .cornerRadius = CLAY_CORNER_RADIUS(10) }) {
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(4), CLAY_SIZING_FIXED(34) } },
                           .backgroundColor = cca(NORD8, on ? 255 : 0), .cornerRadius = CLAY_CORNER_RADIUS(2) }) {}
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 2, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                        CLAY_TEXT(ui_str(items[i].label), ui_text(on ? FONT_BOLD : FONT_MEDIUM, 24, on ? NORD6 : dim(NORD4, 200)));
                        CLAY_TEXT(items[i].sub, ui_text(FONT_REGULAR, 14, on ? dim(NORD4, 200) : dim(NORD4, 120)));
                    }
                    if (on) CLAY_TEXT(CLAY_STRING("›"), ui_text(FONT_BOLD, 28, NORD8));
                }
                if (ui_clicked(id)) pending = items[i].act;
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(10) } } }) {}
            CLAY_TEXT(CLAY_STRING("Up / Down to choose · Enter to select · F11 fullscreen"), ui_text(FONT_REGULAR, 13, dim(NORD4, 110)));
        }
        ui_spacer();
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0) }, .padding = { 0, 32, 0, 26 }, .childGap = 4,
                           .childAlignment = { .x = CLAY_ALIGN_X_RIGHT, .y = CLAY_ALIGN_Y_BOTTOM }, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
            CLAY_TEXT(CLAY_STRING("Built with raylib · Clay · raygui"), ui_text(FONT_MEDIUM, 13, dim(NORD4, 140)));
            CLAY_TEXT(CLAY_STRING("Terrain: ETOPO1 and CHIRPS (public domain)"), ui_text(FONT_REGULAR, 12, dim(NORD4, 100)));
        }
    }
}

/* ------------------------------------------------------------- new game */

/* New game: choose the world. Each card says where you begin and whether it
 * would replace that world's save. */
static void newgame_layout(App *app)
{
    static int pending = -1, sel = -1;
    static bool doBack;
    static Vector2 lastMouse;
    if (doBack) { doBack = false; app->screen = SCREEN_TITLE; return; }
    if (pending >= 0) { app->mapSelected = pending; pending = -1; sel = -1; app_new_game(app); return; }

    /* The Hanse first (the default world), then Earth. */
    int worlds[3] = { -1, 0, -1 };
    for (int i = 1; i < MAP_COUNT; i++) if (MAPS[i].world && worlds[0] < 0) worlds[0] = i;
    int n = 2;
    if (worlds[0] < 0) { worlds[0] = 0; n = 1; }
    for (int i = 1; i < MAP_COUNT; i++) if (MAPS[i].world == &WORLD_WASTELAND) worlds[n++] = i;
    static bool townPrev, townNext;
    int towns = WASTE_TEXAS_TOWNS;     /* you begin in Texas */
    if (townPrev) { townPrev = false; app->startCity = (app->startCity + towns - 1) % towns; }
    if (townNext) { townNext = false; app->startCity = (app->startCity + 1) % towns; }
    if (sel < 0) { sel = 0; for (int k = 1; k < n; k++) if (app->mapSelected == worlds[k]) sel = k; }
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S) || IsKeyPressed(KEY_RIGHT)) sel = (sel + 1) % n;
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W) || IsKeyPressed(KEY_LEFT)) sel = (sel + n - 1) % n;
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE)) pending = worlds[sel];
    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) doBack = true;
    Vector2 mouse = GetMousePosition();
    bool mouseMoved = Vector2Distance(mouse, lastMouse) > 0.5f;
    lastMouse = mouse;

    float sw = GetScreenWidth() / app->uiScale, sh = GetScreenHeight() / app->uiScale;
    CLAY({ .id = CLAY_ID("NewRoot"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(30),
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } } }) {
        CLAY({ .id = CLAY_ID("NewCard"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(fminf(760, sw - 60)), CLAY_SIZING_FIT(0, sh - 60) }, .padding = { 40, 40, 34, 34 }, .childGap = 14,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cca(NORD0, 235), .cornerRadius = CLAY_CORNER_RADIUS(18),
               .border = { .color = cc(THEME_PANEL_EDGE), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            CLAY_TEXT(CLAY_STRING("New game"), ui_text(FONT_BOLD, 32, NORD6));
            CLAY_TEXT(CLAY_STRING("Choose a world. You begin with 600 d, something to ride and a little to sell."),
                      ui_text_wrap(FONT_REGULAR, 15, dim(NORD4, 180)));
            for (int k = 0; k < n; k++) {
                int i = worlds[k];
                const WorldDef *def = MAPS[i].world ? MAPS[i].world : &WORLD_EARTH_1300;
                Clay_ElementId id = Clay_GetElementIdWithIndex(CLAY_STRING("NewWorld"), (uint32_t)k);
                if (mouseMoved && ui_hovered(id)) sel = k;
                bool on = sel == k;
                char summary[96];
                bool has = app_save_summary(app, i, summary, sizeof summary);
                CLAY({ .id = id,
                       .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 18, 18, 14, 14 }, .childGap = 5,
                                   .layoutDirection = CLAY_TOP_TO_BOTTOM },
                       .backgroundColor = cc(on ? NORD2 : dim(NORD1, 150)), .cornerRadius = CLAY_CORNER_RADIUS(12),
                       .border = { .color = cca(NORD8, on ? 255 : 0), .width = CLAY_BORDER_OUTSIDE(on ? 1 : 0) } }) {
                    bool earth = MAPS[i].world == NULL, waste = MAPS[i].world == &WORLD_WASTELAND;
                    ui_section_title(waste ? "TEXAS · 25 YEARS AFTER THE BOMBS" : earth ? "THE MEDIEVAL WORLD · ANNO 1300" : "THE BALTIC AND NORTH SEA · ANNO 1400");
                    CLAY_TEXT(ui_str(waste ? "Apocalypse Trader Tycoon" : earth ? "Earth" : "The Hanse"), ui_text(FONT_BOLD, 22, NORD6));
                    CLAY_TEXT(waste ? ui_fmt("%d towns and %d factions between the craters. Gas from the Gulf, scrap from the Permian, panels off the High Plains, whiskey from the hills.",
                                              def->cityCount, def->realmCount)
                              : earth ? ui_fmt("From London to Khanbaliq: %d cities in %d realms, on level %d hexes. Spices, silk and porcelain from the east; wool and cloth from the west.",
                                              def->cityCount, def->realmCount, MAPS[i].level)
                                     : ui_fmt("%d towns in %d realms around the Baltic and North Sea. Grain and timber from Prussia, furs and wax from Novgorod, herring and stockfish from the north, cloth from Bruges.",
                                              def->cityCount, def->realmCount),
                              ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 200)));
                    CLAY_TEXT(waste ? ui_fmt("Begin in %s%s.", def->cities[app->startCity].name, app->startCity ? "" : " (the easy start)")
                                    : ui_fmt("Begin in %s.", def->start), ui_text(FONT_MEDIUM, 14, NORD4));
                    if (has) CLAY_TEXT(ui_fmt("Replaces your saved game: %s.", summary), ui_text_wrap(FONT_MEDIUM, 14, NORD13));
                    else CLAY_TEXT(CLAY_STRING("No saved game in this world yet."), ui_text(FONT_REGULAR, 14, dim(NORD4, 130)));
                }
                if (ui_clicked(id)) pending = i;
            }
            if (n > 1 && MAPS[worlds[sel]].world == &WORLD_WASTELAND) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 12, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                    CLAY_TEXT(CLAY_STRING("Starting town"), ui_text(FONT_MEDIUM, 15, NORD4));
                    ui_spacer();
                    ui_control("TownPrev", 0, CTRL_BUTTON, "<", &townPrev, 48, 36, false);
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(170), CLAY_SIZING_FIT(0) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER } } }) {
                        CLAY_TEXT(ui_str(WORLD_WASTELAND.cities[app->startCity].name), ui_text(FONT_BOLD, 17, NORD6));
                    }
                    ui_control("TownNext", 0, CTRL_BUTTON, ">", &townNext, 48, 36, false);
                }
            }
            CLAY_TEXT(CLAY_STRING("Up / Down to choose · Enter to begin · Esc to go back"), ui_text(FONT_REGULAR, 13, dim(NORD4, 110)));
            ui_control("NewBack", 0, CTRL_BUTTON, "Back", &doBack, 0, 50, false);
        }
    }
}

/* ------------------------------------------------------------- cargo */

/* One side of the Cargo window: the caravan or the hold, each good a row
 * that moves to the other side when clicked (Shift five, Ctrl all). */
static void cargo_side(App *app, int ship, bool hold, float width)
{
    Player *p = &app->player;
    const Ship *s = &p->ships[ship];
    const Inventory *inv = hold ? &s->hold : &p->inv;
    float weight = inv_weight(inv);
    int cap = hold ? VESSELS[s->type].hold : inv_capacity(&p->inv);
    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(width), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(16), .childGap = 8,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10) }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            ui_section_title(hold ? "IN THE HOLD" : "YOUR CARAVAN");
            ui_spacer();
            CLAY_TEXT(ui_fmt("%.0f / %d", weight, cap), ui_text(FONT_MEDIUM, 15, weight > cap ? NORD11 : dim(NORD4, 180)));
        }
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(8) } }, .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(4) }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_PERCENT(fminf(1.0f, cap > 0 ? weight / cap : 0)), CLAY_SIZING_GROW(0) } },
                   .backgroundColor = cc(hold ? NORD9 : NORD8), .cornerRadius = CLAY_CORNER_RADIUS(4) }) {}
        }
        int shown = 0;
        for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g)) {
            if (!inv->count[g]) continue;
            shown++;
            bool animal = GOODS[g].carry > 0;
            int can = cargo_movable(p, ship, g, !hold);
            Clay_ElementId id = Clay_GetElementIdWithIndex(ui_str(hold ? "CargoHold" : "CargoPack"), (uint32_t)g);
            bool hover = ui_hovered(id) && can > 0;
            CLAY({ .id = id,
                   .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 8, 10, 4, 4 }, .childGap = 10,
                               .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                   .backgroundColor = cc(hover ? NORD2 : NORD1), .cornerRadius = CLAY_CORNER_RADIUS(6) }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(30), CLAY_SIZING_FIXED(30) } }, .image = { .imageData = (void *)icon_image(g) } }) {}
                CLAY_TEXT(ui_str(GOODS[g].name), ui_text(FONT_MEDIUM, 15, can > 0 ? NORD6 : dim(NORD4, 130)));
                ui_spacer();
                CLAY_TEXT(ui_fmt("%d", inv->count[g]), ui_text(FONT_BOLD, 15, can > 0 ? NORD6 : dim(NORD4, 130)));
                CLAY_TEXT(animal ? CLAY_STRING("stays ashore") : (can > 0 ? (hold ? CLAY_STRING("unload") : CLAY_STRING("load"))
                                                                       : CLAY_STRING("no room")),
                          ui_text(FONT_REGULAR, 13, hover ? NORD8 : dim(NORD4, 120)));
            }
            if (ui_clicked(id) && can > 0) {
                int n = (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL)) ? can
                        : ((IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) ? 5 : 1);
                cargo_move(p, ship, g, n, !hold);
            }
        }
        if (!shown) CLAY_TEXT(hold ? CLAY_STRING("Her hold is empty.") : CLAY_STRING("Your pack is empty."), ui_text(FONT_REGULAR, 15, dim(NORD4, 130)));
    }
}

static void cargo_layout(App *app)
{
    static bool done;
    int ship = app->cargoShip;
    const Player *p = &app->player;
    if (done || IsKeyPressed(KEY_ESCAPE) || ship >= p->shipCount || p->ships[ship].tile != p->tile) {
        done = false;
        app->cargoShip = -1;
        app_save(app);
        return;
    }
    const Ship *s = &p->ships[ship];
    float sw = GetScreenWidth() / app->uiScale, sh = GetScreenHeight() / app->uiScale;
    float cardW = fminf(980, sw - 40), sideW = (cardW - 48 - 16) / 2;
    CLAY({ .id = CLAY_ID("CargoShade"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20 },
           .layout = { .sizing = { CLAY_SIZING_FIXED(sw), CLAY_SIZING_FIXED(sh) },
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = { 20, 23, 30, 150 } }) {
        CLAY({ .id = CLAY_ID("Cargo"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(cardW), CLAY_SIZING_FIT(0, sh - 40) }, .padding = CLAY_PADDING_ALL(24), .childGap = 16,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(14),
               .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            CLAY({ .layout = { .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                ui_section_title("CARGO");
                CLAY_TEXT(ui_fmt("The %s %s in %s", TextToLower(VESSELS[s->type].name), ship_name(s),
                                 app->world.cities[app->world.city[s->tile]].name), ui_text(FONT_BOLD, 28, NORD6));
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 16 } }) {
                cargo_side(app, ship, false, sideW);
                cargo_side(app, ship, true, sideW);
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 16, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY_TEXT(CLAY_STRING("Click a good to move one · Shift five · Ctrl all. Coins stay in your purse and horses ashore."),
                          ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 140)));
                ui_control("CargoDone", 0, CTRL_BUTTON, "Done", &done, 140, 44, false);
            }
        }
    }
}

/* ------------------------------------------------------------- realms */

/* One cell of the Realms table: a fixed share of the width. */
static void realm_cell(float width, Clay_String text, Color col, int font)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(width), CLAY_SIZING_FIT(0) } } }) {
        CLAY_TEXT(text, ui_text_wrap(font, 15, col));
    }
}

/* The wasteland's factions side by side: what each makes cheaply, what it
 * pays over the odds for, and what it won't let go. */
static void factions_layout(App *app)
{
    const World *w = &app->world;
    if (IsKeyPressed(KEY_ESCAPE)) { app->realmsOpen = false; return; }
    float sw = GetScreenWidth() / app->uiScale, sh = GetScreenHeight() / app->uiScale;
    float cardW = fminf(1240, sw - 40), inner = cardW - 48;
    static const float share[5] = { 0.2f, 0.3f, 0.21f, 0.19f, 0.1f };
    static const char *heads[5] = { "FACTION", "MAKES", "SHORT OF", "LEAVING ITS LAND", "TOLL" };
    float colW[5];
    for (int i = 0; i < 5; i++) colW[i] = share[i] * (inner - 4 * 14);
    CLAY({ .id = CLAY_ID("RealmsShade"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20 },
           .layout = { .sizing = { CLAY_SIZING_FIXED(sw), CLAY_SIZING_FIXED(sh) },
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = { 20, 23, 30, 150 } }) {
        CLAY({ .id = CLAY_ID("Realms"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(cardW), CLAY_SIZING_FIT(0, sh - 40) }, .padding = CLAY_PADDING_ALL(24), .childGap = 12,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(14),
               .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY_TEXT(CLAY_STRING("Who runs what"), ui_text(FONT_BOLD, 26, NORD6));
                ui_spacer();
                ui_control("RealmsClose", 0, CTRL_TOGGLE, "Close", &app->realmsOpen, 120, 40, false);
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 14, .padding = { 10, 0, 4, 4 } } }) {
                for (int c = 0; c < 5; c++) realm_cell(colW[c] - (c == 0 ? 10 : 0), ui_str(heads[c]), dim(NORD4, 140), FONT_BOLD);
            }
            CLAY({ .id = CLAY_ID("RealmsRows"),
                   .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 2, .layoutDirection = CLAY_TOP_TO_BOTTOM },
                   .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
                for (int r = 0; r < w->realmCount; r++) {
                    char makes[240] = "", wants[120] = "", leaves[120] = "";
                    for (int g = 0; g < GOOD_COUNT; g++) {
                        size_t len = strlen(makes);
                        if (world_has_good(w, g) && world_good_origin(w, g) == r) snprintf(makes + len, sizeof makes - len, "%s%s", len ? ", " : "", GOODS[g].name);
                    }
                    for (int k = 0; k < 3 && w->def->realms[r].culture[k].tag >= 0; k++) {
                        size_t len = strlen(wants);
                        snprintf(wants + len, sizeof wants - len, "%s%s +%d%%", len ? ", " : "", tag_name((Tag)w->def->realms[r].culture[k].tag), w->def->realms[r].culture[k].pct);
                    }
                    for (int e = 0; e < w->def->exportCount; e++) {
                        const ExportDef *ed = &w->def->exports[e];
                        if (ed->realm != r) continue;
                        size_t len = strlen(leaves);
                        if (ed->dutyPct == LAW_EXPORT_BANNED) snprintf(leaves + len, sizeof leaves - len, "%sNo %s", len ? ", " : "", TextToLower(GOODS[ed->good].name));
                        else snprintf(leaves + len, sizeof leaves - len, "%s%s taxed %d%%", len ? ", " : "", GOODS[ed->good].name, ed->dutyPct);
                    }
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 14, .padding = { 10, 0, 10, 10 } },
                           .backgroundColor = cca(NORD1, r % 2 ? 255 : 120), .cornerRadius = CLAY_CORNER_RADIUS(6) }) {
                        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(colW[0] - 10), CLAY_SIZING_FIT(0) }, .childGap = 3, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                            CLAY_TEXT(ui_str(w->realms[r].name), ui_text_wrap(FONT_MEDIUM, 16, w->realms[r].color));
                            if (w->realms[r].capital >= 0) CLAY_TEXT(ui_str(w->cities[w->realms[r].capital].name), ui_text(FONT_REGULAR, 13, dim(NORD4, 160)));
                        }
                        realm_cell(colW[1], ui_fmt("%s", makes), NORD6, FONT_REGULAR);
                        realm_cell(colW[2], ui_fmt("%s", wants), NORD14, FONT_REGULAR);
                        realm_cell(colW[3], ui_fmt("%s", leaves[0] ? leaves : "Anything goes"), leaves[0] ? NORD13 : dim(NORD4, 140), FONT_REGULAR);
                        realm_cell(colW[4], ui_fmt("%d d", w->def->realms[r].toll), NORD6, FONT_REGULAR);
                    }
                }
            }
            CLAY_TEXT(CLAY_STRING("Goods are cheaper in the land that makes them. Traders pay over the odds for what their faction is short of. "
                                  "Tolls are for every 40 miles of pavement; dirt is free."),
                      ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 140)));
        }
    }
}

/* The realms side by side: their coin and what it fetches where you are,
 * prices since the start, mines, what they won't let go, tolls and roads. */
/* ------------------------------------------------------------- collection */

/* The collection book: a card per good with a pip per tier, lit once found. */
/* One trader of the town on the Town screen: who, whether they're about
 * today, how you stand with them, and what their trade is. */
static void town_trader(App *app, int ni, int ci)
{
    const World *w = &app->world;
    const Npc *n = &w->npcs[ni];
    int day = app->player.day;
    bool visiting = n->traveller;
    bool here = visiting ? npc_trading_in(w, n, ci, day) : npc_present(w, n, day);
    int rg = npc_regard(n);
    CLAY({ .id = CLAY_IDI("TownTrader", ni),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = CLAY_PADDING_ALL(12), .childGap = 12 },
           .backgroundColor = cca(NORD1, here ? 255 : 150), .cornerRadius = CLAY_CORNER_RADIUS(10) }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(PORTRAIT_THUMB), CLAY_SIZING_FIXED(PORTRAIT_THUMB) } },
               .image = { .imageData = (void *)(world_is_wasteland(w) ? trader_thumb3d(app, ni) : portrait_thumb(w, ni)) }, .backgroundColor = { 255, 255, 255, here ? 255 : 110 },
               .border = { .color = cca(w->realms[n->realm].color, 200), .width = CLAY_BORDER_OUTSIDE(1) } }) {}
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 3, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 8, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY_TEXT(ui_str(n->name), ui_text(FONT_BOLD, 17, here ? NORD6 : dim(NORD4, 170)));
                CLAY_TEXT(ui_str(npc_trade_name(n)), ui_text(FONT_REGULAR, 14, visiting ? NORD15 : NORD8));
                ui_spacer();
                CLAY_TEXT(ui_str(regard_name(rg)), ui_text(FONT_MEDIUM, 14, rg >= REGARD_FRIEND ? NORD13 : rg > 0 ? NORD14 : dim(NORD4, 150)));
            }
            Clay_String where;
            if (visiting) {
                int left, next;
                npc_city_on(w, n, day, &left, &next);
                where = ui_fmt("Visiting from afar, %d more day%s", left, left == 1 ? "" : "s");
            } else if (here) where = CLAY_STRING("At the market today");
            else where = ui_fmt("Away until market day (%s)", weekday_name(w->cities[ci].marketDay));
            CLAY_TEXT(where, ui_text(FONT_REGULAR, 14, here ? NORD14 : dim(NORD4, 140)));
            const char *line = workshop_line(w, n->profession);
            if (line && line[0]) CLAY_TEXT(ui_fmt("\"%s\"", line), ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 170)));
        }
    }
}

/* What this town pays well for, and what it has plenty of. */
static void town_goods(App *app, int ci, bool wanted)
{
    const World *w = &app->world;
    int list[8], n = 0;
    float lv[8];
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (good_is_coin(g) || !world_has_good(w, g) || GOODS[g].carry > 0 || GOODS[g].value < 4) continue;
        /* The town's price: its traders' asking and buying prices, averaged, against the usual worth. */
        const City *c = &w->cities[ci];
        float sum = 0;
        for (int i = 0; i < c->npcCount; i++) {
            const Npc *tn = &w->npcs[c->firstNpc + i];
            sum += 0.5f * (npc_sell_price(w, tn, g) + npc_buy_price(w, tn, g));
        }
        float l = c->npcCount ? sum / c->npcCount / GOODS[g].value : 1.0f;
        if (wanted ? l <= 1.05f : l >= 0.95f) continue;
        int k = n < 8 ? n++ : 8;
        while (k > 0 && (wanted ? lv[k - 1] < l : lv[k - 1] > l)) { if (k < 8) { list[k] = list[k - 1]; lv[k] = lv[k - 1]; } k--; }
        if (k < 8) { list[k] = g; lv[k] = l; }
    }
    ui_section_title(wanted ? "HIGH DEMAND · SELL HERE" : "SURPLUS · BUY HERE");
    if (!n) CLAY_TEXT(wanted ? CLAY_STRING("No goods in high demand right now.") : CLAY_STRING("No surplus right now."),
                      ui_text(FONT_REGULAR, 15, dim(NORD4, 150)));
    for (int i = 0; i < n; i++) {
        float d = wanted ? lv[i] - 1.0f : 1.0f - lv[i];   /* how far off the usual */
        Color c = wanted ? NORD12 : NORD14;
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(32), CLAY_SIZING_FIXED(32) } }, .image = { .imageData = (void *)icon_image(list[i]) } }) {}
            CLAY_TEXT(ui_str(GOODS[list[i]].name), ui_text(FONT_MEDIUM, 16, NORD6));
            ui_spacer();
            CLAY_TEXT(ui_fmt("%s%d%% vs avg", wanted ? "+" : "-", (int)roundf(d * 100)), ui_text(FONT_MEDIUM, 14, c));
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(70), CLAY_SIZING_FIXED(6) } }, .backgroundColor = cca(NORD4, 30),
                   .cornerRadius = CLAY_CORNER_RADIUS(3) }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(70 * fminf(1.0f, d / 0.6f)), CLAY_SIZING_GROW(0) } },
                       .backgroundColor = cc(c), .cornerRadius = CLAY_CORNER_RADIUS(3) }) {}
            }
        }
    }
}

/* The Town screen: a full window about the selected town, its people,
 * traders and trade, with the market a click away when you're there. */
static void town_layout(App *app)
{
    World *w = &app->world;
    int t = app->globe.selectedTile;
    int ci = t >= 0 && t < w->tileCount ? w->city[t] : -1;
    if (ci < 0) ci = app_player_city(app);   /* else the town you're in */
    if (ci < 0 || IsKeyPressed(KEY_ESCAPE)) { app->townOpen = false; return; }
    const City *city = &w->cities[ci];
    const Realm *realm = &w->realms[city->realm];
    bool here = app->player.tile == city->tile && !app->journey.active;
    static bool enter, fill;
    if (fill) { fill = false; app_fill_tank(app); }
    if (enter) { enter = false; app->townOpen = false; app_open_market(app, ci); return; }
    float sw = GetScreenWidth() / app->uiScale, sh = GetScreenHeight() / app->uiScale;
    bool tight = world_is_wasteland(w) && sw < 1500;   /* five buttons: the faction goes over the name instead */

    CLAY({ .id = CLAY_ID("TownShade"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20 },
           .layout = { .sizing = { CLAY_SIZING_FIXED(sw), CLAY_SIZING_FIXED(sh) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER } },
           .backgroundColor = cc(THEME_SPACE) }) {
        CLAY({ .id = CLAY_ID("Town"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(fminf(1880, sw)), CLAY_SIZING_FIXED(sh) }, .padding = { 24, 24, 18, 18 }, .childGap = 16,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD0) }) {
            /* Header: name, realm, size; the market and the way out. */
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 16, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY({ .layout = { .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    ui_section_title(tight ? ui_fmt("%s", TextToUpper(realm->name)).chars : city->capital ? (world_is_wasteland(w) ? "FACTION SEAT" : "CAPITAL CITY") : "TOWN");
                    CLAY_TEXT(ui_str(city->name), ui_text(FONT_BOLD, 32, NORD6));
                }
                if (!tight) CLAY({ .layout = { .padding = { 12, 12, 6, 6 }, .childGap = 8, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                       .backgroundColor = cca(realm->color, 40), .cornerRadius = CLAY_CORNER_RADIUS(8) }) {
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10) } },
                           .backgroundColor = cc(realm->color), .cornerRadius = CLAY_CORNER_RADIUS(5) }) {}
                    CLAY_TEXT(ui_str(realm->name), ui_text(FONT_MEDIUM, 15, realm->color));
                }
                ui_spacer();
                if (here && world_is_wasteland(w)) fill_button(app, ci, "TownFill", tight ? 170 : 230, &fill);
                else CLAY_TEXT(here ? ui_str(world_is_wasteland(&app->world) ? "You're here." : "Your caravan is here.") : CLAY_STRING("You're looking from afar."),
                          ui_text(FONT_REGULAR, 16, here ? NORD13 : dim(NORD4, 160)));
                if (here && ci == base_city(w)) ui_control("TownHome", 0, CTRL_TOGGLE, app->player.base.level ? "Your place" : "Lockup for sale", &app->homeOpen, 170, 40, false);
                if (here && world_is_wasteland(w)) ui_control("TownFleet", 0, CTRL_TOGGLE, dealer_here(w, ci) ? "Mechanic and dealer" : "Mechanic", &app->fleetOpen, 190, 40, false);
                ui_control("TownMarket", 0, CTRL_BUTTON, here ? "Enter market" : "Market (travel here first)", &enter, tight && here ? 160 : 220, 40, !here);
                ui_control("TownClose", 0, CTRL_TOGGLE, "Close", &app->townOpen, 120, 40, false);
            }
            ui_divider();
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 18 } }) {
                CLAY({ .id = CLAY_ID("TownAbout"),
                       .layout = { .sizing = { CLAY_SIZING_FIXED(430), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(20), .childGap = 14,
                                   .layoutDirection = CLAY_TOP_TO_BOTTOM },
                       .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() },
                       .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(12) }) {
                    ui_section_title("ABOUT THE TOWN");
                    town_rows(app, ci);
                }
                CLAY({ .id = CLAY_ID("TownTraders"),
                       .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(20), .childGap = 10,
                                   .layoutDirection = CLAY_TOP_TO_BOTTOM },
                       .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() },
                       .backgroundColor = cca(NORD1, 140), .cornerRadius = CLAY_CORNER_RADIUS(12) }) {
                    ui_section_title("TRADERS");
                    for (int i = 0; i < city->npcCount; i++) town_trader(app, city->firstNpc + i, ci);
                    for (int ni = 0; ni < w->npcCount; ni++)
                        if (w->npcs[ni].traveller && npc_trading_in(w, &w->npcs[ni], ci, app->player.day)) town_trader(app, ni, ci);
                }
                CLAY({ .id = CLAY_ID("TownTrade"),
                       .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(20), .childGap = 10,
                                   .layoutDirection = CLAY_TOP_TO_BOTTOM },
                       .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() },
                       .backgroundColor = cca(NORD1, 140), .cornerRadius = CLAY_CORNER_RADIUS(12) }) {
                    town_goods(app, ci, true);
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(10) } } }) {}
                    town_goods(app, ci, false);
                }
            }
        }
    }
}

static void collection_layout(App *app)
{
    const World *w = &app->world;
    const Player *p = &app->player;
    if (IsKeyPressed(KEY_ESCAPE)) { app->collectionOpen = false; return; }
    float sw = GetScreenWidth() / app->uiScale, sh = GetScreenHeight() / app->uiScale;
    float cardW = fminf(1300, sw - 40), inner = cardW - 48;
    int cols = (int)((inner + 12) / (196 + 12));
    if (cols < 2) cols = 2;
    float itemW = (inner - 12 * (cols - 1)) / cols;
    int total = 0, found = collection_found(w, p, -1, &total);
    static int hoverGood = -1;
    int hovered = -1;

    CLAY({ .id = CLAY_ID("CollectionShade"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20 },
           .layout = { .sizing = { CLAY_SIZING_FIXED(sw), CLAY_SIZING_FIXED(sh) },
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = { 10, 12, 16, 160 } }) {
        CLAY({ .id = CLAY_ID("Collection"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(cardW), CLAY_SIZING_FIT(0, sh - 40) }, .padding = CLAY_PADDING_ALL(24), .childGap = 14,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(14),
               .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY({ .layout = { .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    ui_section_title("COLLECTION");
                    CLAY_TEXT(ui_fmt("%d of %d found", found, total), ui_text(FONT_BOLD, 26, NORD6));
                }
                ui_spacer();
                ui_control("CollectionClose", 0, CTRL_TOGGLE, "Close", &app->collectionOpen, 120, 40, false);
            }
            /* Progress per tier. */
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10 } }) {
                for (int t = 0; t < TIER_COUNT; t++) {
                    int tt = 0, ft = collection_found(w, p, t, &tt);
                    CLAY({ .layout = { .padding = { 12, 12, 6, 6 }, .childGap = 8, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                           .backgroundColor = cca(tier_color(t), 28), .cornerRadius = CLAY_CORNER_RADIUS(8),
                           .border = { .color = cca(tier_color(t), 140), .width = CLAY_BORDER_OUTSIDE(1) } }) {
                        CLAY_TEXT(ui_str(tier_name(t)), ui_text(FONT_BOLD, 15, tier_color(t)));
                        CLAY_TEXT(ui_fmt("%d / %d", ft, tt), ui_text(FONT_MEDIUM, 15, NORD4));
                    }
                }
            }
            CLAY({ .id = CLAY_ID("CollectionGrid"),
                   .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 12, .layoutDirection = CLAY_TOP_TO_BOTTOM },
                   .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
                int list[GOOD_COUNT], nl = 0;
                for (int g = 0; g < GOOD_COUNT; g++) if (collection_has(w, g, TIER_COMMON)) list[nl++] = g;
                for (int i = 0; i < nl; i += cols) {
                    CLAY({ .layout = { .childGap = 12 } }) {
                        for (int j = i; j < nl && j < i + cols; j++) {
                            int g = list[j];
                            bool any = false;
                            int top = -1;
                            for (int t = 0; t < TIER_COUNT; t++) if (p->found[g][t].day > 0) { any = true; top = t; }
                            Clay_ElementId id = Clay_GetElementIdWithIndex(CLAY_STRING("CollCard"), (uint32_t)g);
                            bool hov = ui_hovered(id);
                            if (hov) hovered = g;
                            Color edge = top > 0 ? tier_color(top) : (any ? NORD3 : dim(NORD3, 120));
                            CLAY({ .id = id,
                                   .layout = { .sizing = { CLAY_SIZING_FIXED(itemW), CLAY_SIZING_FIT(0) }, .padding = CLAY_PADDING_ALL(10), .childGap = 10,
                                               .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                                   .backgroundColor = cc(hov ? NORD2 : (any ? NORD1 : dim(NORD1, 140))), .cornerRadius = CLAY_CORNER_RADIUS(10),
                                   .border = { .color = cc(edge), .width = CLAY_BORDER_OUTSIDE(top >= TIER_EPIC ? 2 : 1) } }) {
                                /* Unfound goods are a dark silhouette. */
                                CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(44), CLAY_SIZING_FIXED(44) } },
                                       .image = { .imageData = (void *)icon_image(g) },
                                       .backgroundColor = any ? (Clay_Color){ 255, 255, 255, 255 } : (Clay_Color){ 30, 32, 38, 255 } }) {}
                                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 6, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                                    CLAY_TEXT(ui_str(any ? GOODS[g].name : "?"), ui_text(FONT_BOLD, 15, any ? NORD6 : dim(NORD4, 120)));
                                    CLAY({ .layout = { .childGap = 5 } }) {
                                        for (int t = 0; t < TIER_COUNT; t++) {
                                            if (!collection_has(w, g, t)) continue;
                                            bool f = p->found[g][t].day > 0;
                                            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(14), CLAY_SIZING_FIXED(14) } },
                                                   .backgroundColor = f ? cc(tier_color(t)) : cca(tier_color(t), 22), .cornerRadius = CLAY_CORNER_RADIUS(3),
                                                   .border = { .color = cca(tier_color(t), f ? 255 : 110), .width = CLAY_BORDER_OUTSIDE(1) } }) {}
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    hoverGood = hovered;
    if (hoverGood < 0) return;
    /* Where and when each tier was first found. */
    int g = hoverGood;
    Vector2 mp = GetMousePosition();
    float x = mp.x / app->uiScale + 18, y = mp.y / app->uiScale + 18;
    if (x + 300 > sw) x -= 336;
    if (y + 200 > sh) y -= 220;
    CLAY({ .id = CLAY_ID("CollTip"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .offset = { x, y }, .zIndex = 40,
                         .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH },
           .layout = { .sizing = { CLAY_SIZING_FIT(240, 320), CLAY_SIZING_FIT(0) }, .padding = { 14, 14, 10, 12 }, .childGap = 5,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(8),
           .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
        bool any = false;
        for (int t = 0; t < TIER_COUNT; t++) any |= p->found[g][t].day > 0;
        CLAY_TEXT(ui_str(any ? GOODS[g].name : "Not yet found"), ui_text(FONT_BOLD, 17, NORD6));
        for (int t = 0; t < TIER_COUNT; t++) {
            if (!collection_has(w, g, t)) continue;
            const Found *f = &p->found[g][t];
            if (f->day <= 0) { CLAY_TEXT(ui_fmt("%s: not yet", tier_name(t)), ui_text(FONT_REGULAR, 14, dim(NORD4, 130))); continue; }
            char date[40];
            world_date_text(w, f->day, false, date, sizeof date);
            const char *where = f->city >= 0 && f->city < w->cityCount ? w->cities[f->city].name : "on the road";
            char line[120];
            if (date[0]) snprintf(line, sizeof line, "%s: %s, %s", tier_name(t), where, date);
            else snprintf(line, sizeof line, "%s: %s, day %d", tier_name(t), where, f->day);
            CLAY_TEXT(ui_fmt("%s", line), ui_text(FONT_MEDIUM, 14, t > 0 ? tier_color(t) : NORD4));
        }
    }
}

static void realms_layout(App *app)
{
    const World *w = &app->world;
    if (world_is_wasteland(w)) { factions_layout(app); return; }
    if (IsKeyPressed(KEY_ESCAPE) || !w->def) { app->realmsOpen = false; return; }
    float sw = GetScreenWidth() / app->uiScale, sh = GetScreenHeight() / app->uiScale;
    float cardW = fminf(1500, sw - 40), inner = cardW - 48;
    /* Columns: realm, coin, worth here, prices, mines, export rules, toll, roads. */
    static const float share[8] = { 0.17f, 0.13f, 0.09f, 0.08f, 0.17f, 0.17f, 0.08f, 0.11f };
    float colW[8];
    for (int i = 0; i < 8; i++) colW[i] = share[i] * (inner - 7 * 10);
    int here = coin_place(w, app->player.tile);
    static const char *heads[8] = { "REALM", "COIN", "WORTH HERE", "PRICES", "MINES", "EXPORTS", "TOLL", "ROADS" };
    CLAY({ .id = CLAY_ID("RealmsShade"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20 },
           .layout = { .sizing = { CLAY_SIZING_FIXED(sw), CLAY_SIZING_FIXED(sh) },
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = { 20, 23, 30, 150 } }) {
        CLAY({ .id = CLAY_ID("Realms"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(cardW), CLAY_SIZING_FIT(0, sh - 40) }, .padding = CLAY_PADDING_ALL(24), .childGap = 12,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(14),
               .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY({ .layout = { .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    ui_section_title("REALMS");
                    CLAY_TEXT(ui_fmt("Coin, prices and roads%s%s", here >= 0 ? " · worth counted at " : "", here >= 0 ? w->cities[here].name : ""),
                              ui_text(FONT_BOLD, 26, NORD6));
                }
                ui_spacer();
                ui_control("RealmsClose", 0, CTRL_TOGGLE, "Close", &app->realmsOpen, 120, 40, false);
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .padding = { 0, 0, 4, 4 } } }) {
                for (int c = 0; c < 8; c++) realm_cell(colW[c], ui_str(heads[c]), dim(NORD4, 140), FONT_BOLD);
            }
            CLAY({ .id = CLAY_ID("RealmsRows"),
                   .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 2, .layoutDirection = CLAY_TOP_TO_BOTTOM },
                   .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
            for (int r = 0; r < w->realmCount && r < w->def->realmCount; r++) {
                const Realm *rm = &w->realms[r];
                const RealmDef *rd = &w->def->realms[r];
                int coin = coin_of_realm(w, r);
                Clay_Color rowBg = r % 2 ? cca(NORD1, 255) : cca(NORD1, 120);
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .padding = { 0, 0, 8, 8 } },
                       .backgroundColor = rowBg, .cornerRadius = CLAY_CORNER_RADIUS(6) }) {
                    /* Realm, with its capital. */
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(colW[0]), CLAY_SIZING_FIT(0) }, .childGap = 8 } }) {
                        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10) } },
                               .backgroundColor = cc(rm->color), .cornerRadius = CLAY_CORNER_RADIUS(5) }) {}
                        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                            CLAY_TEXT(ui_str(rm->name), ui_text_wrap(FONT_MEDIUM, 15, rm->color));
                            if (rm->capital >= 0) CLAY_TEXT(ui_str(w->cities[rm->capital].name), ui_text(FONT_REGULAR, 13, dim(NORD4, 140)));
                        }
                    }
                    if (coin >= 0) {
                        realm_cell(colW[1], ui_fmt("%s · %d d", GOODS[coin].name, GOODS[coin].value), NORD6, FONT_REGULAR);
                        int worth = coin_worth(w, here, coin);
                        Color wc = worth > GOODS[coin].value ? NORD14 : worth < GOODS[coin].value ? NORD12 : NORD6;
                        realm_cell(colW[2], ui_fmt("%d d", worth), wc, FONT_MEDIUM);
                        int idx = mint_index(w, r);
                        realm_cell(colW[3], ui_fmt("%d", idx), idx >= 115 ? NORD11 : idx > 102 ? NORD13 : NORD6, FONT_MEDIUM);
                    } else {
                        realm_cell(colW[1], CLAY_STRING("—"), dim(NORD4, 140), FONT_REGULAR);
                        realm_cell(colW[2], CLAY_STRING("—"), dim(NORD4, 140), FONT_REGULAR);
                        realm_cell(colW[3], CLAY_STRING("—"), dim(NORD4, 140), FONT_REGULAR);
                    }
                    /* Mines in its lands. */
                    char mines[160] = "";
                    for (int m = 0; m < w->def->workCount; m++) {
                        const WorkDef *wk = &w->def->works[m];
                        int wc = work_city(w, wk);
                        if (!wk->mine || wc < 0 || w->cities[wc].realm != r) continue;
                        size_t len = strlen(mines);
                        snprintf(mines + len, sizeof mines - len, "%s%s", len ? ", " : "", wk->name);
                    }
                    for (int m = 0; m < w->def->mineCount; m++) {
                        if (mine_realm(w, &w->def->mines[m]) != r) continue;
                        size_t len = strlen(mines);
                        snprintf(mines + len, sizeof mines - len, "%s%s%s", len ? ", " : "", w->def->mines[m].name, mine_open(w, m) ? "" : " (shut)");
                    }
                    realm_cell(colW[4], ui_fmt("%s", mines[0] ? mines : "—"), mines[0] ? NORD6 : dim(NORD4, 140), FONT_REGULAR);
                    /* What it taxes or forbids on the way out. */
                    char ex[200] = "";
                    for (int e = 0; e < w->def->exportCount; e++) {
                        const ExportDef *ed = &w->def->exports[e];
                        if (ed->realm != r) continue;
                        size_t len = strlen(ex);
                        if (ed->dutyPct == LAW_EXPORT_BANNED) snprintf(ex + len, sizeof ex - len, "%sno %s", len ? ", " : "", GOODS[ed->good].name);
                        else snprintf(ex + len, sizeof ex - len, "%s%s %d%%", len ? ", " : "", GOODS[ed->good].name, ed->dutyPct);
                    }
                    realm_cell(colW[5], ui_fmt("%s", ex[0] ? ex : "free"), ex[0] ? NORD13 : dim(NORD4, 140), FONT_REGULAR);
                    /* Roads. */
                    float rc = travel_realm_road_cond(w, r);
                    if (rc >= 0) {
                        realm_cell(colW[6], ui_fmt("%d d / 10", rd->toll), NORD6, FONT_REGULAR);
                        RoadState st = travel_road_state(rc);
                        Color sc = st == ROAD_SOUND ? NORD14 : st == ROAD_WORN ? NORD13 : NORD11;
                        realm_cell(colW[7], ui_fmt("%s (%d%%)", travel_road_state_name(st), (int)(rc * 100 + 0.5f)), sc, FONT_MEDIUM);
                    } else {
                        realm_cell(colW[6], CLAY_STRING("—"), dim(NORD4, 140), FONT_REGULAR);
                        realm_cell(colW[7], CLAY_STRING("no roads"), dim(NORD4, 140), FONT_REGULAR);
                    }
                }
            }
            }
            CLAY_TEXT(CLAY_STRING("Worth here: what a market trader gives for one coin where you are (foreign coin loses the money changer's cut). "
                                  "Prices: 100 at the start; new silver from the mints pushes them up, and drains away over the years. "
                                  "A realm whose roads fall to ruin mends them for a season."),
                      ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 140)));
        }
    }
}

/* ------------------------------------------------------------- maps */

typedef struct { int level; const char *title; const char *note; } LevelInfo;
static const LevelInfo LEVELS[] = {
    { 5, "Level 5", "10,242 tiles, ~240 km across. The original: quick, with countries a few hexes wide." },
    { 6, "Level 6", "40,962 tiles, ~120 km across. Twice the detail and still very light." },
    { 7, "Level 7", "163,842 tiles, ~60 km across. Regional detail: coasts, seas and mountain ranges take shape." },
    { 8, "Level 8", "655,362 tiles, ~30 km across. Very fine, with long routes. Finer than the Earth data, so expect blocky terrain." },
};



static void map_pick(App *app, int i, bool *chosen)
{
    Clay_ElementId id = Clay_GetElementIdWithIndex(CLAY_STRING("MapPick"), (uint32_t)i);
    bool sel = app->mapSelected == i, hover = ui_hovered(id);
    CLAY({ .id = id,
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 16, 16, 12, 12 }, .childGap = 4,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = cc(sel ? NORD2 : (hover ? NORD1 : dim(NORD1, 150))), .cornerRadius = CLAY_CORNER_RADIUS(10),
           .border = { .color = cca(NORD8, sel ? 255 : 0), .width = CLAY_BORDER_OUTSIDE(sel ? 1 : 0) } }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            CLAY_TEXT(ui_str(MAPS[i].name), ui_text(FONT_BOLD, 18, NORD6));
            ui_spacer();
            if (app->mapLoaded == i) CLAY_TEXT(CLAY_STRING("loaded"), ui_text(FONT_MEDIUM, 13, NORD14));
        }
        CLAY_TEXT(ui_str(MAPS[i].blurb), ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 180)));
    }
    if (ui_clicked(id)) { app->mapSelected = i; *chosen = true; }
}

static void maps_layout(App *app)
{
    static bool doBack, chosen;
    if (doBack || chosen) { doBack = chosen = false; app->screen = SCREEN_TITLE; app_refresh_save_summary(app); return; }
    float sw = GetScreenWidth() / app->uiScale, sh = GetScreenHeight() / app->uiScale;
    CLAY({ .id = CLAY_ID("MapsRoot"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(30),
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } } }) {
        CLAY({ .id = CLAY_ID("MapsCard"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(fminf(760, sw - 60)), CLAY_SIZING_FIT(0, sh - 60) }, .padding = { 40, 40, 34, 34 }, .childGap = 12,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cca(NORD0, 235), .cornerRadius = CLAY_CORNER_RADIUS(18),
               .border = { .color = cc(THEME_PANEL_EDGE), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            /* The list scrolls when the window is short; Back stays put below it. */
            CLAY({ .id = CLAY_ID("MapsScroll"),
                   .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 12, .layoutDirection = CLAY_TOP_TO_BOTTOM },
                   .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
            CLAY_TEXT(CLAY_STRING("Choose a map"), ui_text(FONT_BOLD, 32, NORD6));
            ui_section_title("TRADING GAME · EARTH, ANNO 1300");
            CLAY_TEXT(CLAY_STRING("Same world, finer hexes. Journeys take the same number of days, and each level keeps its own save."),
                      ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 170)));
            for (int k = 0; k < (int)(sizeof(LEVELS) / sizeof(LEVELS[0])); k++) {
                Clay_ElementId id = Clay_GetElementIdWithIndex(CLAY_STRING("TradePick"), (uint32_t)k);
                bool sel = app->mapSelected == 0 && app->settings.earthLevel == LEVELS[k].level, hover = ui_hovered(id);
                CLAY({ .id = id,
                       .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 16, 16, 10, 10 }, .childGap = 3,
                                   .layoutDirection = CLAY_TOP_TO_BOTTOM },
                       .backgroundColor = cc(sel ? NORD2 : (hover ? NORD1 : dim(NORD1, 150))), .cornerRadius = CLAY_CORNER_RADIUS(10),
                       .border = { .color = cca(NORD8, sel ? 255 : 0), .width = CLAY_BORDER_OUTSIDE(sel ? 1 : 0) } }) {
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                        CLAY_TEXT(ui_fmt("Trading map: %s", LEVELS[k].title), ui_text(FONT_BOLD, 18, NORD6));
                        ui_spacer();
                        if (app->mapLoaded == 0 && app->loadedLevel == LEVELS[k].level) CLAY_TEXT(CLAY_STRING("loaded"), ui_text(FONT_MEDIUM, 13, NORD14));
                    }
                    CLAY_TEXT(ui_str(LEVELS[k].note), ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 190)));
                }
                if (ui_clicked(id)) { app_set_trading_level(app, LEVELS[k].level); chosen = true; }
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(6) } } }) {}
            ui_section_title("TRADING GAME · OTHER WORLDS");
            CLAY_TEXT(CLAY_STRING("Worlds on fine hexes, seen from a low, tilted camera. Each keeps its own save."),
                      ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 170)));
            for (int i = 1; i < MAP_COUNT; i++) if (MAPS[i].world) map_pick(app, i, &chosen);
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(6) } } }) {}
            ui_section_title("REGIONS · EXPLORE ONLY");
            CLAY_TEXT(CLAY_STRING("Fine hexes over one part of the world, seen from a low, tilted camera."),
                      ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 170)));
            for (int i = 1; i < MAP_COUNT; i++) if (MAPS[i].region && !MAPS[i].world) map_pick(app, i, &chosen);
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(6) } } }) {}
            ui_section_title("STRESS TESTS · EXPLORE ONLY");
            CLAY_TEXT(CLAY_STRING("The real Earth's terrain on ever finer grids. Tiles are computed rather than stored, so even 167 million load in about a second and stream in detail where you look."),
                      ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 170)));
            for (int i = 1; i < MAP_COUNT; i++) if (!MAPS[i].region) map_pick(app, i, &chosen);
            if (earth_has_hd())
                CLAY_TEXT(CLAY_STRING("Terrain: full-resolution pack installed (1 arc-minute elevation, 0.05 degree rainfall)."),
                          ui_text_wrap(FONT_MEDIUM, 14, NORD14));
            else
                CLAY_TEXT(CLAY_STRING("Terrain: 0.125 degree data, so these maps look blocky up close. Build the full-resolution pack with tools/fetch_earth.py, then bake_earth tier2 (see README)."),
                          ui_text_wrap(FONT_REGULAR, 14, NORD13));
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(6) } } }) {}
            ui_control("MapsBack", 0, CTRL_BUTTON, "Back", &doBack, 0, 50, false);
        }
    }
}

/* ------------------------------------------------------------- options */

static void options_layout(App *app)
{
    Settings *st = &app->settings;
    static bool doBack, textSel[3], palSel[PALETTE_COUNT], sound, showFps, fullscreen, intro, traders3d;
    static bool synced;
    if (!synced) { sound = st->sound; showFps = st->showFps; fullscreen = st->fullscreen; intro = st->intro; traders3d = st->traders3d; synced = true; }
    if (doBack) { doBack = false; synced = false; app_close_options(app); return; }
    /* Radio behaviour for the text size toggles. */
    /* Take the newly clicked toggle; the old one is still set this frame, so stop at the first. */
    for (int i = 0; i < 3; i++) if (textSel[i] && i != st->textSize) { st->textSize = i; ui_textScale = (float[]){ 1.0f, 1.18f, 1.3f }[i]; break; }
    for (int i = 0; i < 3; i++) textSel[i] = i == st->textSize;
    for (int i = 0; i < PALETTE_COUNT; i++) if (palSel[i] && i != st->palette) { st->palette = i; theme_set(i); break; }
    for (int i = 0; i < PALETTE_COUNT; i++) palSel[i] = i == st->palette;
    st->showFps = showFps;
    if (st->sound != sound) { st->sound = sound; sfx_set_enabled(sound); }
    st->fullscreen = fullscreen;
    st->intro = intro;
    st->traders3d = traders3d;

    float sw = GetScreenWidth() / app->uiScale;
    CLAY({ .id = CLAY_ID("OptionsRoot"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(30),
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } } }) {
        CLAY({ .id = CLAY_ID("OptionsCard"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(fminf(820, sw - 60)), CLAY_SIZING_FIT(0) }, .padding = { 40, 40, 34, 34 }, .childGap = 12,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cca(NORD0, 235), .cornerRadius = CLAY_CORNER_RADIUS(18),
               .border = { .color = cc(THEME_PANEL_EDGE), .width = CLAY_BORDER_OUTSIDE(1) },
               .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
            CLAY_TEXT(CLAY_STRING("Options"), ui_text(FONT_BOLD, 32, NORD6));

            ui_section_title("WORLD DETAIL (TRADING MAP)");
            CLAY_TEXT(CLAY_STRING("Smaller hexes make a richer map. Travel times stay the same in days, and each level keeps its own save."),
                      ui_text_wrap(FONT_REGULAR, 15, dim(NORD4, 170)));
            for (int i = 0; i < (int)(sizeof(LEVELS) / sizeof(LEVELS[0])); i++) {
                Clay_ElementId id = Clay_GetElementIdWithIndex(CLAY_STRING("LevelPick"), (uint32_t)i);
                bool sel = st->earthLevel == LEVELS[i].level, hover = ui_hovered(id);
                CLAY({ .id = id,
                       .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 16, 16, 10, 10 }, .childGap = 3,
                                   .layoutDirection = CLAY_TOP_TO_BOTTOM },
                       .backgroundColor = cc(sel ? NORD2 : (hover ? NORD1 : dim(NORD1, 150))), .cornerRadius = CLAY_CORNER_RADIUS(10),
                       .border = { .color = cca(NORD8, sel ? 255 : 0), .width = CLAY_BORDER_OUTSIDE(sel ? 1 : 0) } }) {
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                        CLAY_TEXT(ui_str(LEVELS[i].title), ui_text(FONT_BOLD, 18, NORD6));
                        ui_spacer();
                        if (LEVELS[i].level == 5) CLAY_TEXT(CLAY_STRING("default"), ui_text(FONT_MEDIUM, 13, dim(NORD4, 150)));
                        if (LEVELS[i].level == 7) CLAY_TEXT(CLAY_STRING("recommended detail"), ui_text(FONT_MEDIUM, 13, NORD14));
                    }
                    CLAY_TEXT(ui_str(LEVELS[i].note), ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 190)));
                }
                if (ui_clicked(id)) st->earthLevel = LEVELS[i].level;
            }

            CLAY_TEXT(ui_fmt("Terrain data: %s%s", earth_has_tier1() ? "0.125 degree grid" : "built-in 0.5 degree grid",
                             earth_has_hd() ? ", plus the full-resolution pack for the stress maps" : ""),
                      ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 150)));

            ui_section_title("INTERFACE");
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY_TEXT(CLAY_STRING("Text size"), ui_text(FONT_MEDIUM, 16, NORD4));
                ui_spacer();
                ui_control("TextSize", 0, CTRL_TOGGLE, "Normal", &textSel[0], 120, 40, false);
                ui_control("TextSize", 1, CTRL_TOGGLE, "Large", &textSel[1], 120, 40, false);
                ui_control("TextSize", 2, CTRL_TOGGLE, "Larger", &textSel[2], 120, 40, false);
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY_TEXT(CLAY_STRING("Colours"), ui_text(FONT_MEDIUM, 16, NORD4));
                ui_spacer();
                for (int i = 0; i < PALETTE_COUNT; i++)
                    ui_control("Palette", i, CTRL_TOGGLE, theme_name(i), &palSel[i], 100, 40, false);
            }
            ui_control("OptSound", 0, CTRL_CHECKBOX, "Sound effects", &sound, 0, 34, false);
            ui_control("OptFps", 0, CTRL_CHECKBOX, "Show frames per second in the top bar", &showFps, 0, 34, false);
            ui_control("OptFull", 0, CTRL_CHECKBOX, "Borderless fullscreen (F11)", &fullscreen, 0, 34, false);
            ui_control("OptIntro", 0, CTRL_CHECKBOX, "Play the raylib / Clay / raygui intro at startup", &intro, 0, 34, false);
            ui_control("Opt3d", 0, CTRL_CHECKBOX, "3D traders in the market (off: pixel portraits, medieval worlds only)", &traders3d, 0, 34, false);

            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(8) } } }) {}
            ui_control("OptBack", 0, CTRL_BUTTON, "Save and go back", &doBack, 0, 52, false);
        }
    }
}

bool ui_begin_frame(App *app)
{
    float s = app->uiScale;
    Vector2 m = GetMousePosition();
    g_leftPressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    g_rightPressed = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
    Clay_SetLayoutDimensions((Clay_Dimensions){ GetScreenWidth() / s, GetScreenHeight() / s });
    Clay_SetPointerState((Clay_Vector2){ m.x / s, m.y / s }, IsMouseButtonDown(MOUSE_BUTTON_LEFT));
    Clay_UpdateScrollContainers(false, (Clay_Vector2){ 0, GetMouseWheelMove() * 48.0f }, GetFrameTime());

    if (app->market.open || app->haulOpen || app->digOpen || app->packOpen || app->homeOpen || app->fleetOpen || app->realmsOpen || app->collectionOpen || app->townOpen || app->sceneOpen) return true;
    static const char *panels[] = { "TopBar", "SidePanel", "TownPanel", "MapCard", "LogPanel" };
    for (int i = 0; i < 5; i++)
        if (Clay_PointerOver(Clay_GetElementId(ui_str(panels[i])))) return true;
    return false;
}

void ui_draw(App *app)
{
    float s = app->uiScale;
    g_strUsed = 0;
    g_controlCount = 0;
    ui_apply_raygui_style(s);

    if (app->sceneOpen && app->screen == SCREEN_GAME) {
        cutscene_layout(app);
        if (app->sceneOpen) return;   /* ended this frame: the game shows at once */
    }
    Clay_BeginLayout();
    if (app->screen == SCREEN_TITLE || app->screen == SCREEN_OPTIONS || app->screen == SCREEN_MAPS || app->screen == SCREEN_NEWGAME) {
        if (app->screen == SCREEN_TITLE) title_layout(app);
        else if (app->screen == SCREEN_MAPS) maps_layout(app);
        else if (app->screen == SCREEN_NEWGAME) newgame_layout(app);
        else options_layout(app);
        Clay_RenderCommandArray tcmds = Clay_EndLayout();
        if (app->screen == SCREEN_TITLE) {   /* shade the left side so the menu reads over the globe */
            int w = (int)(760 * s), h = GetScreenHeight();
            DrawRectangle(0, 0, w / 2, h, (Color){ 29, 33, 41, 225 });
            DrawRectangleGradientH(w / 2, 0, w - w / 2, h, (Color){ 29, 33, 41, 225 }, (Color){ 29, 33, 41, 0 });
        }
        ui_render_commands(tcmds, s);
        draw_controls(s, 0);
        return;
    }
    CLAY({ .id = CLAY_ID("Root"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(18), .childGap = 14,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        top_bar(app);
        /* Left: the town panel above the map card and log; right: the side
         * panel, the full height. Both scroll when taller than the window. */
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 14 } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 14, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } } }) {
                    bool grid = app->world.grid && (app->viewOnly || !app->world.regional);
                    if (app->sidePanelOpen && !grid) town_panel(app);
                }
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 14,
                                   .childAlignment = { .y = CLAY_ALIGN_Y_BOTTOM } } }) {
                    map_card(app);
                    log_panel(app);
                }
            }
            if (app->sidePanelOpen) {
                /* Streamed maps, and regional maps when exploring, inspect grid cells;
                 * a regional world in play uses the stored tiles like Earth. */
                if (app->world.grid && (app->viewOnly || !app->world.regional)) side_panel_grid(app); else side_panel(app);
            }
        }
    }
    tooltip(app);
    if (app->market.open) {
        g_layer = 1;
        ui_market_layout(app);
        g_layer = 0;
    } else if (app->cargoShip >= 0) {
        g_layer = 1;
        cargo_layout(app);
        g_layer = 0;
    } else if (app->fleetOpen) {
        g_layer = 1;
        ui_fleet_layout(app);
        g_layer = 0;
    } else if (app->homeOpen) {
        g_layer = 1;
        ui_home_layout(app);
        g_layer = 0;
    } else if (app->packOpen) {
        g_layer = 1;
        ui_pack_layout(app);
        g_layer = 0;
    } else if (app->digOpen) {
        g_layer = 1;
        ui_dig_layout(app);
        g_layer = 0;
    } else if (app->haulOpen) {
        g_layer = 1;
        haul_layout(app);
        g_layer = 0;
    } else if (app->realmsOpen) {
        g_layer = 1;
        realms_layout(app);
        g_layer = 0;
    } else if (app->collectionOpen) {
        g_layer = 1;
        collection_layout(app);
        g_layer = 0;
    } else if (app->townOpen) {
        g_layer = 1;
        town_layout(app);
        g_layer = 0;
    }
    Clay_RenderCommandArray cmds = Clay_EndLayout();

    g_zMax = UI_Z_OVER_CONTROLS - 1;
    ui_render_commands(cmds, s);
    draw_controls(s, app->market.open || app->cargoShip >= 0 || app->haulOpen || app->digOpen || app->packOpen || app->homeOpen || app->fleetOpen || app->realmsOpen || app->collectionOpen || app->townOpen ? 1 : 0);
    g_zMin = UI_Z_OVER_CONTROLS; g_zMax = 32767;
    ui_render_commands(cmds, s);
    g_zMin = -32768;
    ui_market_overlay(app);
    if (!app->market.open) ui_pack_overlay(app);
    ui_dig_overlay(app);
}
