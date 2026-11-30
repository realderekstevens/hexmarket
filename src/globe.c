/* globe.c - hex globe mesh, lighting shader, orbit camera, picking, overlays. */
#include "globe.h"
#include "theme.h"
#include "raymath.h"
#include "rlgl.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define GRID_INSET   0.88f   /* inner hex size; the rest is the darker rim */
#define RIM_SHADE    0.80f
#define TINT_AMOUNT  0.38f
#define MIN_DIST_K   1.22f   /* closest camera distance, in globe radii */
#define MAX_DIST_K   4.20f

static const char *GLOBE_VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec3 vertexNormal; in vec4 vertexColor;\n"
    "uniform mat4 mvp; uniform mat4 matModel;\n"
    "out vec4 fragColor; out vec3 fragNormal; out vec3 fragPos;\n"
    "void main() {\n"
    "  fragColor = vertexColor;\n"
    "  fragNormal = normalize(mat3(matModel) * vertexNormal);\n"
    "  fragPos = vec3(matModel * vec4(vertexPosition, 1.0));\n"
    "  gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "}\n";

static const char *GLOBE_FS =
    "#version 330\n"
    "in vec4 fragColor; in vec3 fragNormal; in vec3 fragPos;\n"
    "uniform vec3 lightDir; uniform vec3 camPos;\n"
    "out vec4 finalColor;\n"
    "void main() {\n"
    "  vec3 n = normalize(fragNormal);\n"
    "  float diff = max(dot(n, normalize(lightDir)), 0.0);\n"
    "  vec3 v = normalize(camPos - fragPos);\n"
    "  float rim = pow(1.0 - max(dot(n, v), 0.0), 2.5);\n"
    "  vec3 c = fragColor.rgb * (0.52 + 0.60 * diff);\n"
    "  c = mix(c, vec3(0.533, 0.753, 0.816), rim * 0.45);\n"   /* nord8 atmosphere */
    "  finalColor = vec4(c, 1.0);\n"
    "}\n";

/* ------------------------------------------------------------------ mesh */

static Color shade(Color c, float k)
{
    return (Color){ (unsigned char)(c.r * k), (unsigned char)(c.g * k), (unsigned char)(c.b * k), 255 };
}

static Color mix_color(Color a, Color b, float t)
{
    return (Color){ (unsigned char)(a.r + (b.r - a.r) * t), (unsigned char)(a.g + (b.g - a.g) * t),
                    (unsigned char)(a.b + (b.b - a.b) * t), 255 };
}

static Color tile_color(const World *w, int i, const GlobeOptions *o)
{
    Color c = terrain_color(w->terrain[i]);
    if (o->showRealmTint && w->realm[i] >= 0) c = mix_color(c, w->realms[w->realm[i]].color, TINT_AMOUNT);
    return c;
}

typedef struct { Mesh *m; int v; } MeshWriter;

static void put_tri(MeshWriter *mw, Vector3 a, Vector3 b, Vector3 c, Color col)
{
    /* Wind counter-clockwise as seen from outside the sphere. */
    if (Vector3DotProduct(Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a)), a) < 0) {
        Vector3 t = b; b = c; c = t;
    }
    Vector3 p[3] = { a, b, c };
    for (int k = 0; k < 3; k++) {
        int v = mw->v++;
        Vector3 n = Vector3Normalize(p[k]);
        mw->m->vertices[v * 3 + 0] = p[k].x; mw->m->vertices[v * 3 + 1] = p[k].y; mw->m->vertices[v * 3 + 2] = p[k].z;
        mw->m->normals[v * 3 + 0] = n.x;     mw->m->normals[v * 3 + 1] = n.y;     mw->m->normals[v * 3 + 2] = n.z;
        mw->m->colors[v * 4 + 0] = col.r; mw->m->colors[v * 4 + 1] = col.g;
        mw->m->colors[v * 4 + 2] = col.b; mw->m->colors[v * 4 + 3] = 255;
    }
}

static Mesh build_globe_mesh(const World *w, const GlobeOptions *o)
{
    int maxVerts = w->tileCount * MAX_TILE_CORNERS * 9;
    Mesh mesh = { 0 };
    mesh.vertices = MemAlloc(sizeof(float) * 3 * maxVerts);
    mesh.normals  = MemAlloc(sizeof(float) * 3 * maxVerts);
    mesh.colors   = MemAlloc(sizeof(unsigned char) * 4 * maxVerts);
    MeshWriter mw = { &mesh, 0 };

    for (int i = 0; i < w->tileCount; i++) {
        const Tile *t = &w->tiles[i];
        Color base = tile_color(w, i, o);
        Color rim = shade(base, RIM_SHADE);
        Vector3 inner[MAX_TILE_CORNERS];
        float inset = o->showGrid ? GRID_INSET : 1.0f;
        for (int k = 0; k < t->cornerCount; k++) inner[k] = Vector3Lerp(t->center, t->corners[k], inset);
        for (int k = 0; k < t->cornerCount; k++) {
            int k2 = (k + 1) % t->cornerCount;
            put_tri(&mw, t->center, inner[k], inner[k2], base);
            if (o->showGrid) {
                put_tri(&mw, inner[k], t->corners[k], t->corners[k2], rim);
                put_tri(&mw, inner[k], t->corners[k2], inner[k2], rim);
            }
        }
    }
    mesh.vertexCount = mw.v;
    mesh.triangleCount = mw.v / 3;
    UploadMesh(&mesh, false);
    return mesh;
}

static void rebuild_model(Globe *g, const World *w)
{
    if (g->model.meshCount > 0) UnloadModel(g->model);
    g->model = LoadModelFromMesh(build_globe_mesh(w, &g->opts));
    g->model.materials[0].shader = g->shader;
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
    rebuild_model(g, w);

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
    UnloadModel(g->model);
    UnloadShader(g->shader);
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

static void place_camera(Globe *g)
{
    float cp = cosf(g->pitch);
    g->camera.position = (Vector3){ cp * sinf(g->yaw) * g->distance, sinf(g->pitch) * g->distance, cp * cosf(g->yaw) * g->distance };
    g->camera.target = (Vector3){ 0, 0, 0 };
}

void globe_update(Globe *g, const World *w, bool pointerBlocked, float dt)
{
    if (memcmp(&g->opts, &g->builtWith, sizeof(GlobeOptions)) != 0) rebuild_model(g, w);

    Vector2 mouse = GetMousePosition();
    g->selectionChanged = false;

    /* Radians of rotation per pixel: keeps the surface under the cursor. */
    float perPixel = 1.15f * (g->distance - w->radius * 0.85f) / (w->radius * (float)GetScreenHeight());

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
    if (wheel != 0) g->targetDistance *= powf(0.88f, wheel);
    if (!pointerBlocked) {
        if (IsKeyDown(KEY_EQUAL) || IsKeyDown(KEY_KP_ADD)) g->targetDistance *= 1.0f - 1.2f * dt;
        if (IsKeyDown(KEY_MINUS) || IsKeyDown(KEY_KP_SUBTRACT)) g->targetDistance *= 1.0f + 1.2f * dt;
    }
    /* Keyboard orbit for people without a mouse handy. */
    float key = 1.4f * dt * (g->distance - w->radius * 0.85f) / w->radius;
    if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT))  g->yaw -= key;
    if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) g->yaw += key;
    if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP))    g->pitch = fminf(g->pitch + key, 80.0f * DEG2RAD);
    if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN))  g->pitch = fmaxf(g->pitch - key, -80.0f * DEG2RAD);

    g->targetDistance = Clamp(g->targetDistance, w->radius * MIN_DIST_K, w->radius * MAX_DIST_K);
    g->distance = Lerp(g->distance, g->targetDistance, 1.0f - expf(-12.0f * dt));
    place_camera(g);

    /* Hover pick. */
    g->hoverTile = -1;
    if ((!pointerBlocked || g->dragging) && IsCursorOnScreen()) {
        Ray ray = GetScreenToWorldRay(mouse, g->camera);
        RayCollision hit = GetRayCollisionSphere(ray, (Vector3){ 0, 0, 0 }, w->radius);
        if (hit.hit) g->hoverTile = world_tile_nearest(w, hit.point);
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
    Vector3 edge = Vector3Add(Vector3Scale(fwd, r * r / d), Vector3Scale(right, limb));
    float rs = Vector2Distance(c, GetWorldToScreen(edge, g->camera));
    for (int i = 0; i < 16; i++) {
        float t0 = i / 16.0f, t1 = (i + 1) / 16.0f;
        unsigned char a = (unsigned char)(70 * (1.0f - t0) * (1.0f - t0));
        DrawRing(c, rs * (0.99f + 0.13f * t0), rs * (0.99f + 0.13f * t1), 0, 360, 128, (Color){ 136, 192, 208, a });
    }
}

static void draw_segments(const Segment *s, int count, float lift, Color col)
{
    for (int i = 0; i < count; i++) DrawLine3D(Vector3Scale(s[i].a, lift), Vector3Scale(s[i].b, lift), col);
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
    DrawModel(g->model, (Vector3){ 0, 0, 0 }, 1.0f, WHITE);

    draw_segments(w->coast, w->coastCount, 1.0015f, (Color){ 46, 52, 64, 210 });
    if (g->opts.showBorders) draw_segments(w->borders, w->borderCount, 1.002f, (Color){ 236, 239, 244, 190 });

    if (g->hoverTile >= 0 && g->hoverTile != g->selectedTile)
        draw_tile_outline(w, g->hoverTile, 1.003f, (Color){ 236, 239, 244, 60 }, NORD8);
    if (g->selectedTile >= 0)
        draw_tile_outline(w, g->selectedTile, 1.0035f, (Color){ 235, 203, 139, 90 }, NORD13);
    EndMode3D();
}

void globe_draw_labels(Globe *g, const World *w, Font font, Font fontBold, float s)
{
    Vector3 camDir = Vector3Normalize(g->camera.position);
    /* 0 when zoomed all the way in, 1 when all the way out. */
    float zoomT = (g->distance / w->radius - MIN_DIST_K) / (MAX_DIST_K - MIN_DIST_K);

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
        float fs = (city->capital ? 21.0f : 18.0f) * s;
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
