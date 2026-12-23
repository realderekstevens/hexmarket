/* ui_market.c - the city market: pick a trader at their stall, then trade face
 * to face on a three-column screen (their goods, the trader, your goods). */
#include "coins.h"
#include "supply.h"
#include "works.h"
#include "ui_internal.h"
#include "sfx.h"
#include "workshop.h"
#include "rlgl.h"
#include <math.h>
#include "icons.h"
#include "npc.h"
#include "trade.h"
#include "law.h"
#include "dialogue.h"
#include "looks.h"
#include "portrait.h"
#include "figure3d.h"
#include "vessel.h"

#include "raymath.h"

#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static const Color GOOD_BADGE = { 163, 190, 140, 255 }; /* nord14 */
static const Color BAD_BADGE  = { 191,  97, 106, 255 }; /* nord11 */

static bool g_nextSource;   /* the "Trading from" button was pressed */

/* Ships of yours lying in this market's town. */
static int ships_here(const App *app)
{
    int n = 0, tile = app->world.cities[app->market.city].tile;
    for (int i = 0; i < app->player.shipCount; i++) n += app->player.ships[i].tile == tile;
    return n + (app->player.base.level > 0 && base_here(&app->world, &app->player));   /* or your place in Austin */
}

/* Caravan -> each ship lying here -> caravan. */
static void next_source(App *app)
{
    int tile = app->world.cities[app->market.city].tile;
    for (int i = app->market.from + 1; i < app->player.shipCount; i++)
        if (app->player.ships[i].tile == tile) { app_market_set_source(app, i); return; }
    if (app->market.from < 0 && app->player.base.level > 0 && base_here(&app->world, &app->player)) { app_market_set_source(app, MARKET_FROM_BASE); return; }
    app_market_set_source(app, -1);
}

static const char *source_name(const App *app)
{
    int s = app->market.from;
    if (s == MARKET_FROM_BASE) return TextFormat("Your %s", TextToLower(BASES[app->player.base.level].name));
    if (s < 0 || s >= app->player.shipCount) return world_is_wasteland(&app->world) ? "Your pack" : "Your caravan";
    return TextFormat("The %s's hold", ship_name(&app->player.ships[s]));
}

static int step_amount(void)
{
    return (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) ? 5 : 1;
}

/* The trader's bias, coloured from the player's side of the deal: when you
 * buy, a negative bias is a discount (green); when you sell, a positive bias
 * means they pay more (green). */
static void bias_badge(int bias, bool buying)
{
    if (bias == 0) return;
    bool goodForPlayer = buying ? bias < 0 : bias > 0;
    Color c = goodForPlayer ? GOOD_BADGE : BAD_BADGE;
    CLAY({ .layout = { .padding = { 6, 6, 1, 1 } }, .backgroundColor = cca(c, 40), .cornerRadius = CLAY_CORNER_RADIUS(4) }) {
        CLAY_TEXT(ui_fmt("%+d%%", bias), ui_text(FONT_MEDIUM, 13, c));
    }
}

static int g_marketRealm;   /* realm whose laws apply in the open market */

/* The trader's last reaction: its face shows for a few seconds, then their
 * mood takes over again. */
static struct { int npc; Expression e; double at; } g_react = { -1, EXPR_NEUTRAL, -100 };
#define REACT_SECONDS 2.5

static void react(Npc *n, int npcIndex, Expression e, int moodDelta)
{
    npc_mood_add(n, moodDelta);
    g_react.npc = npcIndex;
    g_react.e = e;
    g_react.at = GetTime();
}

static void total_row(const char *label, Clay_String value, Color col, int size)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
        CLAY_TEXT(ui_str(label), ui_text(FONT_REGULAR, size - 1, dim(NORD4, 170)));
        ui_spacer();
        CLAY_TEXT(value, ui_text(FONT_BOLD, size, col));
    }
}

/* An amount as coins a trader would name: "2 groats and 3 pennies" (Earth),
 * or plain pennies of account where every realm mints its own: "23 d". */
static bool g_namedCoins = true;
static const char *fmt_coins(int d, char *buf, int len)
{
    if (!g_namedCoins) { snprintf(buf, (size_t)len, "%d d", d); return buf; }
    static const char *ONE[COIN_COUNT] = { "penny", "groat", "ducat" }, *MANY[COIN_COUNT] = { "pennies", "groats", "ducats" };
    int parts[COIN_COUNT] = { d % 10, (d % 100) / 10, d / 100 };
    char *p = buf;
    int left = len, named = 0, total = (parts[0] > 0) + (parts[1] > 0) + (parts[2] > 0);
    buf[0] = 0;
    for (int c = COIN_COUNT - 1; c >= 0; c--) {
        if (!parts[c]) continue;
        named++;
        const char *sep = named == 1 ? "" : (named == total ? " and " : ", ");
        int k = snprintf(p, left, "%s%d %s", sep, parts[c], parts[c] == 1 ? ONE[c] : MANY[c]);
        if (k < 0 || k >= left) break;
        p += k;
        left -= k;
    }
    return buf;
}

/* Selling banned goods to a snitch brings the guards. */
static void snitch_check(App *app, Npc *n, const Basket *sold)
{
    if (!n->snitch) return;
    int value = 0;
    for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g))
        if (sold->sell[g] && law_is_contraband(&app->world, g_marketRealm, g)) value += sold->sell[g] * GOODS[g].value;
    if (!value) return;
    World *w = &app->world;
    int purse = inv_purse(app_market_inventory(app));   /* the guards take coin by its metal */
    int fine = law_fine(value);
    if (fine > purse) fine = purse;
    if (!inv_pay(app_market_inventory(app), fine)) inv_pay(app_market_inventory(app), purse);
    const City *c = &w->cities[app->market.city];
    for (int i = 0; i < c->npcCount; i++) w->npcs[c->firstNpc + i].reputation -= 1;
    snprintf(app->market.status, sizeof app->market.status, "%s reported you! Guards fined you %d d for dealing in banned goods.", n->name, fine);
    app_log(app, "%s", app->market.status);
}

/* After a deal went through: the log line, the snitch, the save. */
/* The market heats up with each deal, more on a quick run of them. */
static struct { double at; int streak; float gain; } g_bustleFx = { -100, 0, 0 };

static void bustle_deal(App *app, const Basket *b)
{
    int v = 0;
    for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g)) v += (b->buy[g] + b->sell[g]) * GOODS[g].value;
    static double last = -100;
    double now = GetTime();
    g_bustleFx.streak = now - last < 25.0 ? g_bustleFx.streak + 1 : 1;   /* deals in quick succession */
    last = now;
    float gain = (0.10f + fminf(0.25f, v / 600.0f)) * (1.0f + 0.3f * (fminf(g_bustleFx.streak, 5) - 1));
    supply_bustle_add(&app->world, app->market.city, gain);
    g_bustleFx.at = now;
    g_bustleFx.gain = gain;
    if (g_bustleFx.streak >= 2) sfx_play(SFX_CHIME, 0.25f + 0.05f * g_bustleFx.streak, 0.9f + 0.08f * g_bustleFx.streak);
}

static void deal_done(App *app, Npc *n, const Basket *before, int paid, bool haggled)
{
    int items = 0;
    for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g)) items += before->buy[g] + before->sell[g];
    const char *how = haggled ? " after haggling" : "";
    if (paid > 0) snprintf(app->market.status, sizeof app->market.status, "Deal%s! You paid %s %d d for %d item(s).", how, n->name, paid, items);
    else if (paid < 0) snprintf(app->market.status, sizeof app->market.status, "Deal%s! %s paid you %d d for %d item(s).", how, n->name, -paid, items);
    else snprintf(app->market.status, sizeof app->market.status, "Deal! An even swap with %s.", n->name);
    app_log(app, "%s", app->market.status);
    supply_record_deal(&app->world, app->market.city, before);   /* the town's market feels it */
    bustle_deal(app, before);
    snitch_check(app, n, before);
    app_save(app);
}

/* You've risen in a trader's regard: they say so, and give you something
 * from their stall, their finest piece if they can spare it. */
static void regard_up(App *app, Npc *n)
{
    int r = npc_regard(n), best = -1, bestTier = 0;
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (good_is_coin(g) || !good_has_tiers(g)) continue;
        for (int t = 0; t < TIER_COUNT; t++) {
            if (inv_tier(&n->stock, g, t) <= 0) continue;
            int v = tier_price(GOODS[g].value, t);
            if (v > 60 * (r + 1)) continue;   /* a token, not a fortune: 120 d for a Customer .. 300 d for a Confidant */
            if (best < 0 || t > bestTier || (t == bestTier && v > tier_price(GOODS[best].value, bestTier))) { best = g; bestTier = t; }
        }
    }
    char name[48];
    if (best >= 0 && inv_take_tier(&n->stock, best, bestTier, 1)) {
        inv_add_tier(app_market_inventory(app), best, bestTier, 1);
        good_in_text(best, name, sizeof name);
        snprintf(app->market.npcLine, sizeof app->market.npcLine, "\"You're a %s of mine now. Here, take this %s%s%s, with my thanks.\"",
                 r >= REGARD_FRIEND ? "friend" : "regular", bestTier > 0 ? tier_name(bestTier) : "", bestTier > 0 ? " " : "", name);
        app_log(app, "%s now counts you a %s, and gave you %s%s%s.", n->name, regard_name(r), bestTier > 0 ? tier_name(bestTier) : "",
                bestTier > 0 ? " " : "", name);
    } else {
        snprintf(app->market.npcLine, sizeof app->market.npcLine, "\"Good to see you again. You'll get my best rates.\"");
        app_log(app, "%s now counts you a %s.", n->name, regard_name(r));
    }
    app->market.npcLineAt = GetTime();
    react(n, app->market.npc, EXPR_SMILING, MOOD_DEAL);
    sfx_play(SFX_CHIME, 0.6f, 1.2f);
}

/* Pressing Offer: trade_offer decides, the trader answers in the speech box. */
void ui_market_offer(App *app)
{
    Market *m = &app->market;
    if (m->npc < 0) return;
    Npc *n = &app->world.npcs[m->npc];
    Basket before = m->basket;
    bool wasHaggling = m->haggle.active;
    int regard0 = npc_regard(n);
    g_namedCoins = world_has_good(&app->world, GOOD_GROAT);
    int purse = purse_worth(&app->world, trade_city(n), app_market_inventory(app));
    DealQuote q;
    OfferResult r = trade_offer(&app->world, n, app_market_inventory(app), &m->basket, &m->haggle, app->player.day, &q);
    int offer = q.hasCoins ? q.coinsIn - q.coinsOut : q.net;
    int price = m->haggle.active ? m->haggle.counter : q.net;
    /* The back-and-forth so far: your offer, then their answer. */
    if (!wasHaggling) { m->haggleLogN = 0; m->patienceMax = m->haggle.patience + 1; }
    if (m->haggleLogN > 6) { memmove(m->haggleLog, m->haggleLog + 2, sizeof(int) * 6); m->haggleLogN = 6; }
    m->haggleLog[m->haggleLogN++] = offer;
    if (r == OFFER_COUNTER || r == OFFER_INSULTED) m->haggleLog[m->haggleLogN++] = price;
    m->npcLineAt = GetTime();
    switch (r) {
    case OFFER_ACCEPTED: sfx_play(SFX_CHIME, 0.45f, 1.0f); sfx_play(SFX_COIN, 0.8f, 1.0f); break;
    case OFFER_COUNTER: sfx_play(SFX_COIN, 0.35f, 0.85f); break;
    case OFFER_INSULTED: case OFFER_WALK_AWAY: case OFFER_FIXED: case OFFER_TIRED: sfx_play(SFX_REFUSE, 0.6f, 0.9f); break;
    default: break;
    }
    char coins[96];
    fmt_coins(price - offer > 0 ? price - offer : 0, coins, sizeof coins);
    bool buying = q.net >= 0;
    switch (r) {
    case OFFER_ACCEPTED:
        react(n, m->npc, EXPR_SMILING, MOOD_DEAL);
        snprintf(m->npcLine, sizeof m->npcLine, wasHaggling || m->haggle.last == HAGGLE_ACCEPT ? "\"Done. Shake on it.\"" : "\"A pleasure doing business.\"");
        deal_done(app, n, &before, purse - purse_worth(&app->world, trade_city(n), app_market_inventory(app)), wasHaggling || m->haggle.last == HAGGLE_ACCEPT);
        memset(&m->haggle, 0, sizeof m->haggle);
        break;
    case OFFER_COUNTER:
        react(n, m->npc, EXPR_THINKING, 0);
        if (buying) snprintf(m->npcLine, sizeof m->npcLine, "\"Hm. Add %s and it's yours.\"", coins);
        else snprintf(m->npcLine, sizeof m->npcLine, "\"Hm. Ask %s less and we have a deal.\"", coins);
        break;
    case OFFER_INSULTED:
        react(n, m->npc, EXPR_ANGRY, MOOD_INSULTED);
        n->reputation -= 1;   /* lowballs are remembered */
        snprintf(m->npcLine, sizeof m->npcLine, "\"You insult me! %s more, and that's generous.\"", coins);
        if (m->npcLine[1] >= 'a' && m->npcLine[1] <= 'z') m->npcLine[1] -= 32;
        break;
    case OFFER_WALK_AWAY:
        react(n, m->npc, EXPR_TURNED_AWAY, MOOD_WALK_AWAY);
        snprintf(m->npcLine, sizeof m->npcLine, "\"Enough! My price stands. Come back tomorrow if you want to haggle.\"");
        app_log(app, "%s is tired of haggling with you today.", n->name);
        n->reputation -= 2;
        break;
    case OFFER_FIXED:
        react(n, m->npc, EXPR_STERN, 0);
        snprintf(m->npcLine, sizeof m->npcLine, "\"My prices are fixed, friend. You're %s short.\"", coins);
        break;
    case OFFER_TIRED:
        react(n, m->npc, EXPR_STERN, 0);
        snprintf(m->npcLine, sizeof m->npcLine, "\"I've haggled enough with you today. You're %s short.\"", coins);
        break;
    default:
        break;
    }
    if (npc_regard(n) > regard0) regard_up(app, n);
}

/* ------------------------------------------------------------ goods tiles */

#define TILE_CELL 64
#define TILE_GAP  8
/* Goods per row: 4 in narrow windows, so the trader in the middle gets room. */
static int g_gridCols = 5;
#define GRID_COLS g_gridCols
#define GRID_W    (GRID_COLS * TILE_CELL + (GRID_COLS - 1) * TILE_GAP)
#define BOX_PAD   14
#define SIDE_W    (GRID_W + 2 * BOX_PAD)

/* Per spot: the id prefix of its tiles and the id of its drop zone. */
static const char *TILE_IDS[SPOT_COUNT] = { "TheirGoodsTile", "TheirOfferTile", "YourGoodsTile", "YourOfferTile", "ConcealedTile" };
static const char *ZONE_IDS[SPOT_COUNT] = { "TheirGoodsBox", "TheirOffer", "YourGoodsBox", "YourOffer", "Concealed" };
/* Where a click sends a tile. */
static const TradeSpot CLICK_TO[SPOT_COUNT] = { SPOT_THEIR_OFFER, SPOT_THEIR_GOODS, SPOT_YOUR_OFFER, SPOT_YOUR_GOODS, SPOT_YOUR_GOODS };

/* The tile under the mouse, for the tooltip drawn on top at the end. */
static struct { bool active; int good; TradeSpot spot; } g_hover;

/* Drag and drop. Clay has none, so this keeps the state: a press on a tile
 * arms it, moving 6 px picks the tile up, releasing over a drop zone moves
 * the goods. A release without moving is a click. */
static struct {
    bool pressed, active;
    TradeSpot from;
    int good;
    Vector2 pressPos;       /* screen px */
    Vector2 grab;           /* mouse offset inside the tile, screen px (-1: centre) */
    int target;             /* drop spot under the mouse, -1 none */
    const char *refusal;    /* why the target won't take it, NULL if it will */
    Vector2 pos;            /* drawn top-left, screen px: trails the mouse a little */
    float tilt, lift;       /* degrees; 0..1 picked-up scale and shadow */
    Rectangle origin;       /* the tile it came from, screen px */
    Vector2 vel, lastMouse; /* the hand's speed, screen px/s, for throws */
} g_drag;

/* Feel: what plays after a drop. A tile that lands flies to its new slot and
 * settles with a bounce, the zone flashes and a few motes puff out; a refused
 * tile glides back to where it came from. */
typedef struct {
    bool active, refused;
    int good;
    TradeSpot to;
    Vector2 from;           /* release point (tile top-left), screen px */
    float size;
    Rectangle back;         /* refused: where it glides home to */
    double t0;
    /* Flight: a spring pulls it to its slot; the mass (from the good's
     * weight) sets how slow, how far it overshoots and how hard it lands. */
    Vector2 p, v;           /* top-left and velocity, screen px */
    bool flying;
    float mass;
    double settleAt;        /* when it arrived */
} LandFx;

/* Coins that spill into a box: little discs under gravity that bounce off
 * the box's floor and walls, spin, clink and settle, then fade into the tile. */
typedef struct { Vector2 p, v; float spin, spinV, r; Color c; Rectangle box; double t0; bool live; float lastBounce; } Coin;
static Coin g_coins[64];
static LandFx g_land;
static struct { int spot; double t0; bool bad; } g_flash = { -1, 0, false };

/* The balance scale between the offers: their side on the left pan, yours
 * on the right. It's a damped spring, so it tips toward the heavier side,
 * overshoots and wobbles; goods landing kick it. */
static struct {
    float angle, vel;       /* radians, + lowers your (right) pan */
    float their, yours;     /* the sides' worth, d */
    float shownTheir, shownYours;
} g_scale;

static bool g_escUsed;      /* Esc cancelled a drag this frame, so don't leave */

static float good_mass(int g)
{
    float w = GOODS[g].weight;
    if (good_is_coin(g)) return 0.5f;
    return 0.6f + fminf(w, 20.0f) / 12.0f;   /* a feather of saffron to a cask */
}

static void land_start(int item, TradeSpot to, Vector2 from, Vector2 vel, float size)
{
    g_land = (LandFx){ .active = true, .good = item, .to = to, .t0 = GetTime(), .from = from, .size = size,
                       .p = from, .v = vel, .flying = true, .mass = good_mass(item % GOOD_COUNT) };
}

static Color coin_color(int g)
{
    int v = GOODS[g].value;
    if (v <= 2) return (Color){ 196, 120, 62, 255 };     /* copper */
    if (v <= 60) return (Color){ 208, 212, 222, 255 };   /* silver */
    return (Color){ 236, 196, 92, 255 };                 /* gold */
}

/* A handful of coins pour into `box` from `at`: one disc per coin, up to 14. */
static void coins_spill(int g, int count, Vector2 at, Vector2 vel, Rectangle box, float s)
{
    int n = count < 14 ? count : 14;
    for (int i = 0, k = 0; i < 64 && k < n; i++) {
        if (g_coins[i].live) continue;
        Coin *c = &g_coins[i];
        float a = GetRandomValue(-100, 100) / 100.0f;
        *c = (Coin){ .live = true, .p = { at.x + a * 18 * s, at.y + GetRandomValue(-10, 10) * s },
                     .v = { vel.x * 0.25f + a * 220 * s, fmaxf(0, vel.y * 0.25f) + GetRandomValue(-40, 160) * s },
                     .spin = GetRandomValue(0, 314) / 100.0f, .spinV = GetRandomValue(8, 22) * (a < 0 ? -1.0f : 1.0f),
                     .r = (GOODS[g].value > 60 ? 6.0f : 7.0f) * s, .c = coin_color(g), .box = box, .t0 = GetTime() };
        k++;
    }
}

static void coins_draw(float s)
{
    float dt = fminf(GetFrameTime(), 0.033f);
    double now = GetTime();
    int clinks = 0;
    for (int i = 0; i < 64; i++) {
        Coin *c = &g_coins[i];
        if (!c->live) continue;
        float age = (float)(now - c->t0);
        if (age > 1.6f) { c->live = false; continue; }
        c->v.y += 1900 * s * dt;   /* gravity */
        c->p.x += c->v.x * dt;
        c->p.y += c->v.y * dt;
        c->spin += c->spinV * dt;
        float floorY = c->box.y + c->box.height - c->r - 6 * s, roofY = c->box.y + c->r + 30 * s;
        if (c->p.y < roofY) { c->p.y = roofY; c->v.y = fabsf(c->v.y) * 0.4f; }
        if (c->p.y > floorY) {
            c->p.y = floorY;
            if (c->v.y > 160 * s && age - c->lastBounce > 0.08f) { clinks++; c->lastBounce = age; }
            c->v.y *= -0.42f;   /* a tinny bounce */
            c->v.x *= 0.72f;
            c->spinV *= 0.6f;
        }
        if (c->p.x < c->box.x + c->r + 4 * s) { c->p.x = c->box.x + c->r + 4 * s; c->v.x = fabsf(c->v.x) * 0.5f; }
        if (c->p.x > c->box.x + c->box.width - c->r - 4 * s) { c->p.x = c->box.x + c->box.width - c->r - 4 * s; c->v.x = -fabsf(c->v.x) * 0.5f; }
        float fade = age > 1.1f ? 1 - (age - 1.1f) / 0.5f : 1;
        float wob = fabsf(cosf(c->spin));   /* edge-on as it flips */
        Color edge = { (unsigned char)(c->c.r * 0.6f), (unsigned char)(c->c.g * 0.6f), (unsigned char)(c->c.b * 0.6f), 255 };
        DrawEllipse((int)c->p.x, (int)(c->p.y + 1.5f * s), c->r * (0.25f + 0.75f * wob), c->r, Fade(edge, fade));
        DrawEllipse((int)c->p.x, (int)c->p.y, c->r * (0.2f + 0.7f * wob), c->r * 0.9f, Fade(c->c, fade));
    }
    if (clinks) sfx_play(SFX_COIN, fminf(0.45f, 0.12f + 0.06f * clinks), 1.2f + GetRandomValue(0, 20) / 100.0f);
}

/* A tile holds one good at one tier: its item key. */
#define ITEM(g, t) ((g) + (t) * GOOD_COUNT)
#define IG(it) ((it) % GOOD_COUNT)
#define IT(it) ((it) / GOOD_COUNT)
#define ITEM_COUNT (GOOD_COUNT * TIER_COUNT)

static Clay_ElementId tile_id(TradeSpot spot, int g) { return Clay_GetElementIdWithIndex(ui_str(TILE_IDS[spot]), (uint32_t)g); }
static Clay_ElementId zone_id(TradeSpot spot) { return Clay_GetElementId(ui_str(ZONE_IDS[spot])); }

static int spot_count(App *app, const Npc *n, int g, TradeSpot spot)
{
    return trade_spot_count(&app->market.basket, &app->market.concealed, &n->stock, app_market_inventory(app), IG(g), IT(g), spot);
}

/* How many a drag or click moves: Ctrl the whole stack, Shift five, else one. */
static int move_amount(App *app, const Npc *n, int g, TradeSpot from)
{
    if (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL)) return spot_count(app, n, g, from);
    return step_amount();
}

/* Why `to` won't take this good, in the trader's words; NULL if it will. */
static const char *move_refusal(App *app, Npc *n, int item, TradeSpot from, TradeSpot to, int count)
{
    int g = IG(item);
    static char line[160];
    World *w = &app->world;
    if (to == SPOT_YOUR_OFFER && !good_is_coin(g) && !npc_will_buy(w, n, g)) {
        if (n->lawful && law_is_contraband(&app->world, g_marketRealm, g)) return "\"I don't deal in that. Not in this town.\"";
        snprintf(line, sizeof line, "\"I've no use for %s.\"", GOODS[g].name);
        return line;
    }
    if (to == SPOT_THEIR_OFFER && !good_is_coin(g) && GOODS[g].weight > 0) {
        Basket b = app->market.basket;
        Inventory hidden = app->market.concealed;
        trade_move(&b, &hidden, &n->stock, app_market_inventory(app), g, IT(item), from, to, count);
        if (!trade_quote(w, n, app_market_inventory(app), &b).fits)
            return app->market.from == MARKET_FROM_BASE ? "\"Your store won't take all that.\"" : app->market.from >= 0 ? "\"Your hold won't take all that.\"" : (world_is_wasteland(&app->world) ? "\"You'll never haul all that in one go.\"" : "\"You'll never carry all that. Get yourself a packhorse.\"");
    }
    return NULL;
}

static void do_move(App *app, Npc *n, int item, TradeSpot from, TradeSpot to, int count)
{
    Market *m = &app->market;
    int g = IG(item), tier = IT(item);
    const char *no = move_refusal(app, n, item, from, to, count);
    if (no) {
        snprintf(m->npcLine, sizeof m->npcLine, "%s", no);
        react(n, m->npc, EXPR_STERN, MOOD_REFUSED);
        sfx_play(SFX_REFUSE, 0.7f, 1.0f);
        g_flash.spot = to; g_flash.t0 = GetTime(); g_flash.bad = true;
        return;
    }
    if (!trade_move(&m->basket, &m->concealed, &n->stock, app_market_inventory(app), g, tier, from, to, count)) return;
    /* Bigger moves land heavier: louder and a touch lower. */
    float heft = fminf(1.0f, 0.55f + 0.12f * log2f((float)count + 1));
    sfx_play_good(g, heft, 1.05f - 0.08f * heft);
    if (tier >= TIER_EPIC) sfx_play(SFX_CHIME, 0.35f + 0.15f * (tier - TIER_EPIC), 1.0f + 0.12f * (tier - TIER_EPIC));
    g_flash.spot = to; g_flash.t0 = GetTime(); g_flash.bad = false;
    if (good_is_coin(g) && (to == SPOT_YOUR_OFFER || to == SPOT_THEIR_OFFER)) {   /* coins pour in */
        Clay_ElementData z = Clay_GetElementData(zone_id(to));
        float sc = app->uiScale;
        Rectangle box = { z.boundingBox.x * sc, z.boundingBox.y * sc, z.boundingBox.width * sc, z.boundingBox.height * sc };
        Vector2 at = g_drag.active ? (Vector2){ g_drag.pos.x + g_drag.origin.width / 2, g_drag.pos.y + g_drag.origin.height / 2 }
                                   : (Vector2){ box.x + box.width / 2, box.y + 40 * sc };
        coins_spill(g, count, at, g_drag.active ? g_drag.vel : (Vector2){ 0 }, box, sc);
    }
    {   /* the scale takes the knock: onto a pan pushes it down, off lifts it */
        float k = 0.9f + 1.4f * heft;
        if (to == SPOT_YOUR_OFFER || from == SPOT_THEIR_OFFER) g_scale.vel += k;
        if (to == SPOT_THEIR_OFFER || from == SPOT_YOUR_OFFER) g_scale.vel -= k;
    }
    if (g_land.t0 != GetTime()) {   /* not set by a drop this frame */
        /* A click (no drag): fly from the tile it left. */
        Clay_ElementData d = Clay_GetElementData(tile_id(from, item));
        float sc = app->uiScale;
        land_start(item, to, (Vector2){ d.boundingBox.x * sc, d.boundingBox.y * sc }, (Vector2){ 0, -520 * sc }, d.boundingBox.width * sc);   /* a little hop */
    }
    /* Offering something they like or dislike shows on their face. */
    if (to == SPOT_YOUR_OFFER && !good_is_coin(g)) {
        int bias = npc_bias(&app->world, n, g);
        char name[40];
        snprintf(name, sizeof name, "%s", GOODS[g].name);
        if (name[0] >= 'A' && name[0] <= 'Z' && strcmp(name, "Flemish cloth") && strcmp(name, "Venetian glass") && strcmp(name, "Baltic amber")
            && strcmp(name, "Gulf pearls")) name[0] += 32;
        if (bias >= 15) {
            snprintf(m->npcLine, sizeof m->npcLine, "\"Fine %s, that.\"", name);
            react(n, m->npc, EXPR_PLEASED, MOOD_LIKED_GOOD);
        } else if (bias <= -15) {
            snprintf(m->npcLine, sizeof m->npcLine, "\"I've little use for %s.\"", name);
            react(n, m->npc, EXPR_DOUBTFUL, MOOD_DISLIKED_GOOD);
        }
    }
}

static void drag_reset(void) { memset(&g_drag, 0, sizeof g_drag); g_drag.target = -1; }

/* Runs before the layout, against last frame's boxes. */
static void drag_update(App *app, Npc *n)
{
    float s = app->uiScale;
    Vector2 mp = GetMousePosition();
    g_escUsed = false;
    if (!g_drag.pressed) return;
    if (IsKeyPressed(KEY_ESCAPE)) { drag_reset(); g_escUsed = true; return; }
    if (!g_drag.active && Vector2Distance(mp, g_drag.pressPos) > 6 * s) {
        g_drag.active = true;
        g_drag.pos = (Vector2){ g_drag.origin.x, g_drag.origin.y };
        sfx_play_good(IG(g_drag.good), 0.3f, 1.3f);   /* a light lift */
    }

    int amount = g_drag.active ? move_amount(app, n, g_drag.good, g_drag.from) : 0;
    g_drag.target = -1;
    g_drag.refusal = NULL;
    if (g_drag.active) {
        for (int sp = 0; sp < SPOT_COUNT; sp++)
            if (trade_move_allowed(IG(g_drag.good), g_drag.from, (TradeSpot)sp) && Clay_PointerOver(zone_id((TradeSpot)sp))) g_drag.target = sp;
        if (g_drag.target >= 0) g_drag.refusal = move_refusal(app, n, g_drag.good, g_drag.from, (TradeSpot)g_drag.target, amount);
    }
    /* The hand's speed, smoothed, for throwing. */
    {
        float dt = fmaxf(GetFrameTime(), 1e-3f), k = 1 - expf(-dt * 25);
        if (g_drag.lastMouse.x == 0 && g_drag.lastMouse.y == 0) g_drag.lastMouse = mp;
        Vector2 v = { (mp.x - g_drag.lastMouse.x) / dt, (mp.y - g_drag.lastMouse.y) / dt };
        g_drag.vel.x += (v.x - g_drag.vel.x) * k;
        g_drag.vel.y += (v.y - g_drag.vel.y) * k;
        g_drag.lastMouse = mp;
    }
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && g_drag.active && g_drag.target < 0 && Vector2Length(g_drag.vel) > 1100 * s) {
        /* A flick: follow its line for a third of a second; a box it crosses catches it. */
        for (float t = 0.02f; t <= 0.34f && g_drag.target < 0; t += 0.02f) {
            Vector2 q = { mp.x + g_drag.vel.x * t, mp.y + g_drag.vel.y * t };
            for (int sp = 0; sp < SPOT_COUNT; sp++) {
                if (!trade_move_allowed(IG(g_drag.good), g_drag.from, (TradeSpot)sp)) continue;
                Clay_ElementData z = Clay_GetElementData(zone_id((TradeSpot)sp));
                Rectangle zr = { z.boundingBox.x * s, z.boundingBox.y * s, z.boundingBox.width * s, z.boundingBox.height * s };
                if (z.found && CheckCollisionPointRec(q, zr)) { g_drag.target = sp; break; }
            }
        }
        if (g_drag.target >= 0) g_drag.refusal = move_refusal(app, n, g_drag.good, g_drag.from, (TradeSpot)g_drag.target, amount);
    }
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
        if (!g_drag.active) do_move(app, n, g_drag.good, g_drag.from, CLICK_TO[g_drag.from], move_amount(app, n, g_drag.good, g_drag.from));
        else if (g_drag.target >= 0 && !g_drag.refusal) {
            land_start(g_drag.good, (TradeSpot)g_drag.target, g_drag.pos, g_drag.vel, g_drag.origin.width);
            do_move(app, n, g_drag.good, g_drag.from, (TradeSpot)g_drag.target, amount);
        } else {
            /* Refused, or dropped on nothing: it glides home. */
            if (g_drag.target >= 0) do_move(app, n, g_drag.good, g_drag.from, (TradeSpot)g_drag.target, amount);
            else sfx_play_good(IG(g_drag.good), 0.25f, 0.9f);
            g_land = (LandFx){ .active = true, .refused = true, .good = g_drag.good, .to = g_drag.from, .t0 = GetTime(),
                                       .from = g_drag.pos, .size = g_drag.origin.width, .back = g_drag.origin };
        }
        drag_reset();
    }
}

static void tile(App *app, Npc *n, TradeSpot spot, int g, int count, bool refused)
{
    Clay_ElementId id = tile_id(spot, g);
    bool hover = ui_hovered(id) && !g_drag.active;
    if (hover) { g_hover.active = true; g_hover.good = g; g_hover.spot = spot; }
    bool lifted = g_drag.active && g_drag.from == spot && g_drag.good == g;
    ui_good_tile_tier(id, IG(g), IT(g), count, TILE_CELL, TILE_GAP, refused ? TILE_REFUSED : (hover || lifted ? TILE_HOVER : TILE_NORMAL));
    if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !g_drag.pressed) {
        float s = app->uiScale;
        Clay_ElementData d = Clay_GetElementData(id);
        Vector2 mp = GetMousePosition();
        drag_reset();
        g_drag.pressed = true;
        g_drag.from = spot;
        g_drag.good = g;
        g_drag.pressPos = mp;
        g_drag.grab = (Vector2){ mp.x - d.boundingBox.x * s, mp.y - d.boundingBox.y * s };
        g_drag.origin = (Rectangle){ d.boundingBox.x * s, d.boundingBox.y * s, d.boundingBox.width * s, d.boundingBox.height * s };
    }
    /* Right-click takes one (Shift: five) back out of an offer or Concealed. */
    if (ui_right_clicked(id)) {
        TradeSpot from = spot == SPOT_THEIR_GOODS ? SPOT_THEIR_OFFER : (spot == SPOT_YOUR_GOODS ? SPOT_YOUR_OFFER : spot);
        do_move(app, n, g, from, CLICK_TO[from], step_amount());
    }
}

/* A grid of goods tiles: 2x2 goods first, two to a row, then 1x1 goods in
 * rows of GRID_COLS (coins first). Shows every good the spot holds. */
static void tile_grid(App *app, Npc *n, TradeSpot spot, const bool *refused)
{
    static int big[ITEM_COUNT], small[ITEM_COUNT], count[ITEM_COUNT];
    int nb = 0, ns = 0;
    for (int g = 0; g < GOOD_COUNT; g++)
        for (int t = TIER_COUNT - 1; t >= 0; t--) {   /* the finest of a good first */
            int it = ITEM(g, t);
            count[it] = spot_count(app, n, it, spot);
            if (count[it] <= 0) continue;
            if (icon_tile_cells(g) > 1) big[nb++] = it; else small[ns++] = it;
        }
    const int bigPerRow = GRID_COLS / 2;
    CLAY({ .layout = { .childGap = TILE_GAP, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        for (int i = 0; i < nb; i += bigPerRow) {
            CLAY({ .layout = { .childGap = TILE_GAP } }) {
                for (int j = i; j < nb && j < i + bigPerRow; j++) tile(app, n, spot, big[j], count[big[j]], refused && refused[IG(big[j])]);
            }
        }
        for (int i = 0; i < ns; i += GRID_COLS) {
            CLAY({ .layout = { .childGap = TILE_GAP } }) {
                for (int j = i; j < ns && j < i + GRID_COLS; j++) tile(app, n, spot, small[j], count[small[j]], refused && refused[IG(small[j])]);
            }
        }
    }
}

static bool spot_empty(App *app, const Npc *n, TradeSpot spot)
{
    for (int it = 0; it < ITEM_COUNT; it++) if (spot_count(app, n, it, spot) > 0) return false;
    return true;
}

static void box_header(const char *title, Clay_String right, Color rightColor)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
        ui_section_title(title);
        ui_spacer();
        CLAY_TEXT(right, ui_text(FONT_MEDIUM, 14, rightColor));
    }
}

static void hint(const char *text)
{
    CLAY_TEXT(ui_str(text), ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 130)));
}

/* Frame of a drop zone: normal, a possible target while dragging, the
 * target under the mouse, or refusing what's held. */
typedef struct { Clay_Color bg, edge; uint16_t width; } ZoneLook;
static ZoneLook zone_look(TradeSpot spot, Color bg, Color edge, unsigned char bgAlpha)
{
    ZoneLook z = { cca(bg, bgAlpha), cc(edge), 1 };
    float since = (float)(GetTime() - g_flash.t0);
    if (g_flash.spot == (int)spot && since < 0.4f && !g_drag.active) {
        float k = 1.0f - since / 0.4f;
        Color c = g_flash.bad ? BAD_BADGE : NORD8;
        return (ZoneLook){ cca(c, (unsigned char)(70 * k)), cca(c, (unsigned char)(255 * k)), 2 };
    }
    if (!g_drag.active || !trade_move_allowed(IG(g_drag.good), g_drag.from, spot)) return z;
    if (g_drag.target != (int)spot) {   /* a gentle pulse on every zone that would take it */
        float p = 0.5f + 0.5f * sinf((float)GetTime() * 6.0f);
        return (ZoneLook){ cca(bg, bgAlpha), cca(NORD8, (unsigned char)(90 + 90 * p)), 2 };
    }
    if (g_drag.target == (int)spot) {
        Color c = g_drag.refusal ? BAD_BADGE : NORD8;
        return (ZoneLook){ cca(c, 45), cc(c), 2 };
    }
    return (ZoneLook){ cca(bg, bgAlpha), cca(NORD8, 150), 2 };
}

/* An offer box: a framed tray of tiles with its value in the trader's eyes. */
static void offer_box(App *app, Npc *n, const char *title, TradeSpot spot, int value, const char *empty)
{
    ZoneLook z = zone_look(spot, NORD1, NORD3, 255);
    CLAY({ .id = zone_id(spot),
           .layout = { .sizing = { CLAY_SIZING_FIXED(SIDE_W), CLAY_SIZING_FIT(2 * TILE_CELL + TILE_GAP + 2 * BOX_PAD + 30) },
                       .padding = CLAY_PADDING_ALL(BOX_PAD), .childGap = 10, .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = z.bg, .cornerRadius = CLAY_CORNER_RADIUS(10),
           .border = { .color = z.edge, .width = CLAY_BORDER_OUTSIDE(z.width) } }) {
        /* The total rolls to its new value, so you see it climb or slide. */
        static float shown[SPOT_COUNT];
        float k = 1 - expf(-fminf(GetFrameTime(), 0.05f) * 12);
        shown[spot] += (value - shown[spot]) * k;
        if (fabsf(value - shown[spot]) < 0.5f) shown[spot] = (float)value;
        bool moving = shown[spot] != (float)value;
        box_header(title, ui_fmt("worth %s", ui_thousands((int)roundf(shown[spot]), " d").chars), moving ? NORD6 : NORD13);
        if (!spot_empty(app, n, spot)) tile_grid(app, n, spot, NULL);
        else hint(empty);
    }
}

/* An inventory: a scrolling grid. */
static void goods_box(App *app, Npc *n, const char *scrollId, const char *title, Clay_String right, TradeSpot spot, const bool *refused,
                      const char *empty)
{
    ZoneLook z = zone_look(spot, NORD0, NORD0, 0);
    CLAY({ .id = zone_id(spot),
           .layout = { .sizing = { CLAY_SIZING_FIXED(SIDE_W), CLAY_SIZING_GROW(0) }, .padding = { BOX_PAD, BOX_PAD, 8, 0 }, .childGap = 10,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = z.bg, .cornerRadius = CLAY_CORNER_RADIUS(10),
           .border = { .color = z.edge, .width = CLAY_BORDER_OUTSIDE(g_drag.active ? z.width : 0) } }) {
        box_header(title, right, dim(NORD4, 160));
        CLAY({ .id = Clay_GetElementId(ui_str(scrollId)),
               .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = { 0, 0, 2, 8 }, .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
            if (!spot_empty(app, n, spot)) tile_grid(app, n, spot, refused);
            else hint(empty);
        }
    }
}

/* For screenshots: show a reaction on the current trader (HEXMARKET_REACT). */
void ui_market_fake_react(App *app, int expression)
{
    if (app->market.npc < 0) return;
    g_react.npc = app->market.npc;
    g_react.e = (Expression)expression;
    g_react.at = 1e9;   /* far in the future: holds, without the bounce */
}

/* A tile drawn by hand over everything: the icon on its plate, scaled about
 * its centre, turned, with an optional count badge. */
static void draw_float_tile(int item, Rectangle r, float scale, float rot, Color edge, float shadow, int count, float s)
{
    int good = IG(item), tier = IT(item);
    if (tier > 0 && edge.r == NORD8.r && edge.g == NORD8.g && edge.b == NORD8.b) edge = Fade(tier_color(tier), edge.a / 255.0f);
    Vector2 c = { r.x + r.width / 2, r.y + r.height / 2 };
    float w = r.width * scale, h = r.height * scale;
    if (shadow > 0) {   /* falls further away the higher it's held */
        Rectangle sh = { c.x - w / 2 + 7 * s * shadow, c.y - h / 2 + 12 * s * shadow, w, h };
        DrawRectangleRounded(sh, 0.18f, 8, Fade(BLACK, 0.35f * shadow));
        DrawRectangleRounded((Rectangle){ sh.x - 3 * s, sh.y - 3 * s, sh.width + 6 * s, sh.height + 6 * s }, 0.2f, 8, Fade(BLACK, 0.12f * shadow));
        /* On dark panels a shadow hardly shows, so it glows a little too. */
        for (int i = 1; i <= 3; i++) {
            float g = 4.0f * i * s * shadow;
            DrawRectangleRounded((Rectangle){ c.x - w / 2 - g, c.y - h / 2 - g, w + 2 * g, h + 2 * g }, 0.25f, 8, Fade(edge, 0.10f * shadow));
        }
    }
    rlPushMatrix();
    rlTranslatef(c.x, c.y, 0);
    rlRotatef(rot, 0, 0, 1);
    Rectangle q = { -w / 2, -h / 2, w, h };
    DrawRectangleRounded(q, 0.18f, 8, dim(NORD1, 240));
    DrawRectangleRoundedLinesEx(q, 0.18f, 8, 2 * s, edge);
    const UiImage *img = icon_image(good);
    float pad = 3 * s * scale;
    DrawTexturePro(img->tex, img->src, (Rectangle){ q.x + pad, q.y + pad, q.width - 2 * pad, q.height - 2 * pad }, (Vector2){ 0, 0 }, 0, WHITE);
    if (count > 0) {
        const char *txt = TextFormat("%d", count);
        float fs = 15 * UI_TEXT_SCALE * s;
        Vector2 m = MeasureTextEx(ui_fonts[FONT_BOLD], txt, fs, 0);
        Rectangle badge = { q.x + q.width - m.x - 12 * s, q.y + q.height - m.y - 6 * s, m.x + 10 * s, m.y + 2 * s };
        DrawRectangleRounded(badge, 0.4f, 6, dim(NORD0, 230));
        DrawTextEx(ui_fonts[FONT_BOLD], txt, (Vector2){ badge.x + 5 * s, badge.y + 1 * s }, fs, 0, NORD6);
    }
    rlPopMatrix();
}

static float ease_out(float t) { t = 1 - t; return 1 - t * t * t; }

/* The landing after a drop: fly to the slot, squash, settle; motes and a ring. */
static void draw_landing(App *app)
{
    if (!g_land.active) return;
    float s = app->uiScale, t = (float)(GetTime() - g_land.t0);
    const float FLY = 0.13f, SETTLE = 0.32f;
    Rectangle dest;
    if (g_land.refused) dest = g_land.back;
    else {
        Clay_ElementData d = Clay_GetElementData(tile_id(g_land.to, g_land.good));
        if (!d.found) { g_land.active = false; return; }
        dest = (Rectangle){ d.boundingBox.x * s, d.boundingBox.y * s, d.boundingBox.width * s, d.boundingBox.height * s };
    }
    if (g_land.refused) {
        const float BACK = 0.22f;
        if (t > BACK) { g_land.active = false; return; }
        float k = ease_out(t / BACK);
        Rectangle r = { g_land.from.x + (dest.x - g_land.from.x) * k, g_land.from.y + (dest.y - g_land.from.y) * k, dest.width, dest.height };
        draw_float_tile(g_land.good, r, 1.12f - 0.12f * k, 0, BAD_BADGE, 1 - k, 0, s);
        return;
    }
    (void)FLY;
    Vector2 c = { dest.x + dest.width / 2, dest.y + dest.height / 2 };
    if (g_land.flying) {
        /* A spring to the slot: light goods zip and overshoot, heavy ones lumber in. */
        float m = g_land.mass, K = 320.0f / m, C = 2 * (0.42f + 0.22f * m) * sqrtf(K);
        float dt = fminf(GetFrameTime(), 0.033f) / 4;
        for (int i = 0; i < 4; i++) {
            Vector2 a = { K * (dest.x - g_land.p.x) - C * g_land.v.x, K * (dest.y - g_land.p.y) - C * g_land.v.y };
            g_land.v.x += a.x * dt; g_land.v.y += a.y * dt;
            g_land.p.x += g_land.v.x * dt; g_land.p.y += g_land.v.y * dt;
        }
        float dist = Vector2Distance(g_land.p, (Vector2){ dest.x, dest.y }), speed = Vector2Length(g_land.v);
        if ((dist < 2 * s && speed < 120 * s) || t > 1.2f) {
            g_land.flying = false;
            g_land.settleAt = GetTime();
            if (g_land.mass > 1.3f) g_scale.vel += (g_land.to == SPOT_YOUR_OFFER ? 1 : g_land.to == SPOT_THEIR_OFFER ? -1 : 0) * g_land.mass;   /* a thud */
        } else {
            float k = fminf(1.0f, dist / (dest.width * 2 + 1));
            draw_float_tile(g_land.good, (Rectangle){ g_land.p.x, g_land.p.y, dest.width, dest.height }, 1.0f + 0.12f * k,
                            fmaxf(-18, fminf(18, g_land.v.x * 0.012f / s)), NORD8, k, 0, s);
            return;
        }
    }
    float u = (float)(GetTime() - g_land.settleAt) / SETTLE;
    if (u > 1) { g_land.active = false; return; }
    /* Damped bounce: squashes on impact, springs back; heavier goods squash harder. */
    float bounce = expf(-6 * u) * cosf(u * 2 * PI * 1.6f);
    float scale = 1.0f - (0.06f + 0.06f * fminf(g_land.mass, 2.0f)) * bounce;
    draw_float_tile(g_land.good, dest, scale, 0, Fade(NORD8, 1 - u), 0, 0, s);
    /* Ring spreading from the slot. */
    float ring = dest.width * (0.55f + 0.6f * ease_out(u));
    DrawRing(c, ring - 2 * s, ring, 0, 360, 48, Fade(NORD8, 0.5f * (1 - u)));
    /* Motes: coins sparkle gold, everything else puffs dust. */
    bool coin = good_is_coin(IG(g_land.good));
    int tier = IT(g_land.good);
    Color mote = tier > 0 ? tier_color(tier) : coin ? NORD13 : NORD4;
    int motes = 8 + 6 * tier;   /* finer goods land with more of a flourish */
    if (tier > 0) DrawRing(c, ring * 1.25f - 3 * s, ring * 1.25f, 0, 360, 48, Fade(tier_color(tier), 0.45f * (1 - u)));
    for (int i = 0; i < motes; i++) {
        float a = (i / (float)motes) * 2 * PI + g_land.good * 0.7f;
        float dist = dest.width * (0.45f + 0.5f * ease_out(u));
        Vector2 p = { c.x + cosf(a) * dist, c.y + sinf(a) * dist * 0.8f - (coin ? 10 * s * u : 0) };
        DrawCircleV(p, (coin ? 2.6f : 3.2f) * s * (1 - u), Fade(mote, 0.8f * (1 - u)));
    }
}

void ui_market_fake_move(App *app, int from, int good, int to, int count)
{
    if (app->market.npc < 0) return;
    do_move(app, &app->world.npcs[app->market.npc], good, (TradeSpot)from, (TradeSpot)to, count);
}

/* For screenshots: hold a tile as if picked up (HEXMARKET_DRAG). */
void ui_market_fake_drag(App *app, int spot, int good)
{
    drag_reset();
    g_drag.pressed = g_drag.active = true;
    g_drag.from = (TradeSpot)spot;
    g_drag.good = good;
    g_drag.grab = (Vector2){ -1, -1 };   /* centred: the scale isn't known yet */
    g_drag.pressPos = (Vector2){ -100, -100 };
    g_drag.lift = 1;
    g_drag.pos = (Vector2){ -1, -1 };
    (void)app;
}

/* If the held goods dropped where they hover: the two sides' worth, and the
 * first and last unit's price of the lot (the price slides as units pile up). */
typedef struct { bool on; float their, yours; int delta, first, last, amount; bool toYours; } Preview;
static Preview drag_preview(App *app, Npc *n)
{
    Preview p = { 0 };
    if (!g_drag.active || g_drag.target < 0 || g_drag.refusal || g_drag.target == (int)g_drag.from) return p;
    TradeSpot to = (TradeSpot)g_drag.target, from = g_drag.from;
    bool offers = to == SPOT_THEIR_OFFER || to == SPOT_YOUR_OFFER || from == SPOT_THEIR_OFFER || from == SPOT_YOUR_OFFER;
    if (!offers) return p;
    int g = IG(g_drag.good), tier = IT(g_drag.good);
    int amount = move_amount(app, n, g_drag.good, from), have = spot_count(app, n, g_drag.good, from);
    if (amount > have) amount = have;
    if (amount <= 0) return p;
    Basket b = app->market.basket;
    Inventory hidden = app->market.concealed;
    if (!trade_move(&b, &hidden, &n->stock, app_market_inventory(app), g, tier, from, to, amount)) return p;
    DealQuote q = trade_quote(&app->world, n, app_market_inventory(app), &b);
    p.on = true;
    p.their = (float)(q.buyTotal + q.coinsOut);
    p.yours = (float)(q.sellTotal + q.coinsIn);
    p.toYours = to == SPOT_YOUR_OFFER || from == SPOT_YOUR_OFFER;
    p.delta = p.toYours ? (int)(p.yours - g_scale.yours) : (int)(p.their - g_scale.their);
    p.amount = amount;
    if (!good_is_coin(g) && (to == SPOT_YOUR_OFFER || to == SPOT_THEIR_OFFER)) {
        bool theySell = to == SPOT_THEIR_OFFER;
        int start = theySell ? app->market.basket.buy[g] : app->market.basket.sell[g];
        p.first = trade_unit_price(&app->world, n, g, tier, start, theySell);
        p.last = trade_unit_price(&app->world, n, g, tier, start + amount - 1, theySell);
    }
    return p;
}

/* The top good on one side of the deal, to show on its pan. */
static int pan_good(App *app, TradeSpot spot)
{
    int best = -1, bestV = 0;
    for (int g = 0; g < GOOD_COUNT; g++) {
        int c = spot == SPOT_THEIR_OFFER ? app->market.basket.buy[g] : app->market.basket.sell[g];
        if (c <= 0) continue;
        int v = c * (GOODS[g].value > 0 ? GOODS[g].value : 1);
        if (v > bestV) { bestV = v; best = g; }
    }
    return best;
}

static void draw_scale(App *app, Npc *n, const Preview *pv)
{
    Clay_ElementData el = Clay_GetElementData(CLAY_ID("Scale"));
    if (!el.found) return;
    float s = app->uiScale, dt = fminf(GetFrameTime(), 0.05f);
    Rectangle r = { el.boundingBox.x * s, el.boundingBox.y * s, el.boundingBox.width * s, el.boundingBox.height * s };
    float their = pv->on ? pv->their : g_scale.their, yours = pv->on ? pv->yours : g_scale.yours;
    float total = their + yours;
    float target = total > 0 ? 0.22f * (yours - their) / total : 0;
    /* A damped spring: tips, overshoots, settles. Held goods preview it. */
    float acc = -55.0f * (g_scale.angle - target) - 6.5f * g_scale.vel;
    g_scale.vel += acc * dt;
    g_scale.angle += g_scale.vel * dt;
    if (g_scale.angle > 0.3f) { g_scale.angle = 0.3f; g_scale.vel *= -0.3f; }   /* the beam hits its stops */
    if (g_scale.angle < -0.3f) { g_scale.angle = -0.3f; g_scale.vel *= -0.3f; }
    float k = 1 - expf(-dt * 10);
    g_scale.shownTheir += (their - g_scale.shownTheir) * k;
    g_scale.shownYours += (yours - g_scale.shownYours) * k;

    Color brass = { 214, 178, 106, 255 }, dark = { 120, 98, 60, 255 };
    Vector2 pivot = { r.x + r.width / 2, r.y + 40 * s };
    float L = fminf(r.width * 0.30f, 140 * s);
    float ca = cosf(g_scale.angle), sa = sinf(g_scale.angle);
    Vector2 left = { pivot.x - L * ca, pivot.y - L * sa }, right = { pivot.x + L * ca, pivot.y + L * sa };
    float footY = r.y + r.height - 26 * s;
    DrawRectangleRounded((Rectangle){ pivot.x - 3 * s, pivot.y, 6 * s, footY - pivot.y }, 0.5f, 4, dark);   /* post */
    DrawRectangleRounded((Rectangle){ pivot.x - 24 * s, footY, 48 * s, 6 * s }, 0.6f, 4, dark);   /* foot */
    DrawLineEx(left, right, 5 * s, brass);
    DrawCircleV(pivot, 6 * s, brass);
    DrawCircleV(pivot, 2.5f * s, dark);
    TradeSpot spots[2] = { SPOT_THEIR_OFFER, SPOT_YOUR_OFFER };
    Vector2 ends[2] = { left, right };
    float values[2] = { g_scale.shownTheir, g_scale.shownYours };
    for (int i = 0; i < 2; i++) {   /* pans hang straight down from each end */
        Vector2 e = ends[i];
        float hang = 26 * s, pw = 60 * s;
        Vector2 pc = { e.x, e.y + hang };
        DrawLineEx(e, (Vector2){ pc.x - pw / 2 + 4 * s, pc.y }, 1.5f * s, Fade(brass, 0.8f));
        DrawLineEx(e, (Vector2){ pc.x + pw / 2 - 4 * s, pc.y }, 1.5f * s, Fade(brass, 0.8f));
        int g = pan_good(app, spots[i]);
        if (g >= 0) {   /* the side's top good sits in the pan */
            const UiImage *img = icon_image(g);
            float isz = 28 * s;
            if (img && img->tex.id)
                DrawTexturePro(img->tex, img->src, (Rectangle){ pc.x - isz / 2, pc.y - isz + 4 * s, isz, isz }, (Vector2){ 0 }, 0, WHITE);
        }
        DrawEllipse((int)pc.x, (int)(pc.y + 3 * s), pw / 2, 7 * s, brass);
        DrawEllipse((int)pc.x, (int)(pc.y + 1 * s), pw / 2 - 3 * s, 4 * s, dark);
        const char *txt = TextFormat("%d d", (int)roundf(values[i]));
        float fs = 16 * s;
        Vector2 ts = MeasureTextEx(ui_fonts[FONT_BOLD], txt, fs, 0);
        float tx = i == 0 ? fmaxf(r.x, pc.x - pw / 2 - ts.x - 10 * s) : fminf(r.x + r.width - ts.x, pc.x + pw / 2 + 10 * s);
        DrawTextEx(ui_fonts[FONT_BOLD], txt, (Vector2){ tx, pc.y - ts.y / 2 }, fs, 0, i == 0 ? NORD13 : GOOD_BADGE);
        const char *who = i == 0 ? "theirs" : "yours";
        Vector2 ws = MeasureTextEx(ui_fonts[FONT_REGULAR], who, 12 * s, 0);
        DrawTextEx(ui_fonts[FONT_REGULAR], who, (Vector2){ i == 0 ? tx + ts.x - ws.x : tx, pc.y + ts.y / 2 }, 12 * s, 0, Fade(NORD4, 0.6f));
    }
    float gap = yours - their;   /* the verdict, under the foot */
    const char *v; Color vc;
    if (total <= 0) { v = "Empty scale"; vc = Fade(NORD4, 0.5f); }
    else if (fabsf(gap) <= fmaxf(1.0f, total * 0.02f)) { v = "Balanced"; vc = GOOD_BADGE; }
    else if (gap > 0) { v = TextFormat("%d d your way", (int)roundf(gap)); vc = NORD4; }
    else { v = TextFormat("%d d their way", (int)roundf(-gap)); vc = NORD4; }
    Vector2 vs = MeasureTextEx(ui_fonts[FONT_MEDIUM], v, 14 * s, 0);
    DrawTextEx(ui_fonts[FONT_MEDIUM], v, (Vector2){ pivot.x - vs.x / 2, r.y + r.height - 18 * s }, 14 * s, 0, vc);
}

/* The price tag that rides with held goods over an offer: what they add,
 * and how the price slides across the lot. */
static void draw_price_tag(App *app, const Preview *pv, Rectangle tileR)
{
    if (!pv->on || pv->delta == 0) return;
    float s = app->uiScale;
    char a[32], b[48];
    snprintf(a, sizeof a, "%+d d", pv->delta);
    bool slide = pv->amount > 1 && pv->first != pv->last;
    if (slide) snprintf(b, sizeof b, "%d to %d d each", pv->first, pv->last);
    float fs = 17 * s, fs2 = 13 * s;
    Vector2 as = MeasureTextEx(ui_fonts[FONT_BOLD], a, fs, 0);
    Vector2 bs = slide ? MeasureTextEx(ui_fonts[FONT_REGULAR], b, fs2, 0) : (Vector2){ 0 };
    float w = fmaxf(as.x, bs.x) + 18 * s, h = as.y + (slide ? bs.y + 2 * s : 0) + 10 * s;
    Rectangle box = { tileR.x + tileR.width * 0.7f, tileR.y - h * 0.6f, w, h };
    Color c = pv->toYours ? GOOD_BADGE : NORD13;
    DrawRectangleRounded((Rectangle){ box.x + 2 * s, box.y + 3 * s, box.width, box.height }, 0.35f, 6, Fade(BLACK, 0.35f));
    DrawRectangleRounded(box, 0.35f, 6, NORD1);
    DrawRectangleRoundedLinesEx(box, 0.35f, 6, 1.5f * s, c);
    DrawTextEx(ui_fonts[FONT_BOLD], a, (Vector2){ box.x + 9 * s, box.y + 5 * s }, fs, 0, c);
    if (slide) DrawTextEx(ui_fonts[FONT_REGULAR], b, (Vector2){ box.x + 9 * s, box.y + 7 * s + as.y }, fs2, 0, Fade(NORD4, 0.8f));
}

/* The dragged tile follows the mouse with a little weight: it trails behind,
 * tilts with its swing, is held up with a shadow beneath. Drawn with raylib
 * after Clay so it floats over everything. */
void ui_market_overlay(App *app)
{
    if (!app->market.open || app->market.npc < 0) { g_land.active = false; return; }
    Npc *n = &app->world.npcs[app->market.npc];
    Preview pv = drag_preview(app, n);
    draw_scale(app, n, &pv);
    {   /* a deal heats the market: a rising note by the meter */
        float t = (float)(GetTime() - g_bustleFx.at), s = app->uiScale;
        Clay_ElementData el = Clay_GetElementData(CLAY_ID("Bustle"));
        if (t < 1.4f && el.found) {
            const char *txt = g_bustleFx.streak >= 2 ? TextFormat("Streak x%d!  Market heating up", g_bustleFx.streak) : "Market heating up";
            float a = t < 1.0f ? 1 : 1 - (t - 1.0f) / 0.4f, fs = 16 * s;
            Vector2 ts = MeasureTextEx(ui_fonts[FONT_BOLD], txt, fs, 0);
            Vector2 at = { el.boundingBox.x * s - ts.x - 14 * s, (el.boundingBox.y + el.boundingBox.height / 2) * s - ts.y / 2 + (6 - 10 * t) * s };   /* beside the meter, rising */
            DrawTextEx(ui_fonts[FONT_BOLD], txt, (Vector2){ at.x + 1 * s, at.y + 2 * s }, fs, 0, Fade(BLACK, 0.5f * a));
            DrawTextEx(ui_fonts[FONT_BOLD], txt, at, fs, 0, Fade(g_bustleFx.streak >= 2 ? NORD12 : NORD13, a));
        }
    }
    draw_landing(app);
    coins_draw(app->uiScale);
    if (!g_drag.active) return;
    float s = app->uiScale, dt = fminf(GetFrameTime(), 0.05f);
    Vector2 mp = GetMousePosition();
    int cells = icon_tile_cells(IG(g_drag.good));
    float size = (TILE_CELL * cells + TILE_GAP * (cells - 1)) * s;
    if (g_drag.origin.width <= 0) g_drag.origin = (Rectangle){ mp.x - size / 2, mp.y - size / 2, size, size };
    Vector2 grab = g_drag.grab.x < 0 ? (Vector2){ size / 2, size / 2 } : g_drag.grab;
    Vector2 want = { mp.x - grab.x, mp.y - grab.y };
    if (g_drag.pos.x < 0) g_drag.pos = want;
    Vector2 prev = g_drag.pos;
    float follow = 1 - expf(-dt * 22);   /* trails by a few frames */
    g_drag.pos.x += (want.x - g_drag.pos.x) * follow;
    g_drag.pos.y += (want.y - g_drag.pos.y) * follow;
    float vx = dt > 0 ? (g_drag.pos.x - prev.x) / dt / s : 0;
    float wantTilt = fmaxf(-14, fminf(14, vx * 0.02f));
    g_drag.tilt += (wantTilt - g_drag.tilt) * (1 - expf(-dt * 14));
    g_drag.lift += (1 - g_drag.lift) * (1 - expf(-dt * 18));
    int amount = move_amount(app, n, g_drag.good, g_drag.from);
    int have = spot_count(app, n, g_drag.good, g_drag.from);
    if (amount > have) amount = have;
    Color edge = g_drag.refusal ? BAD_BADGE : NORD8;
    /* Over a zone that will take it, it dips toward the slot. */
    float scale = 1.0f + 0.14f * g_drag.lift - (g_drag.target >= 0 && !g_drag.refusal ? 0.05f : 0);
    draw_float_tile(g_drag.good, (Rectangle){ g_drag.pos.x, g_drag.pos.y, size, size }, scale, g_drag.tilt, edge, g_drag.lift, amount, s);
    draw_price_tag(app, &pv, (Rectangle){ g_drag.pos.x, g_drag.pos.y, size, size });
}

/* ------------------------------------------------------------ deal state */

typedef struct Deal {
    DealQuote q;
    bool haggling;
    int price;          /* their current price: > 0 you pay, < 0 they pay */
    bool canPay, npcCanPay, ok;
    const char *problem;
} Deal;

static Deal deal_state(App *app, Npc *n)
{
    Market *m = &app->market;
    Deal d = { 0 };
    /* Haggling is about these goods with this trader; changing the goods
     * resets it, changing the coins (your offer) doesn't. */
    Basket goods = m->basket;
    for (int c = 0; c < GOOD_COUNT; c++) if (good_is_coin(c)) goods.buy[c] = goods.sell[c] = 0;
    uint32_t sig = trade_basket_sig(&goods);
    if (sig != m->basketSig || m->haggleNpc != m->npc) {
        bool wasActive = m->haggle.active;
        memset(&m->haggle, 0, sizeof(m->haggle));
        m->basketSig = sig;
        m->haggleNpc = m->npc;
        if (wasActive) m->npcLine[0] = 0;
    }
    d.haggling = m->haggle.active;
    d.q = trade_quote(&app->world, n, app_market_inventory(app), &m->basket);
    d.price = d.haggling ? m->haggle.counter : d.q.net;
    d.canPay = d.price <= 0 || purse_worth(&app->world, trade_city(n), app_market_inventory(app)) >= d.price;
    d.npcCanPay = d.price >= 0 || purse_worth(&app->world, trade_city(n), &n->stock) >= -d.price;
    d.ok = !d.q.empty && d.q.available && !d.q.refused && d.q.fits && d.canPay && d.npcCanPay;
    if (d.q.hasCoins) {   /* short offers are allowed: that's haggling */
        d.ok = !d.q.empty && d.q.available && !d.q.refused && d.q.fits;
        if (d.q.empty) d.problem = "Add some goods: coins alone aren't a deal.";
        else if (d.q.refused) d.problem = "They refuse goods they dislike.";
        else if (!d.q.available) d.problem = "You can't offer more than you have.";
        else if (!d.q.fits) d.problem = app->market.from == MARKET_FROM_BASE ? "No room for that in your store." : app->market.from >= 0 ? "Too much for the hold." : d.q.noRoom ? "No room for that in your pack." : world_is_wasteland(&app->world) ? "Too heavy for what you're driving." : "Too heavy. A packhorse would help.";
        return d;
    }
    if (!d.q.empty) {
        if (d.q.refused) d.problem = "They refuse goods they dislike.";
        else if (!d.canPay) d.problem = "You don't have enough coin.";
        else if (!d.npcCanPay) d.problem = "They can't afford that much.";
        else if (!d.q.fits) d.problem = app->market.from == MARKET_FROM_BASE ? "No room for that in your store." : app->market.from >= 0 ? "Too much for the hold." : d.q.noRoom ? "No room for that in your pack." : world_is_wasteland(&app->world) ? "Too heavy for what you're driving." : "Too heavy. A packhorse would help.";
    }
    return d;
}

/* ------------------------------------------------------------ the three columns */

static void their_column(App *app, Npc *n, const Deal *d)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0) }, .childGap = 14, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        offer_box(app, n, "THEIR OFFER", SPOT_THEIR_OFFER, d->q.buyTotal + d->q.coinsOut, "Click or drag their goods here.");
        goods_box(app, n, "TheirGoods", "THEIR GOODS", ui_fmt("purse %s", ui_thousands(purse_worth(&app->world, trade_city(n), &n->stock), " d").chars),
                  SPOT_THEIR_GOODS, NULL, "Sold out.");
    }
}

static void your_column(App *app, Npc *n, const Deal *d)
{
    World *w = &app->world;
    Inventory *inv = app_market_inventory(app);
    bool refused[GOOD_COUNT];
    for (int g = 0; g < GOOD_COUNT; g++) refused[g] = !good_is_coin(g) && !npc_will_buy(w, n, g);

    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0) }, .childGap = 14, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        /* With a ship in port, trade from the caravan or straight from her hold. */
        if (ships_here(app)) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(SIDE_W), CLAY_SIZING_FIT(0) }, .padding = { BOX_PAD, BOX_PAD, 0, 0 }, .childGap = 10,
                               .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                ui_section_title("TRADING FROM");
                ui_spacer();
                ui_control("TradeSource", 0, CTRL_BUTTON, ui_fmt("%s  ›", source_name(app)).chars, &g_nextSource, 200, 34, false);
            }
        }
        offer_box(app, n, "YOUR OFFER", SPOT_YOUR_OFFER, d->q.sellTotal + d->q.coinsIn, "Click or drag your goods or coins here.");

        /* Load after the deal, as a bar. */
        float frac = d->q.capacityAfter > 0 ? d->q.weightAfter / d->q.capacityAfter : 0;
        Color barCol = d->q.fits ? NORD8 : BAD_BADGE;
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(SIDE_W), CLAY_SIZING_FIT(0) }, .padding = { BOX_PAD, BOX_PAD, 0, 0 }, .childGap = 6,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
            box_header(app->market.from == MARKET_FROM_BASE ? "STORE" : app->market.from >= 0 ? "HOLD" : "LOAD", ui_fmt("%.0f / %d after the deal", d->q.weightAfter, d->q.capacityAfter), d->q.fits ? dim(NORD4, 170) : BAD_BADGE);
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(10) } }, .backgroundColor = cc(NORD1),
                   .cornerRadius = CLAY_CORNER_RADIUS(5) }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_PERCENT(fminf(1.0f, frac)), CLAY_SIZING_GROW(0) } }, .backgroundColor = cc(barCol),
                       .cornerRadius = CLAY_CORNER_RADIUS(5) }) {}
            }
        }

        goods_box(app, n, "YourGoods", app->market.from == MARKET_FROM_BASE ? "IN STORE" : app->market.from >= 0 ? "IN THE HOLD" : "YOUR GOODS", ui_fmt("purse %s", ui_thousands(purse_worth(w, trade_city(n), inv), " d").chars),
                  SPOT_YOUR_GOODS, refused, app->market.from == MARKET_FROM_BASE ? "Bare shelves." : app->market.from >= 0 ? "Her hold is empty." : "Your pack is empty.");

        /* Concealed: in your pack, out of the trader's sight, never offered. */
        ZoneLook z = zone_look(SPOT_CONCEALED, NORD1, NORD3, 140);
        CLAY({ .id = zone_id(SPOT_CONCEALED),
               .layout = { .sizing = { CLAY_SIZING_FIXED(SIDE_W), CLAY_SIZING_FIT(TILE_CELL + 2 * BOX_PAD + 30) },
                           .padding = CLAY_PADDING_ALL(BOX_PAD), .childGap = 8, .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = z.bg, .cornerRadius = CLAY_CORNER_RADIUS(10),
               .border = { .color = z.edge, .width = CLAY_BORDER_OUTSIDE(z.width) } }) {
            box_header("CONCEALED", CLAY_STRING("out of sight"), dim(NORD4, 130));
            if (!spot_empty(app, n, SPOT_CONCEALED)) tile_grid(app, n, SPOT_CONCEALED, NULL);
            else hint("Drag goods here to keep them out of the trader's sight.");
        }
    }
}

/* The placeholder bust until the portrait art exists: head and shoulders in
 * flat shapes over a backdrop in the realm's colour. */
static void portrait(App *app, Npc *n)
{
    const Realm *realm = &app->world.realms[n->realm];
    int npcIndex = (int)(n - app->world.npcs);
    double since = GetTime() - g_react.at;
    bool reacting = g_react.npc == npcIndex && since < REACT_SECONDS;
    Expression e = reacting ? g_react.e : expression_for_mood(n->mood);
    /* The picture keeps its shape and fills the slot (last frame's size). */
    Clay_ElementData slot = Clay_GetElementData(CLAY_ID("Portrait"));
    float h = slot.found ? slot.boundingBox.height : 300, w = slot.found ? slot.boundingBox.width : 280;
    /* Your own art first: assets/portraits/<name>.png for one trader, else
     * <profession>.png (lowercase, spaces as _), drawn whole, standing on the bottom. */
    {
        static UiImage art[1024];
        static signed char tried[1024];   /* 0 not yet, 1 found, -1 none */
        int slotI = npcIndex % 1024;
        if (!tried[slotI]) {
            char file[128], base[64];
            snprintf(base, sizeof base, "%s", n->name);
            for (char *c = base; *c; c++) *c = (*c >= 'A' && *c <= 'Z') ? (char)(*c + 32) : (*c == ' ' ? '_' : *c);
            snprintf(file, sizeof file, "portraits/%s.png", base);
            Texture2D t = ui_load_texture(file);
            if (!t.id) {
                snprintf(base, sizeof base, "%s", npc_trade_name(n));
                for (char *c = base; *c; c++) *c = (*c >= 'A' && *c <= 'Z') ? (char)(*c + 32) : (*c == ' ' ? '_' : *c);
                snprintf(file, sizeof file, "portraits/%s.png", base);
                t = ui_load_texture(file);
            }
            tried[slotI] = t.id ? 1 : -1;
            if (t.id) art[slotI] = ui_image(t);
        }
        if (tried[slotI] > 0) {
            const UiImage *img = &art[slotI];
            float k = fminf(w / img->src.width, h / img->src.height);
            CLAY({ .id = CLAY_ID("Portrait"),
                   .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(240, fmaxf(240, w * 1.1f)) },
                               .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_BOTTOM } },
                   .backgroundColor = cca(realm->color, 45), .cornerRadius = CLAY_CORNER_RADIUS(12),
                   .border = { .color = cca(realm->color, 120), .width = CLAY_BORDER_OUTSIDE(1) },
                   .clip = { .horizontal = true, .vertical = true } }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(img->src.width * k), CLAY_SIZING_FIXED(img->src.height * k) } },
                       .image = { .imageData = (void *)img } }) {}
            }
            return;
        }
    }
    if (app->settings.traders3d || world_is_wasteland(&app->world)) {   /* the 3D trader, rendered to fit the slot exactly */
        static UiImage img3d;
        int pw = (int)(w * app->uiScale), ph = (int)(h * app->uiScale);
        img3d.tex = figure3d_portrait(&app->world, npcIndex, pw, ph, e, reacting ? (float)since : -1.0f, (float)GetTime());
        img3d.src = (Rectangle){ 0, 0, (float)img3d.tex.width, -(float)img3d.tex.height };   /* render textures are upside down */
        CLAY({ .id = CLAY_ID("Portrait"),
               .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(240, fmaxf(240, w * 1.1f)) } },
               .backgroundColor = cca(realm->color, 45), .cornerRadius = CLAY_CORNER_RADIUS(12),
               .border = { .color = cca(realm->color, 120), .width = CLAY_BORDER_OUTSIDE(1) },
               .clip = { .horizontal = true, .vertical = true } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(pw / app->uiScale), CLAY_SIZING_FIXED(ph / app->uiScale) } },
                   .image = { .imageData = &img3d } }) {}
        }
        return;
    }
    const UiImage *img = portrait_frame(&app->world, npcIndex, e, reacting ? (float)since : -1.0f);
    /* Whole-number scaling keeps the pixel art's pixels square. */
    float px = fminf(h / PORTRAIT_H, w / PORTRAIT_W) * app->uiScale;   /* screen pixels per art pixel */
    float whole = floorf(px * 1.1f);   /* up to 10% over: the slot clips the edge */
    float scale = (whole >= 1 && whole >= px * 0.85f ? whole : px) / app->uiScale;   /* else fill the slot */
    float ih = PORTRAIT_H * scale, iw = PORTRAIT_W * scale;
    CLAY({ .id = CLAY_ID("Portrait"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(240, fmaxf(240, w * 1.1f)) },
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_BOTTOM } },
           .backgroundColor = cca(realm->color, 45), .cornerRadius = CLAY_CORNER_RADIUS(12),
           .border = { .color = cca(realm->color, 120), .width = CLAY_BORDER_OUTSIDE(1) },
           .clip = { .horizontal = true, .vertical = true } }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(iw), CLAY_SIZING_FIXED(ih) } }, .image = { .imageData = (void *)img } }) {}
    }
}

static void middle_column(App *app, Npc *n, Deal *d)
{
    World *w = &app->world;
    Market *m = &app->market;
    static bool doDeal, doClear, doBalance, talk[TALK_COUNT], quick[5];
    for (int t = 0; t < TALK_COUNT; t++) {
        if (!talk[t]) continue;
        talk[t] = false;
        char line[sizeof m->npcLine];
        dialogue_say(w, n, app_market_inventory(app), m->city, app->player.day, (TalkTopic)t, line, sizeof line);
        if (t == TALK_GOODBYE) {   /* they go, and the next in line steps up */
            app_market_next(app);
            drag_reset();
            if (m->npc >= 0 && supply_bustle(w, m->city) >= 0.4f) {   /* a busy day puts them in good spirits */
                Npc *next = &w->npcs[m->npc];
                react(next, m->npc, EXPR_PLEASED, MOOD_DEAL);
                snprintf(m->npcLine, sizeof m->npcLine, "\"Busy day! I hear you've been trading all morning. What have you got?\"");
                m->npcLineAt = GetTime();
            }
            if (m->npc >= 0) snprintf(m->status, sizeof m->status, "%s: %.200s  Next up: %s.", n->name, line, w->npcs[m->npc].name);
            else snprintf(m->status, sizeof m->status, "%s: %.240s", n->name, line);
            return;
        }
        snprintf(m->npcLine, sizeof m->npcLine, "%s", line);
    }
    if (doClear) { doClear = false; memset(&m->basket, 0, sizeof(m->basket)); m->status[0] = 0; m->npcLine[0] = 0; }
    if (doBalance) {
        doBalance = false;
        if (!trade_balance_to(w, n, app_market_inventory(app), &m->basket, d->price))
            snprintf(m->status, sizeof m->status, "The coins on hand can't even this out (yours for paying, theirs for change).");
        *d = deal_state(app, n);
    }
    if (doDeal) {
        doDeal = false;
        if (d->ok) ui_market_offer(app);
        *d = deal_state(app, n);
    }
    /* Quick offers: one click puts the coins down and makes the offer.
     * 0-2: 90/80/70% of their price (asking 10/20/30% more when selling);
     * 3: halfway between your last offer and their counter; 4: their price. */
    for (int k = 0; k < 5; k++) {
        if (!quick[k]) continue;
        quick[k] = false;
        int price = d->price, target = price;
        if (k < 3) {
            float pct = 0.1f * (k + 1);
            target = price >= 0 ? (int)lroundf(price * (1 - pct)) : (int)lroundf(price * (1 + pct));
        } else if (k == 3 && m->haggleLogN >= 2) {
            target = (m->haggleLog[m->haggleLogN - 2] + price) / 2;
            if (target == m->haggleLog[m->haggleLogN - 2]) target += price > target ? 1 : -1;
        }
        if (!trade_balance_to(w, n, app_market_inventory(app), &m->basket, target)) {
            snprintf(m->status, sizeof m->status, "The coins on hand can't make that offer (yours for paying, theirs for change).");
            break;
        }
        *d = deal_state(app, n);
        if (d->ok) ui_market_offer(app);
        *d = deal_state(app, n);
    }

    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 12, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        /* Name banner */
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 16, 16, 10, 10 }, .childGap = 12,
                           .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
               .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10) }) {
            CLAY_TEXT(ui_str(n->name), ui_text(FONT_BOLD, 26, NORD6));
            CLAY_TEXT(ui_str(npc_trade_name(n)), ui_text(FONT_MEDIUM, 18, NORD8));
            ui_spacer();
            /* Standing: the level, and pips toward the next. */
            int rg = npc_regard(n), bonus = npc_rate_bonus(n);
            CLAY({ .layout = { .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM, .childAlignment = { .x = CLAY_ALIGN_X_RIGHT } } }) {
                CLAY_TEXT(ui_fmt("%s%s", regard_name(rg), bonus > 0 ? ui_fmt(" · %d%% better", bonus).chars : ""),
                          ui_text(FONT_MEDIUM, 15, rg >= REGARD_FRIEND ? NORD13 : rg > 0 ? GOOD_BADGE : dim(NORD4, 170)));
                if (rg + 1 < REGARD_COUNT) {
                    int lo = regard_threshold(rg), hi = regard_threshold(rg + 1), at = n->reputation - lo;
                    CLAY({ .layout = { .childGap = 3 } }) {
                        for (int i = 0; i < hi - lo && i < 12; i++)
                            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(8), CLAY_SIZING_FIXED(8) } },
                                   .backgroundColor = i < at ? cc(GOOD_BADGE) : cca(NORD4, 30), .cornerRadius = CLAY_CORNER_RADIUS(4) }) {}
                    }
                }
            }
        }

        portrait(app, n);

        /* Speech box: their last words, or a greeting that says what they like. */
        float said = (float)(GetTime() - m->npcLineAt), flash = m->npcLine[0] && said < 0.6f ? 1.0f - said / 0.6f : 0.0f;
        CLAY({ .id = CLAY_ID("Speech"),
               .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(64) }, .padding = { 18, 18, 12, 12 }, .childGap = 4,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(ColorLerp(NORD1, NORD13, 0.12f * flash)), .cornerRadius = CLAY_CORNER_RADIUS(10),
               .border = { .color = cc(ColorLerp(NORD3, NORD13, flash)), .width = CLAY_BORDER_OUTSIDE(flash > 0 ? 2 : 1) } }) {
            if (m->npcLine[0]) {
                CLAY_TEXT(ui_str(m->npcLine), ui_text_wrap(FONT_MEDIUM, 17, NORD13));
            } else {
                char news[200];
                workshop_news(&n->log, news, sizeof news);
                if (news[0]) CLAY_TEXT(ui_fmt("\"%s\"", news), ui_text_wrap(FONT_MEDIUM, 17, NORD8));
                char likes[96], dislikes[96];
                npc_likes_text(w, n, likes, sizeof likes, dislikes, sizeof dislikes);
                char spoken[128];
                dialogue_list(likes, spoken, sizeof spoken);
                if (likes[0]) CLAY_TEXT(ui_fmt("\"Welcome, friend. I'm always glad of %s.\"", spoken), ui_text_wrap(FONT_MEDIUM, 17, NORD6));
                else CLAY_TEXT(CLAY_STRING("\"Welcome, friend. Have a look.\""), ui_text_wrap(FONT_MEDIUM, 17, NORD6));
                dialogue_list(dislikes, spoken, sizeof spoken);
                if (dislikes[0]) CLAY_TEXT(ui_fmt("No %s, mind.", spoken), ui_text_wrap(FONT_REGULAR, 15, dim(NORD4, 170)));
            }
            if (n->lawful) CLAY_TEXT(CLAY_STRING("Law-abiding: won't touch banned goods."), ui_text_wrap(FONT_REGULAR, 14, NORD9));
        }

        /* Things to say. */
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 8, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
            static const char *TALK[TALK_COUNT] = { [TALK_WHO] = "Who?", [TALK_NEEDS] = "Needs?", [TALK_ADVICE] = "Advice?",
                                                    [TALK_GOODBYE] = "Bye", [TALK_TRADE] = "Trade?" };
            static const int ORDER[5] = { TALK_WHO, TALK_NEEDS, TALK_TRADE, TALK_ADVICE, TALK_GOODBYE };
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 6 } }) {
                for (int k = 0; k < 5; k++) ui_control("Talk", ORDER[k], CTRL_BUTTON, TALK[ORDER[k]], &talk[ORDER[k]], 0, 36, false);
            }
        }

        /* The balance and the deal buttons. */
        g_scale.their = (float)(d->q.buyTotal + d->q.coinsOut);
        g_scale.yours = (float)(d->q.sellTotal + d->q.coinsIn);
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 16, 16, 12, 12 }, .childGap = 10,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10) }) {
            CLAY({ .id = CLAY_ID("Scale"), .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(118) } } }) {}   /* drawn in the overlay */
            if (d->q.hasCoins && !d->q.empty) {
                total_row("Their side", ui_thousands(d->q.buyTotal + d->q.coinsOut, " d"), NORD6, 16);
                total_row("Your side", ui_thousands(d->q.sellTotal + d->q.coinsIn, " d"), NORD6, 16);
                if (d->haggling) {
                    int offer = d->q.coinsIn - d->q.coinsOut;
                    total_row(d->price >= 0 ? "Their price now" : "They'd pay now", ui_thousands(d->price >= 0 ? d->price : -d->price, " d"), NORD8, 16);
                    int shortBy = d->price - offer;
                    if (shortBy > 0) total_row("Still apart by", ui_thousands(shortBy, " d"), NORD13, 20);
                    else total_row("That covers it", CLAY_STRING("Offer!"), GOOD_BADGE, 20);
                } else if (d->q.gap > 0) total_row("You're short", ui_thousands(d->q.gap, " d"), NORD13, 20);
                else if (d->q.gap < 0) total_row("You're paying extra", ui_thousands(-d->q.gap, " d"), NORD13, 20);
                else total_row("An even deal", CLAY_STRING("0 d"), GOOD_BADGE, 20);
                if (d->problem) CLAY_TEXT(ui_str(d->problem), ui_text(FONT_MEDIUM, 15, BAD_BADGE));
            } else if (d->q.empty) {
                if (d->problem) CLAY_TEXT(ui_str(d->problem), ui_text(FONT_MEDIUM, 15, BAD_BADGE));
                else hint("Click or drag goods and coins into the offers. Right-click puts one back; Shift moves five, Ctrl the whole stack.");
            } else {
                if (d->price >= 0)
                    total_row(d->haggling ? "Their price: you pay" : "You pay", ui_thousands(d->price, " d"), d->canPay ? NORD13 : BAD_BADGE, 20);
                else
                    total_row(d->haggling ? "Their price: you get" : "You receive", ui_thousands(-d->price, " d"), d->npcCanPay ? GOOD_BADGE : BAD_BADGE, 20);
                if (d->problem) CLAY_TEXT(ui_str(d->problem), ui_text(FONT_MEDIUM, 15, BAD_BADGE));
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10 } }) {
                ui_control("DealClear", 0, CTRL_BUTTON, "Nevermind", &doClear, 140, 48, d->q.empty && !d->q.hasCoins);
                ui_control("DealBalance", 0, CTRL_BUTTON, "Balance", &doBalance, 120, 48, d->q.empty);
                ui_control("DealGo", 0, CTRL_BUTTON, "Offer", &doDeal, 0, 48, !d->ok);
            }
            bool canHaggle = haggle_willing(n) && n->haggleLockDay != app->player.day;
            if (!d->q.empty && canHaggle) {
                /* One-click haggling. */
                bool selling = d->price < 0;
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 8 } }) {
                    if (!d->haggling) {
                        static const char *BUY[3] = { "Try 90%", "Try 80%", "Try 70%" }, *SELL[3] = { "Ask +10%", "Ask +20%", "Ask +30%" };
                        for (int k = 0; k < 3; k++) ui_control("Quick", k, CTRL_BUTTON, selling ? SELL[k] : BUY[k], &quick[k], 0, 40, false);
                    } else {
                        ui_control("Quick", 3, CTRL_BUTTON, "Meet halfway", &quick[3], 0, 40, m->haggleLogN < 2);
                        ui_control("Quick", 4, CTRL_BUTTON, "Take their price", &quick[4], 0, 40, false);
                    }
                }
            }
            if (!d->q.empty && d->haggling) {
                /* Patience as pips, and the offers so far. */
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 5, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                    CLAY_TEXT(CLAY_STRING("Patience"), ui_text(FONT_MEDIUM, 14, dim(NORD4, 170)));
                    int maxP = m->patienceMax > m->haggle.patience ? m->patienceMax : m->haggle.patience;
                    for (int i = 0; i < maxP && i < 12; i++) {
                        bool left = i < m->haggle.patience;
                        Color c = m->haggle.patience <= 1 ? BAD_BADGE : NORD13;
                        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(12), CLAY_SIZING_FIXED(12) } },
                               .backgroundColor = left ? cc(c) : cca(c, 25), .cornerRadius = CLAY_CORNER_RADIUS(6),
                               .border = { .color = cca(c, 160), .width = CLAY_BORDER_OUTSIDE(1) } }) {}
                    }
                    ui_spacer();
                    for (int i = 0; i < m->haggleLogN; i++) {
                        bool mine = i % 2 == 0;
                        int v = m->haggleLog[i];
                        CLAY({ .layout = { .padding = { 6, 6, 2, 2 } }, .backgroundColor = cca(mine ? NORD8 : NORD13, 40), .cornerRadius = CLAY_CORNER_RADIUS(5) }) {
                            CLAY_TEXT(ui_fmt("%s%d", mine ? "" : "› ", v < 0 ? -v : v), ui_text(FONT_BOLD, 13, mine ? NORD8 : NORD13));
                        }
                    }
                }
            } else if (!d->q.empty && !d->q.hasCoins)
                hint(canHaggle ? (d->price < 0 ? "Offer takes their price, or ask more above. Each try costs a little patience."
                                               : "Offer pays their price, or try a lower one above. Each try costs a little patience.")
                               : "Offer pays their price. This trader keeps fixed prices today.");
        }
    }
}

/* ------------------------------------------------------------ trader stalls */

/* One trader in today's line: done (seen already), at your stall now, or waiting. */
/* One still per trader in view, upside down like any render texture. */
const UiImage *trader_thumb3d(const App *app, int npcIndex)
{
    static UiImage thumbs3d[64];
    UiImage *t = &thumbs3d[npcIndex % 64];
    t->tex = figure3d_thumb(&app->world, npcIndex, (int)(PORTRAIT_THUMB * app->uiScale + 0.5f));
    t->src = (Rectangle){ 0, 0, (float)t->tex.width, -(float)t->tex.height };
    return t;
}

static void stall(App *app, int npcIndex, bool done)
{
    World *w = &app->world;
    Npc *n = &w->npcs[npcIndex];
    Clay_ElementId id = Clay_GetElementIdWithIndex(CLAY_STRING("Stall"), (uint32_t)npcIndex);
    bool selected = app->market.npc == npcIndex;
    const Realm *realm = &w->realms[n->realm];
    CLAY({ .id = id,
           .layout = { .sizing = { CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(64) }, .padding = { 10, 16, 0, 0 }, .childGap = 10,
                       .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = cc(selected ? NORD2 : dim(NORD1, done ? 60 : 120)), .cornerRadius = CLAY_CORNER_RADIUS(10),
           .border = { .color = cca(NORD8, selected ? 255 : 0), .width = CLAY_BORDER_OUTSIDE(selected ? 2 : 0) } }) {
        const UiImage *thumb = portrait_thumb(w, npcIndex);
        if (app->settings.traders3d || world_is_wasteland(w)) thumb = trader_thumb3d(app, npcIndex);
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(PORTRAIT_THUMB), CLAY_SIZING_FIXED(PORTRAIT_THUMB) } },
               .image = { .imageData = (void *)thumb }, .backgroundColor = { 255, 255, 255, done ? 90 : 255 },
               .border = { .color = cca(realm->color, done ? 80 : 200), .width = CLAY_BORDER_OUTSIDE(1) } }) {}
        CLAY({ .layout = { .childGap = 1, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
            CLAY_TEXT(ui_str(n->name), ui_text(FONT_BOLD, 17, done ? dim(NORD4, 120) : NORD6));
            if (done) CLAY_TEXT(CLAY_STRING("seen today"), ui_text(FONT_REGULAR, 13, dim(NORD4, 110)));
            else if (selected) CLAY_TEXT(ui_fmt("%s · at your stall", npc_trade_name(n)), ui_text(FONT_REGULAR, 13, NORD13));
            else if (n->traveller) CLAY_TEXT(ui_fmt("%s · travelling", npc_trade_name(n)), ui_text(FONT_REGULAR, 13, NORD15));
            else CLAY_TEXT(ui_str(npc_trade_name(n)), ui_text(FONT_REGULAR, 13, NORD8));
        }
    }
}

static void stall_row(App *app)
{
    World *w = &app->world;
    const City *city = &w->cities[app->market.city];
    CLAY({ .id = CLAY_ID("Stalls"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
           .clip = { .horizontal = true, .childOffset = Clay_GetScrollOffset() } }) {
        int away = 0;
        for (int i = 0; i < city->npcCount; i++) away += !npc_present(w, &w->npcs[city->firstNpc + i], app->player.day);
        /* Today's line, in the order they come; those seen already stay, greyed. */
        for (int q = 0; q < app->queueN; q++) {
            if (q > 0) CLAY_TEXT(CLAY_STRING("›"), ui_text(FONT_BOLD, 20, dim(NORD4, 90)));
            stall(app, app->queue[q], q < app->queuePos);
        }
        if (away) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIT(0, 260), CLAY_SIZING_FIT(0) }, .padding = { 8, 0, 0, 0 } } }) {
                CLAY_TEXT(ui_fmt("%d trader%s away. Everyone comes on market day (%s).", away, away == 1 ? " is" : "s are",
                                 weekday_name(city->marketDay)), ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 150)));
            }
        }
    }
}

/* ------------------------------------------------------------ tooltip */

static void tooltip(App *app)
{
    if (!g_hover.active || app->market.npc < 0) return;
    World *w = &app->world;
    Npc *n = &w->npcs[app->market.npc];
    int g = IG(g_hover.good), tier = IT(g_hover.good);
    bool theirs = g_hover.spot == SPOT_THEIR_OFFER || g_hover.spot == SPOT_THEIR_GOODS;
    float s = app->uiScale;
    Vector2 mp = GetMousePosition();
    float x = mp.x / s + 18, y = mp.y / s + 18;
    float sw = GetScreenWidth() / s, sh = GetScreenHeight() / s;
    if (x + 300 > sw) x = mp.x / s - 318;
    if (y + 170 > sh) y = mp.y / s - 188;
    bool buys = theirs || npc_will_buy(w, n, g);

    CLAY({ .id = CLAY_ID("TileTip"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .offset = { x, y }, .zIndex = 40,
                         .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH },
           .layout = { .sizing = { CLAY_SIZING_FIT(220, 300), CLAY_SIZING_FIT(0) }, .padding = { 14, 14, 10, 12 }, .childGap = 5,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(8),
           .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
        CLAY_TEXT(ui_str(GOODS[g].name), ui_text(FONT_BOLD, 17, tier > 0 ? tier_color(tier) : NORD6));
        if (good_has_tiers(g)) {
            char tl[64];
            if (tier > 0) snprintf(tl, sizeof tl, "%s · worth %gx", tier_name(tier), tier_mult(tier));
            else snprintf(tl, sizeof tl, "%s", tier_name(tier));
            CLAY_TEXT(ui_fmt("%s", tl), ui_text(FONT_MEDIUM, 14, tier > 0 ? tier_color(tier) : dim(NORD4, 170)));
        }
        CLAY({ .layout = { .childGap = 8, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            if (good_is_coin(g)) CLAY_TEXT(ui_fmt("Worth %d d each here", coin_worth(w, trade_city(n), g)), ui_text(FONT_MEDIUM, 15, NORD13));
            else if (!buys) CLAY_TEXT(CLAY_STRING("They won't buy this"), ui_text(FONT_MEDIUM, 15, BAD_BADGE));
            else CLAY_TEXT(ui_fmt("%s %s each", theirs ? "They sell at" : "They pay",
                                  ui_thousands(tier_price(theirs ? npc_sell_price(w, n, g) : npc_buy_price(w, n, g), tier), " d").chars),
                           ui_text(FONT_MEDIUM, 15, NORD13));
            if (!good_is_coin(g)) bias_badge(npc_bias(w, n, g), theirs);
        }
        if (!good_is_coin(g))
            CLAY_TEXT(ui_fmt("Base %d d · weight %g", GOODS[g].value, GOODS[g].weight), ui_text(FONT_REGULAR, 14, dim(NORD4, 170)));
        else if (g != GOOD_PENNY) {   /* where it was minted, and what that does to it here */
            int origin = world_good_origin(w, g);
            if (origin >= 0) CLAY_TEXT(ui_fmt("Face %d d · minted in %s", GOODS[g].value, w->realms[origin].name), ui_text(FONT_REGULAR, 14, dim(NORD4, 170)));
            else CLAY_TEXT(ui_fmt("Face %d d", GOODS[g].value), ui_text(FONT_REGULAR, 14, dim(NORD4, 170)));
            int city = trade_city(n);
            if (origin >= 0 && city >= 0 && w->cities[city].realm != origin)
                CLAY_TEXT(ui_fmt("Foreign coin here: -%d%% at the changer's", COIN_FOREIGN_PCT), ui_text(FONT_MEDIUM, 14, NORD12));
            int lp = (int)roundf((supply_level(w, city, g) - 1.0f) * 100.0f);
            if (lp <= -2) CLAY_TEXT(ui_fmt("Plenty in town lately: %d%%", lp), ui_text(FONT_MEDIUM, 14, NORD14));
            else if (lp >= 2) CLAY_TEXT(ui_fmt("Scarce in town lately: %+d%%", lp), ui_text(FONT_MEDIUM, 14, NORD12));
        }
        if (GOODS[g].carry) CLAY_TEXT(ui_fmt("Carries %d more · eats %d d a day", GOODS[g].carry, GOODS[g].upkeep), ui_text(FONT_REGULAR, 14, NORD8));
        if (!n->traveller) {   /* the year's trade and the Kontor's terms */
            const SeasonDef *sd = world_season(w, n->city, g);
            int pct = world_season_pct(w, n->city, g, n->stockDay >= 0 ? n->stockDay : app->player.day);
            float lvl = supply_level(w, n->city, g);
            int lp = (int)roundf((lvl - 1.0f) * 100.0f);
            char why[160];
            town_price_reason(w, n->city, g, why, sizeof why);
            if (lp <= -3 || lp >= 3) {
                CLAY_TEXT(ui_fmt("%s here: %s, %+d%%", w->cities[n->city].name, lp < 0 ? "cheap" : "dear", lp), ui_text(FONT_MEDIUM, 14, lp < 0 ? NORD14 : NORD12));
                if (!good_is_coin(g) && why[0]) CLAY_TEXT(ui_fmt("%s", why), ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 190)));
            }
            if (sd && pct) CLAY_TEXT(ui_fmt("%s here: %+d%%", pct < 0 ? "In season" : "Out of season", pct), ui_text(FONT_MEDIUM, 14, pct < 0 ? NORD14 : NORD12));
            if (!good_is_coin(g) && npc_kontor_bonus(w, n)) CLAY_TEXT(ui_fmt("Kontor terms: %d%% better", npc_kontor_bonus(w, n)), ui_text(FONT_MEDIUM, 14, NORD8));
        }
        {   /* customs on the way out of this realm */
            int duty = law_export_duty(w, g_marketRealm, g);
            if (duty == LAW_EXPORT_BANNED) CLAY_TEXT(ui_fmt("May not leave the %s", w->realms[g_marketRealm].name), ui_text(FONT_MEDIUM, 14, NORD11));
            else if (duty > 0) CLAY_TEXT(ui_fmt("Export duty leaving the %s: %d%%", w->realms[g_marketRealm].name, duty), ui_text(FONT_MEDIUM, 14, NORD12));
        }
        if (law_is_contraband(&app->world, g_marketRealm, g)) {
            CLAY({ .layout = { .padding = { 6, 6, 1, 1 } }, .backgroundColor = cca(BAD_BADGE, 70), .cornerRadius = CLAY_CORNER_RADIUS(4) }) {
                CLAY_TEXT(CLAY_STRING("BANNED HERE"), ui_text(FONT_BOLD, 12, NORD6));
            }
        }
    }
}

/* ------------------------------------------------------------ screen */

static void trade_area(App *app)
{
    World *w = &app->world;
    if (app->market.npc < 0) {   /* everyone's been: the day's trading is done */
        static bool doRest, doLeave;
        int cost = fleet_upkeep(&app->player);
        const City *city = &w->cities[app->market.city];
        int toMarket = city_days_to_market(w, app->market.city, app->player.day + 1);
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) },
                           .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(520), CLAY_SIZING_FIT(0) }, .padding = CLAY_PADDING_ALL(28), .childGap = 14,
                               .layoutDirection = CLAY_TOP_TO_BOTTOM, .childAlignment = { .x = CLAY_ALIGN_X_CENTER } },
                   .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(14) }) {
                CLAY_TEXT(app->queueN ? CLAY_STRING("That's everyone for today.") : CLAY_STRING("No one is trading today."),
                          ui_text(FONT_BOLD, 24, NORD6));
                CLAY_TEXT(ui_fmt(toMarket == 0 ? "Tomorrow is market day in %s: every trader will be here." :
                                 "New faces may come tomorrow. Market day in %s is %s.", city->name, weekday_name(city->marketDay)),
                          ui_text_wrap(FONT_REGULAR, 16, dim(NORD4, 200)));
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 12 } }) {
                    ui_control("MarketRest", 0, CTRL_BUTTON, ui_fmt("Stay the night (%d d)", cost).chars, &doRest, 0, 44,
                               inv_purse(&app->player.inv) < cost);
                    ui_control("MarketLeave", 0, CTRL_BUTTON, "Leave market", &doLeave, 0, 44, false);
                }
            }
        }
        if (doRest) {   /* a night's sleep, then tomorrow's line */
            doRest = false;
            int c = app->market.city;
            app_close_market(app);
            app_rest_day(app);
            app_open_market(app, c);
        }
        if (doLeave) { doLeave = false; app_close_market(app); }
        return;
    }
    Npc *n = &w->npcs[app->market.npc];
    Deal d = deal_state(app, n);
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 18 } }) {
        their_column(app, n, &d);
        middle_column(app, n, &d);
        your_column(app, n, &d);
    }
}

bool ui_market_blocks_pointer(App *app) { return app->market.open; }

void ui_market_layout(App *app)
{
    if (g_nextSource) { g_nextSource = false; next_source(app); }
    World *w = &app->world;
    const City *city = &w->cities[app->market.city];
    const Realm *realm = &w->realms[city->realm];
    g_marketRealm = city->realm;
    g_hover.active = false;
    float s = app->uiScale;
    float sw = GetScreenWidth() / s, sh = GetScreenHeight() / s;
    g_gridCols = sw < 1500 ? 4 : 5;
    static bool doClose;
    if (app->market.npc >= 0) drag_update(app, &w->npcs[app->market.npc]);
    else drag_reset();
    if (doClose || (IsKeyPressed(KEY_ESCAPE) && !g_escUsed)) {
        doClose = false;
        drag_reset();
        app_close_market(app);
        return;
    }

    CLAY({ .id = CLAY_ID("MarketShade"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20 },
           .layout = { .sizing = { CLAY_SIZING_FIXED(sw), CLAY_SIZING_FIXED(sh) },
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = cc(THEME_SPACE) }) {
        /* The market fills the window: you're in the town now, not over the map. */
        float mw = fminf(1880, sw), mh = sh;
        CLAY({ .id = CLAY_ID("Market"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(mw), CLAY_SIZING_FIXED(mh) },
                           .padding = { 24, 24, 18, 18 }, .childGap = 16, .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD0) }) {
            /* Header */
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 16, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY({ .layout = { .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    ui_section_title("MARKET");
                    CLAY_TEXT(ui_str(city->name), ui_text(FONT_BOLD, 32, NORD6));
                }
                CLAY({ .layout = { .padding = { 12, 12, 6, 6 }, .childGap = 8, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                       .backgroundColor = cca(realm->color, 40), .cornerRadius = CLAY_CORNER_RADIUS(8) }) {
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10) } },
                           .backgroundColor = cc(realm->color), .cornerRadius = CLAY_CORNER_RADIUS(5) }) {}
                    CLAY_TEXT(ui_str(realm->name), ui_text(FONT_MEDIUM, 16, realm->color));
                }
                ui_spacer();
                int toMarket = city_days_to_market(w, app->market.city, app->player.day);
                if (toMarket == 0) {
                    CLAY({ .layout = { .padding = { 10, 10, 4, 4 } }, .backgroundColor = cca(NORD13, 45), .cornerRadius = CLAY_CORNER_RADIUS(6) }) {
                        CLAY_TEXT(CLAY_STRING("Market day"), ui_text(FONT_BOLD, 15, NORD13));
                    }
                }
                /* Kontor terms and goods in season here, as badges. */
                if (city->kontor && w->def && w->def->kontorPct) {
                    CLAY({ .layout = { .padding = { 10, 10, 4, 4 } }, .backgroundColor = cca(NORD8, 40), .cornerRadius = CLAY_CORNER_RADIUS(6) }) {
                        CLAY_TEXT(ui_fmt("Kontor: %d%% better terms", w->def->kontorPct), ui_text(FONT_BOLD, 15, NORD8));
                    }
                }
                {   /* what the town's works make */
                    char made[96] = "";
                    for (int wi = 0; w->def && wi < w->def->workCount; wi++) {
                        const WorkDef *wk = &w->def->works[wi];
                        if (work_city(w, wk) != app->market.city || strstr(made, GOODS[wk->good].name)) continue;
                        size_t len = strlen(made);
                        snprintf(made + len, sizeof made - len, "%s%s", len ? ", " : "", GOODS[wk->good].name);
                    }
                    if (made[0]) {
                        CLAY({ .layout = { .padding = { 10, 10, 4, 4 } }, .backgroundColor = cca(NORD14, 40), .cornerRadius = CLAY_CORNER_RADIUS(6) }) {
                            CLAY_TEXT(ui_fmt("Made here: %s", made), ui_text(FONT_BOLD, 15, NORD14));
                        }
                    }
                }
                int doy = world_day_of_year(w, app->player.day);
                for (int si = 0; doy && w->def && si < w->def->seasonCount; si++) {
                    const SeasonDef *sd = &w->def->seasons[si];
                    if (strcmp(sd->city, city->name) || !world_in_season(sd, doy)) continue;
                    CLAY({ .layout = { .padding = { 10, 10, 4, 4 } }, .backgroundColor = cca(NORD14, 40), .cornerRadius = CLAY_CORNER_RADIUS(6) }) {
                        CLAY_TEXT(ui_fmt("%s in season", GOODS[sd->good].name), ui_text(FONT_BOLD, 15, NORD14));
                    }
                }
                {   /* the market's momentum today */
                    float b = supply_bustle(w, app->market.city);
                    Color bc = b >= 0.7f ? NORD12 : b >= 0.4f ? NORD13 : b >= 0.15f ? NORD14 : dim(NORD4, 150);
                    CLAY({ .id = CLAY_ID("Bustle"), .layout = { .padding = { 12, 12, 6, 6 }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                           .backgroundColor = cca(NORD1, 255), .cornerRadius = CLAY_CORNER_RADIUS(8) }) {
                        CLAY_TEXT(ui_str(supply_bustle_name(b)), ui_text(FONT_BOLD, 15, bc));
                        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(90), CLAY_SIZING_FIXED(8) } }, .backgroundColor = cca(NORD4, 30),
                               .cornerRadius = CLAY_CORNER_RADIUS(4) }) {
                            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(90 * b), CLAY_SIZING_GROW(0) } }, .backgroundColor = cc(bc),
                                   .cornerRadius = CLAY_CORNER_RADIUS(4) }) {}
                        }
                        if (b > 0.02f) CLAY_TEXT(ui_fmt("they pay +%d%%", (int)roundf(b * BUSTLE_BID_PCT)), ui_text(FONT_REGULAR, 14, dim(NORD4, 190)));
                        else CLAY_TEXT(CLAY_STRING("deals warm it up"), ui_text(FONT_REGULAR, 14, dim(NORD4, 140)));
                    }
                }
                char date[24];
                world_date_text(w, app->player.day, true, date, sizeof date);
                if (date[0]) CLAY_TEXT(ui_fmt("%s, %s", weekday_name(world_weekday(app->player.day)), date), ui_text(FONT_MEDIUM, 17, NORD4));
                else CLAY_TEXT(ui_fmt("%s, day %d", weekday_name(world_weekday(app->player.day)), app->player.day), ui_text(FONT_MEDIUM, 17, NORD4));
                ui_control("MarketClose", 0, CTRL_BUTTON, "Leave market", &doClose, 170, 44, false);
            }
            stall_row(app);
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1) } }, .backgroundColor = cc(NORD2) }) {}
            trade_area(app);
            /* Footer */
            if (app->market.status[0])
                CLAY_TEXT(ui_str(app->market.status), ui_text(FONT_MEDIUM, 16, GOOD_BADGE));
        }
        tooltip(app);
    }
}
