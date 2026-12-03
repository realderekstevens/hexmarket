/* portrait.h - drawing trader portraits from their parts (looks.h).
 *
 * The art is placeholder: flat shapes in raylib, drawn at PORTRAIT_W x
 * PORTRAIT_H. Each part is its own small function, so real PNG parts can
 * replace them one at a time. A trader's figure (everything but the face) is
 * composed once into a cached render texture; the face is drawn fresh each
 * frame from the expression. */
#ifndef PORTRAIT_H_INCLUDED
#define PORTRAIT_H_INCLUDED

#include "ui_internal.h"
#include "looks.h"

struct World;

#define PORTRAIT_W 840
#define PORTRAIT_H 600

void portrait_init(void);       /* after the window exists */
void portrait_shutdown(void);

/* The big portrait: backdrop, figure and face with `e`. react is the time in
 * seconds since the last reaction (a short bounce or head shake plays in the
 * first 0.3 s), or a negative number for none. Valid until the next call. */
const UiImage *portrait_frame(const struct World *w, int npcIndex, Expression e, float react);
/* A small head-and-shoulders picture with a neutral face, for the stalls. */
const UiImage *portrait_thumb(const struct World *w, int npcIndex);

#endif
