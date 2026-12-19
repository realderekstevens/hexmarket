/* Merchant Dude Tycoon, step 1: walk the house in first person.
 *
 * The look is low-poly boxes with moody light: every material is a texture
 * painted in code and mapped by world position (triplanar), lit by candles,
 * the hearth and daylight from the street, each light kept to its own room,
 * then tone-mapped, vignetted and given a little grain. */
#include "home.h"
#include "house.h"
#include "../app.h"
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------ shaders */

static const char *SCENE_VS =
    "#version 330\n"
    "in vec3 vertexPosition;\n"
    "in vec3 vertexNormal;\n"
    "uniform mat4 mvp;\n"
    "out vec3 fragPos;\n"
    "out vec3 fragNormal;\n"
    "void main() {\n"
    "    fragPos = vertexPosition;\n"      /* the house is built in world space */
    "    fragNormal = vertexNormal;\n"
    "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "}\n";

static const char *SCENE_FS =
    "#version 330\n"
    "#define MAXL 16\n"
    "in vec3 fragPos;\n"
    "in vec3 fragNormal;\n"
    "uniform sampler2D texture0;\n"
    "uniform vec4 colDiffuse;\n"
    "uniform float texScale;\n"
    "uniform float emissive;\n"
    "uniform vec3 viewPos;\n"
    "uniform vec3 ambient;\n"
    "uniform vec3 sunColor;\n"
    "uniform vec3 sunDir;\n"
    "uniform vec3 houseMin;\n"
    "uniform vec3 houseMax;\n"
    "uniform float floor2;\n"
    "uniform int lightCount;\n"
    "uniform vec3 lightPos[MAXL];\n"
    "uniform vec3 lightColor[MAXL];\n"
    "uniform float lightRadius[MAXL];\n"
    "uniform vec3 lightMin[MAXL];\n"
    "uniform vec3 lightMax[MAXL];\n"
    "out vec4 finalColor;\n"
    "vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }\n"
    "void main() {\n"
    "    vec3 n = normalize(fragNormal);\n"
    "    vec3 an = abs(n);\n"
    "    vec2 uv = an.x > an.y && an.x > an.z ? fragPos.zy : (an.y > an.z ? fragPos.xz : fragPos.xy);\n"
    "    vec3 alb = pow(texture(texture0, uv / texScale).rgb * colDiffuse.rgb, vec3(2.2));\n"
    "    if (emissive > 0.0) { finalColor = vec4(pow(aces(alb * emissive), vec3(1.0 / 2.2)), 1.0); return; }\n"
    "    vec3 light;\n"
    "    bool outside = any(lessThan(fragPos, houseMin)) || any(greaterThan(fragPos, houseMax));\n"
    "    if (outside) {\n"
    "        light = sunColor * (max(dot(n, -sunDir), 0.0) * 0.9 + 0.55);\n"
    "    } else {\n"
    "        light = ambient * (0.8 + 0.2 * n.y);\n"
    /* walls darken towards the floor and the corners they meet */
    "        float h = fragPos.y < floor2 - 0.2 ? fragPos.y : fragPos.y - floor2;\n"
    "        float ao = an.y < 0.5 ? 0.55 + 0.45 * smoothstep(0.0, 1.1, h) : 1.0;\n"
    "        for (int i = 0; i < lightCount; i++) {\n"
    "            if (any(lessThan(fragPos, lightMin[i])) || any(greaterThan(fragPos, lightMax[i]))) continue;\n"
    "            vec3 L = lightPos[i] - fragPos;\n"
    "            float d = length(L);\n"
    "            L /= d;\n"
    "            float w = clamp(1.0 - pow(d / lightRadius[i], 4.0), 0.0, 1.0);\n"
    "            float att = w * w / (1.0 + d * d);\n"
    "            float ndl = max(dot(n, L) * 0.8 + 0.2, 0.0);\n"
    "            light += lightColor[i] * att * ndl;\n"
    "        }\n"
    "        light *= ao;\n"
    "    }\n"
    "    vec3 col = alb * light;\n"
    "    float dist = length(fragPos - viewPos);\n"
    "    col = mix(col, vec3(0.012, 0.01, 0.009), outside ? 0.0 : 1.0 - exp(-dist * 0.035));\n"
    "    finalColor = vec4(pow(aces(col * 1.25), vec3(1.0 / 2.2)), 1.0);\n"
    "}\n";

static const char *POST_FS =
    "#version 330\n"
    "in vec2 fragTexCoord;\n"
    "uniform sampler2D texture0;\n"
    "uniform float time;\n"
    "uniform vec2 res;\n"
    "out vec4 finalColor;\n"
    "float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }\n"
    "void main() {\n"
    "    vec3 c = texture(texture0, fragTexCoord).rgb;\n"
    "    vec2 q = fragTexCoord - 0.5;\n"
    "    q.x *= res.x / res.y;\n"
    "    c *= clamp(1.0 - dot(q, q) * 0.85, 0.0, 1.0);\n"                 /* vignette */
    "    float l = dot(c, vec3(0.299, 0.587, 0.114));\n"
    "    c = mix(vec3(l), c, 0.9) * vec3(1.04, 0.99, 0.92);\n"            /* warm, a touch faded */
    "    c += (hash(floor(fragTexCoord * res) + fract(time) * 91.0) - 0.5) * 0.035;\n"   /* grain */
    "    finalColor = vec4(c, 1.0);\n"
    "}\n";

/* ------------------------------------------------------------ painted textures */

static unsigned hash2(int x, int y, unsigned seed)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

/* Value noise that tiles with period px x py lattice cells. */
static float vnoise(float x, float y, int px, int py, unsigned seed)
{
    int x0 = (int)floorf(x), y0 = (int)floorf(y);
    float fx = x - x0, fy = y - y0;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    #define V(i, j) ((hash2(((x0 + (i)) % px + px) % px, ((y0 + (j)) % py + py) % py, seed) & 0xffff) / 65535.0f)
    float a = V(0, 0), b = V(1, 0), c = V(0, 1), d = V(1, 1);
    #undef V
    return Lerp(Lerp(a, b, fx), Lerp(c, d, fx), fy);
}

/* Tiling fractal noise over a size x size texture, u, v in pixels; stretch
 * makes the y lattice coarser (wood grain). Result about 0..1. */
static float fbm(float u, float v, int size, int base, int stretch, unsigned seed)
{
    float sum = 0, amp = 0.5f, norm = 0;
    for (int o = 0, p = base; o < 5; o++, p *= 2) {
        int py = p / stretch > 0 ? p / stretch : 1;
        sum += amp * vnoise(u / size * p, v / size * py, p, py, seed + o * 17);
        norm += amp; amp *= 0.5f;
    }
    return sum / norm;
}

static Color shade(Color c, float k)
{
    return (Color){ (unsigned char)Clamp(c.r * k, 0, 255), (unsigned char)Clamp(c.g * k, 0, 255),
                    (unsigned char)Clamp(c.b * k, 0, 255), 255 };
}

#define TEX 256

static Texture2D paint(int mat)
{
    Color *px = malloc(sizeof(Color) * TEX * TEX);
    for (int y = 0; y < TEX; y++)
        for (int x = 0; x < TEX; x++) {
            Color c;
            float n = fbm((float)x, (float)y, TEX, 4, 1, (unsigned)mat * 31 + 7);
            switch (mat) {
            case MAT_PLASTER: case MAT_FACADE: {
                Color base = mat == MAT_PLASTER ? (Color){ 204, 190, 164, 255 } : (Color){ 200, 158, 104, 255 };
                float stain = fbm((float)x, (float)y, TEX, 2, 1, 99);
                c = shade(base, 0.84f + 0.26f * n - (stain > 0.62f ? (stain - 0.62f) * 0.9f : 0));
                break;
            }
            case MAT_COTTO: {
                int t = TEX / 4, tx = x / t, ty = y / t, gx = x % t, gy = y % t;
                bool grout = gx < 3 || gy < 3;
                float tone = 0.82f + 0.3f * ((hash2(tx, ty, 5) & 0xff) / 255.0f);
                c = grout ? (Color){ 92, 78, 66, 255 } : shade((Color){ 170, 88, 56, 255 }, tone * (0.86f + 0.24f * n));
                if (!grout && (gx < 6 || gy < 6)) c = shade(c, 0.88f);   /* worn edges */
                break;
            }
            case MAT_WOOD: case MAT_BEAM: {
                int plank = TEX / 5, k = x / plank;
                float grain = fbm((float)x, (float)y + k * 37, TEX, 16, 8, 3 + k);
                c = shade((Color){ 112, 76, 48, 255 }, 0.7f + 0.5f * grain + 0.08f * ((hash2(k, 0, 9) & 0xff) / 255.0f));
                if (mat == MAT_WOOD && x % plank < 2) c = (Color){ 40, 28, 20, 255 };
                break;
            }
            case MAT_STONE: {
                float speck = (hash2(x, y, 41) & 0xff) / 255.0f;
                c = shade((Color){ 126, 130, 130, 255 }, 0.82f + 0.3f * n + (speck > 0.93f ? 0.12f : 0));
                break;
            }
            case MAT_IRON:
                c = shade((Color){ 56, 52, 50, 255 }, 0.7f + 0.6f * n);
                break;
            default:   /* wax */
                c = shade((Color){ 238, 226, 196, 255 }, 0.92f + 0.1f * n);
                break;
            }
            px[y * TEX + x] = c;
        }
    Image img = { px, TEX, TEX, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    ImageMipmaps(&img);
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(t, TEXTURE_WRAP_REPEAT);
    return t;
}

/* metres covered by one repeat of each texture, and a tint */
static const float MAT_SCALE[MAT_COUNT] = { 2.4f, 1.2f, 1.0f, 1.6f, 1.4f, 0.5f, 0.3f, 3.0f };
static const Color MAT_TINT[MAT_COUNT] = {
    { 255, 255, 255, 255 }, { 255, 255, 255, 255 }, { 255, 255, 255, 255 }, { 120, 100, 92, 255 },
    { 255, 255, 255, 255 }, { 255, 255, 255, 255 }, { 255, 255, 255, 255 }, { 255, 255, 255, 255 },
};

/* ------------------------------------------------------------ state */

typedef struct Mote { Vector3 p, v; float phase; } Mote;
#define MOTES 360

typedef struct Home {
    bool ready;
    House house;
    Mesh mesh[MAT_COUNT];
    Material material[MAT_COUNT];
    Texture2D tex[MAT_COUNT];
    Texture2D glow;
    Shader scene, post;
    int locTexScale, locEmissive, locViewPos, locAmbient, locSunColor, locSunDir, locHouseMin, locHouseMax,
        locFloor2, locLightCount, locLightPos, locLightColor, locLightRadius, locLightMin, locLightMax,
        locPostTime, locPostRes;
    RenderTexture2D rt;
    int rtW, rtH;
    Mote motes[MOTES];

    Vector3 feet;
    float yaw, pitch, vy, eye, bob, time;
    int skipMouse;
    const char *room;
    float roomShown;
} Home;

static Home H;

/* ------------------------------------------------------------ mesh */

static void push_quad(float *v, float *nrm, int *i, Vector3 a, Vector3 b, Vector3 c, Vector3 d, Vector3 n)
{
    Vector3 q[6] = { a, b, c, a, c, d };
    for (int k = 0; k < 6; k++) {
        v[*i * 3 + 0] = q[k].x; v[*i * 3 + 1] = q[k].y; v[*i * 3 + 2] = q[k].z;
        nrm[*i * 3 + 0] = n.x; nrm[*i * 3 + 1] = n.y; nrm[*i * 3 + 2] = n.z;
        (*i)++;
    }
}

static Mesh build_mesh(const House *h, int mat)
{
    int boxes = 0;
    for (int i = 0; i < h->count; i++) boxes += h->boxes[i].mat == mat;
    Mesh m = { 0 };
    m.vertexCount = boxes * 36;
    m.triangleCount = boxes * 12;
    m.vertices = MemAlloc(sizeof(float) * 3 * m.vertexCount);
    m.normals = MemAlloc(sizeof(float) * 3 * m.vertexCount);
    m.texcoords = MemAlloc(sizeof(float) * 2 * m.vertexCount);
    int k = 0;
    for (int i = 0; i < h->count; i++) {
        const HouseBox *b = &h->boxes[i];
        if (b->mat != mat) continue;
        Vector3 lo = b->min, hi = b->max;
        Vector3 p000 = { lo.x, lo.y, lo.z }, p100 = { hi.x, lo.y, lo.z }, p010 = { lo.x, hi.y, lo.z }, p110 = { hi.x, hi.y, lo.z };
        Vector3 p001 = { lo.x, lo.y, hi.z }, p101 = { hi.x, lo.y, hi.z }, p011 = { lo.x, hi.y, hi.z }, p111 = { hi.x, hi.y, hi.z };
        push_quad(m.vertices, m.normals, &k, p001, p101, p111, p011, (Vector3){ 0, 0, 1 });
        push_quad(m.vertices, m.normals, &k, p100, p000, p010, p110, (Vector3){ 0, 0, -1 });
        push_quad(m.vertices, m.normals, &k, p101, p100, p110, p111, (Vector3){ 1, 0, 0 });
        push_quad(m.vertices, m.normals, &k, p000, p001, p011, p010, (Vector3){ -1, 0, 0 });
        push_quad(m.vertices, m.normals, &k, p011, p111, p110, p010, (Vector3){ 0, 1, 0 });
        push_quad(m.vertices, m.normals, &k, p000, p100, p101, p001, (Vector3){ 0, -1, 0 });
    }
    UploadMesh(&m, false);
    return m;
}

/* ------------------------------------------------------------ setup */

static float frand(void) { return rand() / (float)RAND_MAX; }

static void mote_reset(Mote *m)
{
    /* dust hangs in the daylight from the arch and the upper windows */
    float r = frand();
    if (r < 0.7f) m->p = (Vector3){ 1.6f + frand() * 3.6f, 0.2f + frand() * 3.0f, -0.2f + frand() * 4.5f };
    else          m->p = (Vector3){ 1.2f + frand() * 4.0f, 4.6f + frand() * 2.4f, 0.1f + frand() * 3.0f };
    m->v = (Vector3){ (frand() - 0.5f) * 0.04f, (frand() - 0.6f) * 0.025f, (frand() - 0.5f) * 0.04f };
    m->phase = frand() * 6.28f;
}

static void setup(void)
{
    house_build(&H.house);
    H.scene = LoadShaderFromMemory(SCENE_VS, SCENE_FS);
    H.post = LoadShaderFromMemory(NULL, POST_FS);
    #define LOC(f, name) H.f = GetShaderLocation(H.scene, name)
    LOC(locTexScale, "texScale"); LOC(locEmissive, "emissive"); LOC(locViewPos, "viewPos");
    LOC(locAmbient, "ambient"); LOC(locSunColor, "sunColor"); LOC(locSunDir, "sunDir");
    LOC(locHouseMin, "houseMin"); LOC(locHouseMax, "houseMax"); LOC(locFloor2, "floor2");
    LOC(locLightCount, "lightCount"); LOC(locLightPos, "lightPos"); LOC(locLightColor, "lightColor");
    LOC(locLightRadius, "lightRadius"); LOC(locLightMin, "lightMin"); LOC(locLightMax, "lightMax");
    #undef LOC
    H.locPostTime = GetShaderLocation(H.post, "time");
    H.locPostRes = GetShaderLocation(H.post, "res");
    for (int m = 0; m < MAT_COUNT; m++) {
        H.tex[m] = m == MAT_BEAM ? H.tex[MAT_WOOD] : paint(m);
        H.mesh[m] = build_mesh(&H.house, m);
        H.material[m] = LoadMaterialDefault();
        H.material[m].shader = H.scene;
        H.material[m].maps[MATERIAL_MAP_DIFFUSE].texture = H.tex[m];
        H.material[m].maps[MATERIAL_MAP_DIFFUSE].color = MAT_TINT[m];
    }
    Image g = GenImageGradientRadial(64, 64, 0.0f, WHITE, BLANK);
    H.glow = LoadTextureFromImage(g);
    UnloadImage(g);
    SetTextureFilter(H.glow, TEXTURE_FILTER_BILINEAR);
    for (int i = 0; i < MOTES; i++) mote_reset(&H.motes[i]);
    H.ready = true;
}

void home_enter(App *app)
{
    if (!H.ready) setup();
    H.feet = H.house.spawn;
    H.yaw = H.house.spawnYaw;
    H.pitch = -0.05f;
    H.vy = 0;
    H.eye = 1.62f;
    H.skipMouse = 3;
    H.room = NULL;
    /* HEXMARKET_HOME_CAM=x,y,z,yaw,pitch (degrees) places you (screenshots). */
    const char *cam = getenv("HEXMARKET_HOME_CAM");
    if (cam) {
        float yd = 180, pd = 0;
        sscanf(cam, "%f,%f,%f,%f,%f", &H.feet.x, &H.feet.y, &H.feet.z, &yd, &pd);
        H.yaw = yd * DEG2RAD;
        H.pitch = pd * DEG2RAD;
    }
    DisableCursor();
    app->screen = SCREEN_HOME;
}

void home_shutdown(void)
{
    if (!H.ready) return;
    for (int m = 0; m < MAT_COUNT; m++) {
        UnloadMesh(H.mesh[m]);
        if (m != MAT_BEAM) UnloadTexture(H.tex[m]);
    }
    UnloadTexture(H.glow);
    UnloadShader(H.scene);
    UnloadShader(H.post);
    if (H.rtW) UnloadRenderTexture(H.rt);
    house_free(&H.house);
    memset(&H, 0, sizeof H);
}

/* ------------------------------------------------------------ walking */

#define RADIUS 0.28f
#define STEP   0.52f   /* two stair rises can fall inside the body radius at once */
#define BODY   1.75f

static bool blocks(const HouseBox *b, float feet)
{
    return b->solid && b->max.y > feet + STEP && b->min.y < feet + BODY;
}

/* Pushes the feet out of every box that blocks, in the floor plan. */
static void collide(Vector3 *p)
{
    for (int pass = 0; pass < 3; pass++)
        for (int i = 0; i < H.house.count; i++) {
            const HouseBox *b = &H.house.boxes[i];
            if (!blocks(b, p->y)) continue;
            float cx = Clamp(p->x, b->min.x, b->max.x), cz = Clamp(p->z, b->min.z, b->max.z);
            float dx = p->x - cx, dz = p->z - cz, d2 = dx * dx + dz * dz;
            if (d2 >= RADIUS * RADIUS) continue;
            if (d2 > 1e-8f) {
                float d = sqrtf(d2), push = RADIUS - d;
                p->x += dx / d * push; p->z += dz / d * push;
            } else {   /* centre inside the box: leave by the nearest side */
                float l = p->x - b->min.x, r = b->max.x - p->x, f = p->z - b->min.z, k = b->max.z - p->z;
                float m = fminf(fminf(l, r), fminf(f, k));
                if (m == l) p->x = b->min.x - RADIUS; else if (m == r) p->x = b->max.x + RADIUS;
                else if (m == f) p->z = b->min.z - RADIUS; else p->z = b->max.z + RADIUS;
            }
        }
}

/* The highest surface under the feet that can be stepped onto. */
static float ground(Vector3 p)
{
    float g = -100;
    for (int i = 0; i < H.house.count; i++) {
        const HouseBox *b = &H.house.boxes[i];
        if (!b->solid || b->max.y > p.y + STEP) continue;
        if (p.x < b->min.x || p.x > b->max.x || p.z < b->min.z || p.z > b->max.z) continue;
        g = fmaxf(g, b->max.y);
    }
    return g;
}

static void walk(float dt)
{
    Vector2 md = GetMouseDelta();
    if (H.skipMouse > 0) { H.skipMouse--; md = (Vector2){ 0 }; }
    H.yaw -= md.x * 0.0024f;
    H.pitch = Clamp(H.pitch - md.y * 0.0024f, -1.45f, 1.45f);

    Vector3 fwd = { sinf(H.yaw), 0, cosf(H.yaw) }, right = { -cosf(H.yaw), 0, sinf(H.yaw) };
    Vector3 move = { 0 };
    if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)) move = Vector3Add(move, fwd);
    if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN)) move = Vector3Subtract(move, fwd);
    if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) move = Vector3Add(move, right);
    if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) move = Vector3Subtract(move, right);
    float speed = IsKeyDown(KEY_LEFT_SHIFT) ? 3.8f : 2.1f;
    float len = Vector3Length(move);
    if (len > 0) {
        move = Vector3Scale(move, speed * dt / len);
        /* small sub-steps so a fast frame never tunnels through a wall */
        int n = 1 + (int)(Vector3Length(move) / 0.1f);
        for (int i = 0; i < n; i++) {
            H.feet.x += move.x / n; H.feet.z += move.z / n;
            collide(&H.feet);
        }
        H.bob += dt * speed * 3.2f;
    }

    float g = ground(H.feet);
    if (g >= H.feet.y) { H.eye -= g - H.feet.y; H.feet.y = g; H.vy = 0; }   /* step up, eye catches up */
    else {
        H.vy -= 9.8f * dt;
        H.feet.y += H.vy * dt;
        if (H.feet.y <= g) { H.feet.y = g; H.vy = 0; }
    }
    H.eye += (1.62f - H.eye) * (1.0f - expf(-14.0f * dt));
}

/* ------------------------------------------------------------ drawing */

static float flicker(int i, float t)
{
    float ph = i * 1.7f;
    return 1.0f + 0.10f * sinf(t * 9.3f + ph) + 0.07f * sinf(t * 21.1f + ph * 2.3f) + 0.05f * sinf(t * 37.7f + ph * 0.7f);
}

static void set_lights(Camera3D cam)
{
    const House *h = &H.house;
    Vector3 pos[HOUSE_MAX_LIGHTS], col[HOUSE_MAX_LIGHTS], mn[HOUSE_MAX_LIGHTS], mx[HOUSE_MAX_LIGHTS];
    float rad[HOUSE_MAX_LIGHTS];
    for (int i = 0; i < h->lightCount; i++) {
        const HouseLight *l = &h->lights[i];
        float f = l->flicker > 0 ? flicker(i, H.time) : 1.0f;
        pos[i] = l->pos;
        if (l->flicker > 0) pos[i].x += 0.015f * sinf(H.time * 7.0f + i);
        col[i] = Vector3Scale(l->color, f);
        rad[i] = l->radius;
        mn[i] = l->min; mx[i] = l->max;
    }
    SetShaderValue(H.scene, H.locLightCount, &h->lightCount, SHADER_UNIFORM_INT);
    SetShaderValueV(H.scene, H.locLightPos, pos, SHADER_UNIFORM_VEC3, h->lightCount);
    SetShaderValueV(H.scene, H.locLightColor, col, SHADER_UNIFORM_VEC3, h->lightCount);
    SetShaderValueV(H.scene, H.locLightRadius, rad, SHADER_UNIFORM_FLOAT, h->lightCount);
    SetShaderValueV(H.scene, H.locLightMin, mn, SHADER_UNIFORM_VEC3, h->lightCount);
    SetShaderValueV(H.scene, H.locLightMax, mx, SHADER_UNIFORM_VEC3, h->lightCount);
    SetShaderValue(H.scene, H.locViewPos, &cam.position, SHADER_UNIFORM_VEC3);
    Vector3 amb = { 0.022f, 0.019f, 0.017f }, sun = { 2.1f, 1.9f, 1.6f }, sunDir = Vector3Normalize((Vector3){ 0.35f, -1.0f, 0.55f });
    Vector3 hmin = { -0.45f, -0.35f, -0.5f }, hmax = { 6.85f, 7.95f, 12.45f };
    float f2 = h->floor2;
    SetShaderValue(H.scene, H.locAmbient, &amb, SHADER_UNIFORM_VEC3);
    SetShaderValue(H.scene, H.locSunColor, &sun, SHADER_UNIFORM_VEC3);
    SetShaderValue(H.scene, H.locSunDir, &sunDir, SHADER_UNIFORM_VEC3);
    SetShaderValue(H.scene, H.locHouseMin, &hmin, SHADER_UNIFORM_VEC3);
    SetShaderValue(H.scene, H.locHouseMax, &hmax, SHADER_UNIFORM_VEC3);
    SetShaderValue(H.scene, H.locFloor2, &f2, SHADER_UNIFORM_FLOAT);
}

static void draw_flames(Camera3D cam)
{
    const House *h = &H.house;
    for (int i = 0; i < h->lightCount; i++) {
        const HouseLight *l = &h->lights[i];
        if (l->flicker <= 0) continue;
        float f = flicker(i, H.time);
        if (l->flame) {
            Rectangle src = { 0, 0, 64, 64 };
            Vector3 p = l->pos;
            DrawBillboardRec(cam, H.glow, src, (Vector3){ p.x, p.y + 0.01f, p.z }, (Vector2){ 0.05f * f, 0.11f * f }, (Color){ 255, 200, 120, 255 });
            DrawBillboardRec(cam, H.glow, src, p, (Vector2){ 0.025f, 0.06f * f }, (Color){ 255, 245, 220, 255 });
            DrawBillboard(cam, H.glow, p, 0.5f * f, (Color){ 255, 150, 60, 40 });
        } else {   /* the hearth fire: a few tongues of flame over the logs */
            for (int k = 0; k < 5; k++) {
                float ph = H.time * (3.0f + k) + k * 2.1f;
                Vector3 p = { l->pos.x + 0.05f * sinf(ph), l->pos.y - 0.12f + 0.04f * (k % 3), l->pos.z - 0.3f + k * 0.15f };
                float s = (0.22f + 0.08f * sinf(ph * 1.7f)) * f;
                DrawBillboardRec(cam, H.glow, (Rectangle){ 0, 0, 64, 64 }, p, (Vector2){ s * 0.6f, s }, (Color){ 255, 140 + k * 15, 50, 200 });
            }
            DrawBillboard(cam, H.glow, l->pos, 1.4f * f, (Color){ 255, 110, 30, 45 });
        }
    }
}

static void draw_motes(Camera3D cam, float dt)
{
    for (int i = 0; i < MOTES; i++) {
        Mote *m = &H.motes[i];
        m->p = Vector3Add(m->p, Vector3Scale(m->v, dt));
        m->p.x += 0.01f * sinf(H.time * 0.5f + m->phase) * dt;
        bool up = m->p.y > 4.3f;
        bool out = up ? (m->p.y < 4.5f || m->p.y > 7.3f || m->p.z < 0.05f || m->p.z > 3.4f)
                      : (m->p.y < 0.1f || m->p.y > 3.4f || m->p.z < -0.3f || m->p.z > 5.0f);
        if (out || m->p.x < 1.0f || m->p.x > 5.6f) mote_reset(m);
        /* brightest in the shafts of daylight, nearest the openings */
        float near = up ? 1.0f - m->p.z / 3.4f : 1.0f - m->p.z / 5.0f;
        float tw = 0.55f + 0.45f * sinf(H.time * 1.3f + m->phase * 3.0f);
        unsigned char a = (unsigned char)Clamp(near * near * tw * 120.0f, 0, 255);
        if (a < 4) continue;
        DrawBillboard(cam, H.glow, m->p, 0.018f, (Color){ 255, 236, 200, a });
    }
}

static void draw_hud(App *app)
{
    float s = app->uiScale;
    int w = GetScreenWidth(), h = GetScreenHeight();
    DrawCircle(w / 2, h / 2, 2.2f * s, Fade(RAYWHITE, 0.55f));

    const char *room = house_room(&H.house, H.feet);
    if (room != H.room) { H.room = room; H.roomShown = 0; }
    H.roomShown += GetFrameTime();
    float a = H.roomShown < 3.5f ? 1.0f : fmaxf(0.0f, 1.0f - (H.roomShown - 3.5f));
    if (a > 0) {
        DrawTextEx(app->fontBold, room, (Vector2){ 36 * s, h - 78 * s }, 30 * s, 1, Fade((Color){ 236, 222, 196, 255 }, a));
        DrawTextEx(app->fontRegular, "Florence, by the Mercato Vecchio · anno 1400", (Vector2){ 36 * s, h - 44 * s }, 17 * s, 0,
                   Fade((Color){ 200, 186, 160, 255 }, 0.8f * a));
    }
    float hint = fmaxf(0.0f, 1.0f - fmaxf(0.0f, H.time - 9.0f));
    if (hint > 0) {
        DrawTextEx(app->fontBold, "MERCHANT DUDE TYCOON", (Vector2){ 36 * s, 30 * s }, 20 * s, 3, Fade((Color){ 236, 222, 196, 255 }, hint));
        DrawTextEx(app->fontRegular, "WASD walk  ·  mouse look  ·  Shift hurry  ·  Esc leave", (Vector2){ 36 * s, 58 * s }, 16 * s, 0,
                   Fade((Color){ 200, 186, 160, 255 }, 0.8f * hint));
    }
}

void home_frame(App *app, float dt)
{
    dt = fminf(dt, 0.05f);
    H.time += dt;
    if (IsKeyPressed(KEY_ESCAPE)) {
        EnableCursor();
        app->screen = SCREEN_TITLE;
        return;
    }
    walk(dt);

    int w = GetScreenWidth(), h = GetScreenHeight();
    if (w != H.rtW || h != H.rtH) {
        if (H.rtW) UnloadRenderTexture(H.rt);
        H.rt = LoadRenderTexture(w, h);
        H.rtW = w; H.rtH = h;
    }

    float bob = sinf(H.bob) * 0.022f;
    Camera3D cam = { 0 };
    cam.position = (Vector3){ H.feet.x, H.feet.y + H.eye + bob, H.feet.z };
    Vector3 look = { cosf(H.pitch) * sinf(H.yaw), sinf(H.pitch), cosf(H.pitch) * cosf(H.yaw) };
    cam.target = Vector3Add(cam.position, look);
    cam.up = (Vector3){ 0, 1, 0 };
    cam.fovy = 68;
    cam.projection = CAMERA_PERSPECTIVE;

    set_lights(cam);
    BeginTextureMode(H.rt);
    ClearBackground((Color){ 170, 196, 222, 255 });   /* the sky over the street */
    BeginMode3D(cam);
    rlDisableBackfaceCulling();
    for (int m = 0; m < MAT_COUNT; m++) {
        float scale = MAT_SCALE[m], em = 0;
        SetShaderValue(H.scene, H.locTexScale, &scale, SHADER_UNIFORM_FLOAT);
        SetShaderValue(H.scene, H.locEmissive, &em, SHADER_UNIFORM_FLOAT);
        DrawMesh(H.mesh[m], H.material[m], MatrixIdentity());
    }
    rlEnableBackfaceCulling();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);
    draw_flames(cam);
    draw_motes(cam, dt);
    EndBlendMode();
    rlEnableDepthMask();
    EndMode3D();
    EndTextureMode();

    BeginDrawing();
    ClearBackground(BLACK);
    float res[2] = { (float)w, (float)h };
    SetShaderValue(H.post, H.locPostTime, &H.time, SHADER_UNIFORM_FLOAT);
    SetShaderValue(H.post, H.locPostRes, res, SHADER_UNIFORM_VEC2);
    BeginShaderMode(H.post);
    DrawTextureRec(H.rt.texture, (Rectangle){ 0, 0, (float)w, (float)-h }, (Vector2){ 0, 0 }, WHITE);
    EndShaderMode();
    draw_hud(app);
    EndDrawing();
}
