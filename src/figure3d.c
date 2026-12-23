/* figure3d.c - low-poly 3D traders built from their portrait parts. */
#include "figure3d.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raymath.h"
#include "rlgl.h"
#include "looks.h"
#include "npc.h"
#include "portrait.h"
#include "world.h"

/* ------------------------------------------------------------ shader */

static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec3 vertexNormal; in vec4 vertexColor; in vec2 vertexTexCoord;\n"
    "uniform mat4 mvp; uniform mat4 matNormal;\n"
    "out vec4 fragColor; out vec3 fragNormal; out vec2 fragTexCoord;\n"
    "void main() {\n"
    "    fragColor = vertexColor;\n"
    "    fragTexCoord = vertexTexCoord;\n"
    "    fragNormal = (matNormal * vec4(vertexNormal, 0.0)).xyz;\n"
    "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "}\n";

/* One sun plus a sky (from above) / ground (from below) ambient. */
static const char *FS =
    "#version 330\n"
    "in vec4 fragColor; in vec3 fragNormal; in vec2 fragTexCoord;\n"
    "uniform vec4 colDiffuse; uniform vec3 toSun; uniform sampler2D texture0;\n"
    "out vec4 finalColor;\n"
    "void main() {\n"
    "    vec3 n = normalize(fragNormal);\n"
    "    float sun = max(dot(n, toSun), 0.0);\n"
    "    vec3 amb = mix(vec3(0.50, 0.46, 0.46), vec3(0.58, 0.62, 0.70), 0.5 + 0.5 * n.y);\n"
    "    vec3 light = amb + vec3(0.62, 0.58, 0.50) * sun;\n"
    "    /* Fading figures dissolve in a 4x4 ordered dither: no sorting needed. */\n"
    "    if (colDiffuse.a < 0.999) {\n"
    "        int i = int(mod(gl_FragCoord.x, 4.0)) + 4 * int(mod(gl_FragCoord.y, 4.0));\n"
    "        float bayer[16] = float[16](0.,8.,2.,10.,12.,4.,14.,6.,3.,11.,1.,9.,15.,7.,13.,5.);\n"
    "        if (colDiffuse.a * 16.0 <= bayer[i] + 0.5) discard;\n"
    "    }\n"
    "    vec4 tex = texture(texture0, fragTexCoord);   /* white for the built-in meshes */\n"
    "    if (tex.a < 0.5) discard;\n"
    "    finalColor = vec4(fragColor.rgb * tex.rgb * colDiffuse.rgb * light, 1.0);\n"
    "}\n";

static Shader g_shader;
static Material g_material;
static int g_sunLoc = -1;
static bool g_ready;

/* .glb overrides, one per profession, loaded on first use. */
typedef struct TraderArt { bool tried; bool ok; Model model; ModelAnimation *anims; int animCount, idle, walk; float scale, lift; } TraderArt;
static TraderArt g_art[PROF_COUNT];

/* The market portrait: one figure, its backdrop and its render target. */
static Mesh g_pBack;
static bool g_pBackUsed;
static Figure3D g_pFig;
static int g_pNpc = -1;
static const World *g_pWorld;
static uint32_t g_pSeed;   /* the same World struct is reused by every new game */
static RenderTexture2D g_pRt;

void figure3d_set_sun(Vector3 toSun)
{
    if (!g_ready) return;
    Vector3 s = Vector3Normalize(toSun);
    SetShaderValue(g_shader, g_sunLoc, &s, SHADER_UNIFORM_VEC3);
}

void figure3d_init(void)
{
    if (g_ready) return;
    g_shader = LoadShaderFromMemory(VS, FS);
    g_sunLoc = GetShaderLocation(g_shader, "toSun");
    g_material = LoadMaterialDefault();
    g_material.shader = g_shader;
    g_ready = true;
    figure3d_set_sun((Vector3){ 0.45f, 0.8f, 0.55f });
}

static void thumbs_free(void);

void figure3d_shutdown(void)
{
    if (!g_ready) return;
    thumbs_free();
    for (int i = 0; i < PROF_COUNT; i++)
        if (g_art[i].ok) {
            if (g_art[i].anims) UnloadModelAnimations(g_art[i].anims, g_art[i].animCount);
            UnloadModel(g_art[i].model);
        }
    memset(g_art, 0, sizeof g_art);
    if (g_pNpc >= 0) figure3d_free(&g_pFig);
    if (g_pBackUsed) UnloadMesh(g_pBack);
    g_pBackUsed = false;
    if (g_pRt.id) UnloadRenderTexture(g_pRt);
    g_pRt = (RenderTexture2D){ 0 };
    g_pNpc = -1;
    MemFree(g_material.maps);
    UnloadShader(g_shader);
    g_ready = false;
}

/* ------------------------------------------------------------ mesh builder */

/* Triangles in figure space, every face with its own three vertices. Shapes
 * are convex, so each face is turned to point away from the shape's centre. */
#define BUILD_MAX_TRIS 12000

/* Cuts leave out the triangles of a shape on one side, to open a face in a
 * hood or keep only the front panel of an apron (tested on the triangle's
 * centre, before the builder's matrix). */
typedef enum CutKind {
    CUT_NONE,
    CUT_FACE,       /* drop z > a below y = b: the face opening of a hood */
    CUT_BACK,       /* keep only z < a: the back half */
    CUT_FRONT,      /* keep only z > a and |x| < b: a front panel */
} CutKind;

typedef struct Builder {
    float pos[BUILD_MAX_TRIS * 9];
    float nrm[BUILD_MAX_TRIS * 9];
    unsigned char col[BUILD_MAX_TRIS * 12];
    int tris;
    Matrix m;          /* applied to every vertex added */
    CutKind cut;
    float cutA, cutB;
    bool inward;       /* faces turned toward the centre: linings seen from inside */
} Builder;

static void cut(Builder *b, CutKind k, float a, float bb) { b->cut = k; b->cutA = a; b->cutB = bb; }

static bool cut_away(const Builder *b, Vector3 m)
{
    switch (b->cut) {
    case CUT_FACE:  return m.z > b->cutA && m.y < b->cutB;
    case CUT_BACK:  return m.z > b->cutA;
    case CUT_FRONT: return m.z < b->cutA || fabsf(m.x) > b->cutB;
    default:        return false;
    }
}

static void tri(Builder *b, Vector3 a, Vector3 c1, Vector3 c2, Vector3 inside, Color col)
{
    if (b->tris >= BUILD_MAX_TRIS) return;
    Vector3 n = Vector3CrossProduct(Vector3Subtract(c1, a), Vector3Subtract(c2, a));
    if (Vector3LengthSqr(n) < 1e-14f) return;   /* collapsed at a pole */
    Vector3 mid = Vector3Scale(Vector3Add(Vector3Add(a, c1), c2), 1.0f / 3.0f);
    if (cut_away(b, mid)) return;
    if ((Vector3DotProduct(n, Vector3Subtract(mid, inside)) < 0) != b->inward) { Vector3 t = c1; c1 = c2; c2 = t; }
    Vector3 v[3] = { Vector3Transform(a, b->m), Vector3Transform(c1, b->m), Vector3Transform(c2, b->m) };
    Vector3 wn = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(v[1], v[0]), Vector3Subtract(v[2], v[0])));
    for (int k = 0; k < 3; k++) {
        int i = b->tris * 3 + k;
        b->pos[i * 3] = v[k].x; b->pos[i * 3 + 1] = v[k].y; b->pos[i * 3 + 2] = v[k].z;
        b->nrm[i * 3] = wn.x; b->nrm[i * 3 + 1] = wn.y; b->nrm[i * 3 + 2] = wn.z;
        b->col[i * 4] = col.r; b->col[i * 4 + 1] = col.g; b->col[i * 4 + 2] = col.b; b->col[i * 4 + 3] = 255;
    }
    b->tris++;
}

static void quad(Builder *b, Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, Vector3 inside, Color col)
{
    tri(b, p0, p1, p2, inside, col);
    tri(b, p0, p2, p3, inside, col);
}

/* A tapered prism along Y: an elliptical ring (rx0, rz0) at y0 and (rx1, rz1)
 * at y1, `sides` faces round, capped at both ends. Six sides gives the hex
 * look; `phase` turns the ring (radians). */
static void prism(Builder *b, Vector3 base, float y1, float rx0, float rz0, float rx1, float rz1, int sides, float phase, Color col)
{
    Vector3 lo[32], hi[32];
    if (sides > 32) sides = 32;
    for (int i = 0; i < sides; i++) {
        float a = phase + 2 * PI * i / sides;
        lo[i] = (Vector3){ base.x + cosf(a) * rx0, base.y, base.z + sinf(a) * rz0 };
        hi[i] = (Vector3){ base.x + cosf(a) * rx1, base.y + y1, base.z + sinf(a) * rz1 };
    }
    Vector3 in = { base.x, base.y + y1 * 0.5f, base.z };
    Vector3 cl = base, ch = { base.x, base.y + y1, base.z };
    for (int i = 0; i < sides; i++) {
        int j = (i + 1) % sides;
        quad(b, lo[i], lo[j], hi[j], hi[i], in, col);
        tri(b, cl, lo[i], lo[j], ch, ColorBrightness(col, -0.15f));
        tri(b, ch, hi[i], hi[j], cl, col);
    }
}

/* A low-poly ellipsoid; only the band between latitudes lat0..lat1 (radians,
 * -pi/2 .. pi/2), capped flat where it is cut. */
static void ellipsoid_band(Builder *b, Vector3 c, float rx, float ry, float rz, int slices, int rings, float lat0, float lat1, Color col)
{
    Vector3 ring[2][32];
    if (slices > 32) slices = 32;
    for (int r = 0; r <= rings; r++) {
        float lat = lat0 + (lat1 - lat0) * r / rings;
        float cy = sinf(lat), cr = cosf(lat);
        Vector3 *now = ring[r & 1], *prev = ring[(r - 1) & 1];
        for (int i = 0; i < slices; i++) {
            float a = 2 * PI * (i + 0.5f * (r & 1)) / slices;
            now[i] = (Vector3){ c.x + cosf(a) * cr * rx, c.y + cy * ry, c.z + sinf(a) * cr * rz };
        }
        if (r == 0) continue;
        for (int i = 0; i < slices; i++) {   /* staggered rings make triangles, not quads */
            int j = (i + 1) % slices;
            if (r & 1) { tri(b, prev[i], prev[j], now[i], c, col); tri(b, now[i], prev[j], now[j], c, col); }
            else       { tri(b, prev[i], now[j], now[i], c, col); tri(b, prev[i], prev[j], now[j], c, col); }
        }
    }
    float ends[2] = { lat0, lat1 };
    for (int e = 0; e < 2; e++) {
        if (fabsf(ends[e]) > PI / 2 - 0.01f) continue;
        Vector3 cc = { c.x, c.y + sinf(ends[e]) * ry, c.z };
        Vector3 first[32], *rg = ring[rings & 1];
        if (e == 0) {   /* ring 0 is gone from the two-row buffer: rebuild it */
            for (int i = 0; i < slices; i++) {
                float a = 2 * PI * i / slices;
                first[i] = (Vector3){ c.x + cosf(a) * cosf(lat0) * rx, cc.y, c.z + sinf(a) * cosf(lat0) * rz };
            }
            rg = first;
        }
        for (int i = 0; i < slices; i++) tri(b, cc, rg[i], rg[(i + 1) % slices], c, col);
    }
}

static void ellipsoid(Builder *b, Vector3 c, float rx, float ry, float rz, int slices, int rings, Color col)
{
    ellipsoid_band(b, c, rx, ry, rz, slices, rings, -PI / 2, PI / 2, col);
}

static void box(Builder *b, Vector3 c, Vector3 size, Color col)
{
    Vector3 h = Vector3Scale(size, 0.5f), p[8];
    for (int i = 0; i < 8; i++)
        p[i] = (Vector3){ c.x + (i & 1 ? h.x : -h.x), c.y + (i & 2 ? h.y : -h.y), c.z + (i & 4 ? h.z : -h.z) };
    static const int F[6][4] = { { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
    for (int f = 0; f < 6; f++) quad(b, p[F[f][0]], p[F[f][1]], p[F[f][2]], p[F[f][3]], c, col);
}

/* A body of revolution along Y from rings of (y, rx, rz), each section in
 * its ring's colour, centred on (cx, cz). Ends are capped when asked. */
typedef struct Ring { float y, rx, rz; Color c; } Ring;

static void loft(Builder *b, float cx, float cz, const Ring *r, int n, int sides, bool capLo, bool capHi)
{
    Vector3 lo[32], hi[32];
    if (sides > 32) sides = 32;
    for (int k = 0; k + 1 < n; k++) {
        for (int i = 0; i < sides; i++) {
            float a = 2 * PI * i / sides, ca = cosf(a), sa = sinf(a);
            lo[i] = (Vector3){ cx + ca * r[k].rx, r[k].y, cz + sa * r[k].rz };
            hi[i] = (Vector3){ cx + ca * r[k + 1].rx, r[k + 1].y, cz + sa * r[k + 1].rz };
        }
        Vector3 in = { cx, (r[k].y + r[k + 1].y) * 0.5f, cz };
        for (int i = 0; i < sides; i++) quad(b, lo[i], lo[(i + 1) % sides], hi[(i + 1) % sides], hi[i], in, r[k].c);
        if (k == 0 && capLo) {
            Vector3 cc = { cx, r[0].y, cz }, inn = { cx, r[0].y + (r[1].y > r[0].y ? 0.01f : -0.01f), cz };
            for (int i = 0; i < sides; i++) tri(b, cc, lo[i], lo[(i + 1) % sides], inn, r[0].c);
        }
        if (k + 2 == n && capHi) {
            Vector3 cc = { cx, r[n - 1].y, cz }, inn = { cx, r[n - 1].y + (r[n - 2].y > r[n - 1].y ? 0.01f : -0.01f), cz };
            for (int i = 0; i < sides; i++) tri(b, cc, hi[i], hi[(i + 1) % sides], inn, r[n - 2].c);
        }
    }
}

/* The radius of a profile (rings by rising y) at height y. */
static void profile_at(const Ring *r, int n, float y, float *rx, float *rz)
{
    if (y <= r[0].y) { *rx = r[0].rx; *rz = r[0].rz; return; }
    for (int k = 0; k + 1 < n; k++)
        if (y <= r[k + 1].y) {
            float t = (y - r[k].y) / (r[k + 1].y - r[k].y);
            *rx = Lerp(r[k].rx, r[k + 1].rx, t);
            *rz = Lerp(r[k].rz, r[k + 1].rz, t);
            return;
        }
    *rx = r[n - 1].rx; *rz = r[n - 1].rz;
}

/* A layer over a profile between y0 and y1, `off` further out everywhere:
 * belts, collars, aprons and tabards that follow the body instead of
 * cutting through it. */
static void shell(Builder *b, const Ring *prof, int n, float y0, float y1, float off, int sides, Color c)
{
    Ring r[24];
    int m = 0;
    r[m].y = y0; profile_at(prof, n, y0, &r[m].rx, &r[m].rz); m++;
    for (int k = 0; k < n && m < 23; k++)
        if (prof[k].y > y0 + 0.005f && prof[k].y < y1 - 0.005f) { r[m] = prof[k]; m++; }
    r[m].y = y1; profile_at(prof, n, y1, &r[m].rx, &r[m].rz); m++;
    for (int k = 0; k < m; k++) { r[k].rx += off; r[k].rz += off; r[k].c = c; }
    loft(b, 0, 0, r, m, sides, false, false);
}

static Mesh finish(Builder *b, int *triangles)
{
    Mesh m = { 0 };
    m.vertexCount = b->tris * 3;
    m.triangleCount = b->tris;
    m.vertices = MemAlloc(sizeof(float) * 3 * m.vertexCount);
    m.normals = MemAlloc(sizeof(float) * 3 * m.vertexCount);
    m.colors = MemAlloc(4 * m.vertexCount);
    memcpy(m.vertices, b->pos, sizeof(float) * 3 * m.vertexCount);
    memcpy(m.normals, b->nrm, sizeof(float) * 3 * m.vertexCount);
    memcpy(m.colors, b->col, 4 * m.vertexCount);
    UploadMesh(&m, false);
    *triangles += b->tris;
    b->tris = 0;
    b->m = MatrixIdentity();
    b->cut = CUT_NONE;
    b->inward = false;
    return m;
}

/* ------------------------------------------------------------ the figure */

static uint32_t hsh(uint32_t seed, uint32_t salt)
{
    uint32_t x = seed ^ (salt * 0x9E3779B9u);
    x ^= x >> 16; x *= 0x7FEB352Du;
    x ^= x >> 15; x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

static bool long_robe(int prof)
{
    return prof == PROF_MERCHANT || prof == PROF_PRIEST || prof == PROF_SCRIBE || prof == PROF_JEWELLER || prof == PROF_APOTHECARY;
}

/* Proportions, in metres. */
#define HIP_Y      0.88f
#define SHOULDER_Y 1.34f    /* the shoulder joint */
#define NECK_Y     1.47f
#define HEAD_Y     1.605f
#define ARM_X      0.17f
#define ARM_LEN    0.58f
#define BODY_SIDES 16
#define LIMB_SIDES 10

static Color mix(Color a, Color b, float t)
{
    return (Color){ (unsigned char)Lerp(a.r, b.r, t), (unsigned char)Lerp(a.g, b.g, t), (unsigned char)Lerp(a.b, b.b, t), 255 };
}

/* The body from hem to collar: a long robe, or a tunic to the knee. Belly
 * and hips scale with bulk; shoulders don't. Returns the ring count. */
static int body_profile(Ring *r, bool robe, float k, Color cloth, Color hem)
{
    static const float ROBE[][3] = {
        { 0.02f, 0.29f, 0.25f }, { 0.07f, 0.285f, 0.245f }, { 0.45f, 0.245f, 0.20f }, { 0.80f, 0.205f, 0.16f },
        { 0.97f, 0.19f, 0.145f }, { 1.12f, 0.205f, 0.15f }, { 1.27f, 0.215f, 0.148f }, { 1.35f, 0.21f, 0.142f },
        { 1.40f, 0.19f, 0.128f }, { 1.435f, 0.12f, 0.095f }, { 1.46f, 0.07f, 0.068f },
    };
    static const float TUNIC[][3] = {
        { 0.52f, 0.25f, 0.21f }, { 0.57f, 0.245f, 0.205f }, { 0.80f, 0.205f, 0.16f },
        { 0.97f, 0.19f, 0.145f }, { 1.12f, 0.205f, 0.15f }, { 1.27f, 0.215f, 0.148f }, { 1.35f, 0.21f, 0.142f },
        { 1.40f, 0.19f, 0.128f }, { 1.435f, 0.12f, 0.095f }, { 1.46f, 0.07f, 0.068f },
    };
    const float (*src)[3] = robe ? ROBE : TUNIC;
    int n = robe ? (int)(sizeof ROBE / sizeof ROBE[0]) : (int)(sizeof TUNIC / sizeof TUNIC[0]);
    for (int i = 0; i < n; i++) {
        float y = src[i][0], s = y < 1.25f ? k : 1.0f;
        r[i] = (Ring){ y, src[i][1] * s, src[i][2] * s, i == 0 ? hem : cloth };
    }
    return n;
}

static void build_head(Builder *b, const PortraitParts *p, const PortraitColors *c, uint32_t s, float *top)
{
    static const float HEAD_SHAPE[LOOK_HEADS][2] = {   /* width, height factors, like the portrait's heads */
        { 1.0f, 1.0f }, { 1.07f, 1.0f }, { 0.96f, 1.06f }, { 1.1f, 1.0f }, { 1.0f, 1.09f }, { 1.04f, 0.94f },
    };
    float rx = 0.102f * HEAD_SHAPE[p->head % LOOK_HEADS][0], ry = 0.128f * HEAD_SHAPE[p->head % LOOK_HEADS][1], rz = 0.112f;
    const float Y = HEAD_Y;
    Color skin = c->skin, skinDark = ColorBrightness(skin, -0.12f);
    Color white = { 236, 232, 224, 255 };
    bool bald = p->hair == 8 || p->hair == 9;
    bool longHair = p->hair == 5 || p->hair == 6;

    /* Neck, skull, and a narrower jaw in front of it. */
    loft(b, 0, -0.005f, (Ring[]){ { NECK_Y - 0.1f, 0.056f, 0.056f, skin }, { Y - 0.06f, 0.05f, 0.05f, skin } }, 2, LIMB_SIDES, false, false);
    ellipsoid(b, (Vector3){ 0, Y, 0 }, rx, ry, rz, 14, 9, skin);
    ellipsoid(b, (Vector3){ 0, Y - 0.055f, 0.018f }, rx * 0.78f, 0.075f, 0.092f, 12, 6, skin);
    for (int e = -1; e <= 1; e += 2)   /* ears */
        ellipsoid(b, (Vector3){ e * rx * 0.97f, Y - 0.005f, -0.01f }, 0.018f, 0.032f, 0.024f, 6, 4, skinDark);

    /* Eyes (whites and pupils), brows, nose, mouth. */
    for (int e = -1; e <= 1; e += 2) {
        box(b, (Vector3){ e * 0.038f, Y + 0.018f, 0.1f }, (Vector3){ 0.03f, 0.016f, 0.012f }, white);
    }
    Vector3 nose[4] = { { 0, Y - 0.02f, rz + 0.03f }, { -0.018f, Y - 0.036f, rz - 0.012f },
                        { 0.018f, Y - 0.036f, rz - 0.012f }, { 0, Y + 0.028f, rz - 0.008f } };
    Vector3 nin = { 0, Y - 0.01f, rz - 0.03f };
    tri(b, nose[0], nose[1], nose[2], nin, ColorBrightness(skin, -0.1f));
    tri(b, nose[0], nose[1], nose[3], nin, skin);
    tri(b, nose[0], nose[2], nose[3], nin, skin);

    int hw = p->headwear;
    bool covers = hw == HW_HOOD || hw == HW_TURBAN || hw == HW_HELM || hw == HW_COIF;
    float crown = Y + ry;
    if (!covers && !bald) {
        float v = hsh(s, 31) % 2 ? 1.08f : 1.12f;   /* fuller or flatter */
        cut(b, CUT_FACE, rz * 0.45f, Y + 0.07f);    /* a hairline above the brow */
        ellipsoid_band(b, (Vector3){ 0, Y + 0.008f, -0.008f }, rx * v, ry * 1.07f, rz * 1.08f, 14, 5, -0.05f, PI / 2, c->hair);
        cut(b, CUT_BACK, -0.015f, 0);               /* and down the back of the head */
        ellipsoid_band(b, (Vector3){ 0, Y + 0.008f, -0.008f }, rx * v, ry * 1.07f, rz * 1.08f, 14, 4, -0.75f, 0.0f, c->hair);
        if (longHair) {   /* to the shoulders, behind the neck */
            cut(b, CUT_BACK, -0.035f, 0);
            loft(b, 0, -0.055f, (Ring[]){ { Y, 0.115f, 0.075f, c->hair }, { Y - 0.12f, 0.12f, 0.07f, c->hair }, { 1.43f, 0.115f, 0.055f, c->hair } },
                 3, 14, false, true);
        }
        cut(b, CUT_NONE, 0, 0);
        crown = Y + ry * 1.07f;
    }
    switch (hw) {
    case HW_COIF:   /* linen hugging the head */
        cut(b, CUT_FACE, rz * 0.35f, Y + 0.075f);
        ellipsoid_band(b, (Vector3){ 0, Y + 0.01f, -0.01f }, rx * 1.14f, ry * 1.1f, rz * 1.12f, 14, 7, -0.75f, PI / 2, c->hat);
        cut(b, CUT_NONE, 0, 0);
        crown = Y + ry * 1.1f + 0.01f;
        break;
    case HW_HOOD: {  /* hood, a point down the back, and a short cape over the shoulders */
        cut(b, CUT_FACE, rz * 0.25f, Y + 0.09f);
        ellipsoid_band(b, (Vector3){ 0, Y + 0.015f, -0.03f }, rx * 1.32f, ry * 1.2f, rz * 1.25f, 14, 7, -0.8f, PI / 2, c->hat);
        b->inward = true;   /* the lining, seen round the face */
        ellipsoid_band(b, (Vector3){ 0, Y + 0.015f, -0.03f }, rx * 1.3f, ry * 1.18f, rz * 1.23f, 14, 7, -0.8f, PI / 2, ColorBrightness(c->hat, -0.55f));
        b->inward = false;
        cut(b, CUT_NONE, 0, 0);
        b->m = MatrixMultiply(MatrixRotateX(-2.75f), MatrixTranslate(0, Y + 0.04f, -0.14f));
        prism(b, (Vector3){ 0 }, 0.3f, 0.05f, 0.045f, 0.012f, 0.012f, 8, 0, ColorBrightness(c->hat, -0.04f));
        b->m = MatrixIdentity();
        crown = Y + ry * 1.2f + 0.02f;
    } break;
    case HW_CAP:    /* a soft cap with a brim, worn a little to one side */
        prism(b, (Vector3){ 0.01f, crown - 0.045f, 0 }, 0.025f, rx * 1.28f, rz * 1.22f, rx * 1.24f, rz * 1.18f, 14, 0, ColorBrightness(c->hat, -0.1f));
        ellipsoid_band(b, (Vector3){ 0.012f, crown - 0.025f, -0.005f }, rx * 1.08f, 0.075f, rz * 1.05f, 14, 4, 0, PI / 2, c->hat);
        crown += 0.05f;
        break;
    case HW_TURBAN:
        prism(b, (Vector3){ 0, crown - 0.07f, 0 }, 0.06f, rx * 1.3f, rz * 1.3f, rx * 1.36f, rz * 1.33f, 14, 0, c->hat);
        prism(b, (Vector3){ 0, crown - 0.01f, -0.005f }, 0.05f, rx * 1.32f, rz * 1.3f, rx * 1.05f, rz * 1.05f, 14, PI / 14, ColorBrightness(c->hat, -0.12f));
        ellipsoid_band(b, (Vector3){ 0, crown + 0.04f, -0.01f }, rx * 0.86f, 0.05f, rz * 0.86f, 14, 3, 0, PI / 2, c->hat);
        if (hsh(s, 24) % 2) ellipsoid(b, (Vector3){ 0, crown - 0.035f, rz * 1.36f }, 0.016f, 0.016f, 0.012f, 6, 4, (Color){ 200, 50, 70, 255 });
        crown += 0.09f;
        break;
    case HW_FUR_HAT:
        prism(b, (Vector3){ 0, crown - 0.05f, 0 }, 0.13f, rx * 1.02f, rz * 1.02f, rx * 0.95f, rz * 0.95f, 12, 0, c->hat);
        ellipsoid_band(b, (Vector3){ 0, crown + 0.08f, 0 }, rx * 0.95f, 0.03f, rz * 0.95f, 12, 2, 0, PI / 2, c->hat);
        prism(b, (Vector3){ 0, crown - 0.07f, 0 }, 0.065f, rx * 1.3f, rz * 1.3f, rx * 1.3f, rz * 1.3f, 12, 0, (Color){ 128, 98, 70, 255 });
        crown += 0.11f;
        break;
    case HW_HELM: { /* a conical helm with a nasal, over a mail coif */
        Color mail = ColorBrightness(c->steel, -0.25f);
        cut(b, CUT_FACE, rz * 0.3f, Y + 0.06f);
        ellipsoid_band(b, (Vector3){ 0, Y, -0.015f }, rx * 1.18f, ry * 1.12f, rz * 1.12f, 14, 5, -0.75f, 0.3f, mail);
        b->inward = true;
        ellipsoid_band(b, (Vector3){ 0, Y, -0.015f }, rx * 1.16f, ry * 1.1f, rz * 1.1f, 14, 5, -0.75f, 0.3f, ColorBrightness(mail, -0.5f));
        b->inward = false;
        cut(b, CUT_NONE, 0, 0);
        prism(b, (Vector3){ 0, Y + 0.03f, 0 }, 0.17f, rx * 1.22f, rz * 1.22f, 0.006f, 0.006f, 12, 0, c->steel);
        prism(b, (Vector3){ 0, Y + 0.02f, 0 }, 0.025f, rx * 1.27f, rz * 1.27f, rx * 1.27f, rz * 1.27f, 12, 0, ColorBrightness(c->steel, -0.2f));
        box(b, (Vector3){ 0, Y - 0.005f, rz * 1.22f }, (Vector3){ 0.02f, 0.09f, 0.016f }, ColorBrightness(c->steel, -0.2f));
        crown = Y + 0.2f;
    } break;
    default: break;
    }
    *top = crown;
}

/* The thing they carry in the right hand; the hand is at (0, -ARM_LEN, 0)
 * from the shoulder, in arm space. */
static void build_prop(Builder *b, int prof, const PortraitColors *c)
{
    Vector3 hand = { 0, -ARM_LEN - 0.02f, 0.02f };
    Color wood = { 120, 86, 56, 255 };
    switch (prof) {
    case PROF_FARMER:        /* a staff */
    case PROF_HORSE_TRADER:
        prism(b, (Vector3){ 0, -ARM_LEN - 0.5f, 0.03f }, 1.25f, 0.018f, 0.018f, 0.016f, 0.016f, 8, 0, wood);
        if (prof == PROF_FARMER) {   /* a sickle at the top */
            box(b, (Vector3){ 0.05f, -ARM_LEN + 0.74f, 0.03f }, (Vector3){ 0.1f, 0.018f, 0.012f }, c->steel);
        }
        break;
    case PROF_SOLDIER:       /* a spear */
        prism(b, (Vector3){ 0, -ARM_LEN - 0.55f, 0.03f }, 1.75f, 0.016f, 0.016f, 0.016f, 0.016f, 8, 0, wood);
        prism(b, (Vector3){ 0, -ARM_LEN + 1.2f, 0.03f }, 0.16f, 0.03f, 0.012f, 0.002f, 0.002f, 4, 0, c->steel);
        prism(b, (Vector3){ 0, -ARM_LEN + 1.18f, 0.03f }, 0.025f, 0.022f, 0.022f, 0.02f, 0.02f, 8, 0, ColorBrightness(c->steel, -0.3f));
        break;
    case PROF_BLACKSMITH:    /* a hammer */
        prism(b, (Vector3){ 0, hand.y - 0.05f, hand.z }, 0.3f, 0.014f, 0.014f, 0.014f, 0.014f, 8, 0, wood);
        box(b, (Vector3){ 0, hand.y + 0.25f, hand.z + 0.01f }, (Vector3){ 0.05f, 0.05f, 0.12f }, (Color){ 80, 82, 88, 255 });
        break;
    case PROF_SCRIBE:        /* a ledger */
    case PROF_MERCHANT:
        box(b, (Vector3){ 0.01f, hand.y + 0.02f, hand.z + 0.06f }, (Vector3){ 0.04f, 0.2f, 0.15f }, prof == PROF_SCRIBE ? (Color){ 140, 60, 50, 255 } : (Color){ 104, 70, 46, 255 });
        box(b, (Vector3){ 0.012f, hand.y + 0.02f, hand.z + 0.06f }, (Vector3){ 0.042f, 0.18f, 0.13f }, c->linen);
        break;
    case PROF_APOTHECARY:    /* a bottle */
        prism(b, (Vector3){ 0, hand.y - 0.07f, hand.z + 0.03f }, 0.1f, 0.04f, 0.04f, 0.035f, 0.035f, 10, 0, (Color){ 150, 200, 140, 255 });
        prism(b, (Vector3){ 0, hand.y + 0.03f, hand.z + 0.03f }, 0.05f, 0.014f, 0.014f, 0.014f, 0.014f, 8, 0, (Color){ 150, 110, 70, 255 });
        break;
    case PROF_WEAVER:        /* a bolt of cloth held upright */
        prism(b, (Vector3){ 0.01f, hand.y - 0.26f, hand.z + 0.05f }, 0.5f, 0.05f, 0.05f, 0.05f, 0.05f, 10, 0, c->realm);
        prism(b, (Vector3){ 0.01f, hand.y - 0.27f, hand.z + 0.05f }, 0.52f, 0.015f, 0.015f, 0.015f, 0.015f, 6, 0, (Color){ 120, 86, 56, 255 });
        break;
    case PROF_INNKEEPER:     /* a jug */
        prism(b, (Vector3){ 0, hand.y - 0.1f, hand.z + 0.04f }, 0.16f, 0.055f, 0.055f, 0.045f, 0.045f, 10, 0, (Color){ 176, 120, 84, 255 });
        break;
    case PROF_JEWELLER:      /* a small casket */
        box(b, (Vector3){ 0, hand.y - 0.02f, hand.z + 0.06f }, (Vector3){ 0.1f, 0.07f, 0.12f }, (Color){ 110, 64, 40, 255 });
        box(b, (Vector3){ 0, hand.y + 0.02f, hand.z + 0.06f }, (Vector3){ 0.105f, 0.015f, 0.125f }, c->gold);
        break;
    case PROF_PRIEST:        /* a book */
        box(b, (Vector3){ 0.01f, hand.y + 0.02f, hand.z + 0.06f }, (Vector3){ 0.04f, 0.15f, 0.11f }, (Color){ 52, 44, 50, 255 });
        break;
    default: break;
    }
}

static int profession_art(int prof)
{
    if (prof < 0 || prof >= PROF_COUNT) return -1;
    if (!g_art[prof].tried) {
        g_art[prof].tried = true;
        char file[64], path[1200];
        snprintf(file, sizeof file, "%s", profession_name(prof));
        for (char *c = file; *c; c++) *c = *c == ' ' ? '_' : (char)tolower((unsigned char)*c);
        snprintf(path, sizeof path, "%sassets/traders/%s.glb", GetApplicationDirectory(), file);
        if (!FileExists(path)) snprintf(path, sizeof path, "%s/traders/%s.glb", ASSETS_DIR, file);
        if (FileExists(path)) {
            TraderArt *a = &g_art[prof];
            a->model = LoadModel(path);
            a->anims = LoadModelAnimations(path, &a->animCount);
            /* Lit like the built-in traders, the model's own colours and textures kept. */
            for (int m = 0; m < a->model.materialCount; m++) a->model.materials[m].shader = g_shader;
            /* Animations by name: "idle" and "walk" (any case, anywhere in the
             * name); else the first for both. */
            a->idle = a->walk = a->animCount > 0 ? 0 : -1;
            for (int i = 0; i < a->animCount; i++) {
                const char *n = TextToLower(a->anims[i].name);
                if (TextFindIndex(n, "walk") >= 0) a->walk = i;
                else if (TextFindIndex(n, "idle") >= 0) a->idle = i;
            }
            BoundingBox bb = GetModelBoundingBox(g_art[prof].model);
            float h = bb.max.y - bb.min.y;
            g_art[prof].scale = h > 0 ? 1.78f / h : 1.0f;
            g_art[prof].lift = -bb.min.y * g_art[prof].scale;
            g_art[prof].ok = true;
            TraceLog(LOG_INFO, "FIGURE: %s uses %s (%d triangles, %d animations, idle %s, walk %s)", profession_name(prof), path,
                     a->model.meshCount > 0 ? a->model.meshes[0].triangleCount : 0, a->animCount,
                     a->idle >= 0 ? a->anims[a->idle].name : "-", a->walk >= 0 ? a->anims[a->walk].name : "-");
        }
    }
    return g_art[prof].ok ? prof : -1;
}

/* Something sitting on the body's surface at height y, `out` beyond it. */
static float front_z(const Ring *prof, int n, float y, float out)
{
    float rx, rz;
    profile_at(prof, n, y, &rx, &rz);
    return rz + out;
}

static void build_body(Builder *b, const Ring *prof, int n, int profession, const PortraitColors *c, Color cloth, bool robe)
{
    Color belt = { 92, 66, 44, 255 }, fur = { 128, 96, 64, 255 }, red = { 176, 52, 52, 255 };
    loft(b, 0, 0, prof, n, BODY_SIDES, true, true);
    float rx, rz;

    switch (profession) {
    case PROF_FARMER: case PROF_HORSE_TRADER:   /* a rope belt */
        shell(b, prof, n, 0.955f, 0.985f, 0.01f, BODY_SIDES, ColorBrightness(cloth, -0.45f));
        break;
    case PROF_WEAVER:                           /* a sash in a bright dye */
        shell(b, prof, n, 0.93f, 1.01f, 0.01f, BODY_SIDES, c->realm);
        break;
    default:
        shell(b, prof, n, 0.94f, 1.0f, 0.009f, BODY_SIDES, belt);
        box(b, (Vector3){ 0, 0.97f, front_z(prof, n, 0.97f, 0.014f) }, (Vector3){ 0.04f, 0.045f, 0.012f }, c->gold);   /* buckle */
        break;
    }

    switch (profession) {
    case PROF_MERCHANT:      /* fur collar, a gold chain and a pendant */
        shell(b, prof, n, 1.28f, 1.45f, 0.016f, BODY_SIDES, fur);
        cut(b, CUT_FRONT, 0.0f, 0.17f);
        shell(b, prof, n, 1.19f, 1.215f, 0.012f, BODY_SIDES, c->gold);
        cut(b, CUT_NONE, 0, 0);
        box(b, (Vector3){ 0, 1.17f, front_z(prof, n, 1.17f, 0.016f) }, (Vector3){ 0.035f, 0.04f, 0.012f }, c->gold);
        break;
    case PROF_JEWELLER:
        shell(b, prof, n, 1.40f, 1.43f, 0.01f, BODY_SIDES, c->gold);
        cut(b, CUT_FRONT, 0.0f, 0.15f);
        shell(b, prof, n, 1.22f, 1.24f, 0.012f, BODY_SIDES, c->gold);
        cut(b, CUT_NONE, 0, 0);
        ellipsoid(b, (Vector3){ 0, 1.2f, front_z(prof, n, 1.2f, 0.014f) }, 0.018f, 0.022f, 0.01f, 6, 4, (Color){ 200, 50, 70, 255 });
        break;
    case PROF_BLACKSMITH:    /* an apron with a bib */
    case PROF_INNKEEPER: {
        Color apron = profession == PROF_INNKEEPER ? c->linen : (Color){ 104, 70, 46, 255 };
        cut(b, CUT_FRONT, 0.02f, 0.155f);
        shell(b, prof, n, 0.6f, 1.25f, 0.013f, BODY_SIDES, apron);
        cut(b, CUT_NONE, 0, 0);
    } break;
    case PROF_PRIEST:        /* white collar band and a gold cross */
        shell(b, prof, n, 1.42f, 1.45f, 0.012f, BODY_SIDES, c->linen);
        box(b, (Vector3){ 0, 1.2f, front_z(prof, n, 1.2f, 0.012f) }, (Vector3){ 0.022f, 0.11f, 0.012f }, c->gold);
        box(b, (Vector3){ 0, 1.22f, front_z(prof, n, 1.22f, 0.014f) }, (Vector3){ 0.07f, 0.02f, 0.012f }, c->gold);
        /* and a dark stole down the front */
        cut(b, CUT_FRONT, 0.06f, 0.09f);
        shell(b, prof, n, 0.5f, 1.42f, 0.006f, BODY_SIDES, mix(cloth, red, 0.5f));
        cut(b, CUT_NONE, 0, 0);
        break;
    case PROF_SOLDIER:       /* a linen tabard over the mail, red cross in front */
        cut(b, CUT_FRONT, 0.03f, 0.15f);
        shell(b, prof, n, 0.58f, 1.37f, 0.014f, BODY_SIDES, c->linen);
        cut(b, CUT_BACK, -0.03f, 0);
        shell(b, prof, n, 0.58f, 1.37f, 0.014f, BODY_SIDES, c->linen);
        cut(b, CUT_NONE, 0, 0);
        box(b, (Vector3){ 0, 1.1f, front_z(prof, n, 1.1f, 0.022f) }, (Vector3){ 0.045f, 0.34f, 0.01f }, red);
        box(b, (Vector3){ 0, 1.17f, front_z(prof, n, 1.17f, 0.024f) }, (Vector3){ 0.2f, 0.045f, 0.01f }, red);
        break;
    case PROF_APOTHECARY:    /* a satchel on the hip */
        profile_at(prof, n, 0.9f, &rx, &rz);
        box(b, (Vector3){ -(rx + 0.03f), 0.88f, 0.02f }, (Vector3){ 0.055f, 0.14f, 0.16f }, (Color){ 150, 110, 70, 255 });
        box(b, (Vector3){ -(rx + 0.035f), 0.93f, 0.02f }, (Vector3){ 0.058f, 0.04f, 0.165f }, (Color){ 120, 86, 56, 255 });
        break;
    case PROF_SCRIBE:        /* an ink horn at the belt */
        profile_at(prof, n, 0.92f, &rx, &rz);
        prism(b, (Vector3){ rx + 0.02f, 0.86f, 0.03f }, 0.1f, 0.012f, 0.012f, 0.026f, 0.026f, 8, 0, (Color){ 214, 196, 160, 255 });
        break;
    case PROF_HORSE_TRADER:  /* a riding cloak down the back */
        cut(b, CUT_BACK, -0.04f, 0);
        shell(b, prof, n, 0.8f, 1.42f, 0.025f, BODY_SIDES, mix(ColorBrightness(cloth, -0.25f), c->realm, 0.25f));
        cut(b, CUT_NONE, 0, 0);
        break;
    default: break;
    }
    (void)robe;
}

/* What hangs from the headwear onto the shoulders: a hood's short cape
 * with a dagged hem, or the helm's mail collar. Part of the body, so it
 * stays put when the head turns. */
static void build_mantle(Builder *b, const PortraitParts *p, const PortraitColors *c)
{
    if (p->headwear == HW_HOOD) {
        Color cape = ColorBrightness(c->hat, -0.06f), hem = ColorBrightness(cape, -0.1f);
        enum { SIDES = 20 };
        const float hemY = 1.25f, hrx = 0.25f, hrz = 0.178f, cz = -0.01f;
        /* Steep over the shoulders, then hanging nearly straight. */
        loft(b, 0, cz, (Ring[]){ { 1.51f, 0.09f, 0.085f, cape }, { 1.48f, 0.14f, 0.115f, cape }, { 1.445f, 0.195f, 0.15f, cape },
                                 { 1.405f, 0.235f, 0.17f, cape }, { 1.355f, 0.252f, 0.18f, cape }, { 1.29f, 0.252f, 0.18f, hem },
                                 { hemY, hrx, hrz, hem } }, 7, SIDES, false, false);
        for (int i = 0; i < SIDES; i++) {   /* dags: a pointed tongue under every face */
            float a0 = 2 * PI * i / SIDES, a1 = 2 * PI * (i + 1) / SIDES, am = (a0 + a1) * 0.5f;
            Vector3 v0 = { cosf(a0) * hrx, hemY, cz + sinf(a0) * hrz }, v1 = { cosf(a1) * hrx, hemY, cz + sinf(a1) * hrz };
            Vector3 tip = { cosf(am) * hrx * 0.985f, hemY - 0.055f, cz + sinf(am) * hrz * 0.985f };
            tri(b, v0, v1, tip, (Vector3){ 0, hemY, cz }, hem);
        }
    } else if (p->headwear == HW_HELM) {
        Color mail = ColorBrightness(c->steel, -0.25f);
        loft(b, 0, -0.01f, (Ring[]){ { 1.5f, 0.1f, 0.09f, mail }, { 1.45f, 0.165f, 0.13f, mail }, { 1.40f, 0.225f, 0.158f, mail },
                                     { 1.35f, 0.24f, 0.165f, mail } }, 4, 18, false, false);
    }
}

/* ------------------------------------------------------------ the face */

/* Where the face pieces sit, in figure space (the head mesh's). */
#define EYE_X    0.038f
#define EYE_Y    (HEAD_Y + 0.018f)
#define EYE_TOP  (HEAD_Y + 0.027f)
#define BROW_X   0.04f
#define BROW_Y   (HEAD_Y + 0.048f)
#define MOUTH_Y  (HEAD_Y - 0.07f)

/* Brow, lid and pupil are built at the origin and placed each frame; the
 * mouths are built in place. */
static void build_face(Builder *b, Figure3D *f, const PortraitParts *p, const PortraitColors *c)
{
    bool bald = p->hair == 8 || p->hair == 9;
    Color browC = bald ? ColorBrightness(c->skin, -0.35f) : ColorBrightness(c->hair, -0.1f);
    Color lip = mix(ColorBrightness(c->skin, -0.4f), (Color){ 150, 60, 60, 255 }, 0.35f);
    Color dark = { 40, 36, 40, 255 }, inside = { 70, 34, 38, 255 }, teeth = { 236, 232, 224, 255 };
    int unused = 0;
    box(b, (Vector3){ 0 }, (Vector3){ 0.038f, 0.009f, 0.012f }, browC);
    f->brow = finish(b, &unused);
    box(b, (Vector3){ 0, -0.5f, 0 }, (Vector3){ 0.034f, 1.0f, 0.004f }, ColorBrightness(c->skin, -0.04f));   /* top at 0, scaled in y */
    f->lid = finish(b, &unused);
    box(b, (Vector3){ 0 }, (Vector3){ 0.014f, 0.016f, 0.006f }, dark);
    f->pupil = finish(b, &unused);

    const float z = 0.104f;
    for (int m = 0; m < MOUTH_COUNT; m++) {
        switch (m) {
        case MOUTH_FLAT:
            box(b, (Vector3){ 0, MOUTH_Y, z }, (Vector3){ 0.045f, 0.01f, 0.012f }, lip);
            break;
        case MOUTH_TIGHT:   /* pressed thin */
            box(b, (Vector3){ 0, MOUTH_Y, z }, (Vector3){ 0.036f, 0.006f, 0.012f }, ColorBrightness(lip, -0.15f));
            break;
        case MOUTH_SMILE: case MOUTH_FROWN: {   /* a flat middle and corners turned up or down */
            float up = m == MOUTH_SMILE ? 1.0f : -1.0f;
            box(b, (Vector3){ 0, MOUTH_Y, z }, (Vector3){ 0.026f, 0.009f, 0.012f }, lip);
            for (int e = -1; e <= 1; e += 2) {
                b->m = MatrixMultiply(MatrixRotateZ(e * up * 0.65f), MatrixTranslate(e * 0.021f, MOUTH_Y + up * 0.006f, z - 0.001f));
                box(b, (Vector3){ 0 }, (Vector3){ 0.022f, 0.009f, 0.014f }, lip);
                b->m = MatrixIdentity();
            }
        } break;
        case MOUTH_GRIN:    /* open in a smile, teeth showing */
            box(b, (Vector3){ 0, MOUTH_Y - 0.002f, z }, (Vector3){ 0.04f, 0.016f, 0.012f }, inside);
            box(b, (Vector3){ 0, MOUTH_Y + 0.003f, z + 0.002f }, (Vector3){ 0.034f, 0.005f, 0.01f }, teeth);
            for (int e = -1; e <= 1; e += 2) {
                b->m = MatrixMultiply(MatrixRotateZ(e * 0.65f), MatrixTranslate(e * 0.025f, MOUTH_Y + 0.007f, z - 0.001f));
                box(b, (Vector3){ 0 }, (Vector3){ 0.018f, 0.009f, 0.014f }, lip);
                b->m = MatrixIdentity();
            }
            break;
        case MOUTH_OPEN:    /* speaking, or shouting */
            box(b, (Vector3){ 0, MOUTH_Y - 0.004f, z - 0.001f }, (Vector3){ 0.03f, 0.024f, 0.012f }, inside);
            box(b, (Vector3){ 0, MOUTH_Y + 0.008f, z + 0.001f }, (Vector3){ 0.032f, 0.006f, 0.012f }, lip);
            box(b, (Vector3){ 0, MOUTH_Y - 0.016f, z + 0.001f }, (Vector3){ 0.03f, 0.006f, 0.012f }, lip);
            break;
        }
        f->mouth[m] = finish(b, &unused);
    }
    f->hasFace = true;
}

FaceShape figure3d_face(Expression e)
{
    switch (e) {
    case EXPR_PLEASED:     return (FaceShape){ .browL = 0.004f, .browR = 0.004f, .browTilt = 0.08f, .lid = 0.2f, .mouth = MOUTH_SMILE };
    case EXPR_SMILING:     return (FaceShape){ .browL = 0.006f, .browR = 0.006f, .browTilt = 0.05f, .lid = 0.38f, .mouth = MOUTH_GRIN };
    case EXPR_DOUBTFUL:    return (FaceShape){ .browL = 0.009f, .browR = -0.002f, .browTilt = 0.0f, .lid = 0.25f, .lookX = -0.004f,
                                               .mouthX = 0.006f, .mouthTilt = -0.14f, .mouth = MOUTH_TIGHT };
    case EXPR_STERN:       return (FaceShape){ .browL = -0.004f, .browR = -0.004f, .browTilt = -0.28f, .lid = 0.36f, .mouth = MOUTH_TIGHT };
    case EXPR_THINKING:    return (FaceShape){ .browL = 0.007f, .browR = 0.001f, .browTilt = 0.12f, .lid = 0.1f, .lookX = 0.004f, .lookY = 0.004f,
                                               .mouthX = -0.005f, .mouthTilt = 0.1f, .mouth = MOUTH_FLAT };
    case EXPR_ANGRY:       return (FaceShape){ .browL = -0.006f, .browR = -0.006f, .browTilt = -0.5f, .lid = 0.3f, .mouth = MOUTH_OPEN };
    case EXPR_TURNED_AWAY: return (FaceShape){ .browL = -0.002f, .browR = -0.002f, .browTilt = -0.15f, .lid = 0.5f, .lookX = -0.005f, .mouth = MOUTH_FROWN };
    default:               return (FaceShape){ .lid = 0.12f, .mouth = MOUTH_FLAT };
    }
}

const char *figure3d_expression_name(Expression e)
{
    static const char *NAMES[EXPR_COUNT] = { "neutral", "pleased", "doubtful", "stern", "thinking", "angry", "smiling", "turned away" };
    return e >= 0 && e < EXPR_COUNT ? NAMES[e] : "?";
}

static bool g_noBlink;   /* still frames for the face sheet */

static void draw_face(const Figure3D *f, Matrix head, const FaceShape *fs, float t)
{
    if (!f->hasFace) return;
    float lid = Clamp(fs->lid, 0, 1);
    float period = 3.2f + (f->seed % 7) * 0.4f, ph = fmodf(t, period);
    if (!g_noBlink && ph < 0.14f) lid = fmaxf(lid, 1.0f - fabsf(ph - 0.07f) / 0.07f);   /* a blink */
    for (int e = -1; e <= 1; e += 2) {
        float x = e * EYE_X, raise = e > 0 ? fs->browL : fs->browR;
        Matrix m = MatrixMultiply(MatrixRotateZ(-e * fs->browTilt), MatrixTranslate(e * BROW_X, BROW_Y + raise, 0.096f));
        DrawMesh(f->brow, g_material, MatrixMultiply(m, head));
        m = MatrixTranslate(x - e * 0.002f + fs->lookX, EYE_Y + fs->lookY, 0.1065f);
        DrawMesh(f->pupil, g_material, MatrixMultiply(m, head));
        if (lid > 0.02f) {
            m = MatrixMultiply(MatrixScale(1, 0.019f * lid, 1), MatrixTranslate(x, EYE_TOP, 0.1105f));
            DrawMesh(f->lid, g_material, MatrixMultiply(m, head));
        }
    }
    int mouth = fs->mouth >= 0 && fs->mouth < MOUTH_COUNT ? fs->mouth : MOUTH_FLAT;
    Matrix m = MatrixMultiply(MatrixMultiply(MatrixTranslate(0, -MOUTH_Y, 0), MatrixRotateZ(fs->mouthTilt)), MatrixTranslate(fs->mouthX, MOUTH_Y, 0));
    DrawMesh(f->mouth[mouth], g_material, MatrixMultiply(m, head));
}

/* ------------------------------------------------------------ the wasteland's wardrobe */

typedef enum { WH_BARE, WH_BANDANA, WH_BALLCAP, WH_COWBOY, WH_BEANIE, WH_GOGGLES, WH_HARDHAT, WH_PADDED } WasteHat;

static bool waste_figure(const Npc *n) { return n->book == TRADES_WASTELAND; }
static bool waste_player(const Npc *n) { return n->city < 0 && !n->traveller; }     /* the map's figure of you */

static Color one_of(const Color *list, int n, uint32_t s, uint32_t salt) { return list[hsh(s, salt) % (uint32_t)n]; }

static WasteHat waste_hat_of(const Npc *n)
{
    static const WasteHat USUAL[PROF_COUNT][3] = {
        [PROF_MERCHANT] = { WH_COWBOY, WH_GOGGLES, WH_BALLCAP },   [PROF_BLACKSMITH] = { WH_BALLCAP, WH_BANDANA, WH_GOGGLES },
        [PROF_WEAVER] = { WH_BANDANA, WH_BEANIE, WH_BARE },        [PROF_FARMER] = { WH_COWBOY, WH_COWBOY, WH_BALLCAP },
        [PROF_INNKEEPER] = { WH_BARE, WH_BANDANA, WH_BALLCAP },    [PROF_APOTHECARY] = { WH_BARE, WH_GOGGLES, WH_BEANIE },
        [PROF_PRIEST] = { WH_COWBOY, WH_BARE, WH_COWBOY },         [PROF_SCRIBE] = { WH_BEANIE, WH_BARE, WH_BALLCAP },
        [PROF_SOLDIER] = { WH_PADDED, WH_PADDED, WH_HARDHAT },     [PROF_JEWELLER] = { WH_COWBOY, WH_BARE, WH_BARE },
        [PROF_HORSE_TRADER] = { WH_BALLCAP, WH_BANDANA, WH_GOGGLES },
    };
    if (waste_player(n)) return WH_GOGGLES;
    return USUAL[n->profession % PROF_COUNT][hsh(n->seed, 60) % 3];
}

/* On top of a bare head with its hair; everything clears the hair (1.12 x the skull). */
static void waste_hat(Builder *b, WasteHat hat, Color cloth, float rx, float ry, uint32_t s, float *top)
{
    const float Y = HEAD_Y, rz = 0.112f, brow = Y + 0.062f;
    const Color dark = { 44, 42, 46, 255 }, lens = { 214, 142, 58, 255 }, strap = { 74, 54, 42, 255 };
    Color shadow = ColorBrightness(cloth, -0.25f);
    float r = rx * 1.18f, d = rz * 1.18f;
    switch (hat) {
    case WH_BANDANA:    /* tied at the back */
        ellipsoid_band(b, (Vector3){ 0, Y + 0.01f, -0.006f }, r, ry * 1.14f, d, 14, 4, 0.4f, PI / 2, cloth);
        prism(b, (Vector3){ 0, brow - 0.012f, -0.006f }, 0.03f, r * 0.96f, d * 0.96f, r * 0.94f, d * 0.94f, 14, 0, shadow);
        for (int e = -1; e <= 1; e += 2) {
            b->m = MatrixMultiply(MatrixRotateZ(e * 0.35f), MatrixTranslate(e * 0.02f, brow - 0.04f, -d - 0.012f));
            box(b, (Vector3){ 0 }, (Vector3){ 0.03f, 0.1f, 0.012f }, cloth);
            b->m = MatrixIdentity();
        }
        *top = Y + ry * 1.15f;
        break;
    case WH_BALLCAP:
        ellipsoid_band(b, (Vector3){ 0, Y + 0.012f, -0.006f }, r, ry * 1.18f, d, 14, 4, 0.36f, PI / 2, cloth);
        cut(b, CUT_FRONT, 0.03f, 1);
        prism(b, (Vector3){ 0, brow - 0.006f, 0.05f }, 0.014f, rx * 0.95f, 0.16f, rx * 0.95f, 0.16f, 14, 0, shadow);
        cut(b, CUT_NONE, 0, 0);
        box(b, (Vector3){ 0, brow + 0.05f, d * 0.93f }, (Vector3){ 0.05f, 0.035f, 0.012f }, (Color){ 222, 210, 184, 255 });     /* somebody's old logo */
        *top = Y + ry * 1.19f;
        break;
    case WH_COWBOY:     /* a brim turned up at the sides, a creased crown */
        prism(b, (Vector3){ 0, brow, 0 }, 0.013f, rx * 2.0f, rz * 2.05f, rx * 2.05f, rz * 2.1f, 18, 0, shadow);
        for (int e = -1; e <= 1; e += 2) {
            b->m = MatrixMultiply(MatrixRotateZ(e * 0.7f), MatrixTranslate(e * rx * 2.0f, brow + 0.022f, 0));
            box(b, (Vector3){ 0 }, (Vector3){ 0.06f, 0.013f, rz * 2.3f }, shadow);
            b->m = MatrixIdentity();
        }
        prism(b, (Vector3){ 0, brow + 0.008f, 0 }, 0.12f, r, d, rx * 0.92f, rz * 0.98f, 14, 0, cloth);
        prism(b, (Vector3){ 0, brow + 0.012f, 0 }, 0.024f, r * 1.02f, d * 1.02f, r * 1.0f, d * 1.0f, 14, 0, strap);
        for (int e = -1; e <= 1; e += 2) ellipsoid(b, (Vector3){ e * rx * 0.45f, brow + 0.125f, 0 }, rx * 0.46f, 0.024f, rz * 0.9f, 8, 4, cloth);
        *top = brow + 0.15f;
        break;
    case WH_BEANIE:
        ellipsoid_band(b, (Vector3){ 0, Y + 0.015f, -0.006f }, r, ry * 1.22f, d, 14, 5, 0.35f, PI / 2, cloth);
        prism(b, (Vector3){ 0, brow - 0.015f, -0.006f }, 0.045f, r * 1.0f, d * 1.0f, r * 1.0f, d * 1.0f, 14, 0, shadow);
        *top = Y + ry * 1.23f;
        break;
    case WH_GOGGLES:    /* pushed up on the forehead */
        prism(b, (Vector3){ 0, brow + 0.004f, -0.004f }, 0.022f, rx * 1.1f, rz * 1.1f, rx * 1.08f, rz * 1.08f, 14, 0, strap);
        for (int e = -1; e <= 1; e += 2) {
            b->m = MatrixMultiply(MatrixRotateX(PI / 2), MatrixTranslate(e * 0.037f, brow + 0.016f, rz * 0.92f));
            prism(b, (Vector3){ 0 }, 0.035f, 0.034f, 0.028f, 0.034f, 0.028f, 10, 0, dark);
            prism(b, (Vector3){ 0, 0.03f, 0 }, 0.009f, 0.026f, 0.02f, 0.026f, 0.02f, 10, 0, lens);
            b->m = MatrixIdentity();
        }
        break;
    case WH_HARDHAT:
        ellipsoid_band(b, (Vector3){ 0, Y + 0.025f, 0 }, r * 1.06f, ry * 1.22f, d * 1.08f, 14, 5, 0.25f, PI / 2, cloth);
        prism(b, (Vector3){ 0, brow - 0.006f, 0.014f }, 0.013f, r * 1.22f, d * 1.32f, r * 1.2f, d * 1.3f, 14, 0, cloth);
        box(b, (Vector3){ 0, Y + ry * 1.2f + 0.022f, 0 }, (Vector3){ 0.03f, 0.018f, 0.16f }, shadow);
        *top = Y + ry * 1.22f + 0.035f;
        break;
    case WH_PADDED:     /* a football helmet, bars and all */
        cut(b, CUT_FACE, rz * 0.35f, brow);
        ellipsoid_band(b, (Vector3){ 0, Y + 0.01f, -0.008f }, rx * 1.34f, ry * 1.27f, rz * 1.32f, 16, 8, -0.62f, PI / 2, cloth);
        b->inward = true;
        ellipsoid_band(b, (Vector3){ 0, Y + 0.01f, -0.008f }, rx * 1.31f, ry * 1.24f, rz * 1.29f, 16, 8, -0.62f, PI / 2, dark);
        b->inward = false;
        cut(b, CUT_FRONT, -0.01f, 1);   /* the brow, a clean edge over the opening */
        prism(b, (Vector3){ 0, brow - 0.012f, -0.008f }, 0.045f, rx * 1.36f, rz * 1.34f, rx * 1.26f, rz * 1.24f, 16, 0, ColorBrightness(cloth, -0.12f));
        cut(b, CUT_NONE, 0, 0);
        for (int k = 0; k < 9; k++) {   /* a stripe over the top */
            float a = 0.62f + (PI - 0.62f - 0.3f) * ((float)k + 0.5f) / 9;
            b->m = MatrixMultiply(MatrixRotateX(PI / 2 - a), MatrixTranslate(0, Y + 0.01f + sinf(a) * ry * 1.27f, -0.008f + cosf(a) * rz * 1.32f));
            box(b, (Vector3){ 0 }, (Vector3){ 0.04f, 0.012f, 0.05f }, (Color){ 220, 212, 190, 255 });
        }
        b->m = MatrixIdentity();
        cut(b, CUT_NONE, 0, 0);
        for (int k = 0; k < 2; k++) {
            float y = Y - 0.045f - 0.045f * (float)k;
            box(b, (Vector3){ 0, y, rz * 1.5f }, (Vector3){ 0.17f, 0.012f, 0.012f }, (Color){ 176, 176, 180, 255 });
            for (int e = -1; e <= 1; e += 2) box(b, (Vector3){ e * 0.112f, y, rz * 0.93f }, (Vector3){ 0.012f, 0.012f, 0.14f }, (Color){ 176, 176, 180, 255 });
        }
        *top = Y + ry * 1.28f;
        break;
    default: break;
    }
    (void)s;
}

static void waste_prop(Builder *b, const Npc *n, const PortraitColors *c)
{
    Vector3 hand = { 0, -ARM_LEN - 0.02f, 0.02f };
    const Color wood = { 126, 92, 60, 255 }, steel = { 150, 152, 156, 255 }, dark = { 48, 46, 50, 255 }, rust = { 142, 84, 52, 255 };
    if (waste_player(n)) return;
    switch (n->profession) {
    case PROF_MERCHANT:         /* a clipboard */
        box(b, (Vector3){ 0.01f, hand.y + 0.03f, hand.z + 0.07f }, (Vector3){ 0.012f, 0.24f, 0.18f }, wood);
        box(b, (Vector3){ -0.002f, hand.y + 0.02f, hand.z + 0.07f }, (Vector3){ 0.012f, 0.2f, 0.15f }, c->linen);
        box(b, (Vector3){ 0, hand.y + 0.145f, hand.z + 0.07f }, (Vector3){ 0.026f, 0.02f, 0.06f }, steel);
        break;
    case PROF_BLACKSMITH:       /* a wrench */
        box(b, (Vector3){ 0, hand.y + 0.1f, hand.z }, (Vector3){ 0.02f, 0.34f, 0.034f }, steel);
        for (int e = -1; e <= 1; e += 2) box(b, (Vector3){ 0, hand.y + 0.29f, hand.z + e * 0.03f }, (Vector3){ 0.026f, 0.07f, 0.026f }, steel);
        break;
    case PROF_FARMER:           /* a pitchfork */
        prism(b, (Vector3){ 0, -ARM_LEN - 0.55f, 0.03f }, 1.35f, 0.016f, 0.016f, 0.016f, 0.016f, 8, 0, wood);
        box(b, (Vector3){ 0, -ARM_LEN + 0.8f, 0.03f }, (Vector3){ 0.17f, 0.018f, 0.014f }, rust);
        for (int k = -1; k <= 1; k++) box(b, (Vector3){ k * 0.076f, -ARM_LEN + 0.9f, 0.03f }, (Vector3){ 0.013f, 0.2f, 0.013f }, rust);
        break;
    case PROF_INNKEEPER:        /* a bottle of something */
        prism(b, (Vector3){ 0, hand.y - 0.1f, hand.z + 0.03f }, 0.15f, 0.036f, 0.036f, 0.034f, 0.034f, 10, 0, (Color){ 150, 92, 40, 255 });
        prism(b, (Vector3){ 0, hand.y + 0.05f, hand.z + 0.03f }, 0.09f, 0.014f, 0.014f, 0.013f, 0.013f, 8, 0, (Color){ 150, 92, 40, 255 });
        break;
    case PROF_SCRIBE:           /* a two-way radio */
        box(b, (Vector3){ 0, hand.y + 0.02f, hand.z + 0.04f }, (Vector3){ 0.05f, 0.17f, 0.07f }, dark);
        box(b, (Vector3){ -0.027f, hand.y + 0.05f, hand.z + 0.04f }, (Vector3){ 0.004f, 0.05f, 0.05f }, (Color){ 122, 172, 92, 255 });
        prism(b, (Vector3){ 0, hand.y + 0.1f, hand.z + 0.06f }, 0.34f, 0.006f, 0.006f, 0.004f, 0.004f, 6, 0, steel);
        break;
    case PROF_SOLDIER:          /* a bat with nails in */
        prism(b, (Vector3){ 0, hand.y - 0.08f, hand.z }, 0.78f, 0.017f, 0.017f, 0.036f, 0.036f, 8, 0, wood);
        for (int k = 0; k < 6; k++) {
            float y = hand.y + 0.42f + 0.045f * (float)k;
            box(b, (Vector3){ 0, y, hand.z }, k % 2 ? (Vector3){ 0.14f, 0.007f, 0.007f } : (Vector3){ 0.007f, 0.007f, 0.14f }, steel);
        }
        break;
    case PROF_JEWELLER:         /* a tin lunch box */
        box(b, (Vector3){ 0, hand.y - 0.09f, hand.z + 0.02f }, (Vector3){ 0.09f, 0.15f, 0.22f }, (Color){ 162, 60, 52, 255 });
        box(b, (Vector3){ 0, hand.y - 0.06f, hand.z + 0.02f }, (Vector3){ 0.094f, 0.02f, 0.224f }, steel);
        box(b, (Vector3){ 0, hand.y + 0.005f, hand.z + 0.02f }, (Vector3){ 0.02f, 0.02f, 0.1f }, dark);
        break;
    case PROF_HORSE_TRADER:     /* a tire iron, the four-way sort */
        box(b, (Vector3){ 0, hand.y + 0.06f, hand.z }, (Vector3){ 0.02f, 0.44f, 0.02f }, rust);
        box(b, (Vector3){ 0, hand.y + 0.12f, hand.z }, (Vector3){ 0.02f, 0.02f, 0.4f }, rust);
        break;
    default: build_prop(b, n->profession, c); break;     /* a bottle, a bolt of cloth and a book haven't changed */
    }
}

/* A straight-edged panel lying on the front of the body, `off` out from it. */
static void panel(Builder *b, const Ring *prof, int n, float cx, float half, float lo, float hi, float off, Color col)
{
    enum { COLS = 6 };
    float ys[20];
    int ny = 0;
    ys[ny++] = lo;
    for (int i = 0; i < n && ny < 19; i++) if (prof[i].y > lo + 0.004f && prof[i].y < hi - 0.004f) ys[ny++] = prof[i].y;
    ys[ny++] = hi;
    for (int j = 0; j + 1 < ny; j++)
        for (int i = 0; i < COLS; i++) {
            Vector3 v[4];
            for (int k = 0; k < 4; k++) {
                float y = ys[j + (k == 2 || k == 3)], x = cx + half * (2.0f * (float)(i + (k == 1 || k == 2)) / COLS - 1), rx, rz;
                profile_at(prof, n, y, &rx, &rz);
                float u = x / (rx + off);
                v[k] = (Vector3){ x, y, (rz + off) * sqrtf(fmaxf(0, 1 - u * u)) };
            }
            quad(b, v[0], v[1], v[2], v[3], (Vector3){ 0, (ys[j] + ys[j + 1]) * 0.5f, -0.5f }, col);
        }
}

/* Jackets to the hip (or a duster to the knee), open over a shirt; jeans and boots. */
static void build_waste_figure(Builder *b, Figure3D *f, const Npc *n, PortraitParts p, PortraitColors c)
{
    static const Color DENIM[] = { { 70, 88, 112, 255 }, { 56, 68, 88, 255 }, { 92, 104, 118, 255 }, { 84, 76, 62, 255 }, { 62, 60, 58, 255 } };
    static const Color COATS[] = { { 112, 82, 56, 255 }, { 88, 92, 66, 255 }, { 124, 70, 50, 255 }, { 78, 80, 84, 255 }, { 140, 118, 82, 255 }, { 82, 98, 106, 255 } };
    static const Color SHIRTS[] = { { 186, 172, 146, 255 }, { 152, 78, 62, 255 }, { 120, 132, 116, 255 }, { 88, 84, 88, 255 }, { 176, 138, 84, 255 } };
    static const Color HATS[] = { { 150, 120, 82, 255 }, { 92, 74, 58, 255 }, { 72, 72, 76, 255 }, { 142, 62, 50, 255 }, { 86, 104, 88, 255 } };
    const Color boot = { 58, 44, 36, 255 }, leather = { 92, 64, 44, 255 }, steel = { 150, 152, 156, 255 }, rubber = { 46, 45, 48, 255 };
    uint32_t s = n->seed;
    int prof = n->profession;
    bool you = waste_player(n), duster = !you && (prof == PROF_MERCHANT || prof == PROF_PRIEST || prof == PROF_APOTHECARY);
    Color jeans = one_of(DENIM, 5, s, 61), coat = one_of(COATS, 6, s, 62), shirt = one_of(SHIRTS, 5, s, 63), hatC = one_of(HATS, 5, s, 64);
    WasteHat hat = waste_hat_of(n);
    if (you) { coat = (Color){ 104, 62, 42, 255 }; shirt = (Color){ 196, 184, 158, 255 }; jeans = DENIM[0]; }
    else switch (prof) {
    case PROF_BLACKSMITH:   coat = jeans = one_of((Color[]){ { 72, 84, 102, 255 }, { 96, 90, 76, 255 } }, 2, s, 65); break;    /* coveralls */
    case PROF_FARMER:       coat = one_of((Color[]){ { 156, 74, 60, 255 }, { 96, 118, 100, 255 }, { 176, 150, 104, 255 } }, 3, s, 65); jeans = DENIM[hsh(s, 66) % 2]; break;
    case PROF_INNKEEPER:    coat = shirt; break;
    case PROF_APOTHECARY:   coat = (Color){ 196, 190, 174, 255 }; break;
    case PROF_PRIEST:       coat = shirt = (Color){ 50, 47, 52, 255 }; hatC = (Color){ 44, 42, 46, 255 }; break;
    case PROF_SOLDIER:      coat = (Color){ 84, 88, 68, 255 }; hatC = hat == WH_HARDHAT ? (Color){ 214, 162, 54, 255 } : mix(c.realm, rubber, 0.35f); break;
    case PROF_JEWELLER:     coat = one_of((Color[]){ { 108, 54, 74, 255 }, { 62, 84, 104, 255 }, { 118, 96, 50, 255 } }, 3, s, 65); break;
    default: break;
    }
    float bulk = 1.0f + ((int)(hsh(s, 30) % 5) - 2) * 0.04f;

    Ring ring[16];
    int rn = 0;
    static const float BODY[][3] = {
        { 0.80f, 0.205f, 0.16f }, { 0.97f, 0.195f, 0.15f }, { 1.12f, 0.208f, 0.153f }, { 1.27f, 0.22f, 0.15f }, { 1.35f, 0.215f, 0.144f },
        { 1.40f, 0.19f, 0.128f }, { 1.435f, 0.12f, 0.095f }, { 1.46f, 0.07f, 0.068f },
    };
    if (duster) ring[rn++] = (Ring){ 0.42f, 0.26f, 0.215f, ColorBrightness(coat, -0.2f) };
    for (int i = 0; i < 8; i++) ring[rn++] = (Ring){ BODY[i][0], BODY[i][1] * (BODY[i][0] < 1.25f ? bulk : 1), BODY[i][2] * (BODY[i][0] < 1.25f ? bulk : 1), i || duster ? coat : ColorBrightness(coat, -0.2f) };
    loft(b, 0, 0, ring, rn, BODY_SIDES, true, true);
#define PATCH(y, x, w, h, ...) box(b, (Vector3){ (x), (y), front_z(ring, rn, (y), 0.0f) * sqrtf(fmaxf(0, 1 - ((x) / 0.215f) * ((x) / 0.215f))) + 0.008f }, (Vector3){ (w), (h), 0.014f }, (__VA_ARGS__))
#define STRIP(lo, hi, half, off, ...) panel(b, ring, rn, 0, (half), (lo), (hi), (off) + 0.004f, (__VA_ARGS__))

    bool open = you || prof == PROF_MERCHANT || prof == PROF_WEAVER || prof == PROF_APOTHECARY || prof == PROF_SCRIBE || prof == PROF_JEWELLER || prof == PROF_HORSE_TRADER;
    if (open) {
        STRIP(duster ? 0.86f : 0.82f, 1.43f, 0.062f, 0.005f, shirt);
        for (int e = -1; e <= 1; e += 2) {      /* lapels */
            b->m = MatrixMultiply(MatrixRotateZ(e * -0.16f), MatrixTranslate(e * 0.076f, 1.29f, front_z(ring, rn, 1.29f, 0.0f) * 0.945f + 0.008f));
            box(b, (Vector3){ 0 }, (Vector3){ 0.042f, 0.2f, 0.018f }, ColorBrightness(coat, -0.22f));
            b->m = MatrixIdentity();
        }
    }
    if (!duster) {      /* a belt */
        shell(b, ring, rn, 0.87f, 0.915f, 0.007f, BODY_SIDES, leather);
        box(b, (Vector3){ 0, 0.892f, front_z(ring, rn, 0.892f, 0.012f) }, (Vector3){ 0.055f, 0.042f, 0.012f }, steel);
    }
    float rx, rz;
    if (you) {
        shell(b, ring, rn, 1.405f, 1.475f, 0.022f, BODY_SIDES, (Color){ 164, 52, 44, 255 });      /* a red bandana at the neck */
        STRIP(1.33f, 1.41f, 0.05f, 0.016f, ((Color){ 164, 52, 44, 255 }));
        cut(b, CUT_BACK, -0.05f, 0);
        shell(b, ring, rn, 0.96f, 1.36f, 0.1f, 8, (Color){ 104, 100, 72, 255 });                  /* and a pack on the back */
        cut(b, CUT_NONE, 0, 0);
    } else switch (prof) {
    case PROF_MERCHANT:         /* a scarf in the faction's colour */
        shell(b, ring, rn, 1.40f, 1.475f, 0.026f, BODY_SIDES, mix(c.realm, coat, 0.25f));
        box(b, (Vector3){ 0.07f, 1.26f, front_z(ring, rn, 1.26f, 0.014f) }, (Vector3){ 0.06f, 0.26f, 0.018f }, mix(c.realm, coat, 0.35f));
        break;
    case PROF_BLACKSMITH:       /* a zip, a rag and grease */
        STRIP(0.92f, 1.43f, 0.008f, 0.006f, steel);
        PATCH(1.27f, 0.1f, 0.07f, 0.045f, (Color){ 214, 200, 170, 255 });
        PATCH(1.09f, -0.09f, 0.08f, 0.06f, rubber);
        profile_at(ring, rn, 0.84f, &rx, &rz);
        box(b, (Vector3){ rx, 0.79f, 0.05f }, (Vector3){ 0.03f, 0.17f, 0.09f }, (Color){ 164, 60, 48, 255 });
        break;
    case PROF_WEAVER:           /* more patch than jacket */
        for (int k = 0; k < 6; k++) PATCH(0.98f + 0.075f * (float)k, (k % 2 ? -1 : 1) * (0.105f + 0.02f * (float)(hsh(s, 70 + (uint32_t)k) % 3)), 0.075f, 0.065f, one_of(SHIRTS, 5, s, 80 + (uint32_t)k));
        break;
    case PROF_FARMER:           /* dungarees over a work shirt */
        shell(b, ring, rn, 0.80f, 1.0f, 0.009f, BODY_SIDES, jeans);
        STRIP(0.95f, 1.24f, 0.105f, 0.012f, jeans);
        for (int e = -1; e <= 1; e += 2) {
            panel(b, ring, rn, e * 0.085f, 0.018f, 1.2f, 1.41f, 0.017f, jeans);
            box(b, (Vector3){ e * 0.085f, 1.215f, front_z(ring, rn, 1.215f, 0.01f) }, (Vector3){ 0.026f, 0.026f, 0.014f }, c.gold);
        }
        PATCH(1.12f, 0, 0.09f, 0.06f, ColorBrightness(jeans, -0.18f));
        break;
    case PROF_INNKEEPER:        /* a vest, and a cloth over the shoulder */
        STRIP(0.55f, 0.95f, 0.15f, 0.013f, c.linen);
        cut(b, CUT_BACK, 0.03f, 0);
        shell(b, ring, rn, 0.93f, 1.40f, 0.008f, BODY_SIDES, leather);
        cut(b, CUT_NONE, 0, 0);
        for (int e = -1; e <= 1; e += 2) box(b, (Vector3){ e * 0.125f, 1.14f, front_z(ring, rn, 1.14f, -0.02f) }, (Vector3){ 0.075f, 0.42f, 0.026f }, leather);
        box(b, (Vector3){ 0.14f, 1.33f, 0.09f }, (Vector3){ 0.07f, 0.22f, 0.12f }, c.linen);
        break;
    case PROF_APOTHECARY:       /* a stained white coat with a red cross, and a tube round the neck */
        PATCH(1.24f, 0.13f, 0.02f, 0.065f, (Color){ 176, 48, 44, 255 });
        PATCH(1.24f, 0.13f, 0.065f, 0.02f, (Color){ 176, 48, 44, 255 });
        PATCH(1.0f, -0.12f, 0.06f, 0.05f, (Color){ 150, 128, 92, 255 });
        shell(b, ring, rn, 1.425f, 1.45f, 0.022f, BODY_SIDES, rubber);
        for (int e = -1; e <= 1; e += 2) box(b, (Vector3){ e * 0.055f, 1.32f, front_z(ring, rn, 1.32f, 0.016f) }, (Vector3){ 0.012f, 0.22f, 0.012f }, rubber);
        break;
    case PROF_PRIEST:           /* a white collar, and a cross cut from a road sign */
        shell(b, ring, rn, 1.425f, 1.46f, 0.012f, BODY_SIDES, c.linen);
        PATCH(1.18f, 0, 0.026f, 0.15f, (Color){ 206, 164, 60, 255 });
        PATCH(1.21f, 0, 0.095f, 0.026f, (Color){ 206, 164, 60, 255 });
        break;
    case PROF_SCRIBE:           /* a tool belt of odds and ends, headphones at the neck */
        shell(b, ring, rn, 1.425f, 1.45f, 0.028f, BODY_SIDES, rubber);
        for (int e = -1; e <= 1; e += 2) ellipsoid(b, (Vector3){ e * 0.105f, 1.42f, 0.085f }, 0.036f, 0.044f, 0.03f, 8, 5, (Color){ 186, 92, 48, 255 });
        PATCH(1.2f, 0.12f, 0.055f, 0.075f, ColorBrightness(coat, -0.25f));
        PATCH(1.25f, 0.12f, 0.01f, 0.07f, (Color){ 214, 200, 90, 255 });
        break;
    case PROF_SOLDIER:          /* a vest of road signs and tire-tread shoulders */
        shell(b, ring, rn, 0.98f, 1.34f, 0.014f, BODY_SIDES, rubber);
        PATCH(1.17f, 0, 0.2f, 0.2f, (Color){ 206, 164, 60, 255 });
        b->m = MatrixMultiply(MatrixRotateZ(0.5f), MatrixTranslate(0, 1.17f, front_z(ring, rn, 1.17f, 0.018f)));
        box(b, (Vector3){ 0 }, (Vector3){ 0.03f, 0.2f, 0.012f }, rubber);
        b->m = MatrixIdentity();
        for (int e = -1; e <= 1; e += 2)
            for (int k = 0; k < 3; k++) {
                b->m = MatrixMultiply(MatrixRotateZ(e * -(0.25f + 0.35f * (float)k)), MatrixTranslate(e * (0.17f + 0.045f * (float)k), 1.425f - 0.03f * (float)k, 0));
                box(b, (Vector3){ 0 }, (Vector3){ 0.07f, 0.035f, 0.17f }, k % 2 ? ColorBrightness(rubber, 0.12f) : rubber);
                b->m = MatrixIdentity();
            }
        break;
    case PROF_JEWELLER:         /* gold, all of it at once */
        for (int k = 0; k < 3; k++) STRIP(1.17f + 0.06f * (float)k, 1.186f + 0.06f * (float)k, 0.07f + 0.015f * (float)k, 0.014f, c.gold);
        PATCH(1.14f, 0, 0.05f, 0.05f, c.gold);
        break;
    case PROF_HORSE_TRADER:     /* a tire slung across the chest */
        for (int k = 0; k < 18; k++) {
            float a = 2 * PI * (float)k / 18;
            b->m = MatrixMultiply(MatrixRotateZ(a), MatrixMultiply(MatrixTranslate(cosf(a) * 0.235f, sinf(a) * 0.3f, 0), MatrixMultiply(MatrixRotateY(PI / 2 - 0.62f), MatrixTranslate(0, 1.13f, 0.02f))));
            box(b, (Vector3){ 0 }, (Vector3){ 0.06f, 0.1f, 0.075f }, k % 2 ? rubber : ColorBrightness(rubber, 0.1f));
        }
        b->m = MatrixIdentity();
        break;
    default: break;
    }
#undef PATCH
#undef STRIP
    f->part[FIG_BODY] = finish(b, &f->triangles);
    f->used[FIG_BODY] = true;

    float top = 0;
    p.headwear = HW_NONE;
    build_head(b, &p, &c, s, &top);
    waste_hat(b, hat, hatC, 0.107f, 0.132f, s, &top);
    f->part[FIG_HEAD] = finish(b, &f->triangles);
    f->used[FIG_HEAD] = true;
    build_face(b, f, &p, &c);
    f->pivot[FIG_HEAD] = (Vector3){ 0, NECK_Y, 0 };
    f->height = top;

    bool rolled = !you && (prof == PROF_BLACKSMITH || prof == PROF_INNKEEPER || prof == PROF_FARMER || prof == PROF_HORSE_TRADER);
    bool gloves = you || prof == PROF_SOLDIER || prof == PROF_BLACKSMITH;
    for (int side = 0; side < 2; side++) {
        float x = side ? -ARM_X : ARM_X;
        b->m = MatrixMultiply(MatrixRotateZ(side ? -0.16f : 0.16f), MatrixTranslate(x, SHOULDER_Y, 0));
        Color sleeve = ColorBrightness(coat, -0.05f), fore = rolled ? c.skin : sleeve, hand = gloves ? leather : c.skin;
        ellipsoid(b, (Vector3){ 0 }, 0.068f, 0.064f, 0.072f, 12, 6, sleeve);
        loft(b, 0, 0, (Ring[]){ { 0.0f, 0.064f, 0.064f, sleeve }, { -0.27f, 0.056f, 0.058f, sleeve }, { -0.31f, 0.056f, 0.058f, sleeve } }, 3, LIMB_SIDES, false, true);
        loft(b, 0, 0, (Ring[]){ { -0.30f, rolled ? 0.042f : 0.054f, rolled ? 0.044f : 0.056f, fore }, { -0.48f, rolled ? 0.034f : 0.047f, rolled ? 0.036f : 0.049f, fore },
                                { -0.535f, rolled ? 0.031f : 0.046f, rolled ? 0.032f : 0.048f, fore } }, 3, LIMB_SIDES, true, true);
        if (hsh(s, 90 + (uint32_t)side) % 3 == 0 && !rolled) box(b, (Vector3){ 0, -0.3f, 0.055f }, (Vector3){ 0.06f, 0.07f, 0.014f }, ColorBrightness(coat, -0.3f));   /* an elbow patch, of sorts */
        ellipsoid(b, (Vector3){ 0, -0.585f, 0.008f }, 0.032f, 0.05f, 0.042f, 8, 5, hand);
        ellipsoid(b, (Vector3){ side ? 0.012f : -0.012f, -0.57f, 0.036f }, 0.014f, 0.028f, 0.014f, 6, 3, hand);
        if (side == 1) waste_prop(b, n, &c);
        b->m = MatrixIdentity();
        int part = side ? FIG_ARM_R : FIG_ARM_L;
        f->part[part] = finish(b, &f->triangles);
        f->used[part] = true;
        f->pivot[part] = (Vector3){ x, SHOULDER_Y, 0 };
    }
    for (int side = 0; side < 2; side++) {
        float x = side ? -0.092f : 0.092f;
        loft(b, x, 0, (Ring[]){ { HIP_Y, 0.095f, 0.1f, jeans }, { 0.55f, 0.074f, 0.078f, jeans }, { 0.47f, 0.068f, 0.072f, jeans },
                                { 0.27f, 0.062f, 0.066f, jeans } }, 4, LIMB_SIDES, true, true);
        if ((int)(hsh(s, 95) % 3) == side || you) box(b, (Vector3){ x, 0.5f, 0.072f }, (Vector3){ 0.075f, 0.09f, 0.014f }, ColorBrightness(jeans, -0.25f));   /* a knee gone */
        loft(b, x, 0, (Ring[]){ { 0.29f, 0.066f, 0.07f, boot }, { 0.10f, 0.054f, 0.06f, boot }, { 0.02f, 0.056f, 0.064f, boot } }, 3, LIMB_SIDES, true, true);
        ellipsoid_band(b, (Vector3){ x, 0.02f, 0.045f }, 0.056f, 0.065f, 0.115f, 10, 5, -0.3f, PI / 2, boot);
        int part = side ? FIG_LEG_R : FIG_LEG_L;
        f->part[part] = finish(b, &f->triangles);
        f->used[part] = true;
        f->pivot[part] = (Vector3){ x, HIP_Y, 0 };
    }
}

/* Behind a wasteland trader: a stall knocked up from roofing tin, planks,
 * road signs and a string of bulbs. */
static Mesh build_waste_backdrop(Color realm, uint32_t seed)
{
    static Builder b;
    b.tris = 0; b.m = MatrixIdentity(); b.cut = CUT_NONE; b.inward = false;
    const float Z = -1.3f;
    static const Color TIN[] = { { 118, 104, 94, 255 }, { 132, 86, 60, 255 }, { 104, 108, 108, 255 }, { 124, 96, 74, 255 }, { 92, 84, 80, 255 } };
    const Color plank = { 92, 70, 52, 255 }, dark = { 44, 40, 40, 255 }, bulb = { 250, 214, 130, 255 };
    for (int i = -5; i <= 5; i++) {     /* sheets, each a little out of true, with their ribs */
        Color c = ColorBrightness(TIN[hsh(seed, (uint32_t)(i + 40)) % 5], -0.18f);
        float lean = ((float)(hsh(seed, (uint32_t)(i + 60)) % 100) / 100.0f - 0.5f) * 0.03f;
        b.m = MatrixMultiply(MatrixRotateZ(lean), MatrixTranslate((float)i * 0.78f, 1.8f, Z + ((i & 1) ? 0.02f : 0.0f)));
        box(&b, (Vector3){ 0 }, (Vector3){ 0.84f, 4.0f, 0.03f }, c);
        for (int k = -4; k <= 4; k++) box(&b, (Vector3){ (float)k * 0.092f, 0, 0.02f }, (Vector3){ 0.03f, 4.0f, 0.03f }, ColorBrightness(c, -0.12f));
        b.m = MatrixIdentity();
    }
    box(&b, (Vector3){ 0, 1.12f, Z + 0.08f }, (Vector3){ 10, 0.14f, 0.05f }, plank);
    box(&b, (Vector3){ 0, 2.16f, Z + 0.08f }, (Vector3){ 10, 0.1f, 0.05f }, plank);
    float side = hsh(seed, 71) % 2 ? 1.0f : -1.0f;
    /* a warning sign on its corner, and a square one in the faction's colour */
    b.m = MatrixMultiply(MatrixRotateZ(PI / 4 + 0.06f), MatrixTranslate(side * 0.62f, 1.74f, Z + 0.1f));
    box(&b, (Vector3){ 0 }, (Vector3){ 0.36f, 0.36f, 0.02f }, dark);
    box(&b, (Vector3){ 0, 0, 0.008f }, (Vector3){ 0.325f, 0.325f, 0.02f }, (Color){ 196, 152, 52, 255 });
    b.m = MatrixMultiply(MatrixRotateZ(0.06f), MatrixTranslate(side * 0.62f, 1.74f, Z + 0.12f));
    box(&b, (Vector3){ 0, 0.03f, 0.008f }, (Vector3){ 0.035f, 0.17f, 0.02f }, dark);
    box(&b, (Vector3){ 0, -0.1f, 0.008f }, (Vector3){ 0.035f, 0.035f, 0.02f }, dark);
    b.m = MatrixMultiply(MatrixRotateZ(-0.07f), MatrixTranslate(-side * 0.64f, 1.66f, Z + 0.1f));
    box(&b, (Vector3){ 0 }, (Vector3){ 0.42f, 0.28f, 0.02f }, (Color){ 206, 198, 180, 255 });
    box(&b, (Vector3){ 0, 0, 0.008f }, (Vector3){ 0.385f, 0.245f, 0.02f }, ColorBrightness(mix(realm, dark, 0.3f), -0.1f));
    box(&b, (Vector3){ 0, 0.03f, 0.016f }, (Vector3){ 0.26f, 0.03f, 0.02f }, (Color){ 206, 198, 180, 255 });
    box(&b, (Vector3){ -0.03f, -0.04f, 0.016f }, (Vector3){ 0.2f, 0.03f, 0.02f }, (Color){ 206, 198, 180, 255 });
    b.m = MatrixIdentity();
    for (int i = -9; i <= 9; i++) {     /* bulbs on a sagging wire */
        float x = (float)i * 0.23f, u = fmodf(fabsf(x), 1.38f) / 1.38f, y = 2.08f - 0.16f * 4 * u * (1 - u);
        box(&b, (Vector3){ x, y + 0.03f, Z + 0.16f }, (Vector3){ 0.24f, 0.008f, 0.008f }, dark);
        ellipsoid(&b, (Vector3){ x, y, Z + 0.16f }, 0.018f, 0.026f, 0.018f, 6, 4, hsh(seed, (uint32_t)(i + 90)) % 5 ? bulb : dark);
    }
    int unused = 0;
    return finish(&b, &unused);
}

Figure3D figure3d_build(const World *w, int npcIndex)
{
    return figure3d_build_npc(&w->npcs[npcIndex]);
}

Figure3D figure3d_build_npc(const Npc *n)
{
    static Builder b;   /* ~1 MB: keep it off the stack */
    PortraitParts p = portrait_parts(n);
    PortraitColors c = portrait_colors(n);
    uint32_t s = n->seed;
    int prof = n->profession;
    Figure3D f = { .profession = prof, .seed = s, .art = -1 };
    b.tris = 0;
    b.m = MatrixIdentity();
    b.cut = CUT_NONE;

    if (waste_figure(n)) { build_waste_figure(&b, &f, n, p, c); return f; }     /* its own clothes, whatever art the old worlds have */

    Color cloth = prof == PROF_SOLDIER ? ColorBrightness(c.steel, -0.25f) : c.cloth;   /* soldiers: mail under the tabard */
    Color hose = ColorBrightness(c.cloth, -0.35f), shoe = { 62, 46, 38, 255 };
    float bulk = 1.0f + ((int)(hsh(s, 30) % 5) - 2) * 0.04f;   /* some are stouter */
    bool robe = long_robe(prof);

    Ring prof_r[16];
    int pn = body_profile(prof_r, robe, bulk, cloth, ColorBrightness(cloth, -0.18f));
    build_body(&b, prof_r, pn, prof, &c, cloth, robe);
    build_mantle(&b, &p, &c);
    if (robe)   /* toes out from under the hem */
        for (int e = -1; e <= 1; e += 2)
            ellipsoid_band(&b, (Vector3){ e * 0.085f, 0.017f, 0.17f }, 0.048f, 0.05f, 0.1f, 10, 5, -0.35f, PI / 2, shoe);
    f.part[FIG_BODY] = finish(&b, &f.triangles);
    f.used[FIG_BODY] = true;

    float top = 0;
    build_head(&b, &p, &c, s, &top);
    f.part[FIG_HEAD] = finish(&b, &f.triangles);
    f.used[FIG_HEAD] = true;
    build_face(&b, &f, &p, &c);
    f.pivot[FIG_HEAD] = (Vector3){ 0, NECK_Y, 0 };
    f.height = top;

    /* Arms, built hanging from the shoulder joint at the origin: a ball
     * tucked into the torso, upper arm, elbow, forearm, cuff and hand. */
    for (int side = 0; side < 2; side++) {
        float x = side ? -ARM_X : ARM_X;
        b.m = MatrixMultiply(MatrixRotateZ(side ? -0.16f : 0.16f), MatrixTranslate(x, SHOULDER_Y, 0));
        Color sleeve = ColorBrightness(cloth, -0.04f), cuffC = robe ? ColorBrightness(cloth, -0.18f) : sleeve;
        float cuffR = robe ? 0.066f : 0.05f;
        ellipsoid(&b, (Vector3){ 0, 0, 0 }, 0.066f, 0.062f, 0.07f, 12, 6, sleeve);
        loft(&b, 0, 0, (Ring[]){ { 0.0f, 0.062f, 0.062f, sleeve }, { -0.27f, 0.054f, 0.056f, sleeve }, { -0.30f, 0.052f, 0.054f, sleeve },
                                 { -0.48f, 0.046f, 0.048f, cuffC }, { -0.50f, cuffR, cuffR, cuffC }, { -0.535f, cuffR, cuffR, cuffC } },
             6, LIMB_SIDES, false, true);
        ellipsoid(&b, (Vector3){ 0, -0.585f, 0.008f }, 0.032f, 0.05f, 0.042f, 8, 5, c.skin);
        ellipsoid(&b, (Vector3){ side ? 0.012f : -0.012f, -0.57f, 0.036f }, 0.014f, 0.028f, 0.014f, 6, 3, c.skin);   /* thumb */
        if (side == 1) build_prop(&b, prof, &c);
        int part = side ? FIG_ARM_R : FIG_ARM_L;
        f.part[part] = finish(&b, &f.triangles);
        f.used[part] = true;
        f.pivot[part] = (Vector3){ x, SHOULDER_Y, 0 };
    }
    /* Legs (short tunics only): hose with a knee, and shoes. */
    if (!robe) {
        for (int side = 0; side < 2; side++) {
            float x = side ? -0.085f : 0.085f;
            loft(&b, x, 0, (Ring[]){ { HIP_Y, 0.08f, 0.08f, hose }, { 0.55f, 0.062f, 0.065f, hose }, { 0.47f, 0.056f, 0.06f, hose },
                                     { 0.30f, 0.05f, 0.055f, hose }, { 0.10f, 0.042f, 0.045f, hose }, { 0.06f, 0.042f, 0.045f, hose } },
                 6, LIMB_SIDES, true, true);
            ellipsoid_band(&b, (Vector3){ x, 0.017f, 0.035f }, 0.048f, 0.05f, 0.105f, 10, 5, -0.35f, PI / 2, shoe);
            int part = side ? FIG_LEG_R : FIG_LEG_L;
            f.part[part] = finish(&b, &f.triangles);
            f.used[part] = true;
            f.pivot[part] = (Vector3){ x, HIP_Y, 0 };
        }
    }
    f.art = profession_art(prof);
    return f;
}

void figure3d_free(Figure3D *f)
{
    for (int i = 0; i < FIG_PARTS; i++)
        if (f->used[i]) UnloadMesh(f->part[i]);
    if (f->hasFace) {
        UnloadMesh(f->brow);
        UnloadMesh(f->lid);
        UnloadMesh(f->pupil);
        for (int i = 0; i < MOUTH_COUNT; i++) UnloadMesh(f->mouth[i]);
    }
    memset(f, 0, sizeof *f);
}

/* A rotation about `pivot` (in figure space), then the figure's placement. */
static Matrix about(Vector3 pivot, Matrix rot, Matrix world)
{
    Matrix m = MatrixMultiply(MatrixTranslate(-pivot.x, -pivot.y, -pivot.z), rot);
    m = MatrixMultiply(m, MatrixTranslate(pivot.x, pivot.y, pivot.z));
    return MatrixMultiply(m, world);
}

void figure3d_draw(const Figure3D *f, Matrix world, FigurePose pose)
{
    if (!g_ready) return;
    float t = pose.time + (f->seed % 1000) * 0.013f;   /* so a crowd doesn't breathe in step */
    float cycle = t * 7.0f;
    float walk = Clamp(pose.walk, 0, 1);
    if (f->art >= 0) {
        TraderArt *a = &g_art[f->art];
        /* raylib samples glTF animations at 60 frames a second; walking
         * blends in from idle with the pose's walk. */
        if (a->idle >= 0) {
            ModelAnimation *ia = &a->anims[a->idle], *wa = &a->anims[a->walk];
            float fi = fmodf(t * 60.0f, (float)ia->keyframeCount), fw = fmodf(t * 60.0f, (float)wa->keyframeCount);
            if (a->walk != a->idle && walk > 0.0f && walk < 1.0f) UpdateModelAnimationEx(a->model, *ia, fi, *wa, fw, walk);
            else if (walk >= 1.0f) UpdateModelAnimation(a->model, *wa, fw);
            else UpdateModelAnimation(a->model, *ia, fi);
        }
        unsigned char alpha = g_material.maps[MATERIAL_MAP_DIFFUSE].color.a;   /* the stage's fade */
        for (int m = 0; m < a->model.materialCount; m++) a->model.materials[m].maps[MATERIAL_MAP_DIFFUSE].color.a = alpha;
        Matrix m = MatrixMultiply(MatrixScale(a->scale, a->scale, a->scale), MatrixTranslate(0, a->lift, 0));
        Matrix saved = a->model.transform;
        a->model.transform = MatrixMultiply(m, world);
        DrawModel(a->model, (Vector3){ 0 }, 1.0f, WHITE);
        a->model.transform = saved;
        return;
    }
    float bob = walk * fabsf(sinf(cycle)) * 0.035f + (1 - walk) * sinf(t * 1.7f) * 0.004f;
    Matrix body = MatrixMultiply(MatrixTranslate(0, bob, 0), world);
    float swing = walk * sinf(cycle) * 0.55f;
    float idle = (1 - walk) * sinf(t * 1.3f) * 0.05f;
    for (int i = 0; i < FIG_PARTS; i++) {
        if (!f->used[i]) continue;
        Matrix rot = MatrixIdentity();
        switch (i) {
        case FIG_HEAD:  rot = MatrixMultiply(MatrixRotateX(pose.nod + sinf(t * 0.9f) * 0.03f), MatrixRotateY(pose.headYaw + sinf(t * 0.45f) * 0.18f * (1 - walk))); break;
        case FIG_ARM_L: rot = MatrixRotateX(-swing + idle); break;
        case FIG_ARM_R: rot = MatrixRotateX(swing * 0.6f - idle); break;   /* it carries something */
        case FIG_LEG_L: rot = MatrixRotateX(swing); break;
        case FIG_LEG_R: rot = MatrixRotateX(-swing); break;
        }
        Matrix m = i == FIG_BODY ? body : about(f->pivot[i], rot, i == FIG_LEG_L || i == FIG_LEG_R ? world : body);
        DrawMesh(f->part[i], g_material, m);
        if (i == FIG_HEAD) draw_face(f, m, &pose.face, t);
    }
}

/* ------------------------------------------------------------ pack animals */

/* A dirt bike: about 2 m long, wheels 0.68 m, the gas tank strapped on its left. */
#define BIKE_WHEEL 0.34f
static Animal3D build_bike(uint32_t seed)
{
    static Builder b;
    Animal3D a = { .seed = seed, .wheels = 2 };
    b.tris = 0; b.m = MatrixIdentity(); b.cut = CUT_NONE; b.inward = false;
    const Color paint = { 206, 84, 44, 255 }, steel = { 150, 156, 166, 255 }, dark = { 52, 52, 58, 255 }, seat = { 40, 38, 42, 255 }, can = { 176, 52, 44, 255 };
    box(&b, (Vector3){ 0, 0.48f, 0.0f }, (Vector3){ 0.24f, 0.3f, 0.4f }, steel);               /* engine */
    for (int i = 0; i < 3; i++) box(&b, (Vector3){ 0, 0.5f + i * 0.07f, 0.02f }, (Vector3){ 0.28f, 0.025f, 0.3f }, dark);
    b.m = MatrixMultiply(MatrixRotateX(0.12f), MatrixTranslate(0, 0.86f, 0.2f));
    box(&b, (Vector3){ 0 }, (Vector3){ 0.24f, 0.2f, 0.46f }, paint);                           /* tank */
    b.m = MatrixMultiply(MatrixRotateX(0.08f), MatrixTranslate(0, 0.88f, -0.32f));
    box(&b, (Vector3){ 0 }, (Vector3){ 0.19f, 0.09f, 0.66f }, seat);
    b.m = MatrixMultiply(MatrixRotateX(0.3f), MatrixTranslate(0, 0.84f, -0.78f));
    box(&b, (Vector3){ 0 }, (Vector3){ 0.17f, 0.035f, 0.4f }, paint);                          /* back fender */
    b.m = MatrixMultiply(MatrixRotateX(-0.1f), MatrixTranslate(0, 0.76f, 0.76f));
    box(&b, (Vector3){ 0 }, (Vector3){ 0.15f, 0.035f, 0.48f }, paint);                         /* front fender */
    for (int e = -1; e <= 1; e += 2) {
        b.m = MatrixMultiply(MatrixRotateX(-0.42f), MatrixTranslate(e * 0.1f, 0.34f, 0.72f));
        prism(&b, (Vector3){ 0 }, 0.82f, 0.028f, 0.028f, 0.034f, 0.034f, 6, 0, steel);        /* forks */
        b.m = MatrixIdentity();
        box(&b, (Vector3){ e * 0.1f, 0.38f, -0.4f }, (Vector3){ 0.035f, 0.05f, 0.62f }, dark); /* swingarm */
        box(&b, (Vector3){ e * 0.32f, 1.13f, 0.32f }, (Vector3){ 0.18f, 0.045f, 0.045f }, dark);   /* grips */
        box(&b, (Vector3){ e * 0.2f, 0.36f, -0.02f }, (Vector3){ 0.16f, 0.03f, 0.07f }, dark);    /* pegs */
    }
    box(&b, (Vector3){ 0, 1.12f, 0.34f }, (Vector3){ 0.52f, 0.035f, 0.035f }, steel);          /* bars */
    box(&b, (Vector3){ 0, 0.98f, 0.5f }, (Vector3){ 0.16f, 0.2f, 0.06f }, (Color){ 236, 226, 190, 255 });   /* headlight plate */
    b.m = MatrixMultiply(MatrixRotateX(PI / 2 + 0.25f), MatrixTranslate(-0.18f, 0.72f, -0.75f));
    prism(&b, (Vector3){ 0 }, 0.55f, 0.055f, 0.055f, 0.045f, 0.045f, 8, 0, steel);            /* exhaust */
    b.m = MatrixIdentity();
    box(&b, (Vector3){ 0.24f, 0.7f, -0.5f }, (Vector3){ 0.15f, 0.34f, 0.36f }, can);           /* side tank */
    box(&b, (Vector3){ 0.24f, 0.895f, -0.42f }, (Vector3){ 0.06f, 0.05f, 0.08f }, dark);
    box(&b, (Vector3){ 0, 1.02f, -0.66f }, (Vector3){ 0.36f, 0.24f, 0.3f }, (Color){ 112, 104, 72, 255 });   /* bedroll and pack */
    a.body = finish(&b, &a.triangles);
    for (int k = 0; k < 2; k++) {
        b.m = MatrixMultiply(MatrixTranslate(0, -0.055f, 0), MatrixRotateZ(PI / 2));   /* an axle along x, centred on the origin */
        prism(&b, (Vector3){ 0 }, 0.11f, BIKE_WHEEL, BIKE_WHEEL, BIKE_WHEEL, BIKE_WHEEL, 14, 0, dark);
        prism(&b, (Vector3){ 0, -0.008f, 0 }, 0.126f, 0.2f, 0.2f, 0.2f, 0.2f, 10, 0, steel);
        b.m = MatrixIdentity();
        box(&b, (Vector3){ 0 }, (Vector3){ 0.14f, 0.36f, 0.05f }, dark);    /* a spoke, so it is seen to turn */
        a.leg[k] = finish(&b, &a.triangles);
        a.legPivot[k] = (Vector3){ 0, BIKE_WHEEL, k ? -0.7f : 0.74f };
    }
    a.used = true;
    return a;
}

/* An axle with a wheel at each end, turning about x. */
static void axle(Builder *b, Animal3D *a, float half, float r, float width, float z, bool one)
{
    const Color dark = { 44, 44, 48, 255 }, steel = { 142, 140, 138, 255 };
    for (int e = one ? 1 : -1; e <= 1; e += 2) {
        b->m = MatrixMultiply(MatrixTranslate(0, -width / 2, 0), MatrixMultiply(MatrixRotateZ(PI / 2), MatrixTranslate(e * half, 0, 0)));
        prism(b, (Vector3){ 0 }, width, r, r, r, r, 14, 0, dark);
        prism(b, (Vector3){ 0, -0.012f, 0 }, width + 0.024f, r * 0.55f, r * 0.55f, r * 0.55f, r * 0.55f, 8, 0, steel);
        b->m = MatrixIdentity();
        box(b, (Vector3){ e * half, 0, 0 }, (Vector3){ width + 0.04f, r * 1.0f, 0.07f }, dark);
    }
    a->leg[a->wheels] = finish(b, &a->triangles);
    a->legPivot[a->wheels++] = (Vector3){ 0, r, z };
}

/* The bike with a sidecar on its right, and the trucks: a cab, a bed or a
 * box, rust and patched panels. Drawn a little small, or they'd hide the map. */
static Animal3D build_vehicle(AnimalKind kind, uint32_t seed)
{
    static Builder b;
    Animal3D a = { .seed = seed, .cab = true };
    b.tris = 0; b.m = MatrixIdentity(); b.cut = CUT_NONE; b.inward = false;
    const Color dark = { 48, 46, 50, 255 }, steel = { 146, 146, 148, 255 }, glass = { 70, 96, 108, 255 }, rust = { 136, 78, 48, 255 }, lamp = { 240, 226, 170, 255 };
    if (kind == VEHICLE_SIDECAR) {
        a = build_bike(seed);
        const Color tub = { 74, 104, 112, 255 };
        Mesh bike = a.body;
        box(&b, (Vector3){ 0, 0.62f, 0.18f }, (Vector3){ 0.32f, 0.34f, 0.62f }, tub);          /* the big twin's tank and fairing */
        box(&b, (Vector3){ 0, 1.1f, 0.56f }, (Vector3){ 0.5f, 0.42f, 0.08f }, tub);
        box(&b, (Vector3){ 0, 1.36f, 0.5f }, (Vector3){ 0.42f, 0.24f, 0.03f }, glass);
        box(&b, (Vector3){ 0, 0.42f, -0.02f }, (Vector3){ 0.42f, 0.3f, 0.5f }, steel);
        box(&b, (Vector3){ 0, 0.86f, -0.36f }, (Vector3){ 0.3f, 0.12f, 0.72f }, dark);
        box(&b, (Vector3){ 0, 0.86f, -0.84f }, (Vector3){ 0.5f, 0.4f, 0.36f }, tub);
        box(&b, (Vector3){ -0.72f, 0.5f, -0.1f }, (Vector3){ 0.6f, 0.42f, 1.5f }, tub);        /* the sidecar */
        box(&b, (Vector3){ -0.72f, 0.56f, 0.76f }, (Vector3){ 0.44f, 0.26f, 0.26f }, tub);
        box(&b, (Vector3){ -0.72f, 0.82f, -0.3f }, (Vector3){ 0.5f, 0.3f, 0.7f }, (Color){ 128, 112, 78, 255 });    /* crates under a tarp */
        box(&b, (Vector3){ -0.36f, 0.36f, 0.1f }, (Vector3){ 0.5f, 0.05f, 0.05f }, steel);
        UnloadMesh(bike);
        a.body = finish(&b, &a.triangles);
        a.wheels = 2;
        b.m = MatrixIdentity();
        axle(&b, &a, 1.08f, 0.32f, 0.12f, -0.15f, true);
        a.legPivot[2].x = -2.16f;       /* one wheel, on the far side */
        a.legPivot[2].y = 0.32f;
        return a;
    }
    static const Color PAINTS[4] = { { 86, 118, 96, 255 }, { 158, 74, 52, 255 }, { 196, 172, 118, 255 }, { 78, 98, 128, 255 } };
    int k = kind - VEHICLE_BAJA;
    Color paint = PAINTS[k];
    float r = k == 0 ? 0.36f : k == 1 ? 0.42f : 0.52f, half = k < 2 ? 0.8f : 1.0f, deck = r + 0.2f;
    float cabZ = k == 0 ? 0.35f : k == 1 ? 0.45f : k == 2 ? 1.5f : 3.6f, cabH = k == 0 ? 0.62f : k == 1 ? 0.75f : 1.15f, cabL = k == 3 ? 1.7f : 1.5f;
    float hoodL = k == 2 ? 0.9f : k == 3 ? 1.5f : 1.05f, wide = 2 * half;
    float hoodH = k < 2 ? 0.46f : 0.85f, nose = cabZ + cabL / 2 + hoodL;
    box(&b, (Vector3){ 0, deck + hoodH / 2, cabZ }, (Vector3){ wide, hoodH, cabL }, paint);                                   /* doors */
    box(&b, (Vector3){ 0, deck + hoodH + cabH / 2, cabZ - 0.05f }, (Vector3){ wide * 0.9f, cabH, cabL * 0.82f }, glass);       /* glass, and the roof over it */
    box(&b, (Vector3){ 0, deck + hoodH + cabH, cabZ - 0.05f }, (Vector3){ wide * 0.94f, 0.1f, cabL * 0.88f }, paint);
    for (int e = -1; e <= 1; e += 2) box(&b, (Vector3){ e * wide * 0.44f, deck + hoodH + cabH / 2, cabZ - 0.1f }, (Vector3){ 0.1f, cabH, 0.12f }, paint);
    box(&b, (Vector3){ 0, deck + hoodH * 0.45f, cabZ + cabL / 2 + hoodL / 2 }, (Vector3){ wide * (k < 2 ? 0.96f : 0.76f), hoodH * 0.9f, hoodL }, k == 1 ? rust : paint);
    box(&b, (Vector3){ 0, deck + hoodH * 0.4f, nose + 0.02f }, (Vector3){ wide * 0.5f, hoodH * 0.5f, 0.06f }, dark);           /* grille */
    box(&b, (Vector3){ 0, deck - 0.02f, nose + 0.08f }, (Vector3){ wide * 1.02f, 0.18f, 0.14f }, steel);                       /* bumper */
    for (int e = -1; e <= 1; e += 2) box(&b, (Vector3){ e * wide * 0.36f, deck + hoodH * 0.5f, nose + 0.03f }, (Vector3){ 0.2f, 0.16f, 0.06f }, lamp);
    float back = cabZ - cabL / 2, tail = k == 0 ? -1.75f : k == 1 ? -2.2f : k == 2 ? -3.4f : -8.6f;
    box(&b, (Vector3){ 0, deck - 0.1f, (nose + tail) / 2 }, (Vector3){ wide * 0.6f, 0.2f, nose - tail }, dark);               /* frame */
    if (k < 2) {        /* a bed, with a load */
        float len = back - tail, mid = (back + tail) / 2;
        box(&b, (Vector3){ 0, deck + 0.06f, mid }, (Vector3){ wide, 0.12f, len }, dark);
        for (int e = -1; e <= 1; e += 2) box(&b, (Vector3){ e * (half - 0.05f), deck + hoodH / 2, mid }, (Vector3){ 0.1f, hoodH, len }, k == 0 ? paint : e < 0 ? paint : rust);
        box(&b, (Vector3){ 0, deck + hoodH / 2, tail + 0.05f }, (Vector3){ wide, hoodH, 0.1f }, paint);
        box(&b, (Vector3){ -0.25f, deck + 0.4f, mid + len * 0.2f }, (Vector3){ 0.8f, 0.56f, len * 0.36f }, (Color){ 128, 112, 78, 255 });
        box(&b, (Vector3){ 0.35f, deck + 0.34f, mid - len * 0.24f }, (Vector3){ 0.42f, 0.5f, 0.42f }, (Color){ 176, 52, 44, 255 });
    } else {            /* a box, or a trailer */
        float front = k == 2 ? back - 0.1f : back - 0.9f, len = front - tail, h = k == 2 ? 2.1f : 2.5f;
        Color side = k == 2 ? (Color){ 188, 180, 160, 255 } : (Color){ 150, 148, 144, 255 };
        box(&b, (Vector3){ 0, deck + 0.1f + h / 2, front - len / 2 }, (Vector3){ wide * 1.08f, h, len }, side);
        for (int i = 0; i < (k == 2 ? 2 : 4); i++) {   /* patches */
            float z = front - len * (0.18f + 0.22f * (float)i);
            box(&b, (Vector3){ 0, deck + 0.6f + 0.5f * (float)(hsh(seed, (uint32_t)i + 7) % 3), z }, (Vector3){ wide * 1.1f, 0.6f, 0.7f }, rust);
        }
        if (k == 3) for (int e = -1; e <= 1; e += 2) prism(&b, (Vector3){ e * 0.85f, deck + 0.2f, back - 0.14f }, 2.9f, 0.08f, 0.08f, 0.08f, 0.08f, 8, 0, steel);     /* stacks */
    }
    a.body = finish(&b, &a.triangles);
    float width = k < 2 ? 0.24f : 0.34f;
    axle(&b, &a, half - 0.06f, r, width, cabZ + cabL / 2 + hoodL * 0.45f, false);
    if (k == 3) { axle(&b, &a, half - 0.06f, r, width, back - 0.7f, false); axle(&b, &a, half - 0.06f, r, width, tail + 2.0f, false); axle(&b, &a, half - 0.06f, r, width, tail + 0.85f, false); }
    else axle(&b, &a, half - 0.06f, r, width, tail + (k == 2 ? 1.1f : 0.8f), false);
    a.size = k == 0 ? 0.72f : k == 1 ? 0.72f : k == 2 ? 0.62f : 0.5f;
    a.length = (nose - tail) * a.size;
    a.nose = nose * a.size;
    a.used = true;
    return a;
}

Animal3D figure3d_build_animal(AnimalKind kind, uint32_t seed)
{
    if (kind == VEHICLE_BIKE) return build_bike(seed);
    if (kind > VEHICLE_BIKE) return build_vehicle(kind, seed);
    static Builder b;
    Animal3D a = { .seed = seed };
    b.tris = 0; b.m = MatrixIdentity(); b.cut = CUT_NONE; b.inward = false;
    static const Color COATS[] = { { 120, 80, 52, 255 }, { 150, 92, 58, 255 }, { 158, 154, 146, 255 }, { 60, 50, 46, 255 }, { 178, 140, 96, 255 } };
    bool camel = kind == ANIMAL_CAMEL;
    Color coat = camel ? (Color){ 196, 162, 112, 255 } : COATS[hsh(seed, 40) % 5];
    Color mane = ColorBrightness(coat, -0.45f), hoof = { 50, 42, 40, 255 };
    Color cloth = (Color){ 150, 52, 48, 255 }, bag = { 112, 80, 52, 255 }, sack = { 214, 196, 156, 255 };
    float bodyY = camel ? 1.45f : 1.15f, hipY = camel ? 1.3f : 1.0f;

    /* Body: a loft along the spine (built up Y, laid along Z). */
    b.m = MatrixMultiply(MatrixRotateX(PI / 2), MatrixTranslate(0, bodyY, 0));
    loft(&b, 0, 0, (Ring[]){ { -0.72f, 0.14f, 0.16f, coat }, { -0.6f, 0.21f, 0.25f, coat }, { -0.3f, 0.23f, 0.28f, coat },
                             { 0.1f, 0.22f, 0.27f, coat }, { 0.45f, 0.22f, 0.28f, coat }, { 0.65f, 0.17f, 0.22f, coat },
                             { 0.74f, 0.08f, 0.1f, coat } }, 7, 14, true, true);
    b.m = MatrixIdentity();
    if (camel) ellipsoid(&b, (Vector3){ 0, bodyY + 0.3f, -0.08f }, 0.17f, 0.26f, 0.3f, 12, 6, coat);   /* the hump */

    /* Neck, mane, head, ears. */
    float lean = camel ? 0.35f : 0.59f, neckLen = camel ? 0.8f : 0.55f;
    Matrix neck = MatrixMultiply(MatrixRotateX(lean), MatrixTranslate(0, bodyY + 0.1f, 0.52f));
    b.m = neck;
    loft(&b, 0, 0, (Ring[]){ { 0.0f, 0.11f, 0.17f, coat }, { neckLen * 0.55f, 0.085f, 0.12f, coat }, { neckLen, 0.07f, 0.09f, coat } }, 3, 10, false, true);
    if (!camel) box(&b, (Vector3){ 0, neckLen * 0.5f, -0.07f }, (Vector3){ 0.035f, neckLen, 0.07f }, mane);
    Vector3 top = Vector3Transform((Vector3){ 0, neckLen, 0 }, neck);
    b.m = MatrixMultiply(MatrixRotateX(camel ? 1.1f : 0.5f), MatrixTranslate(0, top.y - 0.02f, top.z + 0.1f));
    ellipsoid(&b, (Vector3){ 0, 0, 0.04f }, 0.085f, 0.1f, 0.22f, 10, 5, coat);
    ellipsoid(&b, (Vector3){ 0, -0.015f, 0.21f }, 0.07f, 0.075f, 0.07f, 8, 4, ColorBrightness(coat, -0.2f));
    for (int e = -1; e <= 1; e += 2) {
        prism(&b, (Vector3){ e * 0.05f, 0.07f, -0.12f }, camel ? 0.04f : 0.09f, 0.022f, 0.016f, 0.004f, 0.004f, 5, 0, coat);
        box(&b, (Vector3){ e * 0.072f, 0.025f, 0.06f }, (Vector3){ 0.012f, 0.016f, 0.02f }, hoof);   /* eyes */
    }
    b.m = MatrixIdentity();

    /* Tail. */
    b.m = MatrixMultiply(MatrixRotateX(-2.65f), MatrixTranslate(0, bodyY + 0.1f, -0.7f));
    prism(&b, (Vector3){ 0 }, camel ? 0.35f : 0.6f, 0.05f, 0.05f, 0.025f, 0.03f, 6, 0, mane);
    b.m = MatrixIdentity();

    /* Load: saddle cloth, two bags, and a bundle across the top. */
    float back = bodyY + 0.27f + (camel ? 0.22f : 0.0f);
    box(&b, (Vector3){ 0, back, 0.0f }, (Vector3){ 0.5f, 0.04f, 0.62f }, cloth);
    for (int e = -1; e <= 1; e += 2) {
        box(&b, (Vector3){ e * 0.27f, back - 0.2f, 0.0f }, (Vector3){ 0.12f, 0.32f, 0.44f }, bag);
        box(&b, (Vector3){ e * 0.335f, back - 0.12f, 0.0f }, (Vector3){ 0.012f, 0.05f, 0.4f }, ColorBrightness(bag, -0.3f));   /* strap */
    }
    b.m = MatrixMultiply(MatrixRotateZ(PI / 2), MatrixTranslate(0.27f, back + 0.11f, 0));
    prism(&b, (Vector3){ 0 }, 0.54f, 0.1f, 0.1f, 0.1f, 0.1f, 10, 0, sack);
    b.m = MatrixIdentity();
    a.body = finish(&b, &a.triangles);

    /* Legs, each from its hip or shoulder. */
    for (int k = 0; k < 4; k++) {
        float x = (k & 1) ? -0.13f : 0.13f, z = k < 2 ? 0.48f : -0.5f;
        loft(&b, x, z, (Ring[]){ { hipY + 0.05f, 0.08f, 0.09f, coat }, { hipY * 0.55f, 0.055f, 0.06f, coat }, { hipY * 0.5f, 0.05f, 0.055f, coat },
                                 { 0.12f, 0.042f, 0.045f, coat }, { 0.07f, 0.05f, 0.055f, hoof }, { 0.0f, 0.052f, 0.058f, hoof } },
             6, 8, true, true);
        a.leg[k] = finish(&b, &a.triangles);
        a.legPivot[k] = (Vector3){ x, hipY, z };
    }
    a.used = true;
    return a;
}

void figure3d_free_animal(Animal3D *a)
{
    if (!a->used) return;
    UnloadMesh(a->body);
    for (int k = 0; k < (a->wheels ? a->wheels : 4); k++) UnloadMesh(a->leg[k]);
    memset(a, 0, sizeof *a);
}

void figure3d_draw_animal(const Animal3D *a, Matrix world, float time, float walk)
{
    if (!g_ready || !a->used) return;
    float t = time + (a->seed % 1000) * 0.017f, cycle = t * 6.0f;
    walk = Clamp(walk, 0, 1);
    if (a->wheels) {    /* walk is how fast it rolls */
        if (a->size > 0) world = MatrixMultiply(MatrixScale(a->size, a->size, a->size), world);
        Matrix shake = MatrixMultiply(MatrixTranslate(0, walk * sinf(t * 31.0f) * 0.012f, 0), world);
        DrawMesh(a->body, g_material, shake);
        for (int k = 0; k < a->wheels; k++) {
            Vector3 p = a->legPivot[k];
            DrawMesh(a->leg[k], g_material, MatrixMultiply(MatrixMultiply(MatrixRotateX(time * walk * 9.0f), MatrixTranslate(p.x, p.y, p.z)), world));
        }
        return;
    }
    float bob = walk * fabsf(sinf(cycle)) * 0.03f + (1 - walk) * sinf(t * 1.1f) * 0.005f;
    Matrix body = MatrixMultiply(MatrixTranslate(0, bob, 0), world);
    DrawMesh(a->body, g_material, body);
    for (int k = 0; k < 4; k++) {   /* a walk: diagonal pairs together */
        float ph = (k == 0 || k == 3) ? 0.0f : PI;
        Matrix rot = MatrixRotateX(walk * sinf(cycle + ph) * 0.45f);
        DrawMesh(a->leg[k], g_material, about(a->legPivot[k], rot, world));
    }
}

/* ------------------------------------------------------------ portrait */


/* Head pose for an expression: turn (yaw) and nod; + nod looks down. */
static void expression_pose(Expression e, float react, FigurePose *p)
{
    switch (e) {
    case EXPR_PLEASED: case EXPR_SMILING: p->nod = 0.04f; break;
    case EXPR_STERN:       p->nod = -0.1f; break;     /* chin up */
    case EXPR_ANGRY:       p->nod = -0.06f; p->headYaw = 0.25f; break;
    case EXPR_DOUBTFUL:    p->headYaw = -0.22f; p->nod = 0.05f; break;
    case EXPR_THINKING:    p->headYaw = 0.3f; p->nod = 0.16f; break;
    case EXPR_TURNED_AWAY: p->headYaw = 0.95f; break;
    default: break;
    }
    const float len = 0.8f;
    if (react < 0 || react > len) return;
    float fade = 1.0f - react / len;
    bool yes = e == EXPR_PLEASED || e == EXPR_SMILING || e == EXPR_NEUTRAL;
    if (yes) p->nod += sinf(react * PI * 5.0f) * 0.22f * fade;          /* a nod */
    else p->headYaw += sinf(react * PI * 6.0f) * 0.3f * fade;          /* a shake */
}

/* Behind the trader: a half-timbered town wall with plaster tinted by the
 * realm, laid out for the portrait's frame (about 1-2.6 m up, a metre or
 * two either side): posts either side of the head, shuttered windows over
 * the shoulders, braces further out for wide slots. */
static Mesh build_backdrop(Color realm, Color linen)
{
    static Builder b;
    b.tris = 0;
    b.m = MatrixIdentity();
    b.cut = CUT_NONE;
    const float Z = -1.3f;
    Color plaster = ColorBrightness(mix(linen, realm, 0.2f), -0.34f), beam = { 62, 46, 38, 255 };
    Color stone = { 92, 94, 100, 255 }, glass = { 34, 38, 48, 255 }, shutter = ColorBrightness(realm, -0.2f);
    box(&b, (Vector3){ 0, 2.0f, Z - 0.05f }, (Vector3){ 10, 4.0f, 0.1f }, plaster);
    box(&b, (Vector3){ 0, 0.25f, Z }, (Vector3){ 10, 0.5f, 0.2f }, stone);
    static const float POSTS[] = { 0.42f, 1.22f, 2.02f, 2.82f, 3.62f, 4.42f };
    for (int i = 0; i < 6; i++)
        for (int e = -1; e <= 1; e += 2)
            box(&b, (Vector3){ e * POSTS[i], 2.0f, Z + 0.02f }, (Vector3){ 0.11f, 4.0f, 0.08f }, beam);
    static const float RAILS[] = { 0.56f, 1.36f, 2.26f, 3.2f };
    for (int i = 0; i < 4; i++)
        box(&b, (Vector3){ 0, RAILS[i], Z + 0.03f }, (Vector3){ 10, 0.11f, 0.08f }, beam);
    /* braces: a diagonal in each outer panel, mirrored on the two sides */
    for (int i = 0; i < 5; i++)
        for (int row = 0; row < 3; row++) {
            if (i == 0 && row != 2) continue;   /* the windows, and the panel behind the trader */
            float x0 = POSTS[i], x1 = POSTS[i + 1], y0 = RAILS[row], y1 = RAILS[row + 1];
            float w = x1 - x0, h = y1 - y0, ang = atan2f(h, w), len = sqrtf(w * w + h * h) - 0.08f;
            for (int e = -1; e <= 1; e += 2) {
                bool up = ((i + row) & 1) != 0;
                b.m = MatrixMultiply(MatrixRotateZ((up ? ang : -ang) * e), MatrixTranslate(e * (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, Z + 0.025f));
                box(&b, (Vector3){ 0 }, (Vector3){ len, 0.09f, 0.07f }, beam);
                b.m = MatrixIdentity();
            }
        }
    for (int e = -1; e <= 1; e += 2) {   /* windows over the trader's shoulders */
        float x = e * (POSTS[0] + POSTS[1]) * 0.5f, y = (RAILS[1] + RAILS[2]) * 0.5f;
        box(&b, (Vector3){ x, y, Z + 0.01f }, (Vector3){ 0.42f, 0.6f, 0.06f }, glass);
        box(&b, (Vector3){ x, y, Z + 0.04f }, (Vector3){ 0.04f, 0.6f, 0.05f }, beam);
        box(&b, (Vector3){ x, y + 0.05f, Z + 0.04f }, (Vector3){ 0.42f, 0.04f, 0.05f }, beam);
        for (int k = -1; k <= 1; k += 2)
            box(&b, (Vector3){ x + k * 0.31f, y, Z + 0.05f }, (Vector3){ 0.2f, 0.6f, 0.04f }, shutter);
        box(&b, (Vector3){ x, y - 0.33f, Z + 0.08f }, (Vector3){ 0.56f, 0.05f, 0.16f }, beam);   /* sill */
    }
    int unused = 0;
    return finish(&b, &unused);
}

Texture2D figure3d_portrait(const World *w, int npcIndex, int pxW, int pxH, Expression e, float react, float time)
{
    figure3d_init();
    int tw = Clamp(pxW, 16, 1024) * 2, th = Clamp(pxH, 16, 1024) * 2;
    if (g_pRt.id == 0 || g_pRt.texture.width != tw || g_pRt.texture.height != th) {
        if (g_pRt.id) UnloadRenderTexture(g_pRt);
        g_pRt = LoadRenderTexture(tw, th);
        SetTextureFilter(g_pRt.texture, TEXTURE_FILTER_BILINEAR);
    }
    if (npcIndex != g_pNpc || w != g_pWorld || w->seed != g_pSeed) {   /* a new trader (or a new world under the same index) */
        if (g_pNpc >= 0) figure3d_free(&g_pFig);
        g_pFig = figure3d_build(w, npcIndex);
        PortraitColors pc = portrait_colors(&w->npcs[npcIndex]);
        if (g_pBackUsed) UnloadMesh(g_pBack);
        const Npc *pn = &w->npcs[npcIndex];
        g_pBack = waste_figure(pn) ? build_waste_backdrop(pn->city >= 0 ? w->realms[w->cities[pn->city].realm].color : pc.realm, pn->seed) : build_backdrop(pc.realm, pc.linen);
        g_pBackUsed = true;
        g_pNpc = npcIndex;
        g_pWorld = w;
        g_pSeed = w->seed;
    }
    FigurePose pose = { .time = time };
    expression_pose(e, react, &pose);
    /* The face eases from one expression to the next; a new trader, or a
     * jump in time (the face sheet), starts straight on the target. */
    static FaceShape cur;
    static float lastTime = -1e9f;
    static int lastNpc = -1;
    FaceShape want = figure3d_face(e);
    float dt = time - lastTime;
    if (lastNpc != npcIndex || dt < 0 || dt > 0.5f) cur = want;
    else {
        float k = 1.0f - expf(-14.0f * dt);
        cur.browL = Lerp(cur.browL, want.browL, k); cur.browR = Lerp(cur.browR, want.browR, k);
        cur.browTilt = Lerp(cur.browTilt, want.browTilt, k); cur.lid = Lerp(cur.lid, want.lid, k);
        cur.lookX = Lerp(cur.lookX, want.lookX, k); cur.lookY = Lerp(cur.lookY, want.lookY, k);
        cur.mouthX = Lerp(cur.mouthX, want.mouthX, k); cur.mouthTilt = Lerp(cur.mouthTilt, want.mouthTilt, k);
        cur.mouth = want.mouth;
    }
    lastTime = time;
    lastNpc = npcIndex;
    pose.face = cur;
    /* Head and shoulders at a fixed width of the scene, with the top of the
     * frame just above the head: the slot's height changes with the
     * dialogue below it, and that only shows more or less of the body
     * instead of zooming. Only very tall or very wide slots are clamped,
     * and the camera eases to a new framing rather than jumping. */
    float aspect = tw / (float)th;
    const float sceneWidth = 1.0f;   /* metres across the frame, at the trader */
    float wantSpan = Clamp(sceneWidth / aspect, 0.56f, 0.95f);
    static float span = -1;
    static float spanTime = -1e9f;
    if (span < 0 || time - spanTime > 0.5f || time < spanTime) span = wantSpan;
    else span = Lerp(span, wantSpan, 1.0f - expf(-10.0f * (time - spanTime)));
    spanTime = time;
    float top = fmaxf(g_pFig.height, 1.82f) + 0.04f, bottom = top - span;
    Camera3D cam = { .up = { 0, 1, 0 }, .fovy = 28, .projection = CAMERA_PERSPECTIVE };
    float dist = span * 0.5f / tanf(cam.fovy * 0.5f * DEG2RAD);
    cam.target = (Vector3){ 0, (top + bottom) * 0.5f, 0 };
    cam.position = (Vector3){ 0, cam.target.y + 0.12f, dist };

    /* The globe sets its own clip planes; the wall needs a few metres. */
    double nearWas = rlGetCullDistanceNear(), farWas = rlGetCullDistanceFar();
    rlSetClipPlanes(0.05, 50.0);
    BeginTextureMode(g_pRt);
    ClearBackground(BLANK);
    BeginMode3D(cam);
    figure3d_set_sun((Vector3){ 0.35f, 0.65f, 0.9f });   /* a key light from in front, above the player's shoulder */
    DrawMesh(g_pBack, g_material, MatrixIdentity());
    figure3d_draw(&g_pFig, MatrixRotateY(-0.38f), pose);   /* three-quarter view, facing the player's goods */
    figure3d_set_sun((Vector3){ 0.45f, 0.8f, 0.55f });
    EndMode3D();
    EndTextureMode();
    rlSetClipPlanes(nearWas, farWas);
    return g_pRt.texture;
}

/* ------------------------------------------------------------ stage helpers */

void figure3d_set_alpha(float a)
{
    figure3d_init();
    g_material.maps[MATERIAL_MAP_DIFFUSE].color.a = (unsigned char)(Clamp(a, 0, 1) * 255.0f + 0.5f);
}

Mesh figure3d_backdrop(Color realm, Color linen) { figure3d_init(); return build_backdrop(realm, linen); }

void figure3d_draw_mesh(Mesh m, Matrix world) { if (g_ready) DrawMesh(m, g_material, world); }

/* ------------------------------------------------------------ intro shot */

#define HEX_R 0.9f   /* metres, centre to corner, pointy-top: rows run along x */

/* A strip of countryside on hexes: a road along row 0, grass and fields
 * either side, woods behind, and water at the back. */
static Mesh build_hex_field(uint32_t seed)
{
    static Builder b;
    b.tris = 0; b.m = MatrixIdentity(); b.cut = CUT_NONE; b.inward = false;
    static const Color GRASS[] = { { 126, 150, 96, 255 }, { 112, 140, 86, 255 }, { 138, 156, 98, 255 } };
    Color road = { 178, 152, 112, 255 }, field = { 192, 170, 108, 255 }, wood = { 84, 112, 72, 255 };
    Color water = { 86, 122, 160, 255 }, trunk = { 92, 70, 52, 255 }, leaves = { 66, 98, 62, 255 };
    float w = sqrtf(3.0f) * HEX_R;
    for (int row = -7; row <= 6; row++)
        for (int q = -12; q <= 12; q++) {
            uint32_t h = hsh(seed + (uint32_t)(row * 131 + q * 7919), 5);
            float x = w * (q + (row & 1) * 0.5f), z = 1.5f * HEX_R * row;
            Color c = GRASS[h % 3];
            float top = 0.12f + (h >> 4) % 5 * 0.012f;
            bool trees = false;
            if (row == 0) { c = road; top = 0.1f; }
            else if (row <= -6) { c = water; top = 0.02f; }
            else if (row <= -4) { c = wood; trees = true; }
            else if ((h >> 8) % 5 == 0) c = field;
            else if (row < 0 && (h >> 12) % 4 == 0) trees = true;
            prism(&b, (Vector3){ x, -0.3f, z }, 0.3f + top, HEX_R * 0.97f, HEX_R * 0.97f, HEX_R * 0.97f, HEX_R * 0.97f, 6, PI / 6, c);
            if (trees)
                for (int k = 0; k < 1 + (int)((h >> 16) % 3); k++) {
                    float tx = x + ((int)((h >> (18 + 2 * k)) % 5) - 2) * 0.18f, tz = z + ((int)((h >> (24 + k)) % 3) - 1) * 0.25f;
                    float ht = 1.1f + (h >> (20 + k)) % 4 * 0.25f;
                    prism(&b, (Vector3){ tx, top, tz }, 0.3f, 0.06f, 0.06f, 0.05f, 0.05f, 5, 0, trunk);
                    prism(&b, (Vector3){ tx, top + 0.25f, tz }, ht, 0.38f, 0.38f, 0.0f, 0.0f, 7, 0, leaves);
                }
        }
    int tris;
    return finish(&b, &tris);
}

void figure3d_intro(const World *w, float t, float alpha)
{
    figure3d_init();
    static Mesh field;
    static Figure3D you;
    static Animal3D horse;
    static uint32_t builtFor;
    static bool built;
    uint32_t seed = w ? w->seed : 1;
    if (!built || builtFor != seed) {
        if (built) { UnloadMesh(field); figure3d_free(&you); figure3d_free_animal(&horse); }
        Npc n = { .profession = PROF_MERCHANT, .seed = seed ^ 0x5EEDCAFEu, .look = (uint8_t)(w && w->npcCount ? w->npcs[0].look : 0), .moodDay = -1 };
        you = figure3d_build_npc(&n);
        horse = figure3d_build_animal(ANIMAL_HORSE, seed);
        field = build_hex_field(seed);
        builtFor = seed;
        built = true;
    }
    /* Walking along the road, left to right; the camera keeps pace a little behind. */
    float x = -2.6f + t * 1.15f;
    float aspect = GetScreenWidth() / (float)GetScreenHeight();
    Camera3D cam = { .up = { 0, 1, 0 }, .fovy = 34, .projection = CAMERA_PERSPECTIVE };
    /* About 6.5 m across at the pair, whatever the window's shape; centred
     * between trader and horse, a step ahead of them. */
    float back = fmaxf(3.25f / (tanf(cam.fovy * 0.5f * DEG2RAD) * aspect), 6.0f);
    float mid = x - 0.6f;
    cam.position = (Vector3){ mid - 0.5f, 2.5f, back };
    cam.target = (Vector3){ mid + 0.3f, 1.1f, -0.5f };
    double nearWas = rlGetCullDistanceNear(), farWas = rlGetCullDistanceFar();
    rlSetClipPlanes(0.05, 80.0);
    BeginMode3D(cam);
    figure3d_set_sun((Vector3){ -0.45f, 0.75f, 0.55f });   /* low evening light from the left */
    figure3d_set_alpha(alpha);
    DrawMesh(field, g_material, MatrixIdentity());
    Matrix along = MatrixRotateY(PI / 2);   /* figures face +Z; turn them to +X */
    figure3d_draw(&you, MatrixMultiply(along, MatrixTranslate(x, 0.1f, 0.15f)), (FigurePose){ .time = t, .walk = 1, .face = figure3d_face(EXPR_PLEASED) });
    figure3d_draw_animal(&horse, MatrixMultiply(along, MatrixTranslate(x - 1.55f, 0.1f, -0.15f)), t, 1);
    figure3d_set_alpha(1);
    figure3d_set_sun((Vector3){ 0.45f, 0.8f, 0.55f });
    EndMode3D();
    rlSetClipPlanes(nearWas, farWas);
}

/* ------------------------------------------------------------ thumbnails */

#define THUMB_CACHE 24
static struct { RenderTexture2D rt; uint32_t seed; int npc, size; unsigned used; } g_thumbs[THUMB_CACHE];
static unsigned g_thumbClock;

static void thumbs_free(void)
{
    for (int i = 0; i < THUMB_CACHE; i++)
        if (g_thumbs[i].rt.id) UnloadRenderTexture(g_thumbs[i].rt);
    memset(g_thumbs, 0, sizeof g_thumbs);
}

Texture2D figure3d_thumb(const World *w, int npcIndex, int size)
{
    figure3d_init();
    size = Clamp(size, 16, 256) * 2;
    int slot = 0;
    for (int i = 0; i < THUMB_CACHE; i++) {
        if (g_thumbs[i].rt.id && g_thumbs[i].seed == w->seed && g_thumbs[i].npc == npcIndex && g_thumbs[i].size == size) {
            g_thumbs[i].used = ++g_thumbClock;
            return g_thumbs[i].rt.texture;
        }
        if (g_thumbs[i].used < g_thumbs[slot].used) slot = i;   /* the least recently used (or empty) */
    }
    if (g_thumbs[slot].rt.id && g_thumbs[slot].size != size) { UnloadRenderTexture(g_thumbs[slot].rt); g_thumbs[slot].rt.id = 0; }
    if (!g_thumbs[slot].rt.id) {
        g_thumbs[slot].rt = LoadRenderTexture(size, size);
        SetTextureFilter(g_thumbs[slot].rt.texture, TEXTURE_FILTER_BILINEAR);
    }
    g_thumbs[slot].seed = w->seed;
    g_thumbs[slot].npc = npcIndex;
    g_thumbs[slot].size = size;
    g_thumbs[slot].used = ++g_thumbClock;

    const Npc *n = &w->npcs[npcIndex];
    Figure3D f = figure3d_build(w, npcIndex);
    PortraitColors pc = portrait_colors(n);
    Color plaster = waste_figure(n) ? (Color){ 92, 76, 66, 255 } : ColorBrightness(ColorLerp(pc.linen, pc.realm, 0.2f), -0.34f);
    float top = fmaxf(f.height, 1.82f) + 0.06f, span = 0.54f;
    Camera3D cam = { .up = { 0, 1, 0 }, .fovy = 24, .projection = CAMERA_PERSPECTIVE };
    cam.target = (Vector3){ 0, top - span * 0.5f, 0 };
    cam.position = (Vector3){ 0, cam.target.y + 0.08f, span * 0.5f / tanf(cam.fovy * 0.5f * DEG2RAD) };
    /* A still: no blink, the neutral face, a quarter turn toward the goods. */
    FigurePose pose = { .time = 0.0f, .face = figure3d_face(EXPR_NEUTRAL) };
    bool blinkWas = g_noBlink;
    g_noBlink = true;
    double nearWas = rlGetCullDistanceNear(), farWas = rlGetCullDistanceFar();
    rlSetClipPlanes(0.05, 50.0);
    BeginTextureMode(g_thumbs[slot].rt);
    ClearBackground(plaster);
    BeginMode3D(cam);
    figure3d_set_sun((Vector3){ 0.35f, 0.65f, 0.9f });
    figure3d_draw(&f, MatrixRotateY(-0.3f), pose);
    figure3d_set_sun((Vector3){ 0.45f, 0.8f, 0.55f });
    EndMode3D();
    EndTextureMode();
    rlSetClipPlanes(nearWas, farWas);
    g_noBlink = blinkWas;
    figure3d_free(&f);
    return g_thumbs[slot].rt.texture;
}

/* ------------------------------------------------------------ viewer */

#define VIEW_COUNT 6

/* Where trader i stands: one row of six, or two rows of three in a narrow window. */
static Vector3 view_spot(int i, int cols)
{
    int row = i / cols, col = i % cols;
    return (Vector3){ (col - (cols - 1) * 0.5f) * 1.0f, 0, -row * 1.3f };
}

void figure3d_viewer(const World *w, int first, Font label, const char *shotPath, int frames)
{
    figure3d_init();
    Figure3D figs[VIEW_COUNT] = { 0 };
    int built = -1, frame = 0;
    /* HEXMARKET_FIGURE_ORBIT=<radians> fixes the camera angle (0 = in front). */
    const char *fixed = getenv("HEXMARKET_FIGURE_ORBIT");
    float time = 0, orbit = fixed ? (float)atof(fixed) : 0.5f;
    Camera3D cam = { .up = { 0, 1, 0 }, .fovy = 30, .projection = CAMERA_PERSPECTIVE };
    if (w->npcCount <= 0) return;
    first = ((first % w->npcCount) + w->npcCount) % w->npcCount;
    /* HEXMARKET_PORTRAIT=<w>x<h>: render that trader's market portrait at
     * a slot of that size into shotPath (as the market would), and return. */
    int pw, ph;
    /* With HEXMARKET_FACES=1, a sheet of every expression (4 x 2), labelled. */
    if (getenv("HEXMARKET_PORTRAIT") && sscanf(getenv("HEXMARKET_PORTRAIT"), "%dx%d", &pw, &ph) == 2 && shotPath) {
        bool sheet = getenv("HEXMARKET_FACES") != NULL;
        int count = sheet ? EXPR_COUNT : 1, cols = sheet ? 4 : 1;
        Image out = GenImageColor(pw * cols, ph * ((count + cols - 1) / cols), (Color){ 46, 52, 64, 255 });
        g_noBlink = true;
        for (int k = 0; k < count; k++) {
            Texture2D t = { 0 };
            for (int i = 0; i < 2; i++) {
                BeginDrawing();
                ClearBackground((Color){ 46, 52, 64, 255 });
                t = figure3d_portrait(w, first, pw, ph, sheet ? (Expression)k : EXPR_NEUTRAL, -1, 10.0f + k * 10.0f);
                EndDrawing();
            }
            Image img = LoadImageFromTexture(t);
            ImageFlipVertical(&img);
            ImageResize(&img, pw, ph);
            if (sheet) ImageDrawTextEx(&img, label, figure3d_expression_name((Expression)k), (Vector2){ 10, 8 }, 20, 1, WHITE);
            ImageDrawImage(&out, img, (k % cols) * pw, (k / cols) * ph, WHITE);
            UnloadImage(img);
        }
        g_noBlink = false;
        ExportImage(out, shotPath);
        UnloadImage(out);
        return;
    }
    while (!WindowShouldClose()) {
        if (IsKeyPressed(KEY_RIGHT)) first = (first + VIEW_COUNT) % w->npcCount;
        if (IsKeyPressed(KEY_LEFT)) first = ((first - VIEW_COUNT) % w->npcCount + w->npcCount) % w->npcCount;
        if (built != first) {
            for (int i = 0; i < VIEW_COUNT; i++) figure3d_free(&figs[i]);
            for (int i = 0; i < VIEW_COUNT; i++) figs[i] = figure3d_build(w, (first + i) % w->npcCount);
            built = first;
        }
        float dt = shotPath ? 1.0f / 30.0f : GetFrameTime();
        time += dt;
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) orbit -= GetMouseDelta().x * 0.01f;
        else if (!shotPath && !fixed) orbit += dt * 0.25f;
        float aspect = GetScreenWidth() / (float)GetScreenHeight();
        int cols = aspect < 1.3f ? 3 : VIEW_COUNT, rows = (VIEW_COUNT + cols - 1) / cols;
        /* far enough back that the row fits across the window */
        float half = cols * 0.5f + 0.3f, tanHalf = tanf(cam.fovy * 0.5f * DEG2RAD);
        float dist = fmaxf(4.5f, half / (tanHalf * aspect)) + (rows - 1) * 0.65f;
        float height = rows > 1 ? 2.6f : 1.9f;
        cam.target = (Vector3){ 0, rows > 1 ? 1.2f : 0.95f, -(rows - 1) * 0.65f };
        cam.position = (Vector3){ cam.target.x + sinf(orbit) * dist, height, cam.target.z + cosf(orbit) * dist };

        BeginDrawing();
        ClearBackground((Color){ 46, 52, 64, 255 });
        BeginMode3D(cam);
        for (int i = VIEW_COUNT - 1; i >= 0; i--) {
            Vector3 at = view_spot(i, cols);
            /* a hexagonal plinth under each */
            DrawCylinder((Vector3){ at.x, -0.06f, at.z }, 0.42f, 0.42f, 0.06f, 6, (Color){ 76, 86, 106, 255 });
            DrawCylinderWires((Vector3){ at.x, -0.06f, at.z }, 0.42f, 0.42f, 0.06f, 6, (Color){ 59, 66, 82, 255 });
            FigurePose pose = { .time = time, .walk = i == VIEW_COUNT - 1 ? 1.0f : 0.0f, .headYaw = 0, .nod = 0,
                                .face = figure3d_face((Expression)((first + i) % EXPR_COUNT)) };
            figure3d_draw(&figs[i], MatrixTranslate(at.x, at.y, at.z), pose);
        }
        EndMode3D();
        for (int i = 0; i < VIEW_COUNT; i++) {
            const Npc *n = &w->npcs[(first + i) % w->npcCount];
            Vector3 at = view_spot(i, cols);
            Vector2 sp = GetWorldToScreen((Vector3){ at.x, -0.12f, at.z + 0.45f }, cam);
            const char *a = n->name, *b2 = TextFormat("%s, %s%s", npc_trade_name(n),
                                                       figure3d_expression_name((Expression)((first + i) % EXPR_COUNT)), i == VIEW_COUNT - 1 ? ", walking" : "");
            float fs = 18;
            Vector2 sa = MeasureTextEx(label, a, fs, 1), sb = MeasureTextEx(label, b2, fs * 0.8f, 1);
            DrawTextEx(label, a, (Vector2){ sp.x - sa.x / 2, sp.y }, fs, 1, (Color){ 236, 239, 244, 255 });
            DrawTextEx(label, b2, (Vector2){ sp.x - sb.x / 2, sp.y + fs + 2 }, fs * 0.8f, 1, (Color){ 216, 222, 233, 200 });
        }
        DrawTextEx(label, TextFormat("Traders %d-%d of %d   Left/Right: page   drag: turn   Esc: quit",
                                     first + 1, first + VIEW_COUNT, w->npcCount), (Vector2){ 16, 12 }, 20, 1, (Color){ 216, 222, 233, 255 });
        EndDrawing();
        if (shotPath && ++frame >= frames) { TakeScreenshot(shotPath); break; }
    }
    for (int i = 0; i < VIEW_COUNT; i++) figure3d_free(&figs[i]);
}
