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
    "in vec3 vertexPosition; in vec3 vertexNormal; in vec4 vertexColor;\n"
    "uniform mat4 mvp; uniform mat4 matNormal;\n"
    "out vec4 fragColor; out vec3 fragNormal;\n"
    "void main() {\n"
    "    fragColor = vertexColor;\n"
    "    fragNormal = (matNormal * vec4(vertexNormal, 0.0)).xyz;\n"
    "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "}\n";

/* One sun plus a sky (from above) / ground (from below) ambient. */
static const char *FS =
    "#version 330\n"
    "in vec4 fragColor; in vec3 fragNormal;\n"
    "uniform vec4 colDiffuse; uniform vec3 toSun;\n"
    "out vec4 finalColor;\n"
    "void main() {\n"
    "    vec3 n = normalize(fragNormal);\n"
    "    float sun = max(dot(n, toSun), 0.0);\n"
    "    vec3 amb = mix(vec3(0.50, 0.46, 0.46), vec3(0.58, 0.62, 0.70), 0.5 + 0.5 * n.y);\n"
    "    vec3 light = amb + vec3(0.62, 0.58, 0.50) * sun;\n"
    "    finalColor = vec4(fragColor.rgb * colDiffuse.rgb * light, fragColor.a * colDiffuse.a);\n"
    "}\n";

static Shader g_shader;
static Material g_material;
static int g_sunLoc = -1;
static bool g_ready;

/* .glb overrides, one per profession, loaded on first use. */
typedef struct TraderArt { bool tried; bool ok; Model model; ModelAnimation *anims; int animCount; float scale, lift; } TraderArt;
static TraderArt g_art[PROF_COUNT];

/* The market portrait: one figure and its render target. */
static Figure3D g_pFig;
static int g_pNpc = -1;
static const World *g_pWorld;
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

void figure3d_shutdown(void)
{
    if (!g_ready) return;
    for (int i = 0; i < PROF_COUNT; i++)
        if (g_art[i].ok) {
            if (g_art[i].anims) UnloadModelAnimations(g_art[i].anims, g_art[i].animCount);
            UnloadModel(g_art[i].model);
        }
    memset(g_art, 0, sizeof g_art);
    if (g_pNpc >= 0) figure3d_free(&g_pFig);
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
typedef struct Builder {
    float pos[4096 * 9];
    float nrm[4096 * 9];
    unsigned char col[4096 * 12];
    int tris;
    Matrix m;          /* applied to every vertex added */
    /* A face opening: while set, triangles whose centre lies in front of
     * openZ and below openY are left out (hoods, coifs, mail). */
    bool open;
    float openZ, openY;
} Builder;

static void tri(Builder *b, Vector3 a, Vector3 c1, Vector3 c2, Vector3 inside, Color col)
{
    if (b->tris >= 4096) return;
    Vector3 n = Vector3CrossProduct(Vector3Subtract(c1, a), Vector3Subtract(c2, a));
    if (Vector3LengthSqr(n) < 1e-12f) return;   /* collapsed at a pole */
    Vector3 mid = Vector3Scale(Vector3Add(Vector3Add(a, c1), c2), 1.0f / 3.0f);
    if (b->open && mid.z > b->openZ && mid.y < b->openY) return;
    if (Vector3DotProduct(n, Vector3Subtract(mid, inside)) < 0) { Vector3 t = c1; c1 = c2; c2 = t; }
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
    Vector3 lo[16], hi[16];
    if (sides > 16) sides = 16;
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
    Vector3 ring[2][16];
    if (slices > 16) slices = 16;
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
        Vector3 first[16], *rg = ring[rings & 1];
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
#define HIP_Y      0.86f
#define WAIST_Y    0.98f
#define SHOULDER_Y 1.40f
#define NECK_Y     1.47f
#define HEAD_Y     1.62f
#define ARM_X      0.235f
#define ARM_LEN    0.58f

static void build_head(Builder *b, const PortraitParts *p, const PortraitColors *c, uint32_t s, float *top)
{
    static const float HEAD_SHAPE[LOOK_HEADS][2] = {   /* width, height factors, like the portrait's heads */
        { 1.0f, 1.0f }, { 1.07f, 1.0f }, { 0.96f, 1.06f }, { 1.1f, 1.0f }, { 1.0f, 1.09f }, { 1.04f, 0.94f },
    };
    float rx = 0.115f * HEAD_SHAPE[p->head % LOOK_HEADS][0], ry = 0.135f * HEAD_SHAPE[p->head % LOOK_HEADS][1], rz = 0.125f;
    Vector3 hc = { 0, HEAD_Y, 0 };
    Color dark = { 40, 36, 40, 255 };
    ellipsoid(b, hc, rx, ry, rz, 8, 5, c->skin);
    /* Nose and eyes: enough to see which way they face. */
    Vector3 nose[4] = { { 0, HEAD_Y - 0.01f, rz + 0.035f }, { -0.022f, HEAD_Y - 0.035f, rz - 0.01f },
                        { 0.022f, HEAD_Y - 0.035f, rz - 0.01f }, { 0, HEAD_Y + 0.03f, rz - 0.015f } };
    Vector3 nin = { 0, HEAD_Y - 0.01f, rz - 0.03f };
    tri(b, nose[0], nose[1], nose[2], nin, ColorBrightness(c->skin, -0.08f));
    tri(b, nose[0], nose[1], nose[3], nin, c->skin);
    tri(b, nose[0], nose[2], nose[3], nin, c->skin);
    for (int e = -1; e <= 1; e += 2) box(b, (Vector3){ e * 0.045f, HEAD_Y + 0.02f, rz * 0.93f }, (Vector3){ 0.028f, 0.02f, 0.02f }, dark);
    box(b, (Vector3){ 0, HEAD_Y - 0.072f, rz * 0.86f }, (Vector3){ 0.05f, 0.012f, 0.02f }, ColorBrightness(c->skin, -0.45f));   /* mouth */

    int hw = p->headwear;
    bool covers = hw == HW_HOOD || hw == HW_TURBAN || hw == HW_HELM || hw == HW_COIF;
    bool bald = p->hair == 8 || p->hair == 9;
    bool longHair = p->hair == 5 || p->hair == 6;
    float crown = HEAD_Y + ry;
    if (!covers && !bald) {   /* a skull cap of hair, pushed back off the face */
        ellipsoid_band(b, (Vector3){ 0, HEAD_Y + 0.012f, -0.012f }, rx * 1.1f, ry * 1.06f, rz * 1.06f, 8, 3, 0.15f, PI / 2, c->hair);
        if (longHair) prism(b, (Vector3){ 0, HEAD_Y - 0.2f, -0.06f }, 0.24f, rx * 0.95f, 0.06f, rx * 1.05f, 0.08f, 6, PI / 6, c->hair);
        crown += 0.01f;
    }
    switch (hw) {
    case HW_COIF:   /* linen hugging the head and tied under the chin */
        b->open = true; b->openZ = rz * 0.45f; b->openY = HEAD_Y + 0.07f;
        ellipsoid_band(b, (Vector3){ 0, HEAD_Y + 0.01f, -0.015f }, rx * 1.12f, ry * 1.08f, rz * 1.06f, 8, 4, -0.5f, PI / 2, c->hat);
        b->open = false;
        crown += 0.012f;
        break;
    case HW_HOOD:   /* hood, a point at the back, and a short cape on the shoulders */
        b->open = true; b->openZ = rz * 0.3f; b->openY = HEAD_Y + 0.085f;
        ellipsoid_band(b, (Vector3){ 0, HEAD_Y + 0.015f, -0.03f }, rx * 1.3f, ry * 1.18f, rz * 1.22f, 8, 4, -0.7f, PI / 2, c->hat);
        b->open = false;
        /* the point (liripipe) hangs down the back */
        b->m = MatrixMultiply(MatrixRotateX(-2.75f), MatrixTranslate(0, HEAD_Y + 0.04f, -0.14f));
        prism(b, (Vector3){ 0 }, 0.3f, 0.05f, 0.045f, 0.012f, 0.012f, 6, 0, ColorBrightness(c->hat, -0.04f));
        b->m = MatrixIdentity();
        prism(b, (Vector3){ 0, SHOULDER_Y - 0.1f, 0 }, 0.16f, 0.27f, 0.2f, 0.13f, 0.12f, 6, PI / 6, ColorBrightness(c->hat, -0.06f));
        crown += 0.03f;
        break;
    case HW_CAP:    /* a soft cap with a brim, worn a little to one side */
        prism(b, (Vector3){ 0.01f, crown - 0.05f, 0 }, 0.03f, rx * 1.25f, rz * 1.2f, rx * 1.2f, rz * 1.15f, 8, 0, ColorBrightness(c->hat, -0.1f));
        ellipsoid_band(b, (Vector3){ 0.012f, crown - 0.02f, -0.005f }, rx * 1.05f, 0.07f, rz * 1.02f, 8, 2, 0, PI / 2, c->hat);
        crown += 0.05f;
        break;
    case HW_TURBAN:
        prism(b, (Vector3){ 0, crown - 0.07f, 0 }, 0.06f, rx * 1.3f, rz * 1.3f, rx * 1.35f, rz * 1.32f, 8, 0, c->hat);
        prism(b, (Vector3){ 0, crown - 0.01f, -0.005f }, 0.05f, rx * 1.3f, rz * 1.3f, rx * 1.05f, rz * 1.05f, 8, PI / 8, ColorBrightness(c->hat, -0.12f));
        ellipsoid_band(b, (Vector3){ 0, crown + 0.04f, -0.01f }, rx * 0.85f, 0.05f, rz * 0.85f, 8, 2, 0, PI / 2, c->hat);
        if (hsh(s, 24) % 2) box(b, (Vector3){ 0, crown - 0.03f, rz * 1.33f }, (Vector3){ 0.025f, 0.025f, 0.02f }, (Color){ 200, 50, 70, 255 });
        crown += 0.09f;
        break;
    case HW_FUR_HAT:
        prism(b, (Vector3){ 0, crown - 0.05f, 0 }, 0.13f, rx * 1.0f, rz * 1.0f, rx * 0.95f, rz * 0.95f, 6, PI / 6, c->hat);
        prism(b, (Vector3){ 0, crown - 0.07f, 0 }, 0.06f, rx * 1.28f, rz * 1.28f, rx * 1.28f, rz * 1.28f, 6, PI / 6, (Color){ 128, 98, 70, 255 });
        crown += 0.09f;
        break;
    case HW_HELM:   /* a conical helm with a nasal, over a mail coif */
        b->open = true; b->openZ = rz * 0.3f; b->openY = HEAD_Y + 0.06f;
        ellipsoid_band(b, (Vector3){ 0, HEAD_Y, -0.015f }, rx * 1.16f, ry * 1.1f, rz * 1.1f, 8, 3, -0.6f, 0.3f, ColorBrightness(c->steel, -0.25f));
        b->open = false;
        prism(b, (Vector3){ 0, HEAD_Y + 0.03f, 0 }, 0.17f, rx * 1.22f, rz * 1.22f, 0.006f, 0.006f, 6, PI / 6, c->steel);
        prism(b, (Vector3){ 0, HEAD_Y + 0.02f, 0 }, 0.025f, rx * 1.27f, rz * 1.27f, rx * 1.27f, rz * 1.27f, 6, PI / 6, ColorBrightness(c->steel, -0.2f));
        box(b, (Vector3){ 0, HEAD_Y - 0.0f, rz * 1.2f }, (Vector3){ 0.022f, 0.09f, 0.018f }, ColorBrightness(c->steel, -0.2f));
        crown += 0.08f;
        break;
    default: break;
    }
    *top = crown;
}

/* The thing they carry in the right hand, which hangs at (0, -ARM_LEN, 0)
 * from the shoulder in arm space. */
static void build_prop(Builder *b, int prof, const PortraitColors *c)
{
    Vector3 hand = { 0, -ARM_LEN - 0.02f, 0.02f };
    Color wood = { 120, 86, 56, 255 };
    switch (prof) {
    case PROF_FARMER:        /* a staff */
    case PROF_HORSE_TRADER:
        prism(b, (Vector3){ 0, -ARM_LEN - 0.5f, 0.03f }, 1.25f, 0.018f, 0.018f, 0.016f, 0.016f, 6, 0, wood);
        break;
    case PROF_SOLDIER:       /* a spear */
        prism(b, (Vector3){ 0, -ARM_LEN - 0.55f, 0.03f }, 1.75f, 0.016f, 0.016f, 0.016f, 0.016f, 6, 0, wood);
        prism(b, (Vector3){ 0, -ARM_LEN + 1.2f, 0.03f }, 0.16f, 0.03f, 0.012f, 0.002f, 0.002f, 4, 0, c->steel);
        break;
    case PROF_BLACKSMITH:    /* a hammer */
        prism(b, (Vector3){ 0, hand.y - 0.05f, hand.z }, 0.3f, 0.014f, 0.014f, 0.014f, 0.014f, 6, 0, wood);
        box(b, (Vector3){ 0, hand.y + 0.25f, hand.z + 0.01f }, (Vector3){ 0.05f, 0.05f, 0.12f }, (Color){ 80, 82, 88, 255 });
        break;
    case PROF_SCRIBE:        /* a ledger */
    case PROF_MERCHANT:
        box(b, (Vector3){ 0.01f, hand.y + 0.02f, hand.z + 0.06f }, (Vector3){ 0.04f, 0.2f, 0.15f }, prof == PROF_SCRIBE ? (Color){ 140, 60, 50, 255 } : (Color){ 104, 70, 46, 255 });
        box(b, (Vector3){ 0.012f, hand.y + 0.02f, hand.z + 0.06f }, (Vector3){ 0.042f, 0.18f, 0.13f }, c->linen);
        break;
    case PROF_APOTHECARY:    /* a bottle */
        prism(b, (Vector3){ 0, hand.y - 0.07f, hand.z + 0.03f }, 0.1f, 0.04f, 0.04f, 0.035f, 0.035f, 6, 0, (Color){ 150, 200, 140, 255 });
        prism(b, (Vector3){ 0, hand.y + 0.03f, hand.z + 0.03f }, 0.05f, 0.014f, 0.014f, 0.014f, 0.014f, 6, 0, (Color){ 150, 110, 70, 255 });
        break;
    case PROF_WEAVER:        /* a bolt of cloth under the arm */
        box(b, (Vector3){ 0.02f, -ARM_LEN * 0.5f, 0.06f }, (Vector3){ 0.11f, 0.11f, 0.42f }, c->realm);
        break;
    case PROF_INNKEEPER:     /* a jug */
        prism(b, (Vector3){ 0, hand.y - 0.1f, hand.z + 0.04f }, 0.16f, 0.055f, 0.055f, 0.045f, 0.045f, 6, 0, (Color){ 176, 120, 84, 255 });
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
        if (FileExists(path)) {
            g_art[prof].model = LoadModel(path);
            g_art[prof].anims = LoadModelAnimations(path, &g_art[prof].animCount);
            BoundingBox bb = GetModelBoundingBox(g_art[prof].model);
            float h = bb.max.y - bb.min.y;
            g_art[prof].scale = h > 0 ? 1.78f / h : 1.0f;
            g_art[prof].lift = -bb.min.y * g_art[prof].scale;
            g_art[prof].ok = true;
            TraceLog(LOG_INFO, "FIGURE: %s uses %s", profession_name(prof), path);
        }
    }
    return g_art[prof].ok ? prof : -1;
}

Figure3D figure3d_build(const World *w, int npcIndex)
{
    static Builder b;   /* ~250 KB: keep it off the stack */
    const Npc *n = &w->npcs[npcIndex];
    PortraitParts p = portrait_parts(n);
    PortraitColors c = portrait_colors(n);
    uint32_t s = n->seed;
    int prof = n->profession;
    Figure3D f = { .profession = prof, .seed = s, .art = -1 };
    b.tris = 0;
    b.m = MatrixIdentity();

    Color cloth = c.cloth, hose = ColorBrightness(cloth, -0.35f), shoe = { 62, 46, 38, 255 };
    Color belt = { 92, 66, 44, 255 };
    float bulk = 1.0f + ((int)(hsh(s, 30) % 5) - 2) * 0.04f;   /* some are stouter */
    bool robe = long_robe(prof);

    /* Body: robe or tunic, torso, belt, neck, and the profession's marks. */
    if (robe) {
        prism(&b, (Vector3){ 0, 0.02f, 0 }, WAIST_Y - 0.02f, 0.27f * bulk, 0.24f * bulk, 0.19f * bulk, 0.15f * bulk, 6, PI / 6, cloth);
        for (int e = -1; e <= 1; e += 2) box(&b, (Vector3){ e * 0.08f, 0.025f, 0.12f }, (Vector3){ 0.08f, 0.05f, 0.14f }, shoe);
    } else {
        prism(&b, (Vector3){ 0, HIP_Y - 0.3f, 0 }, WAIST_Y - HIP_Y + 0.3f, 0.25f * bulk, 0.2f * bulk, 0.19f * bulk, 0.15f * bulk, 6, PI / 6, cloth);
    }
    prism(&b, (Vector3){ 0, WAIST_Y, 0 }, SHOULDER_Y - WAIST_Y, 0.19f * bulk, 0.15f * bulk, 0.23f, 0.15f, 6, PI / 6, cloth);
    prism(&b, (Vector3){ 0, SHOULDER_Y - 0.04f, 0 }, 0.06f, 0.23f, 0.15f, 0.12f, 0.1f, 6, PI / 6, ColorBrightness(cloth, 0.06f));
    prism(&b, (Vector3){ 0, WAIST_Y - 0.03f, 0 }, 0.06f, 0.198f * bulk, 0.158f * bulk, 0.198f * bulk, 0.158f * bulk, 6, PI / 6, belt);
    prism(&b, (Vector3){ 0, SHOULDER_Y + 0.01f, 0 }, NECK_Y - SHOULDER_Y + 0.08f, 0.05f, 0.05f, 0.05f, 0.05f, 6, 0, c.skin);
    switch (prof) {
    case PROF_MERCHANT:      /* fur collar and a gold chain */
        prism(&b, (Vector3){ 0, SHOULDER_Y - 0.03f, 0 }, 0.06f, 0.24f, 0.17f, 0.14f, 0.12f, 6, PI / 6, (Color){ 128, 96, 64, 255 });
        box(&b, (Vector3){ 0, SHOULDER_Y - 0.12f, 0.155f }, (Vector3){ 0.04f, 0.04f, 0.02f }, c.gold);
        break;
    case PROF_JEWELLER:
        box(&b, (Vector3){ 0, SHOULDER_Y - 0.1f, 0.155f }, (Vector3){ 0.035f, 0.035f, 0.02f }, (Color){ 200, 50, 70, 255 });
        prism(&b, (Vector3){ 0, SHOULDER_Y - 0.02f, 0 }, 0.02f, 0.2f, 0.152f, 0.16f, 0.13f, 6, PI / 6, c.gold);
        break;
    case PROF_BLACKSMITH:    /* leather apron */
    case PROF_INNKEEPER:
        box(&b, (Vector3){ 0, (WAIST_Y + SHOULDER_Y) * 0.5f - 0.2f, 0.14f * bulk + 0.01f }, (Vector3){ 0.26f, 0.62f, 0.02f },
            prof == PROF_INNKEEPER ? c.linen : (Color){ 104, 70, 46, 255 });
        break;
    case PROF_PRIEST:        /* white band and a gold cross */
        prism(&b, (Vector3){ 0, SHOULDER_Y + 0.01f, 0 }, 0.03f, 0.08f, 0.07f, 0.065f, 0.065f, 6, 0, c.linen);
        box(&b, (Vector3){ 0, SHOULDER_Y - 0.16f, 0.16f }, (Vector3){ 0.025f, 0.11f, 0.02f }, c.gold);
        box(&b, (Vector3){ 0, SHOULDER_Y - 0.14f, 0.16f }, (Vector3){ 0.07f, 0.022f, 0.02f }, c.gold);
        break;
    case PROF_SOLDIER:       /* mail shirt under a linen tabard with a red cross */
        box(&b, (Vector3){ 0, (WAIST_Y + SHOULDER_Y) * 0.5f - 0.08f, 0.15f }, (Vector3){ 0.3f, 0.58f, 0.02f }, c.linen);
        box(&b, (Vector3){ 0, (WAIST_Y + SHOULDER_Y) * 0.5f - 0.04f, 0.162f }, (Vector3){ 0.05f, 0.32f, 0.01f }, (Color){ 176, 52, 52, 255 });
        box(&b, (Vector3){ 0, (WAIST_Y + SHOULDER_Y) * 0.5f + 0.04f, 0.162f }, (Vector3){ 0.2f, 0.05f, 0.01f }, (Color){ 176, 52, 52, 255 });
        break;
    case PROF_APOTHECARY:    /* a satchel on the hip */
        box(&b, (Vector3){ -0.2f, WAIST_Y - 0.08f, 0.02f }, (Vector3){ 0.06f, 0.14f, 0.16f }, (Color){ 150, 110, 70, 255 });
        break;
    case PROF_FARMER:        /* a rope belt instead of leather */
    case PROF_HORSE_TRADER:
        prism(&b, (Vector3){ 0, WAIST_Y - 0.02f, 0 }, 0.035f, 0.2f * bulk, 0.16f * bulk, 0.2f * bulk, 0.16f * bulk, 6, PI / 6, ColorBrightness(cloth, -0.45f));
        break;
    default: break;
    }
    f.part[FIG_BODY] = finish(&b, &f.triangles);
    f.used[FIG_BODY] = true;

    float top = 0;
    build_head(&b, &p, &c, s, &top);
    f.part[FIG_HEAD] = finish(&b, &f.triangles);
    f.used[FIG_HEAD] = true;
    f.pivot[FIG_HEAD] = (Vector3){ 0, NECK_Y, 0 };
    f.height = top;

    /* Arms: built hanging from the shoulder at the origin, moved there by
     * the builder's matrix so the pivot is the shoulder. */
    for (int side = 0; side < 2; side++) {
        float x = (side ? -ARM_X : ARM_X) * (0.96f + 0.04f * bulk);
        b.m = MatrixMultiply(MatrixRotateZ(side ? -0.06f : 0.06f), MatrixTranslate(x, SHOULDER_Y - 0.03f, 0));
        Color sleeve = prof == PROF_SOLDIER ? ColorBrightness(c.steel, -0.25f) : ColorBrightness(cloth, -0.05f);
        prism(&b, (Vector3){ 0, -ARM_LEN + 0.06f, 0 }, ARM_LEN, 0.05f, 0.05f, 0.065f, 0.065f, 6, 0, sleeve);
        ellipsoid(&b, (Vector3){ 0, -ARM_LEN + 0.03f, 0.01f }, 0.04f, 0.05f, 0.045f, 6, 3, c.skin);
        if (side == 1) build_prop(&b, prof, &c);
        int part = side ? FIG_ARM_R : FIG_ARM_L;
        f.part[part] = finish(&b, &f.triangles);
        f.used[part] = true;
        f.pivot[part] = (Vector3){ x, SHOULDER_Y - 0.03f, 0 };
    }
    /* Legs (short tunics only): hose and shoes, from the hip. */
    if (!robe) {
        for (int side = 0; side < 2; side++) {
            float x = side ? -0.09f : 0.09f;
            prism(&b, (Vector3){ x, 0.05f, 0 }, HIP_Y - 0.05f, 0.055f, 0.06f, 0.075f, 0.075f, 6, 0, hose);
            box(&b, (Vector3){ x, 0.03f, 0.035f }, (Vector3){ 0.09f, 0.06f, 0.2f }, shoe);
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
        if (a->animCount > 0 && a->anims[0].keyframeCount > 0)
            UpdateModelAnimation(a->model, a->anims[0], fmodf(t * 30.0f, (float)a->anims[0].keyframeCount));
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

Texture2D figure3d_portrait(const World *w, int npcIndex, int pxW, int pxH, Expression e, float react, float time)
{
    figure3d_init();
    int tw = Clamp(pxW, 16, 1024) * 2, th = Clamp(pxH, 16, 1024) * 2;
    if (g_pRt.id == 0 || g_pRt.texture.width != tw || g_pRt.texture.height != th) {
        if (g_pRt.id) UnloadRenderTexture(g_pRt);
        g_pRt = LoadRenderTexture(tw, th);
        SetTextureFilter(g_pRt.texture, TEXTURE_FILTER_BILINEAR);
    }
    if (npcIndex != g_pNpc || w != g_pWorld) {   /* a new trader (or a new world under the same index) */
        if (g_pNpc >= 0) figure3d_free(&g_pFig);
        g_pFig = figure3d_build(w, npcIndex);
        g_pNpc = npcIndex;
        g_pWorld = w;
    }
    FigurePose pose = { .time = time };
    expression_pose(e, react, &pose);
    /* Waist up; more headroom for tall headwear, a little lower in wide slots. */
    float aspect = tw / (float)th;
    float top = fmaxf(g_pFig.height, 1.85f) + 0.06f, bottom = aspect > 1.2f ? 0.95f : 0.75f;
    Camera3D cam = { .up = { 0, 1, 0 }, .fovy = 28, .projection = CAMERA_PERSPECTIVE };
    float span = top - bottom, dist = span * 0.5f / tanf(cam.fovy * 0.5f * DEG2RAD);
    cam.target = (Vector3){ 0, (top + bottom) * 0.5f, 0 };
    cam.position = (Vector3){ 0, cam.target.y + 0.12f, dist };

    BeginTextureMode(g_pRt);
    ClearBackground(BLANK);
    BeginMode3D(cam);
    figure3d_set_sun((Vector3){ 0.35f, 0.65f, 0.9f });   /* a key light from in front, above the player's shoulder */
    figure3d_draw(&g_pFig, MatrixRotateY(-0.38f), pose);   /* three-quarter view, facing the player's goods */
    figure3d_set_sun((Vector3){ 0.45f, 0.8f, 0.55f });
    EndMode3D();
    EndTextureMode();
    return g_pRt.texture;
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
            FigurePose pose = { .time = time, .walk = i == VIEW_COUNT - 1 ? 1.0f : 0.0f, .headYaw = 0, .nod = 0 };
            figure3d_draw(&figs[i], MatrixTranslate(at.x, at.y, at.z), pose);
        }
        EndMode3D();
        for (int i = 0; i < VIEW_COUNT; i++) {
            const Npc *n = &w->npcs[(first + i) % w->npcCount];
            Vector3 at = view_spot(i, cols);
            Vector2 sp = GetWorldToScreen((Vector3){ at.x, -0.12f, at.z + 0.45f }, cam);
            const char *a = n->name, *b2 = TextFormat("%s, %d tris%s", profession_name(n->profession), figs[i].triangles,
                                                       i == VIEW_COUNT - 1 ? ", walking" : "");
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
