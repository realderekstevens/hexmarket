/* ui.c - Nord-themed HUD: Clay layout + renderer, raygui controls. */
#include "ui.h"
#include "theme.h"

#include "clay.h"
#include "raygui.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FONT_REGULAR, FONT_MEDIUM, FONT_BOLD, FONT_COUNT };

static Font g_fonts[FONT_COUNT];
static void *g_clayMemory;

/* Per-frame scratch for formatted strings; Clay keeps pointers until render. */
static char g_strBuf[16384];
static int g_strUsed;

/* raygui controls declared during layout, drawn after Clay renders. */
typedef enum { CTRL_CHECKBOX, CTRL_TOGGLE } ControlKind;
typedef struct { Clay_ElementId id; ControlKind kind; const char *label; bool *value; } Control;
static Control g_controls[32];
static int g_controlCount;

/* ------------------------------------------------------------- helpers */

static Clay_Color cc(Color c) { return (Clay_Color){ c.r, c.g, c.b, c.a }; }
static Clay_Color cca(Color c, unsigned char a) { return (Clay_Color){ c.r, c.g, c.b, a }; }

static Clay_String fmt(const char *f, ...)
{
    char *dst = g_strBuf + g_strUsed;
    int room = (int)sizeof(g_strBuf) - g_strUsed;
    va_list ap;
    va_start(ap, f);
    int n = vsnprintf(dst, room, f, ap);
    va_end(ap);
    if (n < 0) n = 0;
    if (n >= room) n = room - 1;
    g_strUsed += n + 1;
    return (Clay_String){ .isStaticallyAllocated = false, .length = n, .chars = dst };
}

static Clay_String str(const char *s) { return (Clay_String){ .length = (int32_t)strlen(s), .chars = s }; }

static Clay_TextElementConfig *text_cfg(int font, int size, Color col)
{
    return CLAY_TEXT_CONFIG({ .fontId = (uint16_t)font, .fontSize = (uint16_t)size, .textColor = cc(col) });
}

static Color dim(Color c, unsigned char a) { c.a = a; return c; }

static Clay_Dimensions measure_text(Clay_StringSlice text, Clay_TextElementConfig *config, void *userData)
{
    (void)userData;
    char tmp[512];
    int n = text.length < 511 ? text.length : 511;
    memcpy(tmp, text.chars, n);
    tmp[n] = 0;
    Vector2 sz = MeasureTextEx(g_fonts[config->fontId], tmp, (float)config->fontSize, (float)config->letterSpacing);
    return (Clay_Dimensions){ sz.x, (float)config->fontSize * 1.25f };
}

static void clay_error(Clay_ErrorData e)
{
    TraceLog(LOG_WARNING, "Clay: %.*s", e.errorText.length, e.errorText.chars);
}

static Font load_font(const char *file)
{
    static const char *search[] = { "%sassets/fonts/%s", ASSETS_DIR "/fonts/%s" };
    char path[1024];
    snprintf(path, sizeof(path), search[0], GetApplicationDirectory(), file);
    if (!FileExists(path)) snprintf(path, sizeof(path), search[1], file);

    /* ASCII plus a few typographic extras used in the HUD. */
    int count = 0;
    int *cps = LoadCodepoints(" !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`"
                              "abcdefghijklmnopqrstuvwxyz{|}~°·—–", &count);
    Font f = LoadFontEx(path, 64, cps, count);
    UnloadCodepoints(cps);
    GenTextureMipmaps(&f.texture);
    SetTextureFilter(f.texture, TEXTURE_FILTER_TRILINEAR);
    return f;
}

/* ------------------------------------------------------------- raygui */

static int hexc(Color c) { return ColorToInt(c); }

static void apply_raygui_style(float s)
{
    GuiSetFont(g_fonts[FONT_MEDIUM]);
    GuiSetStyle(DEFAULT, TEXT_SIZE, (int)roundf(18 * s));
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
    /* Checked mark uses the pressed text colour: make it frost. */
    GuiSetStyle(CHECKBOX, TEXT_COLOR_PRESSED, hexc(NORD8));
    GuiSetStyle(CHECKBOX, BASE_COLOR_PRESSED, hexc(NORD8));
}

static void control(const char *idLabel, ControlKind kind, const char *label, bool *value, float w, float h)
{
    if (g_controlCount >= (int)(sizeof(g_controls) / sizeof(g_controls[0]))) return;
    Clay_ElementId id = Clay_GetElementId(str(idLabel));
    CLAY({ .id = id, .layout = { .sizing = { w > 0 ? CLAY_SIZING_FIXED(w) : CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(h) } } }) {}
    g_controls[g_controlCount++] = (Control){ id, kind, label, value };
}

static void draw_controls(float s)
{
    for (int i = 0; i < g_controlCount; i++) {
        Control *c = &g_controls[i];
        Clay_ElementData d = Clay_GetElementData(c->id);
        if (!d.found) continue;
        Rectangle r = { d.boundingBox.x * s, d.boundingBox.y * s, d.boundingBox.width * s, d.boundingBox.height * s };
        if (c->kind == CTRL_CHECKBOX) {
            float box = 20 * s;
            GuiCheckBox((Rectangle){ r.x, r.y + (r.height - box) * 0.5f, box, box }, c->label, c->value);
        } else {
            GuiToggle(r, c->label, c->value);
        }
    }
}

/* ------------------------------------------------------------- renderer */

static void render_commands(Clay_RenderCommandArray cmds, float s)
{
    char tmp[1024];
    for (int i = 0; i < cmds.length; i++) {
        Clay_RenderCommand *cmd = Clay_RenderCommandArray_Get(&cmds, i);
        Clay_BoundingBox b = cmd->boundingBox;
        Rectangle r = { roundf(b.x * s), roundf(b.y * s), roundf(b.width * s), roundf(b.height * s) };
        switch (cmd->commandType) {
        case CLAY_RENDER_COMMAND_TYPE_RECTANGLE: {
            Clay_RectangleRenderData *d = &cmd->renderData.rectangle;
            Color col = { (unsigned char)d->backgroundColor.r, (unsigned char)d->backgroundColor.g,
                          (unsigned char)d->backgroundColor.b, (unsigned char)d->backgroundColor.a };
            float rad = d->cornerRadius.topLeft * s;
            if (rad > 0) DrawRectangleRounded(r, fminf(1.0f, 2 * rad / fminf(r.width, r.height)), 12, col);
            else DrawRectangleRec(r, col);
        } break;
        case CLAY_RENDER_COMMAND_TYPE_BORDER: {
            Clay_BorderRenderData *d = &cmd->renderData.border;
            Color col = { (unsigned char)d->color.r, (unsigned char)d->color.g, (unsigned char)d->color.b, (unsigned char)d->color.a };
            float rad = d->cornerRadius.topLeft * s;
            float thick = fmaxf(1.0f, roundf(d->width.top * s));
            if (rad > 0) DrawRectangleRoundedLinesEx(r, fminf(1.0f, 2 * rad / fminf(r.width, r.height)), 12, thick, col);
            else DrawRectangleLinesEx(r, thick, col);
        } break;
        case CLAY_RENDER_COMMAND_TYPE_TEXT: {
            Clay_TextRenderData *d = &cmd->renderData.text;
            int n = d->stringContents.length < 1023 ? d->stringContents.length : 1023;
            memcpy(tmp, d->stringContents.chars, n);
            tmp[n] = 0;
            Color col = { (unsigned char)d->textColor.r, (unsigned char)d->textColor.g, (unsigned char)d->textColor.b, (unsigned char)d->textColor.a };
            /* Text sits in a box 1.25x the font size tall; centre it. */
            float fs = d->fontSize * s;
            DrawTextEx(g_fonts[d->fontId], tmp, (Vector2){ r.x, roundf(r.y + fs * 0.1f) }, fs, d->letterSpacing * s, col);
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

/* ------------------------------------------------------------- pieces */

#define PANEL_STYLE                                                       \
    .backgroundColor = cc(THEME_PANEL), .cornerRadius = CLAY_CORNER_RADIUS(12), \
    .border = { .color = cc(THEME_PANEL_EDGE), .width = CLAY_BORDER_OUTSIDE(1) }

static void section_title(const char *t)
{
    CLAY_TEXT(str(t), CLAY_TEXT_CONFIG({ .fontId = FONT_BOLD, .fontSize = 13, .letterSpacing = 2, .textColor = cc(NORD9) }));
}

static void divider(void)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1) } }, .backgroundColor = cc(NORD2) }) {}
}

static void stat_chip(const char *label, Clay_String value, Color valueColor)
{
    CLAY({ .layout = { .padding = { 14, 14, 7, 7 }, .childGap = 8, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(8) }) {
        CLAY_TEXT(str(label), text_cfg(FONT_REGULAR, 15, dim(NORD4, 150)));
        CLAY_TEXT(value, text_cfg(FONT_BOLD, 18, valueColor));
    }
}

static void info_row(const char *label, Clay_String value, Color swatch, bool hasSwatch)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
        CLAY_TEXT(str(label), text_cfg(FONT_REGULAR, 16, dim(NORD4, 150)));
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) } } }) {}
        if (hasSwatch) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(12), CLAY_SIZING_FIXED(12) } },
                   .backgroundColor = cc(swatch), .cornerRadius = CLAY_CORNER_RADIUS(3) }) {}
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(8), CLAY_SIZING_FIXED(1) } } }) {}
        }
        CLAY_TEXT(value, text_cfg(FONT_MEDIUM, 16, NORD6));
    }
}

static Clay_String fmt_lat(float v) { return fmt("%.1f° %c", fabsf(v), v >= 0 ? 'N' : 'S'); }
static Clay_String fmt_lon(float v) { return fmt("%.1f° %c", fabsf(v), v >= 0 ? 'E' : 'W'); }

static Clay_String fmt_thousands(int v, const char *suffix)
{
    char raw[32], out[48];
    snprintf(raw, sizeof(raw), "%d", abs(v));
    int len = (int)strlen(raw), o = 0;
    for (int i = 0; i < len; i++) {
        out[o++] = raw[i];
        if ((len - i - 1) % 3 == 0 && i != len - 1) out[o++] = ',';
    }
    out[o] = 0;
    return fmt("%s%s", out, suffix);
}

static void top_bar(App *app)
{
    const World *w = &app->world;
    CLAY({ .id = CLAY_ID("TopBar"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(60) }, .padding = { 22, 14, 0, 0 }, .childGap = 14,
                       .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
           PANEL_STYLE }) {
        CLAY({ .layout = { .childGap = 12, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(26) } },
                   .backgroundColor = cc(NORD8), .cornerRadius = CLAY_CORNER_RADIUS(3) }) {}
            CLAY_TEXT(CLAY_STRING("HEXMARKET"), CLAY_TEXT_CONFIG({ .fontId = FONT_BOLD, .fontSize = 22, .letterSpacing = 4, .textColor = cc(NORD6) }));
            CLAY_TEXT(str(w->name), text_cfg(FONT_REGULAR, 16, dim(NORD4, 140)));
        }
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) } } }) {}

        const char *where = (app->player.tile >= 0 && w->city[app->player.tile] >= 0)
                                ? w->cities[w->city[app->player.tile]].name : "On the road";
        stat_chip("Location", str(where), NORD8);
        stat_chip("Gold", fmt_thousands(app->player.gold, ""), NORD13);
        stat_chip("Day", fmt("%d", app->player.day), NORD6);
        stat_chip("Cargo", fmt("%d / %d", app->player.cargo, app->player.cargoMax), NORD14);
        control("DetailsToggle", CTRL_TOGGLE, "Details", &app->sidePanelOpen, 104, 36);
    }
}

static void side_panel(App *app)
{
    const World *w = &app->world;
    int t = app->globe.selectedTile;

    CLAY({ .id = CLAY_ID("SidePanel"),
           .layout = { .sizing = { CLAY_SIZING_FIXED(380), CLAY_SIZING_FIT(0) }, .padding = CLAY_PADDING_ALL(22), .childGap = 14,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           PANEL_STYLE }) {
        if (t < 0) {
            section_title("NOTHING SELECTED");
            CLAY_TEXT(CLAY_STRING("Click any tile on the globe to inspect it. Cities are marked with dots; realm capitals have a ring."),
                      CLAY_TEXT_CONFIG({ .fontId = FONT_REGULAR, .fontSize = 16, .lineHeight = 24, .textColor = cc(NORD4) }));
        } else {
            int ci = w->city[t];
            int realm = w->realm[t];
            section_title(ci >= 0 ? (w->cities[ci].capital ? "CAPITAL CITY" : "CITY") : "TERRAIN");
            CLAY_TEXT(str(ci >= 0 ? w->cities[ci].name : terrain_name(w->terrain[t])), text_cfg(FONT_BOLD, 30, NORD6));
            if (realm >= 0) {
                CLAY({ .layout = { .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10) } },
                           .backgroundColor = cc(w->realms[realm].color), .cornerRadius = CLAY_CORNER_RADIUS(5) }) {}
                    CLAY_TEXT(str(w->realms[realm].name), text_cfg(FONT_MEDIUM, 17, w->realms[realm].color));
                }
            } else if (!terrain_is_water(w->terrain[t])) {
                CLAY_TEXT(CLAY_STRING("Unclaimed lands"), text_cfg(FONT_MEDIUM, 17, dim(NORD4, 150)));
            } else {
                CLAY_TEXT(CLAY_STRING("Open water"), text_cfg(FONT_MEDIUM, 17, NORD9));
            }
            divider();
            info_row("Terrain", str(terrain_name(w->terrain[t])), terrain_color(w->terrain[t]), true);
            info_row("Latitude", fmt_lat(w->lat[t]), BLANK, false);
            info_row("Longitude", fmt_lon(w->lon[t]), BLANK, false);
            if (terrain_is_water(w->terrain[t]))
                info_row("Depth", fmt_thousands((int)roundf(-w->elevation[t]), " m"), BLANK, false);
            else
                info_row("Elevation", fmt_thousands((int)roundf(w->elevation[t]), " m"), BLANK, false);
            info_row("Rainfall", w->precip[t] >= 0 ? fmt_thousands((int)roundf(w->precip[t]), " mm/yr") : CLAY_STRING("—"), BLANK, false);
            info_row("Tile", fmt("#%d%s", t, w->tiles[t].cornerCount == 5 ? " (pentagon)" : ""), BLANK, false);
            if (ci >= 0) {
                divider();
                CLAY_TEXT(CLAY_STRING("Markets and travel arrive in the next build."),
                          CLAY_TEXT_CONFIG({ .fontId = FONT_REGULAR, .fontSize = 15, .lineHeight = 22, .textColor = cca(NORD4, 130) }));
            }
        }
    }
}

static void map_card(App *app)
{
    CLAY({ .id = CLAY_ID("MapCard"),
           .layout = { .sizing = { CLAY_SIZING_FIXED(300), CLAY_SIZING_FIT(0) }, .padding = { 20, 20, 18, 18 }, .childGap = 8,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           PANEL_STYLE }) {
        section_title("MAP");
        control("CbBorders", CTRL_CHECKBOX, "Realm borders", &app->globe.opts.showBorders, 0, 30);
        control("CbRealm", CTRL_CHECKBOX, "Realm colours", &app->globe.opts.showRealmTint, 0, 30);
        control("CbLabels", CTRL_CHECKBOX, "City names", &app->globe.opts.showLabels, 0, 30);
        control("CbGrid", CTRL_CHECKBOX, "Hex grid", &app->globe.opts.showGrid, 0, 30);
        divider();
        CLAY_TEXT(CLAY_STRING("Drag to rotate · Scroll to zoom\nClick to inspect · F11 fullscreen"),
                  CLAY_TEXT_CONFIG({ .fontId = FONT_REGULAR, .fontSize = 14, .lineHeight = 21, .textColor = cca(NORD4, 130) }));
    }
}

static void log_panel(App *app)
{
    CLAY({ .id = CLAY_ID("LogPanel"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0, 760), CLAY_SIZING_FIT(0) }, .padding = { 20, 14, 14, 14 }, .childGap = 6,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           PANEL_STYLE }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            section_title("LOG");
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) } } }) {}
            control("LogToggle", CTRL_TOGGLE, app->logOpen ? "Hide" : "Show", &app->logOpen, 72, 28);
        }
        int shown = app->logOpen ? 5 : 1;
        for (int i = 0; i < shown && i < app->log.count && i < LOG_LINES; i++) {
            int idx = (app->log.count - 1 - i) % LOG_LINES;
            Color col = (i == 0) ? NORD6 : dim(NORD4, (unsigned char)(200 - i * 30));
            CLAY_TEXT(str(app->log.lines[idx]), text_cfg(FONT_REGULAR, 16, col));
        }
    }
}

static void tooltip(App *app)
{
    const World *w = &app->world;
    int t = app->globe.hoverTile;
    if (t < 0 || app->globe.dragging) return;
    Vector2 m = GetMousePosition();
    float s = app->uiScale;
    int ci = w->city[t];
    CLAY({ .id = CLAY_ID("Tooltip"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .offset = { m.x / s + 18, m.y / s + 20 }, .zIndex = 10,
                         .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH },
           .layout = { .padding = { 12, 12, 8, 8 }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = cc(THEME_PANEL_RAISED), .cornerRadius = CLAY_CORNER_RADIUS(8),
           .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10) } },
               .backgroundColor = cc(terrain_color(w->terrain[t])), .cornerRadius = CLAY_CORNER_RADIUS(2) }) {}
        if (ci >= 0) CLAY_TEXT(str(w->cities[ci].name), text_cfg(FONT_BOLD, 16, NORD6));
        CLAY_TEXT(str(terrain_name(w->terrain[t])), text_cfg(FONT_REGULAR, 15, ci >= 0 ? dim(NORD4, 170) : NORD6));
    }
}

/* ------------------------------------------------------------- public */

void ui_init(App *app)
{
    g_fonts[FONT_REGULAR] = load_font("NotoSans-Regular.ttf");
    g_fonts[FONT_MEDIUM]  = load_font("NotoSans-Medium.ttf");
    g_fonts[FONT_BOLD]    = load_font("NotoSans-Bold.ttf");
    app->fontRegular = g_fonts[FONT_REGULAR];
    app->fontMedium = g_fonts[FONT_MEDIUM];
    app->fontBold = g_fonts[FONT_BOLD];

    uint32_t mem = Clay_MinMemorySize();
    g_clayMemory = malloc(mem);
    Clay_Arena arena = Clay_CreateArenaWithCapacityAndMemory(mem, g_clayMemory);
    Clay_Initialize(arena, (Clay_Dimensions){ UI_REF_WIDTH, UI_REF_HEIGHT }, (Clay_ErrorHandler){ clay_error, NULL });
    Clay_SetMeasureTextFunction(measure_text, NULL);
}

void ui_shutdown(void)
{
    for (int i = 0; i < FONT_COUNT; i++) UnloadFont(g_fonts[i]);
    free(g_clayMemory);
}

bool ui_begin_frame(App *app)
{
    float s = app->uiScale;
    Vector2 m = GetMousePosition();
    Clay_SetLayoutDimensions((Clay_Dimensions){ GetScreenWidth() / s, GetScreenHeight() / s });
    Clay_SetPointerState((Clay_Vector2){ m.x / s, m.y / s }, IsMouseButtonDown(MOUSE_BUTTON_LEFT));

    static const char *panels[] = { "TopBar", "SidePanel", "MapCard", "LogPanel" };
    for (int i = 0; i < 4; i++)
        if (Clay_PointerOver(Clay_GetElementId(str(panels[i])))) return true;
    return false;
}

void ui_draw(App *app)
{
    float s = app->uiScale;
    g_strUsed = 0;
    g_controlCount = 0;
    apply_raygui_style(s);

    Clay_BeginLayout();
    CLAY({ .id = CLAY_ID("Root"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(18), .childGap = 14,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        top_bar(app);
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } } }) {}
            if (app->sidePanelOpen) side_panel(app);
        }
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 14,
                           .childAlignment = { .y = CLAY_ALIGN_Y_BOTTOM } } }) {
            map_card(app);
            log_panel(app);
        }
    }
    tooltip(app);
    Clay_RenderCommandArray cmds = Clay_EndLayout();

    render_commands(cmds, s);
    draw_controls(s);
}
