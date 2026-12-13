/* figure3d.h - low-poly 3D traders, built in code from the same parts and
 * colours as their portraits (looks.h, portrait.c).
 *
 * A figure is a handful of meshes in metres, feet at the origin, facing +Z:
 * body, head (with hair and headwear), two arms and, for short tunics, two
 * legs. Every face has its own vertices, so its normal is flat and the
 * figure looks faceted; robes and limbs are six-sided prisms. The meshes are
 * lit by a small shader with one sun and a sky/ground ambient, so a figure
 * turning in place shades correctly.
 *
 * Art override: if assets/traders/<profession>.glb exists (merchant.glb,
 * priest.glb, ...), that model is drawn instead, scaled to the figure's
 * height and playing its first animation. */
#ifndef FIGURE3D_H
#define FIGURE3D_H

#include <stdbool.h>
#include <stdint.h>
#include "raylib.h"

struct World;

enum { FIG_BODY, FIG_HEAD, FIG_ARM_L, FIG_ARM_R, FIG_LEG_L, FIG_LEG_R, FIG_PARTS };

typedef struct Figure3D {
    Mesh part[FIG_PARTS];
    bool used[FIG_PARTS];
    Vector3 pivot[FIG_PARTS];   /* each part turns about this point */
    int triangles;
    int profession;
    uint32_t seed;
    float height;               /* top of the headwear, in metres */
    int art;                    /* index of a loaded .glb override, or -1 */
} Figure3D;

/* How a figure stands this frame. */
typedef struct FigurePose {
    float time;     /* seconds, drives breathing and the walk cycle */
    float walk;     /* 0 standing .. 1 walking */
    float headYaw;  /* radians, + turns to the figure's left */
    float nod;      /* radians, + looks down */
} FigurePose;

void figure3d_init(void);       /* after the window exists */
void figure3d_shutdown(void);

Figure3D figure3d_build(const struct World *w, int npcIndex);
void figure3d_free(Figure3D *f);
/* Draw inside BeginMode3D. `world` places the figure's feet. */
void figure3d_draw(const Figure3D *f, Matrix world, FigurePose pose);
/* Direction the sunlight comes from, in world space (normalised here). */
void figure3d_set_sun(Vector3 toSun);

/* HEXMARKET_FIGURE=<first npc>: a turntable of traders for tuning the look.
 * Left/Right pages through the traders, Escape quits. With shotPath set it
 * saves a screenshot after `frames` frames and returns. */
void figure3d_viewer(const struct World *w, int first, Font label, const char *shotPath, int frames);

#endif
