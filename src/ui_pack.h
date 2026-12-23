/* ui_pack.h - the pack's grid on screen (ui_pack.c). */
#ifndef UI_PACK_H
#define UI_PACK_H

#include "app.h"
#include "ui_internal.h"

void ui_pack_layout(App *app);                      /* the Pack window */
void ui_pack_grid(App *app, float maxW, float maxH);    /* room for the grids inside another window */
void ui_pack_overlay(App *app);                     /* draws and drags what's in them, after Clay */

#endif
