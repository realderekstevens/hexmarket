/* Lots of goods: how they look, where they stand, taking them up and setting
 * them down. Every container is a handful of simple shapes in object space
 * (origin at the middle of its base, front towards +z), lit by the same
 * shader as the house. */
#include "shop.h"
#include "wares.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ shapes */

enum { SH_CUBE, SH_CYL, SH_CONE, SH_SPHERE, SH_COUNT };
enum { TX_GRAIN, TX_BURLAP, TX_WOOD, TX_COUNT };

static struct {
    bool ready;
    Mesh mesh[SH_COUNT];
    Texture2D tex[TX_COUNT];
    Material mat;
} G;

static unsigned hsh(int x, int y, unsigned seed)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static float smooth_noise(int x, int y, int cell, unsigned seed, int size)
{
    int n = size / cell;
    float fx = (float)(x % cell) / cell, fy = (float)(y % cell) / cell;
    int x0 = x / cell, y0 = y / cell;
    #define V(i, j) ((hsh((x0 + (i)) % n, (y0 + (j)) % n, seed) & 0xff) / 255.0f)
    float a = V(0, 0), b = V(1, 0), c = V(0, 1), d = V(1, 1);
    #undef V
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
}

static Texture2D make_tex(int kind)
{
    enum { N = 128 };
    Color *px = malloc(sizeof(Color) * N * N);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float n = 0.5f * smooth_noise(x, y, 16, 3, N) + 0.3f * smooth_noise(x, y, 8, 4, N) + 0.2f * smooth_noise(x, y, 4, 5, N);
            float v;
            if (kind == TX_BURLAP) {   /* a coarse weave */
                int wx = x % 4, wy = y % 4;
                bool warp = ((x / 4 + y / 4) & 1) ? wx == 1 || wx == 2 : wy == 1 || wy == 2;
                v = 0.62f + 0.22f * n + (warp ? 0.16f : 0.0f) - ((wx == 0 || wy == 0) ? 0.12f : 0);
            } else if (kind == TX_WOOD) {
                float g = smooth_noise(x, y / 8 * 8 + (x * 3) % 8, 4, 9, N);
                v = 0.55f + 0.3f * g + 0.15f * n;
            } else {
                v = 0.80f + 0.14f * n + 0.06f * ((hsh(x, y, 7) & 0xff) / 255.0f);
            }
            unsigned char c = (unsigned char)Clamp(v * 255, 0, 255);
            px[y * N + x] = kind == TX_WOOD ? (Color){ c, (unsigned char)(c * 0.72f), (unsigned char)(c * 0.5f), 255 }
                                            : (Color){ c, c, c, 255 };
        }
    Image img = { px, N, N, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    ImageMipmaps(&img);
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(t, TEXTURE_WRAP_REPEAT);
    return t;
}

void shop_gfx_load(void)
{
    if (G.ready) return;
    G.mesh[SH_CUBE] = GenMeshCube(1, 1, 1);
    G.mesh[SH_CYL] = GenMeshCylinder(1, 1, 12);
    G.mesh[SH_CONE] = GenMeshCone(1, 1, 12);
    G.mesh[SH_SPHERE] = GenMeshSphere(1, 8, 12);
    for (int i = 0; i < TX_COUNT; i++) G.tex[i] = make_tex(i);
    G.mat = LoadMaterialDefault();
    G.ready = true;
}

void shop_gfx_unload(void)
{
    if (!G.ready) return;
    for (int i = 0; i < SH_COUNT; i++) UnloadMesh(G.mesh[i]);
    for (int i = 0; i < TX_COUNT; i++) UnloadTexture(G.tex[i]);
    memset(&G, 0, sizeof G);
}

/* ------------------------------------------------------------ containers */

typedef struct Size { float hx, hz, h; } Size;   /* half-width, half-depth, height */

static const Size SIZE[CT_COUNT] = {
    [CT_SACK] = { 0.16f, 0.16f, 0.34f },  [CT_JAR] = { 0.09f, 0.09f, 0.30f },
    [CT_CASKET] = { 0.12f, 0.10f, 0.26f }, [CT_LOAF] = { 0.10f, 0.10f, 0.34f },
    [CT_BILLETS] = { 0.19f, 0.11f, 0.19f }, [CT_CAKES] = { 0.11f, 0.11f, 0.19f },
    [CT_CANDLES] = { 0.07f, 0.07f, 0.31f }, [CT_REAM] = { 0.15f, 0.11f, 0.13f },
    [CT_SPOOLS] = { 0.14f, 0.09f, 0.10f }, [CT_ROLLS] = { 0.14f, 0.09f, 0.10f },
    [CT_GLOVES] = { 0.12f, 0.07f, 0.09f }, [CT_BOOKS] = { 0.10f, 0.08f, 0.08f },
};

const char *shop_container_name(int c)
{
    static const char *n[CT_COUNT] = { "a sack", "an albarello", "a casket", "a sugar loaf", "a bundle",
                                       "wax cakes", "a bundle", "reams", "spools", "rolls", "pairs", "little books" };
    return n[c];
}

static Matrix g_base;      /* the lot's placement while its parts are drawn */
static ShopGfx g_gfx;

static void part(int shape, int tex, Color col, float texScale, Vector3 pos, Vector3 scale, float rotX, float rotZ)
{
    Matrix m = MatrixScale(scale.x, scale.y, scale.z);
    if (rotX) m = MatrixMultiply(m, MatrixRotateX(rotX));
    if (rotZ) m = MatrixMultiply(m, MatrixRotateZ(rotZ));
    m = MatrixMultiply(m, MatrixTranslate(pos.x, pos.y, pos.z));
    m = MatrixMultiply(m, g_base);
    G.mat.shader = g_gfx.shader;
    G.mat.maps[MATERIAL_MAP_DIFFUSE].texture = G.tex[tex];
    G.mat.maps[MATERIAL_MAP_DIFFUSE].color = col;
    SetShaderValue(g_gfx.shader, g_gfx.locTexScale, &texScale, SHADER_UNIFORM_FLOAT);
    DrawMesh(G.mesh[shape], G.mat, m);
}

#define V3(x, y, z) ((Vector3){ x, y, z })

static Color shade(Color c, float k)
{
    return (Color){ (unsigned char)Clamp(c.r * k, 0, 255), (unsigned char)Clamp(c.g * k, 0, 255),
                    (unsigned char)Clamp(c.b * k, 0, 255), 255 };
}

static Color hue_shift(Color c, int i)
{
    /* a family of colours for spools and ribbons */
    static const Color fam[] = { { 150, 40, 60, 255 }, { 40, 90, 70, 255 }, { 50, 60, 130, 255 }, { 170, 120, 40, 255 },
                                 { 110, 40, 110, 255 }, { 200, 190, 170, 255 } };
    return i == 0 ? c : fam[i % 6];
}

static void draw_container(int ct, Color content, int cls, int seed)
{
    bool varied = seed >= 0;   /* thread and ribbon in many colours; seed < 0 keeps one */
    if (seed < 0) seed = 0;
    const Color burlap = { 196, 164, 116, 255 }, glaze = { 226, 220, 200, 255 }, blue = { 44, 66, 150, 255 };
    const Color paper = { 222, 210, 176, 255 }, cord = { 70, 54, 40, 255 }, wood = { 168, 150, 140, 255 };
    float front = SIZE[ct].hz, tagY = SIZE[ct].h * 0.45f;
    switch (ct) {
    case CT_SACK:
        part(SH_CYL, TX_BURLAP, burlap, 0.08f, V3(0, 0, 0), V3(0.15f, 0.29f, 0.15f), 0, 0);
        part(SH_CYL, TX_BURLAP, shade(burlap, 0.85f), 0.08f, V3(0, 0.27f, 0), V3(0.16f, 0.045f, 0.16f), 0, 0);
        part(SH_CYL, TX_GRAIN, content, 0.05f, V3(0, 0.28f, 0), V3(0.142f, 0.02f, 0.142f), 0, 0);
        part(SH_SPHERE, TX_GRAIN, content, 0.05f, V3(0, 0.30f, 0), V3(0.12f, 0.04f, 0.12f), 0, 0);
        break;
    case CT_JAR:   /* the albarello: waisted, white glaze, blue bands, a parchment cover */
        part(SH_CYL, TX_GRAIN, glaze, 0.2f, V3(0, 0, 0), V3(0.085f, 0.035f, 0.085f), 0, 0);
        part(SH_CYL, TX_GRAIN, glaze, 0.2f, V3(0, 0.035f, 0), V3(0.072f, 0.19f, 0.072f), 0, 0);
        part(SH_CYL, TX_GRAIN, blue, 0.2f, V3(0, 0.07f, 0), V3(0.0735f, 0.03f, 0.0735f), 0, 0);
        part(SH_CYL, TX_GRAIN, blue, 0.2f, V3(0, 0.17f, 0), V3(0.0735f, 0.03f, 0.0735f), 0, 0);
        part(SH_CYL, TX_GRAIN, glaze, 0.2f, V3(0, 0.225f, 0), V3(0.085f, 0.03f, 0.085f), 0, 0);
        part(SH_CYL, TX_GRAIN, glaze, 0.2f, V3(0, 0.255f, 0), V3(0.066f, 0.025f, 0.066f), 0, 0);
        part(SH_CYL, TX_GRAIN, paper, 0.2f, V3(0, 0.28f, 0), V3(0.074f, 0.012f, 0.074f), 0, 0);
        part(SH_CUBE, TX_GRAIN, content, 0.1f, V3(0, 0.125f, 0.073f), V3(0.06f, 0.05f, 0.006f), 0, 0);   /* label */
        front = 0.075f; tagY = 0.07f;
        break;
    case CT_CASKET:
        part(SH_CUBE, TX_WOOD, wood, 0.3f, V3(0, 0.05f, 0), V3(0.24f, 0.10f, 0.18f), 0, 0);
        part(SH_CUBE, TX_GRAIN, content, 0.05f, V3(0, 0.094f, 0), V3(0.215f, 0.012f, 0.155f), 0, 0);
        part(SH_CUBE, TX_WOOD, wood, 0.3f, V3(0, 0.17f, -0.1f), V3(0.24f, 0.16f, 0.014f), -0.18f, 0);   /* lid, open */
        tagY = 0.05f; front = 0.09f;
        break;
    case CT_LOAF:
        part(SH_CONE, TX_GRAIN, blue, 0.15f, V3(0, 0, 0), V3(0.09f, 0.27f, 0.09f), 0, 0);
        part(SH_CONE, TX_GRAIN, content, 0.1f, V3(0, 0.19f, 0), V3(0.045f, 0.15f, 0.045f), 0, 0);
        part(SH_CYL, TX_GRAIN, cord, 0.1f, V3(0, 0.08f, 0), V3(0.064f, 0.012f, 0.064f), 0, 0);
        front = 0.07f; tagY = 0.03f;
        break;
    case CT_BILLETS:
        for (int i = 0; i < 6; i++) {   /* three, two, one, lying along the shelf */
            int row = i < 3 ? 0 : i < 5 ? 1 : 2, k = i < 3 ? i : i < 5 ? i - 3 : 0;
            float z = (k - (row == 0 ? 1 : row == 1 ? 0.5f : 0)) * 0.065f;
            part(SH_CUBE, TX_WOOD, content, 0.15f, V3(0, 0.03f + row * 0.06f, z), V3(0.36f, 0.06f, 0.06f), 0, 0);
        }
        part(SH_CUBE, TX_GRAIN, cord, 0.1f, V3(0.11f, 0.09f, 0), V3(0.015f, 0.19f, 0.21f), 0, 0);
        part(SH_CUBE, TX_GRAIN, cord, 0.1f, V3(-0.11f, 0.09f, 0), V3(0.015f, 0.19f, 0.21f), 0, 0);
        front = 0.11f;
        break;
    case CT_CAKES:
        for (int i = 0; i < 4; i++)
            part(SH_CYL, TX_GRAIN, shade(content, 1.0f - 0.04f * i), 0.12f, V3(0.008f * ((i * 7) % 3 - 1), i * 0.047f, 0.006f * ((i * 5) % 3 - 1)),
                 V3(0.1f, 0.044f, 0.1f), 0, 0);
        front = 0.1f; tagY = 0.03f;
        break;
    case CT_CANDLES:
        for (int i = 0; i < 7; i++) {
            float a = i * 0.8976f, r = i == 6 ? 0 : 0.032f;
            Vector3 p = V3(r * cosf(a), 0, r * sinf(a));
            part(SH_CYL, TX_GRAIN, content, 0.1f, p, V3(0.014f, 0.29f, 0.014f), 0, 0);
            part(SH_CUBE, TX_GRAIN, cord, 0.1f, V3(p.x, 0.3f, p.z), V3(0.003f, 0.015f, 0.003f), 0, 0);
        }
        part(SH_CYL, TX_GRAIN, cord, 0.1f, V3(0, 0.12f, 0), V3(0.05f, 0.015f, 0.05f), 0, 0);
        front = 0.05f; tagY = 0.14f;
        break;
    case CT_REAM:
        part(SH_CUBE, TX_GRAIN, content, 0.3f, V3(0, 0.055f, 0), V3(0.30f, 0.11f, 0.21f), 0, 0);
        part(SH_CUBE, TX_GRAIN, cord, 0.1f, V3(0, 0.055f, 0), V3(0.012f, 0.114f, 0.214f), 0, 0);
        part(SH_CUBE, TX_GRAIN, cord, 0.1f, V3(0, 0.055f, 0), V3(0.304f, 0.114f, 0.012f), 0, 0);
        front = 0.105f;
        break;
    case CT_SPOOLS:
        part(SH_CUBE, TX_WOOD, wood, 0.3f, V3(0, 0.01f, 0), V3(0.28f, 0.02f, 0.18f), 0, 0);
        for (int i = 0; i < 6; i++) {
            float x = (i % 3 - 1) * 0.085f, z = (i / 3 - 0.5f) * 0.08f;
            part(SH_CYL, TX_GRAIN, varied ? hue_shift(content, (i + seed) % 6 == 0 ? 0 : i + seed) : content, 0.05f, V3(x, 0.028f, z), V3(0.028f, 0.05f, 0.028f), 0, 0);
            part(SH_CYL, TX_WOOD, wood, 0.3f, V3(x, 0.02f, z), V3(0.034f, 0.008f, 0.034f), 0, 0);
            part(SH_CYL, TX_WOOD, wood, 0.3f, V3(x, 0.078f, z), V3(0.034f, 0.008f, 0.034f), 0, 0);
        }
        tagY = 0.01f;
        break;
    case CT_ROLLS:
        for (int i = 0; i < 4; i++)
            part(SH_CYL, TX_GRAIN, varied ? hue_shift(content, i == 0 ? 0 : i + seed) : content, 0.05f, V3(-0.105f + i * 0.07f, 0.045f, 0.0f),
                 V3(0.045f, 0.05f, 0.045f), 0, 1.5708f);
        front = 0.045f; tagY = 0.02f;
        break;
    case CT_GLOVES:
        for (int i = 0; i < 3; i++)
            part(SH_CUBE, TX_GRAIN, shade(content, 1.0f - 0.08f * i), 0.1f, V3(0.01f * (i - 1), 0.015f + i * 0.028f, 0), V3(0.22f, 0.026f, 0.12f), 0, 0);
        tagY = 0.03f; front = 0.06f;
        break;
    case CT_BOOKS:
        for (int i = 0; i < 5; i++) {
            part(SH_CUBE, TX_GRAIN, paper, 0.1f, V3(0.006f * ((i * 3) % 3 - 1), 0.007f + i * 0.015f, 0), V3(0.1f, 0.013f, 0.13f), 0, 0);
            part(SH_CUBE, TX_GRAIN, content, 0.1f, V3(0.006f * ((i * 3) % 3 - 1), 0.007f + i * 0.015f, 0.0005f), V3(0.09f, 0.004f, 0.131f), 0, 0);
        }
        front = 0.065f; tagY = 0.03f;
        break;
    }
    /* the class tag: gold for fine, green for good, grey for common */
    static const Color tag[] = { { 222, 178, 60, 255 }, { 60, 122, 74, 255 }, { 150, 144, 132, 255 } };
    part(SH_CUBE, TX_GRAIN, tag[cls], 0.1f, V3(SIZE[ct].hx * 0.45f, tagY, front + 0.004f), V3(0.035f, 0.026f, 0.004f), 0, 0);
}

/* ------------------------------------------------------------ stock */

static int good_index(const char *en)
{
    for (int i = 0; i < WARES_COUNT; i++)
        if (!strcmp(WARES[i].en, en)) return i;
    return 0;
}

static bool heavy(int ct) { return ct == CT_SACK || ct == CT_BILLETS || ct == CT_CAKES || ct == CT_REAM; }

static bool fits(const House *h, int slot, int good)
{
    return SIZE[WARES[good].container].h <= h->slots[slot].clear;
}

/* The free slot in the area that suits the good best: heavy things low, small
 * things at hand height. */
static int best_slot(const Shop *s, const House *h, SlotArea area, int good)
{
    int best = -1;
    float bestCost = 1e9f;
    for (int i = 0; i < h->slotCount; i++) {
        if (h->slots[i].area != area || s->slotLot[i] >= 0 || !fits(h, i, good)) continue;
        float y = h->slots[i].pos.y;
        float cost = heavy(WARES[good].container) ? y : fabsf(y - 1.05f);
        cost += i * 0.0001f;
        if (cost < bestCost) { bestCost = cost; best = i; }
    }
    return best;
}

static void add_lot(Shop *s, const House *h, const char *en, int cls, SlotArea area)
{
    if (s->count >= SHOP_MAX_LOTS) return;
    int g = good_index(en);
    int slot = best_slot(s, h, area, g);
    if (slot < 0 && area == AREA_COUNTER) slot = best_slot(s, h, AREA_SHOP, g);
    if (slot < 0) slot = best_slot(s, h, AREA_STORE, g);
    if (slot < 0) return;
    Lot *l = &s->lots[s->count];
    *l = (Lot){ g, cls, WARES[g].lotQty, slot };
    s->slotLot[slot] = s->count++;
}

void shop_init(Shop *s, const House *h)
{
    memset(s, 0, sizeof *s);
    s->carried = s->lookLot = s->lookSlot = -1;
    for (int i = 0; i < HOUSE_MAX_SLOTS; i++) s->slotLot[i] = -1;
    enum { F = CLASS_FINE, Gd = CLASS_GOOD, C = CLASS_COMMON };
    /* on the counter, the costly little things */
    add_lot(s, h, "Saffron", F, AREA_COUNTER);
    add_lot(s, h, "Ultramarine", F, AREA_COUNTER);
    add_lot(s, h, "Comfits", Gd, AREA_COUNTER);
    add_lot(s, h, "Gold leaf", Gd, AREA_COUNTER);
    /* in the shop */
    const struct { const char *en; int cls; } shop[] = {
        { "Black pepper", Gd }, { "Ginger", Gd }, { "Almonds", Gd }, { "Rice", C }, { "Sugar", F }, { "Sugar", Gd },
        { "Cinnamon", Gd }, { "Cloves", Gd }, { "Nutmeg", F }, { "Mace", Gd }, { "Long pepper", Gd },
        { "Grains of paradise", C }, { "Galingale", Gd }, { "Saffron", Gd }, { "Theriac", Gd }, { "Camphor", F },
        { "Frankincense", Gd }, { "Wax candles", Gd }, { "Wax candles", C }, { "Beeswax", Gd }, { "Fabriano paper", Gd },
        { "Silk sewing thread", Gd }, { "Gold thread", F }, { "Silk ribbon", Gd }, { "Buttons", C }, { "Needles", Gd },
        { "Kidskin gloves", Gd }, { "Azurite", Gd }, { "Vermilion", Gd }, { "Lead white", Gd },
    };
    for (unsigned i = 0; i < sizeof shop / sizeof shop[0]; i++) add_lot(s, h, shop[i].en, shop[i].cls, AREA_SHOP);
    /* in the storeroom, the bulk goods for the workshops */
    const struct { const char *en; int cls; } store[] = {
        { "Alum", Gd }, { "Kermes", F }, { "Brazilwood", Gd }, { "Indigo", Gd }, { "Woad", C }, { "Madder", Gd },
        { "Oak galls", Gd }, { "Black pepper", C }, { "Beeswax", C }, { "Orpiment", Gd }, { "Lac", Gd },
        { "Rhubarb", Gd }, { "Myrrh", Gd }, { "Fabriano paper", C },
    };
    for (unsigned i = 0; i < sizeof store / sizeof store[0]; i++) add_lot(s, h, store[i].en, store[i].cls, AREA_STORE);
}

long shop_lot_value(const Lot *l)
{
    return (long)WARES[l->good].price[l->cls] * l->qty;
}

/* ------------------------------------------------------------ aiming */

static BoundingBox lot_box(const House *h, int slot, int good)
{
    const HouseSlot *sl = &h->slots[slot];
    Size sz = SIZE[WARES[good].container];
    bool turned = fabsf(sinf(sl->yaw)) > 0.5f;
    float hx = turned ? sz.hz : sz.hx, hz = turned ? sz.hx : sz.hz;
    return (BoundingBox){ { sl->pos.x - hx, sl->pos.y, sl->pos.z - hz }, { sl->pos.x + hx, sl->pos.y + sz.h, sl->pos.z + hz } };
}

static BoundingBox slot_box(const House *h, int slot)
{
    const HouseSlot *sl = &h->slots[slot];
    float r = 0.2f, top = fminf(sl->clear, 0.3f);
    return (BoundingBox){ { sl->pos.x - r, sl->pos.y + 0.003f, sl->pos.z - r }, { sl->pos.x + r, sl->pos.y + top, sl->pos.z + r } };
}

float house_ray(const House *h, Ray ray, float reach)
{
    float best = reach;
    for (int i = 0; i < h->count; i++) {
        const HouseBox *b = &h->boxes[i];
        if (b->mat < 0) continue;
        RayCollision c = GetRayCollisionBox(ray, (BoundingBox){ b->min, b->max });
        if (c.hit && c.distance < best) best = c.distance;
    }
    return best;
}

void shop_aim(Shop *s, const House *h, Ray ray, float reach)
{
    float wall = house_ray(h, ray, reach) + 0.02f;
    s->lookLot = s->lookSlot = -1;
    float best = wall;
    for (int i = 0; i < h->slotCount; i++) {
        int lot = s->slotLot[i];
        if (lot >= 0) {
            RayCollision c = GetRayCollisionBox(ray, lot_box(h, i, s->lots[lot].good));
            if (c.hit && c.distance < best) { best = c.distance; s->lookLot = lot; s->lookSlot = -1; }
        } else if (s->carried >= 0 && fits(h, i, s->lots[s->carried].good)) {
            RayCollision c = GetRayCollisionBox(ray, slot_box(h, i));
            if (c.hit && c.distance < best) { best = c.distance; s->lookSlot = i; s->lookLot = -1; }
        }
    }
    if (s->carried >= 0) s->lookLot = -1;   /* hands full */
}

bool shop_use(Shop *s)
{
    if (s->carried < 0 && s->lookLot >= 0) {
        Lot *l = &s->lots[s->lookLot];
        s->slotLot[l->slot] = -1;
        l->slot = -1;
        s->carried = s->lookLot;
        s->lookLot = -1;
        return true;
    }
    if (s->carried >= 0 && s->lookSlot >= 0) {
        s->lots[s->carried].slot = s->lookSlot;
        s->slotLot[s->lookSlot] = s->carried;
        s->carried = -1;
        s->lookSlot = -1;
        return true;
    }
    return false;
}

/* ------------------------------------------------------------ drawing */

/* Silk comes in many colours; gold thread is gold. */
static int varied_seed(int good, int i)
{
    return strcmp(WARES[good].en, "Gold thread") ? i : -1;
}

void shop_draw(const Shop *s, const House *h, ShopGfx gfx)
{
    g_gfx = gfx;
    for (int i = 0; i < s->count; i++) {
        const Lot *l = &s->lots[i];
        if (l->slot < 0) continue;
        const HouseSlot *sl = &h->slots[l->slot];
        g_base = MatrixMultiply(MatrixRotateY(sl->yaw), MatrixTranslate(sl->pos.x, sl->pos.y, sl->pos.z));
        draw_container(WARES[l->good].container, WARES[l->good].content, l->cls, varied_seed(l->good, i));
    }
}

void shop_draw_target(const Shop *s, const House *h)
{
    if (s->carried < 0 || s->lookSlot < 0) return;
    BoundingBox b = lot_box(h, s->lookSlot, s->lots[s->carried].good);
    Vector3 c = Vector3Scale(Vector3Add(b.min, b.max), 0.5f), d = Vector3Subtract(b.max, b.min);
    DrawCubeWiresV(c, d, (Color){ 255, 214, 150, 90 });
    DrawCubeV((Vector3){ c.x, b.min.y + 0.002f, c.z }, (Vector3){ d.x, 0.002f, d.z }, (Color){ 255, 214, 150, 40 });
}

void shop_draw_held(const Shop *s, Camera3D cam, ShopGfx gfx, float bob)
{
    if (s->carried < 0) return;
    g_gfx = gfx;
    const Lot *l = &s->lots[s->carried];
    int ct = WARES[l->good].container;
    Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, cam.up));
    Vector3 up = Vector3CrossProduct(right, fwd);
    /* held low and in front, its face towards you */
    float scale = 0.6f;
    Vector3 at = Vector3Add(cam.position, Vector3Add(Vector3Scale(fwd, 0.62f),
                 Vector3Add(Vector3Scale(up, -0.33f + bob * 0.5f), Vector3Scale(right, 0.17f))));
    Vector3 zx = Vector3Negate(fwd), xx = Vector3Negate(right);
    Matrix basis = { xx.x * scale, up.x * scale, zx.x * scale, at.x,
                     xx.y * scale, up.y * scale, zx.y * scale, at.y,
                     xx.z * scale, up.z * scale, zx.z * scale, at.z,
                     0, 0, 0, 1 };
    g_base = basis;
    rlDrawRenderBatchActive();
    rlDisableDepthTest();
    rlEnableBackfaceCulling();
    /* hands at the sides, sleeves running back towards you */
    Color skin = { 206, 158, 126, 255 }, sleeve = { 92, 36, 34, 255 };
    float hx = SIZE[ct].hx + 0.03f, hy = fminf(SIZE[ct].h * 0.4f, 0.1f);
    for (int side = -1; side <= 1; side += 2) {
        part(SH_CUBE, TX_GRAIN, sleeve, 0.2f, V3(side * (hx + 0.03f), hy - 0.03f, 0.22f), V3(0.08f, 0.08f, 0.26f), 0, 0);
        part(SH_CUBE, TX_GRAIN, skin, 0.2f, V3(side * hx, hy, 0.02f), V3(0.035f, 0.09f, 0.11f), 0, 0);
    }
    draw_container(ct, WARES[l->good].content, l->cls, varied_seed(l->good, s->carried));
    rlDrawRenderBatchActive();
    rlEnableDepthTest();
}
