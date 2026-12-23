/* ui_internal.h - helpers shared by the UI modules (ui.c, ui_market.c). */
#ifndef UI_INTERNAL_H
#define UI_INTERNAL_H

#include <stdbool.h>
#include "raylib.h"
#include "clay.h"
#include "theme.h"
#include "app.h"

enum { FONT_REGULAR, FONT_MEDIUM, FONT_BOLD, FONT_COUNT };

/* All UI text is drawn this much larger than the sizes written in the layout
 * code; one knob for readability. Fixed line heights are written pre-scaled. */
extern float ui_textScale;  /* set from Options: 1.0, 1.18 or 1.3 */
#define UI_TEXT_SCALE ui_textScale
extern Font ui_fonts[FONT_COUNT];

typedef enum { CTRL_CHECKBOX, CTRL_TOGGLE, CTRL_BUTTON } ControlKind;

/* Colours and strings. Formatted strings live until the end of the frame. */
static inline Clay_Color cc(Color c) { return (Clay_Color){ c.r, c.g, c.b, c.a }; }
static inline Clay_Color cca(Color c, unsigned char a) { return (Clay_Color){ c.r, c.g, c.b, a }; }
static inline Color dim(Color c, unsigned char a) { c.a = a; return c; }
Clay_String ui_fmt(const char *f, ...);
Clay_String ui_str(const char *s);
Clay_String ui_thousands(int v, const char *suffix);
Clay_TextElementConfig *ui_text(int font, int size, Color col);      /* single line */
Clay_TextElementConfig *ui_text_wrap(int font, int size, Color col); /* wraps at words */

/* Building blocks. */
void ui_section_title(const char *t);
void ui_divider(void);
void ui_spacer(void);

/* A raygui control drawn inside a Clay box. For buttons, *value becomes true
 * on the frame it is clicked. disabled greys it out. */
void ui_control(const char *id, int index, ControlKind kind, const char *label, bool *value, float w, float h, bool disabled);

/* Mouse helpers for Clay elements (use the previous frame's layout). */
bool ui_clicked(Clay_ElementId id);         /* left button pressed over it */
bool ui_right_clicked(Clay_ElementId id);
bool ui_hovered(Clay_ElementId id);

#define PANEL_STYLE                                                                    \
    .backgroundColor = cc(THEME_PANEL), .cornerRadius = CLAY_CORNER_RADIUS(12),        \
    .border = { .color = cc(THEME_PANEL_EDGE), .width = CLAY_BORDER_OUTSIDE(1) }

/* An image for Clay's image elements: a texture and the part of it to draw
 * (one atlas cell, or the whole texture). Pass its address as
 * .image.imageData; it must stay alive until the frame is drawn. A non-zero
 * backgroundColor on the element tints the image. */
typedef struct UiImage { Texture2D tex; Rectangle src; } UiImage;
UiImage ui_image(Texture2D tex);
/* Loads assets/<file> next to the binary, else from the source tree. The
 * texture has id 0 when the file doesn't exist. */
Texture2D ui_load_texture(const char *file);

/* Draw Clay's render commands scaled to the window; set raygui's Nord style. */
void ui_render_commands(Clay_RenderCommandArray cmds, float s);
void ui_apply_raygui_style(float s);

/* ui_market.c */
void cutscene_layout(App *app);   /* ui_scene.c: the stage and its text box */
void ui_market_layout(App *app);
const UiImage *trader_thumb3d(const App *app, int npcIndex);   /* a 3D face for a stall or the town screen */
bool ui_market_blocks_pointer(App *app);
void ui_market_overlay(App *app);   /* the dragged tile, after Clay draws */

#endif
