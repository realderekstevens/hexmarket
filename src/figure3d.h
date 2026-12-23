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
#include "looks.h"

struct World;
struct Npc;

enum { FIG_BODY, FIG_HEAD, FIG_ARM_L, FIG_ARM_R, FIG_LEG_L, FIG_LEG_R, FIG_PARTS };

typedef enum MouthShape { MOUTH_FLAT, MOUTH_SMILE, MOUTH_GRIN, MOUTH_FROWN, MOUTH_TIGHT, MOUTH_OPEN, MOUTH_COUNT } MouthShape;

/* The moving parts of a face, in metres and radians. All zero is a calm,
 * open-eyed face with a flat mouth. */
typedef struct FaceShape {
    float browL, browR;     /* raise each brow (the figure's left is +x) */
    float browTilt;         /* + lifts the inner ends (worry), - drops them (anger) */
    float lid;              /* upper lids closed 0..1 */
    float lookX, lookY;     /* pupils off centre */
    float mouthX, mouthTilt;/* mouth pushed to one side and tilted */
    int mouth;              /* MouthShape */
} FaceShape;

typedef struct Figure3D {
    Mesh part[FIG_PARTS];
    bool used[FIG_PARTS];
    Vector3 pivot[FIG_PARTS];   /* each part turns about this point */
    int triangles;
    int profession;
    uint32_t seed;
    float height;               /* top of the headwear, in metres */
    int art;                    /* index of a loaded .glb override, or -1 */
    /* Face pieces drawn over the head, moved by FaceShape. */
    Mesh brow, lid, pupil, mouth[MOUTH_COUNT];
    bool hasFace;
} Figure3D;

/* How a figure stands this frame. */
typedef struct FigurePose {
    float time;     /* seconds, drives breathing and the walk cycle */
    float walk;     /* 0 standing .. 1 walking */
    float headYaw;  /* radians, + turns to the figure's left */
    float nod;      /* radians, + looks down */
    FaceShape face; /* blinks are added from `time` */
} FigurePose;

/* The face for an expression (looks.h). */
FaceShape figure3d_face(Expression e);
const char *figure3d_expression_name(Expression e);

void figure3d_init(void);       /* after the window exists */
void figure3d_shutdown(void);

Figure3D figure3d_build(const struct World *w, int npcIndex);
/* The same from any Npc's looks (seed, profession, look): the player's own figure. */
Figure3D figure3d_build_npc(const struct Npc *n);
void figure3d_free(Figure3D *f);
/* Draw inside BeginMode3D. `world` places the figure's feet. */
void figure3d_draw(const Figure3D *f, Matrix world, FigurePose pose);
/* Direction the sunlight comes from, in world space (normalised here). */
void figure3d_set_sun(Vector3 toSun);

/* A still head-and-shoulders thumbnail of trader npcIndex, size x size
 * pixels on a plaster ground; rendered once and cached (a few dozen). Like
 * figure3d_portrait, the texture is upside down. */
Texture2D figure3d_thumb(const struct World *w, int npcIndex, int size);

/* For other stages (cutscenes): fade what is drawn next (1 = solid; below
 * that the figure dissolves in a dither), the portrait's half-timbered wall
 * (metres, at z = -1.3, about 9 m wide), and drawing a mesh with the figure
 * shader. */
void figure3d_set_alpha(float a);
Mesh figure3d_backdrop(Color realm, Color linen);
void figure3d_draw_mesh(Mesh m, Matrix world);

/* The intro's last shot, drawn over the whole window: your trader and
 * a packhorse walking a road across hexes, t seconds in, faded by alpha. */
void figure3d_intro(const struct World *w, float t, float alpha);

/* Pack animals: walking legs, saddle cloth and bags. Metres, feet at the
 * origin, facing +Z, about 2 m long. */
typedef enum AnimalKind { ANIMAL_HORSE, ANIMAL_CAMEL,
    VEHICLE_BIKE, VEHICLE_SIDECAR, VEHICLE_BAJA, VEHICLE_PICKUP, VEHICLE_BOX_TRUCK, VEHICLE_SEMI    /* in fleet.h's order; their legs are axles */
} AnimalKind;
typedef struct Animal3D {
    Mesh body, leg[4];
    Vector3 legPivot[4];
    bool used;
    int wheels;             /* axles, for something that rolls */
    bool cab;               /* you sit inside */
    float size, length, nose;   /* drawn at this size (0 = life); how long it is then, and how far its nose is out */
    int triangles;
    uint32_t seed;
} Animal3D;
Animal3D figure3d_build_animal(AnimalKind kind, uint32_t seed);
void figure3d_free_animal(Animal3D *a);
void figure3d_draw_animal(const Animal3D *a, Matrix world, float time, float walk);

/* The trader waist-up in a three-quarter view, for the market's portrait
 * slot: rendered each call into a texture of pxW x pxH (drawn at twice that
 * and filtered down, since render textures get no MSAA), on a clear
 * background. The texture is upside down, as render textures are: draw it
 * with a negative source height. `e` sets the head's pose; `react` is the
 * seconds since the last reaction (a nod or a head shake plays), or < 0. */
Texture2D figure3d_portrait(const struct World *w, int npcIndex, int pxW, int pxH, Expression e, float react, float time);

/* HEXMARKET_FIGURE=<first npc>: a turntable of traders for tuning the look.
 * Left/Right pages through the traders, Escape quits. With shotPath set it
 * saves a screenshot after `frames` frames and returns. */
void figure3d_viewer(const struct World *w, int first, Font label, const char *shotPath, int frames);

#endif
