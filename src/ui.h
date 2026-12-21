/* ui.h - Clay lays out and draws the panels; raygui supplies the controls,
 * placed inside rectangles Clay computes. Layout happens in 1920x1080
 * "design units" and is scaled to the window when drawn. */
#ifndef UI_H
#define UI_H

#include <stdbool.h>
#include "app.h"

extern float ui_textScale;  /* UI text size multiplier (Options) */

void ui_init(App *app);
void ui_shutdown(void);

/* Feed this frame's pointer to Clay. Returns true when the pointer is over a
 * panel (based on the previous frame's layout), so the globe should ignore it. */
bool ui_begin_frame(App *app);

/* Startup intro at time t (seconds). Returns true once it has finished.
 * ui_splash_skip gives the start time of the scene after the one at t. */
bool ui_splash(App *app, float t);
float ui_splash_skip(float t);

/* Build this frame's layout and draw it (panels, text, then raygui controls). */
void ui_draw(App *app);
/* Plays the named cutscene from assets/scenes over the game. False when
 * there is no such scene. */
bool cutscene_play(App *app, const char *name);
/* Screenshot helper: hold a market tile as if dragged (spot is a TradeSpot). */
void ui_market_fake_drag(App *app, int spot, int good);
/* For screenshots: move goods as a click would (HEXMARKET_MOVE). */
void ui_market_fake_move(App *app, int from, int good, int to, int count);
/* Presses Offer in the open market (the button, and screenshots). */
void ui_market_offer(App *app);
/* Screenshot helper: hold an expression (looks.h Expression) on the current trader. */
void ui_market_fake_react(App *app, int expression);

#endif
