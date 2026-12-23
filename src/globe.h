/* globe.h - renders a World as a lit 3D hex globe and handles camera input. */
#ifndef GLOBE_H
#define GLOBE_H

#include <stdbool.h>
#include "raylib.h"
#include "world.h"

#define MAX_STREAM_LEVEL 16

typedef struct GlobeOptions {
    bool showBorders;
    bool showLabels;
    bool showRealmTint;
    bool showGrid;
    bool showTrade;     /* the busiest trade routes between towns (shipping.h) */
} GlobeOptions;

/* A named place drawn as a labelled dot (regional maps). Major places are
 * always labelled; towns appear as you zoom in. */
typedef enum PlaceKind { PLACE_TOWN, PLACE_MAJOR, PLACE_KONTOR, PLACE_CRATER } PlaceKind;
typedef struct Place { const char *name; float lat, lon; PlaceKind kind; } Place;

/* A regional map: the camera stays over a lat/lon box and tilts a little. */
typedef struct MapRegion {
    const char *name;
    const char *about;              /* shown when nothing is selected */
    const char *majorLabel;         /* legend: gold dots */
    const char *kontorLabel;        /* legend: blue dots, NULL if none */
    float lat0, lat1, lon0, lon1;   /* focus box, degrees */
    float centerLat, centerLon;     /* where the camera starts */
    const Place *places;
    int placeCount;
    /* Island maps: store only the land keep() accepts plus seaRing tiles of
     * sea around it, floating in black (NULL = the whole box, on the globe). */
    bool (*keep)(float lat, float lon);
    int seaRing;
    float zoom;                     /* >1 starts this many times closer (bigger hexes on screen); 0 = 1 */
    float startDistK;               /* opening distance in globe radii; 0 = from zoom */
    bool cutLand;                   /* cut the land at keep()'s line (states), not whole landmasses (islands) */
    bool placesInPlay;              /* its places are landmarks, named during play as well as when exploring */
} MapRegion;

typedef struct GlobeChunk {
    Mesh mesh;              /* a compact patch of tiles, GPU only */
    Vector3 dir;            /* centre of the patch on the unit sphere */
    float angle;            /* angular radius of the patch, radians */
} GlobeChunk;

typedef struct Globe {
    GlobeChunk *chunks;
    int chunkCount;
    Material material;
    Shader shader;
    int locLightDir, locCamPos, locGrid;
    float minDistK;         /* closest zoom, in globe radii (depends on tile size) */
    int chunksDrawn, trianglesDrawn;   /* last frame, for the stats readout */
    int lastPick;           /* picking walks from here */

    /* Huge (implicit) maps: streamed blocks, and tiles named by GeoCell. */
    struct StreamState *stream;
    int streamLevel, streamPending, streamCached;
    GeoCell hoverCell, selectedCell;    /* valid when hoverTile / selectedTile >= 0 */
    Camera3D camera;

    /* Orbit state: the camera circles the origin. */
    float yaw, pitch, distance, targetDistance;
    float yawVel, pitchVel;
    bool dragging;
    Vector2 lastMouse;
    float dragTravel;       /* pixels moved since press; small = a click */

    int hoverTile;          /* -1 when the pointer is off the globe */
    bool cursorHeld;        /* screenshots: the mouse is held at a position, count it on screen */
#define GLOBE_MAX_CITY_HITS 64
    Rectangle siteHit[640];  /* and of each scavenging site's marker */
    Rectangle cityHit[GLOBE_MAX_CITY_HITS];  /* screen area of each town's dot and name, last frame (0 = not shown) */
    int selectedTile;       /* -1 when nothing selected */
    bool selectionChanged;  /* set for one frame after a click selects */

    GlobeOptions opts;
    GlobeOptions builtWith; /* options the mesh colours were built with */

    /* Regional view: the look-at point stays inside the region's box, zoom is
     * capped, and the camera leans back by tilt (radians) to show the curve. */
    const MapRegion *region;
    float tilt;
    float shiftX;           /* slide the view sideways (fraction of the distance); >0 moves the globe right */

    Vector2 *stars; float *starSize; int starCount;
} Globe;

void globe_init(Globe *g, const World *w);
/* How far a tile stands out from the sphere (1 = on it): relief on island maps. */
float globe_tile_lift(const World *w, int tile);
void globe_unload(Globe *g);

/* pointerBlocked: the UI owns the mouse this frame. */
void globe_update(Globe *g, const World *w, bool pointerBlocked, float dt);

void globe_draw_background(Globe *g, const World *w);
void globe_draw(Globe *g, const World *w);
/* 2D overlay: city markers and labels. uiScale = window / 1920x1080. */
void globe_draw_labels(Globe *g, const World *w, Font font, Font fontBold, float uiScale);

/* Scavenging sites: state[i] 0 = not seen yet (not drawn), 1 = worth a
 * search, 2 = picked clean. Names show when you're close. */
void globe_draw_sites(Globe *g, const World *w, const unsigned char *state, Font font, float uiScale);
/* Dotted route from tiles[startIndex] onward (2D overlay). */
void globe_draw_route(Globe *g, const World *w, const int *tiles, int count, int startIndex, Vector3 from, float uiScale, Color c);
/* The player's caravan marker at a point on the globe. */
void globe_draw_caravan(Globe *g, const World *w, Vector3 pos, float uiScale);
/* The player on the map as a 3D trader with pack animals behind, standing
 * on the surface at pos and facing `heading` (any vector; along the route
 * when travelling, else toward the camera when it is near zero). When the
 * figure would be too small to see, the diamond marker is drawn instead. */
struct Figure3D;
struct Animal3D;
void globe_draw_traveller(Globe *g, const World *w, const struct Figure3D *fig, const struct Animal3D *pack, int packCount,   /* a bike first in the pack is ridden, or pushed */
                          Vector3 pos, Vector3 heading, bool walking, bool pushing, float time, float uiScale);
/* Ease the camera towards looking down at dir. */
/* Select a stored tile from code (also sets the grid cell on grid maps). */
void globe_select_tile(Globe *g, const World *w, int tile);
void globe_follow(Globe *g, Vector3 dir, float dt);
/* A ship you own at pos: in port (slot = its place in the row beside the
 * town) or under sail (slot -1, centred). */
void globe_draw_ship(Globe *g, const World *w, Vector3 pos, int slot, bool cog, float uiScale);

/* Point the camera at a lat/lon (degrees). */
void globe_look_at(Globe *g, float lat, float lon);

/* Enter a regional view (NULL returns to the free orbiting globe). */
void globe_set_region(Globe *g, const World *w, const MapRegion *r);
/* Rivers as smooth screen-space ribbons (needs hydro data). */
void globe_draw_rivers(Globe *g, const World *w, float uiScale);
/* The world's roads, as dashed lines (under the rivers' bridges, over the land). */
void globe_draw_roads(Globe *g, const World *w, float uiScale);
/* The busiest trade routes between towns lately, with goods moving along
 * them (opts.showTrade; worlds with shipping). */
void globe_draw_trade(Globe *g, const World *w, float uiScale, float time);
/* Region outline and place labels (2D/3D overlay). */
/* places: draw the region's own place markers (explore mode; in play the world's towns label themselves). */
void globe_draw_region(Globe *g, const World *w, Font font, Font fontBold, float uiScale, bool places);

#endif
