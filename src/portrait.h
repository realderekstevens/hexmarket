/* portrait.h - trader portraits as pixel art, drawn in code from their parts
 * (looks.h).
 *
 * The portrait is a PORTRAIT_W x PORTRAIT_H pixel canvas, about the pixel
 * density of the goods icons when shown at the usual size, and is drawn the
 * way those icons are: flat shapes with a dark outline, a highlight on the
 * top-left edge and a shadow on the bottom-right. A trader's figure is built
 * once into a back layer (body, clothes, head) and a front layer (hair and
 * headwear); the face is drawn between them each frame from the expression. */
#ifndef PORTRAIT_H_INCLUDED
#define PORTRAIT_H_INCLUDED

#include "ui_internal.h"
#include "looks.h"

struct World;

#define PORTRAIT_W 140
#define PORTRAIT_H 100
#define PORTRAIT_THUMB 44   /* head-and-shoulders crop for the stalls */

void portrait_init(void);       /* after the window exists */
void portrait_shutdown(void);

/* The colours a trader's portrait is painted in, for anything else that
 * draws them (the 3D figures in figure3d.c). */
typedef struct PortraitColors {
    Color skin, hair, cloth, hat, realm;
    Color gold, linen, steel;
} PortraitColors;
PortraitColors portrait_colors(const Npc *n);

/* The big portrait: backdrop, figure and face with `e`. react is the time in
 * seconds since the last reaction (a hop or a head shake plays in the first
 * third of a second), or a negative number for none. Valid until the next
 * call. Draw it scaled by a whole number to keep the pixels square. */
const UiImage *portrait_frame(const struct World *w, int npcIndex, Expression e, float react);
/* A small head-and-shoulders picture with a neutral face, for the stalls. */
const UiImage *portrait_thumb(const struct World *w, int npcIndex);

#endif
