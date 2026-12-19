/* Merchant Dude Tycoon: the 3D house you live in and trade from.
 * Built only with -DHEXMARKET_HOME3D=ON; everything lives in src/home3d/. */
#pragma once
#include <stdbool.h>

struct App;

/* Builds the house (once) and switches to SCREEN_HOME. */
void home_enter(struct App *app);
/* One frame: input, update and drawing. Esc goes back to the title. */
void home_frame(struct App *app, float dt);
void home_shutdown(void);
