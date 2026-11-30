/* theme.h - Nord palette (https://www.nordtheme.com) and derived UI colours. */
#ifndef THEME_H
#define THEME_H

#include "raylib.h"

/* Polar Night */
#define NORD0  (Color){  46,  52,  64, 255 }
#define NORD1  (Color){  59,  66,  82, 255 }
#define NORD2  (Color){  67,  76,  94, 255 }
#define NORD3  (Color){  76,  86, 106, 255 }
/* Snow Storm */
#define NORD4  (Color){ 216, 222, 233, 255 }
#define NORD5  (Color){ 229, 233, 240, 255 }
#define NORD6  (Color){ 236, 239, 244, 255 }
/* Frost */
#define NORD7  (Color){ 143, 188, 187, 255 }
#define NORD8  (Color){ 136, 192, 208, 255 }
#define NORD9  (Color){ 129, 161, 193, 255 }
#define NORD10 (Color){  94, 129, 172, 255 }
/* Aurora */
#define NORD11 (Color){ 191,  97, 106, 255 } /* red    */
#define NORD12 (Color){ 208, 135, 112, 255 } /* orange */
#define NORD13 (Color){ 235, 203, 139, 255 } /* yellow */
#define NORD14 (Color){ 163, 190, 140, 255 } /* green  */
#define NORD15 (Color){ 180, 142, 173, 255 } /* purple */

/* Space behind the globe: a touch darker than nord0. */
#define THEME_SPACE (Color){ 29, 33, 41, 255 }

/* Panel fill: nord0 at ~88% so the globe glows through faintly. */
#define THEME_PANEL       (Color){ 46, 52, 64, 225 }
#define THEME_PANEL_RAISED (Color){ 59, 66, 82, 235 }
#define THEME_PANEL_EDGE  (Color){ 76, 86, 106, 255 }

/* Reference resolution the UI is designed at; it scales from here. */
#define UI_REF_WIDTH  1920.0f
#define UI_REF_HEIGHT 1080.0f

#endif
