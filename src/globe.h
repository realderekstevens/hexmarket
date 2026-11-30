/* globe.h - renders a World as a lit 3D hex globe and handles camera input. */
#ifndef GLOBE_H
#define GLOBE_H

#include <stdbool.h>
#include "raylib.h"
#include "world.h"

typedef struct GlobeOptions {
    bool showBorders;
    bool showLabels;
    bool showRealmTint;
    bool showGrid;
} GlobeOptions;

typedef struct Globe {
    Model model;
    Shader shader;
    int locLightDir, locCamPos;
    Camera3D camera;

    /* Orbit state: the camera circles the origin. */
    float yaw, pitch, distance, targetDistance;
    float yawVel, pitchVel;
    bool dragging;
    Vector2 lastMouse;
    float dragTravel;       /* pixels moved since press; small = a click */

    int hoverTile;          /* -1 when the pointer is off the globe */
    int selectedTile;       /* -1 when nothing selected */
    bool selectionChanged;  /* set for one frame after a click selects */

    GlobeOptions opts;
    GlobeOptions builtWith; /* options the mesh colours were built with */

    Vector2 *stars; float *starSize; int starCount;
} Globe;

void globe_init(Globe *g, const World *w);
void globe_unload(Globe *g);

/* pointerBlocked: the UI owns the mouse this frame. */
void globe_update(Globe *g, const World *w, bool pointerBlocked, float dt);

void globe_draw_background(Globe *g, const World *w);
void globe_draw(Globe *g, const World *w);
/* 2D overlay: city markers and labels. uiScale = window / 1920x1080. */
void globe_draw_labels(Globe *g, const World *w, Font font, Font fontBold, float uiScale);

/* Point the camera at a lat/lon (degrees). */
void globe_look_at(Globe *g, float lat, float lon);

#endif
