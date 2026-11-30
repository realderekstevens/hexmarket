/* globe.c - hex globe mesh, lighting shader, orbit camera, picking, overlays. */
#include "globe.h"
#include "theme.h"
#include "raymath.h"
#include "rlgl.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define TINT_AMOUNT  0.38f
#define MAX_DIST_K   4.20f   /* furthest camera distance, in globe radii */

/* Vertex colour alpha carries "distance to the tile's edge": 0 at the tile
 * centre, 1 on its outline. The fragment shader darkens a thin band near 1
 * to draw the hex grid, sized in screen pixels and faded out when tiles get
 * too small to show it, so the grid costs no extra geometry. Normals come
 * from the position, since the globe is a sphere at the origin. */
static const char *GLOBE_VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec4 vertexColor;\n"
    "uniform mat4 mvp;\n"
    "out vec4 fragColor; out vec3 fragPos;\n"
    "void main() {\n"
    "  fragColor = vertexColor;\n"
    "  fragPos = vertexPosition;\n"
    "  gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "}\n";

static const char *GLOBE_FS =
    "#version 330\n"
    "in vec4 fragColor; in vec3 fragPos;\n"
    "uniform vec3 lightDir; uniform vec3 camPos; uniform float gridStrength;\n"
    "out vec4 finalColor;\n"
    "void main() {\n"
    "  vec3 n = normalize(fragPos);\n"
    "  float diff = max(dot(n, normalize(lightDir)), 0.0);\n"
    "  vec3 v = normalize(camPos - fragPos);\n"
    "  float rim = pow(1.0 - max(dot(n, v), 0.0), 2.5);\n"
    "  vec3 c = fragColor.rgb * (0.52 + 0.60 * diff);\n"
    "  float e = fragColor.a;\n"
    "  float px = max(fwidth(e), 1e-5);\n"                    /* edge units per pixel */
    "  float band = max(0.11, 1.3 * px);\n"                   /* at least ~1.3 px wide */
    "  float line = smoothstep(1.0 - band - px, 1.0 - band, e);\n"
    "  float fade = clamp((1.0 / px - 4.0) / 6.0, 0.0, 1.0);\n" /* hide below ~4 px */
    "  c *= 1.0 - 0.24 * line * fade * gridStrength;\n"
    "  c = mix(c, vec3(0.533, 0.753, 0.816), rim * 0.45);\n"   /* nord8 atmosphere */
    "  finalColor = vec4(c, 1.0);\n"
    "}\n";

/* ------------------------------------------------------------------ mesh */

#define CHUNK_MAX_VERTS 65535               /* 16-bit indices */
#define CHUNK_TARGET_TILES 8000

static Color mix_color(Color a, Color b, float t)
{
    return (Color){ (unsigned char)(a.r + (b.r - a.r) * t), (unsigned char)(a.g + (b.g - a.g) * t),
                    (unsigned char)(a.b + (b.b - a.b) * t), 255 };
}

static Color tile_color(const World *w, int i, const GlobeOptions *o)
{
    Color c = terrain_color(w->terrain[i]);
    if (o->showRealmTint && w->realm[i] >= 0) c = mix_color(c, w->realms[w->realm[i]].color, TINT_AMOUNT);
    /* A whisper of per-tile variation so large areas read as a mosaic. */
    uint32_t h = (uint32_t)i * 2654435761u;
    h ^= h >> 15;
    float k = 0.965f + 0.07f * ((h & 1023) / 1023.0f);
    return (Color){ (unsigned char)fminf(255, c.r * k), (unsigned char)fminf(255, c.g * k), (unsigned char)fminf(255, c.b * k), 255 };
}

/* raylib decides "indexed or not" by whether mesh.indices is non-NULL, even
 * when drawing from the GPU buffer. GPU-only meshes point here instead. */
static unsigned short g_gpuOnlyIndices[1];

static void free_chunks(Globe *g)
{
    for (int i = 0; i < g->chunkCount; i++) {
        g->chunks[i].mesh.indices = NULL;   /* not ours to free */
        UnloadMesh(g->chunks[i].mesh);
    }
    free(g->chunks);
    g->chunks = NULL;
    g->chunkCount = 0;
}

/* Upload tiles order[from..to) as one mesh; CPU copies are dropped after. */
static GlobeChunk build_chunk(const World *w, const GlobeOptions *o, const int *order, int from, int to)
{
    GlobeChunk ch = { 0 };
    int tiles = to - from, maxV = tiles * (MAX_TILE_CORNERS + 1), maxI = tiles * MAX_TILE_CORNERS * 3;
    Mesh *m = &ch.mesh;
    m->vertices = MemAlloc(sizeof(float) * 3 * maxV);
    m->colors = MemAlloc(4 * maxV);
    m->indices = MemAlloc(sizeof(unsigned short) * maxI);
    int v = 0, ix = 0;
    Vector3 sum = { 0 };
    for (int k = from; k < to; k++) {
        int i = order[k];
        const Tile *t = &w->tiles[i];
        Color c = tile_color(w, i, o);
        int base = v;
        Vector3 pts[MAX_TILE_CORNERS + 1];
        pts[0] = t->center;
        for (int j = 0; j < t->cornerCount; j++) pts[j + 1] = t->corners[j];
        for (int j = 0; j <= t->cornerCount; j++) {
            m->vertices[v * 3 + 0] = pts[j].x; m->vertices[v * 3 + 1] = pts[j].y; m->vertices[v * 3 + 2] = pts[j].z;
            m->colors[v * 4 + 0] = c.r; m->colors[v * 4 + 1] = c.g; m->colors[v * 4 + 2] = c.b;
            m->colors[v * 4 + 3] = j == 0 ? 0 : 255;
            v++;
        }
        /* Fan from the centre, wound counter-clockwise seen from outside. */
        Vector3 nrm = Vector3CrossProduct(Vector3Subtract(pts[1], pts[0]), Vector3Subtract(pts[2], pts[0]));
        bool flip = Vector3DotProduct(nrm, pts[0]) < 0;
        for (int j = 0; j < t->cornerCount; j++) {
            int a = base + 1 + j, b = base + 1 + (j + 1) % t->cornerCount;
            m->indices[ix++] = (unsigned short)base;
            m->indices[ix++] = (unsigned short)(flip ? b : a);
            m->indices[ix++] = (unsigned short)(flip ? a : b);
        }
        sum = Vector3Add(sum, t->center);
    }
    m->vertexCount = v;
    m->triangleCount = ix / 3;
    UploadMesh(m, false);
    MemFree(m->vertices); m->vertices = NULL;
    MemFree(m->colors); m->colors = NULL;
    MemFree(m->indices); m->indices = g_gpuOnlyIndices;

    /* Bounding cone for horizon culling. */
    ch.dir = Vector3Normalize(sum);
    float minDot = 1.0f;
    for (int k = from; k < to; k++) {
        float d = Vector3DotProduct(ch.dir, Vector3Normalize(w->tiles[order[k]].center));
        if (d < minDot) minDot = d;
    }
    ch.angle = acosf(Clamp(minDot, -1.0f, 1.0f)) + world_tile_spacing(w) / w->radius;
    return ch;
}

static void rebuild_chunks(Globe *g, const World *w)
{
    free_chunks(g);
    int n = w->tileCount;

    /* Bucket tiles into roughly equal-area lat/lon cells about one chunk in
     * size, so each chunk is a compact patch that can be culled as a unit. */
    int cells = n / CHUNK_TARGET_TILES > 1 ? n / CHUNK_TARGET_TILES : 1;
    float cellDeg = sqrtf(41253.0f / cells);
    int bands = (int)ceilf(180.0f / cellDeg);
    int *cols = malloc(sizeof(int) * bands), *bandStart = malloc(sizeof(int) * (bands + 1));
    bandStart[0] = 0;
    for (int b = 0; b < bands; b++) {
        float mid = -90.0f + (b + 0.5f) * 180.0f / bands;
        cols[b] = (int)fmaxf(1.0f, roundf(360.0f * cosf(mid * DEG2RAD) / cellDeg));
        bandStart[b + 1] = bandStart[b] + cols[b];
    }
    int totalCells = bandStart[bands];
    int *cellOf = malloc(sizeof(int) * n), *count = calloc(totalCells + 1, sizeof(int));
    for (int i = 0; i < n; i++) {
        int b = (int)((w->lat[i] + 90.0f) / 180.0f * bands);
        if (b >= bands) b = bands - 1;
        if (b < 0) b = 0;
        int c = (int)((w->lon[i] + 180.0f) / 360.0f * cols[b]);
        if (c >= cols[b]) c = cols[b] - 1;
        if (c < 0) c = 0;
        cellOf[i] = bandStart[b] + c;
        count[cellOf[i] + 1]++;
    }
    for (int c = 0; c < totalCells; c++) count[c + 1] += count[c];
    int *order = malloc(sizeof(int) * n), *fill = malloc(sizeof(int) * totalCells);
    memcpy(fill, count, sizeof(int) * totalCells);
    for (int i = 0; i < n; i++) order[fill[cellOf[i]]++] = i;

    int cap = totalCells * 2 + 16;
    g->chunks = malloc(sizeof(GlobeChunk) * cap);
    for (int c = 0; c < totalCells; c++) {
        int from = count[c], end = count[c + 1];
        while (from < end) {
            int to = from, verts = 0;
            while (to < end && verts + w->tiles[order[to]].cornerCount + 1 <= CHUNK_MAX_VERTS) verts += w->tiles[order[to++]].cornerCount + 1;
            if (g->chunkCount == cap) { cap *= 2; g->chunks = realloc(g->chunks, sizeof(GlobeChunk) * cap); }
            g->chunks[g->chunkCount++] = build_chunk(w, &g->opts, order, from, to);
            from = to;
        }
    }
    free(cols); free(bandStart); free(cellOf); free(count); free(order); free(fill);
    g->builtWith = g->opts;
}

/* ------------------------------------------------------------- lifecycle */

void globe_init(Globe *g, const World *w)
{
    memset(g, 0, sizeof(*g));
    g->opts = (GlobeOptions){ .showBorders = true, .showLabels = true, .showRealmTint = false, .showGrid = true };
    g->shader = LoadShaderFromMemory(GLOBE_VS, GLOBE_FS);
    g->locLightDir = GetShaderLocation(g->shader, "lightDir");
    g->locCamPos = GetShaderLocation(g->shader, "camPos");
    g->locGrid = GetShaderLocation(g->shader, "gridStrength");
    g->material = LoadMaterialDefault();
    g->material.shader = g->shader;
    /* Close enough to see individual tiles, whatever the level. */
    g->minDistK = fminf(1.22f, 1.0f + 40.0f * world_tile_spacing(w) / w->radius);
    rebuild_chunks(g, w);

    g->camera.up = (Vector3){ 0, 1, 0 };
    g->camera.fovy = 35.0f;
    g->camera.projection = CAMERA_PERSPECTIVE;
    g->distance = g->targetDistance = w->radius * 3.0f;
    g->hoverTile = g->selectedTile = -1;
    globe_look_at(g, 40.0f, 30.0f); /* start over the eastern Mediterranean */

    g->starCount = 420;
    g->stars = malloc(sizeof(Vector2) * g->starCount);
    g->starSize = malloc(sizeof(float) * g->starCount);
    unsigned int s = 1300;
    for (int i = 0; i < g->starCount; i++) {
        s = s * 1664525u + 1013904223u; g->stars[i].x = (s >> 8) / 16777216.0f;
        s = s * 1664525u + 1013904223u; g->stars[i].y = (s >> 8) / 16777216.0f;
        s = s * 1664525u + 1013904223u; g->starSize[i] = (s >> 8) / 16777216.0f;
    }
}

void globe_unload(Globe *g)
{
    free_chunks(g);
    UnloadMaterial(g->material);   /* also unloads the shader */
    free(g->stars);
    free(g->starSize);
}

void globe_look_at(Globe *g, float lat, float lon)
{
    g->yaw = lon * DEG2RAD;
    g->pitch = Clamp(lat, -80.0f, 80.0f) * DEG2RAD;
    g->yawVel = g->pitchVel = 0;
}

/* ------------------------------------------------------------- update */

static void place_camera(Globe *g, const World *w)
{
    float cp = cosf(g->pitch);
    g->camera.position = (Vector3){ cp * sinf(g->yaw) * g->distance, sinf(g->pitch) * g->distance, cp * cosf(g->yaw) * g->distance };
    g->camera.target = (Vector3){ 0, 0, 0 };
    /* Clip planes follow the altitude: raylib's default near plane (0.05)
     * is further than the surface when zoomed right in on a fine map, which
     * clipped the whole planet away. The far side of the globe is the limit. */
    double alt = g->distance - w->radius;
    double nearPlane = alt * 0.25 > 0.0002 ? alt * 0.25 : 0.0002;
    rlSetClipPlanes(nearPlane, g->distance + w->radius * 1.5);
}

void globe_update(Globe *g, const World *w, bool pointerBlocked, float dt)
{
    if (g->opts.showRealmTint != g->builtWith.showRealmTint) rebuild_chunks(g, w);

    Vector2 mouse = GetMousePosition();
    g->selectionChanged = false;

    /* Radians of rotation per pixel: keeps the surface under the cursor. */
    float perPixel = 1.15f * (g->distance - w->radius * 0.97f) / (w->radius * (float)GetScreenHeight());

    if (!pointerBlocked && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        g->dragging = true;
        g->dragTravel = 0;
        g->lastMouse = mouse;
        g->yawVel = g->pitchVel = 0;
    }
    if (g->dragging) {
        Vector2 d = Vector2Subtract(mouse, g->lastMouse);
        g->lastMouse = mouse;
        g->dragTravel += fabsf(d.x) + fabsf(d.y);
        float dy = -d.x * perPixel, dp = d.y * perPixel;
        g->yaw += dy;
        g->pitch += dp;
        if (dt > 0) {
            g->yawVel = Lerp(g->yawVel, dy / dt, 0.5f);
            g->pitchVel = Lerp(g->pitchVel, dp / dt, 0.5f);
        }
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
            g->dragging = false;
            if (g->dragTravel < 6.0f) {               /* it was a click */
                g->yawVel = g->pitchVel = 0;
                g->selectedTile = g->hoverTile;
                g->selectionChanged = true;
            }
        }
    } else {
        float decay = expf(-4.0f * dt);
        g->yaw += g->yawVel * dt;
        g->pitch += g->pitchVel * dt;
        g->yawVel *= decay;
        g->pitchVel *= decay;
    }
    g->pitch = Clamp(g->pitch, -80.0f * DEG2RAD, 80.0f * DEG2RAD);

    float wheel = pointerBlocked ? 0.0f : GetMouseWheelMove();
    /* Zoom scales the height above the surface, so it stays smooth from orbit
     * all the way down to individual tiles. */
    float alt = g->targetDistance - w->radius;
    if (wheel != 0) alt *= powf(0.85f, wheel);
    if (!pointerBlocked) {
        if (IsKeyDown(KEY_EQUAL) || IsKeyDown(KEY_KP_ADD)) alt *= 1.0f - 1.5f * dt;
        if (IsKeyDown(KEY_MINUS) || IsKeyDown(KEY_KP_SUBTRACT)) alt *= 1.0f + 1.5f * dt;
    }
    g->targetDistance = w->radius + alt;
    /* Keyboard orbit for people without a mouse handy. */
    float key = 1.4f * dt * (g->distance - w->radius * 0.97f) / w->radius;
    if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT))  g->yaw -= key;
    if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) g->yaw += key;
    if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP))    g->pitch = fminf(g->pitch + key, 80.0f * DEG2RAD);
    if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN))  g->pitch = fmaxf(g->pitch - key, -80.0f * DEG2RAD);

    g->targetDistance = Clamp(g->targetDistance, w->radius * g->minDistK, w->radius * MAX_DIST_K);
    g->distance = Lerp(g->distance, g->targetDistance, 1.0f - expf(-12.0f * dt));
    place_camera(g, w);

    /* Hover pick. */
    g->hoverTile = -1;
    if ((!pointerBlocked || g->dragging) && IsCursorOnScreen()) {
        Ray ray = GetScreenToWorldRay(mouse, g->camera);
        RayCollision hit = GetRayCollisionSphere(ray, (Vector3){ 0, 0, 0 }, w->radius);
        if (hit.hit) g->hoverTile = g->lastPick = world_tile_nearest_from(w, hit.point, g->lastPick);
    }
}

/* --------------------------------------------------------------- drawing */

void globe_draw_background(Globe *g, const World *w)
{
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    for (int i = 0; i < g->starCount; i++) {
        float s = g->starSize[i];
        unsigned char a = (unsigned char)(40 + 150 * s * s);
        Color c = (i % 7 == 0) ? (Color){ 136, 192, 208, a } : (Color){ 216, 222, 233, a };
        DrawCircleV((Vector2){ g->stars[i].x * sw, g->stars[i].y * sh }, 0.6f + 1.2f * s * s, c);
    }

    /* Atmosphere halo behind the limb. */
    Vector2 c = GetWorldToScreen((Vector3){ 0, 0, 0 }, g->camera);
    Vector3 fwd = Vector3Normalize(Vector3Negate(g->camera.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, g->camera.up));
    /* The visible limb is a bit smaller than the radius for a perspective camera. */
    float d = g->distance, r = w->radius;
    float limb = r * sqrtf(fmaxf(d * d - r * r, 0.0001f)) / d;
    /* The limb circle sits on the camera's side of the centre. */
    Vector3 edge = Vector3Add(Vector3Scale(fwd, -r * r / d), Vector3Scale(right, limb));
    float rs = Vector2Distance(c, GetWorldToScreen(edge, g->camera));
    for (int i = 0; i < 16; i++) {
        float t0 = i / 16.0f, t1 = (i + 1) / 16.0f;
        unsigned char a = (unsigned char)(70 * (1.0f - t0) * (1.0f - t0));
        DrawRing(c, rs * (0.99f + 0.13f * t0), rs * (0.99f + 0.13f * t1), 0, 360, 128, (Color){ 136, 192, 208, a });
    }
}

/* Lines on the far side of the globe are hidden anyway; skipping them keeps
 * the finer maps (tens of thousands of coast edges) cheap. */
static void draw_segments(const Segment *s, int count, float lift, Color col, Vector3 camDir, float cosHorizon)
{
    for (int i = 0; i < count; i++) {
        if (Vector3DotProduct(s[i].a, camDir) < cosHorizon - 0.02f) continue;
        DrawLine3D(Vector3Scale(s[i].a, lift), Vector3Scale(s[i].b, lift), col);
    }
}

static void draw_tile_outline(const World *w, int i, float lift, Color fill, Color line)
{
    const Tile *t = &w->tiles[i];
    Vector3 c = Vector3Scale(t->center, lift);
    for (int k = 0; k < t->cornerCount; k++) {
        Vector3 a = Vector3Scale(t->corners[k], lift);
        Vector3 b = Vector3Scale(t->corners[(k + 1) % t->cornerCount], lift);
        Vector3 n = Vector3CrossProduct(Vector3Subtract(a, c), Vector3Subtract(b, c));
        if (Vector3DotProduct(n, c) < 0) { Vector3 tmp = a; a = b; b = tmp; }
        DrawTriangle3D(c, a, b, fill);
        DrawLine3D(a, b, line);
    }
}

void globe_draw(Globe *g, const World *w)
{
    /* Light from the upper left of the viewer, following the camera. */
    Vector3 fwd = Vector3Normalize(Vector3Negate(g->camera.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, g->camera.up));
    Vector3 up = Vector3CrossProduct(right, fwd);
    Vector3 light = Vector3Normalize(Vector3Add(Vector3Add(Vector3Scale(right, -0.55f), Vector3Scale(up, 0.6f)), Vector3Scale(fwd, -0.9f)));
    SetShaderValue(g->shader, g->locLightDir, &light, SHADER_UNIFORM_VEC3);
    SetShaderValue(g->shader, g->locCamPos, &g->camera.position, SHADER_UNIFORM_VEC3);

    BeginMode3D(g->camera);
    float grid = g->opts.showGrid ? 1.0f : 0.0f;
    SetShaderValue(g->shader, g->locGrid, &grid, SHADER_UNIFORM_FLOAT);
    /* Skip chunks entirely beyond the horizon. */
    Vector3 camDir = Vector3Normalize(g->camera.position);
    float horizon = acosf(Clamp(w->radius / g->distance, -1.0f, 1.0f));
    g->chunksDrawn = 0;
    g->trianglesDrawn = 0;
    for (int i = 0; i < g->chunkCount; i++) {
        GlobeChunk *ch = &g->chunks[i];
        float a = acosf(Clamp(Vector3DotProduct(ch->dir, camDir), -1.0f, 1.0f));
        if (a - ch->angle > horizon) continue;
        DrawMesh(ch->mesh, g->material, MatrixIdentity());
        g->chunksDrawn++;
        g->trianglesDrawn += ch->mesh.triangleCount;
    }

    float cosH = w->radius / g->distance;
    float lift = 1.0f + fminf(0.0015f, world_tile_spacing(w) * 0.15f);
    draw_segments(w->coast, w->coastCount, lift, (Color){ 46, 52, 64, 210 }, camDir, cosH);
    if (g->opts.showBorders) draw_segments(w->borders, w->borderCount, lift + 0.0005f, (Color){ 236, 239, 244, 190 }, camDir, cosH);

    if (g->hoverTile >= 0 && g->hoverTile != g->selectedTile)
        draw_tile_outline(w, g->hoverTile, 1.0f + fminf(0.003f, world_tile_spacing(w) * 0.3f), (Color){ 236, 239, 244, 60 }, NORD8);
    if (g->selectedTile >= 0)
        draw_tile_outline(w, g->selectedTile, 1.0f + fminf(0.0035f, world_tile_spacing(w) * 0.35f), (Color){ 235, 203, 139, 90 }, NORD13);
    EndMode3D();
}

void globe_draw_labels(Globe *g, const World *w, Font font, Font fontBold, float s)
{
    Vector3 camDir = Vector3Normalize(g->camera.position);
    /* 0 when zoomed all the way in, 1 when all the way out. */
    float zoomT = (g->distance / w->radius - g->minDistK) / (MAX_DIST_K - g->minDistK);

    for (int c = 0; c < w->cityCount; c++) {
        const City *city = &w->cities[c];
        Vector3 p = w->tiles[city->tile].center;
        float facing = Vector3DotProduct(Vector3Normalize(p), camDir);
        float alpha = Clamp((facing - 0.30f) / 0.25f, 0.0f, 1.0f);
        if (!city->capital) alpha *= Clamp((0.62f - zoomT) / 0.18f, 0.0f, 1.0f);
        if (alpha <= 0.01f) continue;

        Vector2 sp = GetWorldToScreen(p, g->camera);
        Color realm = w->realms[city->realm].color;
        unsigned char a = (unsigned char)(255 * alpha);

        if (city->capital) {
            DrawCircleV(sp, 7.0f * s, (Color){ 46, 52, 64, a });
            DrawCircleV(sp, 5.0f * s, (Color){ realm.r, realm.g, realm.b, a });
            DrawCircleLinesV(sp, 7.0f * s, (Color){ 236, 239, 244, a });
        } else {
            DrawCircleV(sp, 4.5f * s, (Color){ 46, 52, 64, a });
            DrawCircleV(sp, 3.0f * s, (Color){ 236, 239, 244, a });
        }

        if (!g->opts.showLabels) continue;
        Font f = city->capital ? fontBold : font;
        float fs = (city->capital ? 24.0f : 21.0f) * s;
        Vector2 ts = MeasureTextEx(f, city->name, fs, 0.5f);
        Vector2 tp = { sp.x + 11.0f * s, sp.y - ts.y * 0.5f };
        DrawRectangleRounded((Rectangle){ tp.x - 5 * s, tp.y - 1 * s, ts.x + 10 * s, ts.y + 2 * s }, 0.45f, 6, (Color){ 46, 52, 64, (unsigned char)(170 * alpha) });
        DrawTextEx(f, city->name, tp, fs, 0.5f, (Color){ 236, 239, 244, a });
    }
}

/* ------------------------------------------------------------ journeys */

static bool project_facing(Globe *g, Vector3 p, Vector2 *out, float *alpha)
{
    float facing = Vector3DotProduct(Vector3Normalize(p), Vector3Normalize(g->camera.position));
    if (facing < 0.08f) return false;
    *out = GetWorldToScreen(p, g->camera);
    *alpha = Clamp((facing - 0.08f) / 0.2f, 0.0f, 1.0f);
    return true;
}

void globe_draw_route(Globe *g, const World *w, const int *tiles, int count, int startIndex, Vector3 from, float s, Color c)
{
    if (!tiles || count < 2 || startIndex >= count - 1) return;
    Vector3 prev = from;
    for (int i = startIndex + 1; i < count; i++) {
        Vector3 next = w->tiles[tiles[i]].center;
        for (int k = 0; k < 4; k++) {
            float t = (k + 0.5f) / 4.0f;
            Vector3 p = Vector3Scale(Vector3Normalize(Vector3Lerp(prev, next, t)), w->radius * 1.002f);
            Vector2 sp; float a;
            if (!project_facing(g, p, &sp, &a)) continue;
            DrawCircleV(sp, 4.6f * s, (Color){ 46, 52, 64, (unsigned char)(220 * a) });
            DrawCircleV(sp, 3.0f * s, (Color){ c.r, c.g, c.b, (unsigned char)(255 * a) });
        }
        prev = next;
    }
    /* Destination ring. */
    Vector2 sp; float a;
    if (project_facing(g, w->tiles[tiles[count - 1]].center, &sp, &a)) {
        DrawRing(sp, 8.0f * s, 11.0f * s, 0, 360, 32, (Color){ c.r, c.g, c.b, (unsigned char)(230 * a) });
    }
}

void globe_draw_caravan(Globe *g, const World *w, Vector3 pos, float s)
{
    Vector2 sp; float a;
    if (!project_facing(g, Vector3Scale(Vector3Normalize(pos), w->radius), &sp, &a)) return;
    unsigned char al = (unsigned char)(255 * a);
    /* A small banner: diamond with a dark rim. */
    float r = 10.0f * s;
    Vector2 top = { sp.x, sp.y - r }, right = { sp.x + r, sp.y }, bottom = { sp.x, sp.y + r }, left = { sp.x - r, sp.y };
    float r2 = r + 3 * s;
    DrawTriangle((Vector2){ sp.x, sp.y - r2 }, (Vector2){ sp.x - r2, sp.y }, (Vector2){ sp.x + r2, sp.y }, (Color){ 46, 52, 64, al });
    DrawTriangle((Vector2){ sp.x - r2, sp.y }, (Vector2){ sp.x, sp.y + r2 }, (Vector2){ sp.x + r2, sp.y }, (Color){ 46, 52, 64, al });
    DrawTriangle(top, left, right, (Color){ 235, 203, 139, al });
    DrawTriangle(left, bottom, right, (Color){ 208, 135, 112, al });
}

void globe_follow(Globe *g, Vector3 dir, float dt)
{
    if (g->dragging) return;
    Vector3 d = Vector3Normalize(dir);
    float targetYaw = atan2f(d.x, d.z);
    float targetPitch = Clamp(asinf(Clamp(d.y, -1, 1)), -80.0f * DEG2RAD, 80.0f * DEG2RAD);
    float dy = targetYaw - g->yaw;
    while (dy > PI) dy -= 2 * PI;
    while (dy < -PI) dy += 2 * PI;
    float k = 1.0f - expf(-1.5f * dt);
    g->yaw += dy * k;
    g->pitch += (targetPitch - g->pitch) * k;
    g->yawVel = g->pitchVel = 0;
}
