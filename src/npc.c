/* npc.c - professions, NPC generation, stock rolls and pricing. */
#include "npc.h"
#include "workshop.h"
#include "world.h"
#include "travel.h"
#include "law.h"
#include "supply.h"
#include "coins.h"
#include "mint.h"
#include "raymath.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ rng */

typedef struct { uint32_t s; } Rng;

static uint32_t rng_next(Rng *r)
{
    uint32_t x = r->s ? r->s : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return r->s = x;
}
static float rng_float(Rng *r) { return (rng_next(r) >> 8) / 16777216.0f; }
static int rng_range(Rng *r, int lo, int hi) { return hi <= lo ? lo : lo + (int)(rng_next(r) % (uint32_t)(hi - lo + 1)); }

static uint32_t mix(uint32_t a, uint32_t b)
{
    uint32_t x = a * 0x85EBCA6Bu ^ (b + 0x9E3779B9u + (a << 6) + (a >> 2));
    x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15;
    return x ? x : 1;
}

/* ----------------------------------------------------------- professions */

typedef struct { int tag; int pct; } TagBias;
/* A rule rolls min..max units of one good (good >= 0) or of goods with a tag. */
typedef struct { int good; int tag; int min, max; } StockRule;

typedef struct Profession {
    const char *name;
    TagBias bias[8];
    StockRule rules[10];
    int wealth;             /* most value (pennies) they hold, goods + coin */
} Profession;

#define END_BIAS { -1, 0 }
#define END_RULE { -1, -1, 0, 0 }
#define G(g, lo, hi) { GOOD_##g, -1, lo, hi }
#define TG(t, lo, hi) { -1, TAG_##t, lo, hi }
#define B(t, p) { TAG_##t, p }

static const Profession PROFESSIONS[PROF_COUNT] = {
    [PROF_MERCHANT] = { "Merchant",
        { B(LUXURY, 20), B(CLOTH, 10), B(SPICE, 10), END_BIAS },
        { TG(CLOTH, 1, 5), TG(LUXURY, 0, 3), TG(SPICE, 0, 2), TG(FOOD, 0, 3), TG(DYE, 0, 2),
          G(PENNY, 20, 90), G(GROAT, 10, 50), G(DUCAT, 1, 8), END_RULE }, 6000 },
    [PROF_BLACKSMITH] = { "Blacksmith",
        { B(METAL, 30), B(TOOL, 20), B(WEAPON, 10), B(LUXURY, -20), B(BOOK, -40), END_BIAS },
        { TG(TOOL, 1, 4), TG(WEAPON, 0, 2), G(IRON, 1, 4), TG(ARMOR, 0, 1), G(TIN, 0, 2),
          G(PENNY, 20, 80), G(GROAT, 4, 20), G(DUCAT, 0, 1), END_RULE }, 2500 },
    [PROF_WEAVER] = { "Weaver",
        { B(CLOTH, 30), B(DYE, 40), B(METAL, -20), B(WEAPON, -30), END_BIAS },
        { TG(CLOTH, 2, 7), TG(DYE, 0, 2),
          G(PENNY, 20, 80), G(GROAT, 4, 20), G(DUCAT, 0, 1), END_RULE }, 2200 },
    [PROF_FARMER] = { "Farmer",
        { B(FOOD, 20), B(TOOL, 30), B(ANIMAL, 20), B(LUXURY, -40), B(BOOK, -50), END_BIAS },
        { G(GRAIN, 2, 8), TG(FOOD, 2, 6), TG(ANIMAL, 0, 1), TG(TIMBER, 0, 2),
          G(PENNY, 20, 60), G(GROAT, 2, 10), END_RULE }, 1500 },
    [PROF_INNKEEPER] = { "Innkeeper",
        { B(DRINK, 40), B(FOOD, 30), B(HOUSEHOLD, 20), B(WEAPON, -30), END_BIAS },
        { TG(DRINK, 2, 6), TG(FOOD, 2, 6), TG(HOUSEHOLD, 0, 4),
          G(PENNY, 40, 120), G(GROAT, 4, 20), G(DUCAT, 0, 1), END_RULE }, 2500 },
    [PROF_APOTHECARY] = { "Apothecary",
        { B(MEDICINE, 50), B(SPICE, 30), B(GEM, 10), B(WEAPON, -40), END_BIAS },
        { G(HERBS, 2, 6), TG(SPICE, 0, 3), G(SUGAR, 0, 2),
          G(PENNY, 20, 60), G(GROAT, 5, 25), G(DUCAT, 0, 2), END_RULE }, 3000 },
    [PROF_PRIEST] = { "Priest",
        { B(RELIGIOUS, 50), B(BOOK, 40), B(LUXURY, -20), B(WEAPON, -50), B(ARMOR, -50), END_BIAS },
        { TG(RELIGIOUS, 2, 6), TG(BOOK, 0, 2), G(WINE, 0, 2),
          G(PENNY, 20, 60), G(GROAT, 5, 25), G(DUCAT, 0, 2), END_RULE }, 3000 },
    [PROF_SCRIBE] = { "Scribe",
        { B(BOOK, 50), B(DYE, 20), B(ARMOR, -40), B(TIMBER, -30), END_BIAS },
        { G(PAPER, 1, 4), G(BOOKS, 0, 1), TG(DYE, 0, 2), G(CANDLES, 1, 5),
          G(PENNY, 20, 60), G(GROAT, 4, 20), G(DUCAT, 0, 1), END_RULE }, 2200 },
    [PROF_SOLDIER] = { "Soldier",
        { B(WEAPON, 40), B(ARMOR, 40), B(DRINK, 20), B(BOOK, -40), B(LUXURY, -10), END_BIAS },
        { TG(WEAPON, 1, 2), TG(ARMOR, 0, 1), TG(DRINK, 0, 2),
          G(PENNY, 20, 80), G(GROAT, 4, 20), G(DUCAT, 0, 1), END_RULE }, 2200 },
    [PROF_JEWELLER] = { "Jeweller",
        { B(GEM, 50), B(LUXURY, 30), B(METAL, 10), B(FOOD, -20), B(TIMBER, -40), END_BIAS },
        { TG(GEM, 1, 4), TG(LUXURY, 0, 3), G(COPPER, 0, 2),
          G(PENNY, 10, 40), G(GROAT, 10, 40), G(DUCAT, 2, 12), END_RULE }, 8000 },
    [PROF_HORSE_TRADER] = { "Horse trader",
        { B(ANIMAL, 40), B(FOOD, 10), B(BOOK, -40), B(CERAMIC, -30), END_BIAS },
        { TG(ANIMAL, 1, 3), G(GRAIN, 1, 4),
          G(PENNY, 20, 80), G(GROAT, 5, 30), G(DUCAT, 0, 4), END_RULE }, 4000 },
};

/* The wasteland's trades, in the same places. */
#define COINS(r0, r1, b0, b1, s0, s1) G(PENNY, r0, r1), G(BATTERY, b0, b1), G(SILVER_DOLLAR, s0, s1), END_RULE
static const Profession WASTELAND[PROF_COUNT] = {
    [PROF_MERCHANT] = { "Trader",
        { B(LUXURY, 20), B(CAR_PART, 10), B(ELECTRONICS, 10), END_BIAS },
        { TG(CAR_PART, 1, 4), TG(ELECTRONICS, 0, 3), TG(FOOD, 1, 4), TG(CLOTH, 0, 2), TG(LUXURY, 0, 1), TG(TOOL, 0, 2),
          COINS(20, 90, 10, 45, 2, 14) }, 6000 },
    [PROF_BLACKSMITH] = { "Mechanic",
        { B(CAR_PART, 30), B(METAL, 25), B(TOOL, 20), B(FUEL, 15), B(BOOK, 10), B(LUXURY, -20), END_BIAS },
        { TG(CAR_PART, 2, 6), G(SCRAP, 2, 6), TG(TOOL, 1, 3), G(GASOLINE, 0, 3),
          COINS(20, 80, 4, 20, 0, 4) }, 2800 },
    [PROF_WEAVER] = { "Patcher",
        { B(CLOTH, 35), B(HOUSEHOLD, 20), B(METAL, -20), B(WEAPON, -30), END_BIAS },
        { TG(CLOTH, 2, 6), G(DUCT_TAPE, 1, 4),
          COINS(20, 80, 4, 20, 0, 3) }, 2200 },
    [PROF_FARMER] = { "Farmer",
        { B(TOOL, 30), B(FUEL, 25), B(FOOD, 15), B(LUXURY, -40), B(ELECTRONICS, -20), END_BIAS },
        { G(CORN, 3, 9), TG(FOOD, 1, 4), G(SEEDS, 0, 2), G(WATER, 0, 3),
          COINS(20, 60, 2, 12, 0, 2) }, 1500 },
    [PROF_INNKEEPER] = { "Bartender",
        { B(DRINK, 40), B(FOOD, 30), B(LUXURY, 15), B(CAR_PART, -30), END_BIAS },
        { TG(DRINK, 2, 6), TG(FOOD, 2, 5), G(WHISKEY, 1, 4),
          COINS(40, 120, 5, 22, 0, 4) }, 2500 },
    [PROF_APOTHECARY] = { "Medic",
        { B(MEDICINE, 50), B(DRINK, 15), B(HOUSEHOLD, 15), B(WEAPON, -40), END_BIAS },
        { TG(MEDICINE, 1, 4), G(WATER, 0, 3), G(WHISKEY, 0, 1),
          COINS(20, 60, 5, 25, 1, 5) }, 3000 },
    [PROF_PRIEST] = { "Preacher",
        { B(BOOK, 40), B(FOOD, 20), B(HOUSEHOLD, 25), B(LUXURY, -20), B(WEAPON, -50), END_BIAS },
        { TG(BOOK, 1, 4), G(WATER, 1, 4), G(CANNED_FOOD, 1, 4),
          COINS(20, 60, 4, 20, 0, 4) }, 2500 },
    [PROF_SCRIBE] = { "Radio tech",
        { B(ELECTRONICS, 45), B(BOOK, 30), B(METAL, 10), B(FOOD, -20), END_BIAS },
        { TG(ELECTRONICS, 2, 5), G(MANUALS, 0, 1), G(COPPER_WIRE, 1, 3),
          COINS(20, 60, 8, 30, 0, 4) }, 2800 },
    [PROF_SOLDIER] = { "Guard",
        { B(WEAPON, 40), B(ARMOR, 40), B(DRINK, 20), B(MEDICINE, 15), B(BOOK, -40), END_BIAS },
        { TG(WEAPON, 0, 2), TG(ARMOR, 0, 2), TG(DRINK, 0, 2), G(CANNED_FOOD, 1, 4),
          COINS(40, 120, 4, 20, 0, 3) }, 2200 },
    [PROF_JEWELLER] = { "Collector",
        { B(LUXURY, 50), B(BOOK, 30), B(CLOTH, 15), B(ELECTRONICS, 10), B(FUEL, -40), END_BIAS },
        { TG(LUXURY, 1, 3), TG(BOOK, 1, 4), G(LEATHER_JACKET, 0, 1), G(STEERING_WHEEL, 0, 2),
          COINS(10, 40, 10, 40, 4, 20) }, 8000 },
    [PROF_HORSE_TRADER] = { "Bike dealer",
        { B(VEHICLE, 40), B(CAR_PART, 25), B(FUEL, 25), B(BOOK, -30), END_BIAS },
        { TG(VEHICLE, 0, 2), G(TIRES, 1, 4), G(SPARK_PLUGS, 1, 5), G(GASOLINE, 1, 5),
          COINS(20, 80, 5, 30, 1, 8) }, 4000 },
};

static const Profession *trade_of(int book, int p) { return book == TRADES_WASTELAND ? &WASTELAND[p] : &PROFESSIONS[p]; }

const char *profession_name(int p) { return PROFESSIONS[p].name; }
const char *npc_trade_name(const Npc *n) { return trade_of(n->book, n->profession)->name; }

/* A tag for a personal quirk: medieval traders roll over the old tags, as
 * they always have; elsewhere, over the tags some good in the world has. */
static bool quirk_tag_ok(const struct World *w, int tag)
{
    if (tag == TAG_COIN) return false;
    if (w->def->tradeBook == TRADES_MEDIEVAL) return true;
    if (tag == TAG_VEHICLE) return false;
    for (int g = 0; g < GOOD_COUNT; g++) if (world_has_good(w, g) && good_has_tag(g, (Tag)tag)) return true;
    return false;
}
static int quirk_tag_top(const struct World *w) { return (w->def->tradeBook == TRADES_MEDIEVAL ? TAG_OLD_COUNT : TAG_COUNT) - 1; }

typedef struct { int frugal, haggle, turnover; } Temperament;
static const Temperament TEMPERAMENT[PROF_COUNT] = {
    [PROF_MERCHANT]     = { 60, 80, 70 },
    [PROF_BLACKSMITH]   = { 50, 50, 40 },
    [PROF_WEAVER]       = { 45, 55, 50 },
    [PROF_FARMER]       = { 40, 40, 60 },
    [PROF_INNKEEPER]    = { 50, 60, 80 },
    [PROF_APOTHECARY]   = { 65, 45, 40 },
    [PROF_PRIEST]       = { 70, 15, 30 },
    [PROF_SCRIBE]       = { 55, 35, 30 },
    [PROF_SOLDIER]      = { 35, 50, 50 },
    [PROF_JEWELLER]     = { 75, 70, 30 },
    [PROF_HORSE_TRADER] = { 55, 85, 50 },
};

static int Clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* ------------------------------------------------------------ preferences */

static int profession_tag_bias(int book, int prof, int tag)
{
    const Profession *p = trade_of(book, prof);
    for (int i = 0; i < 8 && p->bias[i].tag >= 0; i++)
        if (p->bias[i].tag == tag) return p->bias[i].pct;
    return 0;
}

/* Realm culture: what the realm is short of, so pays more for. */
static int culture_tag_bias(const struct World *w, int realm, int tag)
{
    if (!w->def || realm < 0 || realm >= w->def->realmCount) return 0;
    const RealmDef *r = &w->def->realms[realm];
    for (int i = 0; i < 3 && r->culture[i].tag >= 0; i++)
        if (r->culture[i].tag == tag) return r->culture[i].pct;
    return 0;
}

static int tag_bias(const struct World *w, const Npc *n, int tag)
{
    int base = (n->personalSet & TAGBIT(tag)) ? n->personal[tag] : profession_tag_bias(n->book, n->profession, tag);
    return base + culture_tag_bias(w, n->realm, tag);
}

int npc_bias(const struct World *w, const Npc *n, int good)
{
    if (good_is_coin(good)) return 0;
    int best = 0;
    for (int t = 0; t < TAG_COUNT; t++) {
        if (!good_has_tag(good, (Tag)t)) continue;
        int b = tag_bias(w, n, t);
        if (abs(b) > abs(best)) best = b;
    }
    if (world_good_origin(w, good) == n->realm) best -= 25;
    if (!n->traveller && !n->lawful && law_is_contraband(w, n->realm, good)) best += LAW_BLACK_MARKET_PREMIUM;
    if (best < -80) best = -80;
    if (best > 150) best = 150;
    return best;
}

bool npc_will_buy(const struct World *w, const Npc *n, int good)
{
    if (!world_has_good(w, good)) return false;
    if (n->lawful && law_is_contraband(w, n->realm, good)) return false;
    return !good_is_coin(good) && npc_bias(w, n, good) > -50;
}

/* A town's traders price a seasonal good by the day they last restocked
 * (saved with them), so prices follow the year without new state. */
static int season_pct(const struct World *w, const Npc *n, int good)
{
    if (n->traveller || !w->def || !w->def->seasonCount) return 0;
    return world_season_pct(w, n->city, good, n->stockDay >= 0 ? n->stockDay : 1);
}

static float npc_value(const struct World *w, const Npc *n, int good, bool theySell)
{
    /* Residents price by their town's supply; travellers bring their own prices.
     * On top, their own stock: inputs they're short of, their make piling up. */
    float market = n->traveller ? 1.0f : supply_level(w, n->city, good);
    /* A busy market day: they pay more for what you bring, ask a little more too. */
    float bustle = n->traveller ? 0.0f : supply_bustle(w, n->city);
    market *= 1.0f + bustle * (theySell ? BUSTLE_ASK_PCT : BUSTLE_BID_PCT) / 100.0f;
    return GOODS[good].value * (1.0f + npc_bias(w, n, good) / 100.0f) * (1.0f + season_pct(w, n, good) / 100.0f) * market
           * workshop_price_k(w, n, good, theySell);
}

int npc_kontor_bonus(const struct World *w, const Npc *n)
{
    if (n->traveller || !w->def || n->city < 0 || n->city >= w->cityCount || !w->cities[n->city].kontor) return 0;
    return w->def->kontorPct;
}

static const int REGARD_AT[REGARD_COUNT] = { 0, 3, 8, 15, 25 };
static const char *REGARD_NAMES[REGARD_COUNT] = { "Stranger", "Customer", "Regular", "Friend", "Confidant" };

int npc_regard(const Npc *n)
{
    int r = REGARD_STRANGER;
    for (int k = 1; k < REGARD_COUNT; k++) if (n->reputation >= REGARD_AT[k]) r = k;
    return r;
}
const char *regard_name(int r) { return r >= 0 && r < REGARD_COUNT ? REGARD_NAMES[r] : REGARD_NAMES[0]; }
int regard_threshold(int r) { return r >= 0 && r < REGARD_COUNT ? REGARD_AT[r] : 0; }

int npc_rate_bonus(const Npc *n)
{
    return n->reputation < 0 ? 0 : (n->reputation > NPC_MAX_REP_BONUS ? NPC_MAX_REP_BONUS : n->reputation);
}

int npc_sell_price(const struct World *w, const Npc *n, int good)
{
    if (good_is_coin(good)) return coin_worth(w, n->city, good);
    int p = (int)ceilf(npc_value(w, n, good, true) * (1.15f - (npc_rate_bonus(n) + npc_kontor_bonus(w, n)) / 100.0f));
    return p < 1 ? 1 : p;
}

int npc_buy_price(const struct World *w, const Npc *n, int good)
{
    if (good_is_coin(good)) return coin_worth(w, n->city, good);
    int p = (int)floorf(npc_value(w, n, good, false) * (0.85f + (npc_rate_bonus(n) + npc_kontor_bonus(w, n)) / 100.0f));
    return p < 1 ? 1 : p;
}

void npc_likes_text(const struct World *w, const Npc *n, char *likes, int likesLen, char *dislikes, int dislikesLen)
{
    int bias[TAG_COUNT];
    for (int t = 0; t < TAG_COUNT; t++) bias[t] = (t == TAG_COIN) ? 0 : tag_bias(w, n, t);
    likes[0] = dislikes[0] = 0;
    /* Top three each way, strongest first. */
    for (int pass = 0; pass < 2; pass++) {
        char *out = pass == 0 ? likes : dislikes;
        int outLen = pass == 0 ? likesLen : dislikesLen;
        bool used[TAG_COUNT] = { 0 };
        for (int k = 0; k < 3; k++) {
            int pick = -1;
            for (int t = 0; t < TAG_COUNT; t++) {
                if (used[t]) continue;
                int b = pass == 0 ? bias[t] : -bias[t];
                if (b >= 20 && (pick < 0 || b > (pass == 0 ? bias[pick] : -bias[pick]))) pick = t;
            }
            if (pick < 0) break;
            used[pick] = true;
            size_t len = strlen(out);
            snprintf(out + len, outLen - len, "%s%s", len ? ", " : "", tag_name((Tag)pick));
        }
    }
}

/* ------------------------------------------------------------ generation */

void npcs_generate(struct World *w, uint32_t seed)
{
    int total = 0;
    for (int c = 0; c < w->cityCount; c++) total += w->cities[c].capital ? 6 : 4;
    w->npcs = calloc(total, sizeof(Npc));
    w->npcCount = 0;

    for (int c = 0; c < w->cityCount; c++) {
        City *city = &w->cities[c];
        Rng r = { mix(seed, (uint32_t)c + 1) };
        int count = city->capital ? 6 : 4;
        city->firstNpc = w->npcCount;
        Rng md = { mix(seed ^ 0xDA75u, (uint32_t)c + 1) };
        city->marketDay = rng_range(&md, 0, 6);
        city->npcCount = count;

        bool profUsed[PROF_COUNT] = { 0 };
        bool nameUsed[12] = { 0 };
        for (int k = 0; k < count; k++) {
            Npc *n = &w->npcs[w->npcCount++];
            memset(n, 0, sizeof(*n));
            n->city = c;
            n->book = (uint8_t)w->def->tradeBook;
            n->realm = city->realm;
            n->look = (uint8_t)w->def->realms[city->realm].look;
            n->stockDay = -1;
            n->seed = mix(seed ^ 0xA5A5u, (uint32_t)(w->npcCount * 7919));

            /* Every market has a merchant; the rest are distinct trades. */
            int prof = PROF_MERCHANT;
            if (k > 0) {
                do prof = rng_range(&r, 1, PROF_COUNT - 1); while (profUsed[prof]);
            }
            profUsed[prof] = true;
            n->profession = prof;

            int ni;
            do ni = rng_range(&r, 0, 11); while (nameUsed[ni]);
            nameUsed[ni] = true;
            snprintf(n->name, sizeof(n->name), "%s", w->def->realms[city->realm].names[ni]);

            /* One or two personal quirks that override the profession. */
            static const int QUIRK[4] = { -50, -30, 30, 50 };
            int quirks = rng_range(&r, 1, 2);
            for (int q = 0; q < quirks; q++) {
                int tag;
                do tag = rng_range(&r, 0, quirk_tag_top(w)); while (!quirk_tag_ok(w, tag));
                n->personal[tag] = (int8_t)QUIRK[rng_range(&r, 0, 3)];
                n->personalSet |= TAGBIT(tag);
            }
            n->politics_x = rng_float(&r) * 2 - 1;
            n->politics_y = rng_float(&r) * 2 - 1;

            /* Temperament comes from its own stream so adding fields never
             * reshuffles names, trades or tastes. */
            Rng t = { mix(seed ^ 0xBEEFu, (uint32_t)w->npcCount) };
            const Temperament *base = &TEMPERAMENT[prof];
            n->frugal = (uint8_t)Clampi(base->frugal + rng_range(&t, -15, 15), 5, 95);
            n->haggle = (uint8_t)Clampi(base->haggle + rng_range(&t, -20, 20), 0, 100);
            n->closeToDeal = (uint8_t)rng_range(&t, 2, 6);
            n->reachingDeal = (uint8_t)rng_range(&t, 25, 60);
            n->turnover = (uint8_t)Clampi(base->turnover + rng_range(&t, -15, 15), 10, 95);
            n->haggleLockDay = -1;
            n->adviceDay = -1;
            n->mood = 0;
            n->moodDay = -1;
            n->lawful = prof == PROF_PRIEST || prof == PROF_SOLDIER;
            n->snitch = !n->lawful && prof != PROF_MERCHANT && rng_range(&t, 1, 100) <= 25;

            /* Merchants keep their stall every day; others 4-6 days a week,
             * always including market day. */
            if (prof == PROF_MERCHANT) n->daysMask = 0x7F;
            else {
                int open = rng_range(&t, 4, 6);
                n->daysMask = (uint8_t)(1u << city->marketDay);
                while (__builtin_popcount(n->daysMask) < open) n->daysMask |= (uint8_t)(1u << rng_range(&t, 0, 6));
            }
        }
    }
}

/* Choose a good carrying `tag`, favouring local and cheaper goods. */
static int pick_good_with_tag(const struct World *w, Rng *r, int tag, int realm)
{
    float weights[GOOD_COUNT], sum = 0;
    for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g)) {
        weights[g] = 0;
        if (!good_has_tag(g, (Tag)tag) || !world_has_good(w, g)) continue;
        if (tag != TAG_ANIMAL && good_has_tag(g, TAG_ANIMAL)) continue;
        int origin = world_good_origin(w, g);
        float wgt = origin == realm ? 5.0f : (origin == NO_REALM ? 3.0f : 1.0f);
        wgt *= 60.0f / (60.0f + GOODS[g].value);
        weights[g] = wgt;
        sum += wgt;
    }
    if (sum <= 0) return -1;
    float x = rng_float(r) * sum;
    for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g)) {
        x -= weights[g];
        if (weights[g] > 0 && x <= 0) return g;
    }
    return -1;
}

int world_weekday(int day) { return ((day - 1) % 7 + 7 + 4) % 7; }

const char *weekday_name(int weekday)
{
    static const char *NAMES[7] = { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday" };
    return NAMES[((weekday % 7) + 7) % 7];
}

int city_days_to_market(const struct World *w, int city, int day)
{
    return ((w->cities[city].marketDay - world_weekday(day)) % 7 + 7) % 7;
}

bool npc_present(const struct World *w, const Npc *n, int day)
{
    (void)w;
    return (n->daysMask >> world_weekday(day)) & 1;
}

int npc_restock_every(const Npc *n) { return 10 - n->turnover / 12; }

int npc_city_on(const struct World *w, const Npc *n, int day, int *daysLeft, int *next)
{
    if (daysLeft) *daysLeft = 0;
    if (next) *next = -1;
    if (!n->traveller) return n->city;
    int cycle = 0;
    for (int i = 0; i < n->itinCount; i++) cycle += n->stay + n->legDays[i];
    int t = ((day + n->phase) % cycle + cycle) % cycle;
    for (int i = 0; i < n->itinCount; i++) {
        int nxt = n->itin[(i + 1) % n->itinCount];
        if (t < n->stay) {
            if (daysLeft) *daysLeft = n->stay - t;
            if (next) *next = nxt;
            return n->itin[i];
        }
        t -= n->stay;
        if (t < n->legDays[i]) {
            if (daysLeft) *daysLeft = n->legDays[i] - t;
            if (next) *next = nxt;
            return -1;
        }
        t -= n->legDays[i];
    }
    return -1;
}

bool npc_trading_in(const struct World *w, const Npc *n, int city, int day)
{
    if (n->traveller) return npc_city_on(w, n, day, NULL, NULL) == city;
    return n->city == city && npc_present(w, n, day);
}

void travellers_generate(struct World *w, uint32_t seed)
{
    static const int PROFS[3] = { PROF_MERCHANT, PROF_JEWELLER, PROF_HORSE_TRADER };
    w->npcs = realloc(w->npcs, sizeof(Npc) * (w->npcCount + w->realmCount));
    for (int r = 0; r < w->realmCount; r++) {
        int home = w->realms[r].capital;
        if (home < 0) continue;
        Rng rng = { mix(seed ^ 0x7EA1u, (uint32_t)r + 1) };
        Npc *n = &w->npcs[w->npcCount];
        memset(n, 0, sizeof(*n));
        n->traveller = true;
        n->city = home;
        n->book = (uint8_t)w->def->tradeBook;
        n->realm = r;
        n->look = (uint8_t)w->def->realms[r].look;
        n->profession = PROFS[r % 3];
        n->stockDay = -1;
        n->haggleLockDay = -1;
            n->adviceDay = -1;
            n->mood = 0;
            n->moodDay = -1;
        n->seed = mix(seed ^ 0x5151u, (uint32_t)w->npcCount);
        /* A name nobody at their home market already has. */
        for (int tries = 0; tries < 32; tries++) {
            const char *nm = w->def->realms[r].names[rng_range(&rng, 0, 11)];
            bool taken = false;
            const City *hc0 = &w->cities[home];
            for (int k = 0; k < hc0->npcCount; k++) taken |= strcmp(w->npcs[hc0->firstNpc + k].name, nm) == 0;
            snprintf(n->name, sizeof n->name, "%s", nm);
            if (!taken) break;
        }
        const Temperament *base = &TEMPERAMENT[n->profession];
        n->frugal = (uint8_t)Clampi(base->frugal + rng_range(&rng, -10, 10), 5, 95);
        n->haggle = (uint8_t)Clampi(base->haggle + rng_range(&rng, -10, 10), 20, 100);
        n->closeToDeal = (uint8_t)rng_range(&rng, 2, 6);
        n->reachingDeal = (uint8_t)rng_range(&rng, 25, 60);
        n->turnover = 90;
        n->daysMask = 0x7F;
        int tag;
        do tag = rng_range(&rng, 0, quirk_tag_top(w)); while (!quirk_tag_ok(w, tag));
        n->personal[tag] = 30;
        n->personalSet = TAGBIT(tag);

        /* Itinerary: home, then the nearest other cities by angle. */
        n->itin[0] = home;
        n->itinCount = 1;
        Vector3 hc = w->tiles[w->cities[home].tile].center;
        while (n->itinCount < NPC_MAX_ITIN) {
            int best = -1;
            float bestDot = -2;
            for (int c = 0; c < w->cityCount; c++) {
                bool used = false;
                for (int k = 0; k < n->itinCount; k++) used |= n->itin[k] == c;
                if (used) continue;
                float d = Vector3DotProduct(hc, w->tiles[w->cities[c].tile].center);
                if (d > bestDot) { bestDot = d; best = c; }
            }
            if (best < 0) break;
            n->itin[n->itinCount++] = best;
        }
        /* Order the stops as a loop: greedy nearest-next from home. */
        for (int i = 1; i < n->itinCount - 1; i++) {
            Vector3 cur = w->tiles[w->cities[n->itin[i - 1]].tile].center;
            int bi = i;
            float bd = -2;
            for (int k = i; k < n->itinCount; k++) {
                float d = Vector3DotProduct(cur, w->tiles[w->cities[n->itin[k]].tile].center);
                if (d > bd) { bd = d; bi = k; }
            }
            int tmp = n->itin[i]; n->itin[i] = n->itin[bi]; n->itin[bi] = tmp;
        }
        npc_plan_legs(w, n);
        n->stay = rng_range(&rng, 4, 7);
        n->phase = rng_range(&rng, 0, 400);
        w->npcCount++;
    }
}

void npc_plan_legs(const struct World *w, Npc *n)
{
    for (int i = 0; i < n->itinCount; i++) {
        Route route;
        int a = w->cities[n->itin[i]].tile, b = w->cities[n->itin[(i + 1) % n->itinCount]].tile;
        n->legDays[i] = travel_find_route(w, a, b, &route) ? (int)(route.days + 0.5f) : 30;
        if (n->legDays[i] < 1) n->legDays[i] = 1;
        route_free(&route);
    }
}

/* A unit's tier when a trader stocks it: mostly Common; finer goods turn
 * up now and then, more often with traders who deal in fine things. */
static int npc_roll_tier(const Npc *n, Rng *r, int g)
{
    if (!good_has_tiers(g)) return TIER_COMMON;
    static const float CHANCE[TIER_COUNT] = { 0, 0.09f, 0.025f, 0.006f, 0.001f };
    /* Friends keep their finer goods for you: the better you stand, the more turn up. */
    float k = (1.0f + n->turnover / 200.0f + (good_has_tag(g, TAG_LUXURY) ? 0.5f : 0.0f)) * (1.0f + 0.4f * npc_regard(n));
    float x = rng_float(r);
    for (int t = TIER_COUNT - 1; t >= 1; t--) {
        if (x < CHANCE[t] * k) return t;
        x -= CHANCE[t] * k;
    }
    return TIER_COMMON;
}

/* A delivery of their usual wares: each rule's goods topped up to a fresh
 * roll, bought wholesale from the purse; in-season goods pour in. */
static void npc_deliver(const struct World *w, Npc *n, int day, bool marketDay)
{
    const Profession *p = trade_of(n->book, n->profession);
    Rng r = { mix(n->seed ^ 0xDE11u, (uint32_t)day) };
    Rng tr = { mix(n->seed ^ 0x71E25u, (uint32_t)day) };
    for (int i = 0; i < 10 && (p->rules[i].good >= 0 || p->rules[i].tag >= 0); i++) {
        const StockRule *rule = &p->rules[i];
        if (rule->good >= 0 && (good_is_coin(rule->good) || !world_has_good(w, rule->good))) continue;
        int bias = rule->good >= 0 ? npc_bias(w, n, rule->good) : tag_bias(w, n, rule->tag);
        int maxQ = (int)roundf(rule->max * (1.0f + bias / 100.0f) * (marketDay ? 1.4f : 1.0f));
        if (maxQ < rule->min) maxQ = rule->min;
        int want = rng_range(&r, rule->min, maxQ);
        int g = rule->good >= 0 ? rule->good : pick_good_with_tag(w, &r, rule->tag, n->realm);
        if (g < 0 || (!n->traveller && law_is_contraband(w, n->realm, g))) continue;
        int add = want - n->stock.count[g];
        int price = (int)ceilf(GOODS[g].value * 0.8f);
        while (add-- > 0 && inv_purse(&n->stock) >= price * 3 && inv_pay(&n->stock, price)) {
            inv_add_tier(&n->stock, g, npc_roll_tier(n, &tr, g), 1);
            n->log.bought += price;
        }
    }
    if (!n->traveller && w->def && w->def->seasonCount) {
        for (int i = 0; i < w->def->seasonCount; i++) {
            const SeasonDef *s = &w->def->seasons[i];
            if (strcmp(s->city, w->cities[n->city].name)) continue;
            if (world_in_season(s, world_day_of_year(w, day))) {
                int top = rng_range(&r, 6, 14);
                if (n->stock.count[s->good] < top) inv_add_tier(&n->stock, s->good, TIER_COMMON, top - n->stock.count[s->good]);
            } else if (n->stock.count[s->good] > 1) inv_take_any(&n->stock, s->good, n->stock.count[s->good] - 1, NULL);
        }
    }
    if (inv_purse(&n->stock) < 10) n->stock.count[GOOD_PENNY] += 10; /* never flat broke */
}

void npc_restock(const struct World *w, Npc *n, int day)
{
    if (n->stockDay == day) return;
    if (n->stockDay >= 0) {
        /* Their days since: the workshop, the townsfolk, deliveries. At most
         * two months are lived through; before that it's all the same. */
        if (day < n->stockDay) { n->stockDay = day; return; }
        int from = n->stockDay + 1;
        if (day - from > 60) from = day - 60;
        int every = npc_restock_every(n);
        for (int d = from; d <= day; d++) {
            bool md = !n->traveller && city_days_to_market(w, n->city, d) == 0;
            workshop_day(w, n, d, false, &n->log);
            if (md || (d + (int)(n->seed % 97u)) % every == 0) npc_deliver(w, n, d, md);
            /* Nobody in the wasteland sits on a hoard: what a trader has beyond
             * their usual means goes on living, a tenth of it a day. */
            if (n->book == TRADES_WASTELAND) {
                int over = inv_purse(&n->stock) - trade_of(n->book, n->profession)->wealth * 2 / 5;
                if (over >= 20) inv_pay(&n->stock, over / 10 + 1);
            }
        }
        inv_tiers_normalise(&n->stock);
        n->stockDay = day;
        return;
    }
    bool marketDay = !n->traveller && city_days_to_market(w, n->city, day) == 0;
    n->stockDay = day;
    memset(&n->stock, 0, sizeof(n->stock));
    memset(&n->log, 0, sizeof(n->log));

    const Profession *p = trade_of(n->book, n->profession);
    Rng r = { mix(n->seed, (uint32_t)day) };
    Rng tr = { mix(n->seed ^ 0x71E25u, (uint32_t)day) };   /* tiers: own stream, so stock is as before */
    int budget = (int)(p->wealth * (0.7f + 0.6f * rng_float(&r)) * (marketDay ? 1.4f : 1.0f));

    /* Goods first, then coin with what the budget leaves. */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < 10 && (p->rules[i].good >= 0 || p->rules[i].tag >= 0); i++) {
            const StockRule *rule = &p->rules[i];
            bool coin = rule->good >= 0 && good_is_coin(rule->good);
            if (coin != (pass == 1)) continue;
            /* Coins this world doesn't mint: the same value in the trader's realm's coin. */
            int coinGood = -1;
            if (coin && !world_has_good(w, rule->good)) {
                coinGood = coin_of_realm(w, n->realm);
                if (coinGood < 0) continue;
            } else if (rule->good >= 0 && !world_has_good(w, rule->good)) continue;

            /* Liked categories are stocked more heavily. */
            int bias = rule->good >= 0 ? npc_bias(w, n, rule->good) : tag_bias(w, n, rule->tag);
            int maxQ = coin ? rule->max : (int)roundf(rule->max * (1.0f + bias / 100.0f));
            if (maxQ < rule->min) maxQ = rule->min;
            int qty = rng_range(&r, rule->min, maxQ);
            if (coinGood >= 0) qty = qty * GOODS[rule->good].value / GOODS[coinGood].value;
            /* More coin about: a realm whose coin buys less, traders hold more of it. */
            int mintOf = coin ? world_good_origin(w, coinGood >= 0 ? coinGood : rule->good) : -1;
            if (mintOf >= 0) qty = (int)lroundf((float)qty / mint_power(w, mintOf));

            for (int u = 0; u < qty; u++) {
                int g = coinGood >= 0 ? coinGood : rule->good >= 0 ? rule->good : pick_good_with_tag(w, &r, rule->tag, n->realm);
                if (g < 0 || GOODS[g].value > budget) continue;
                if (!n->traveller && law_is_contraband(w, n->realm, g)) continue;  /* not on open display */
                inv_add_tier(&n->stock, g, npc_roll_tier(n, &tr, g), 1);
                budget -= GOODS[g].value;
            }
        }
    }
    /* A good in season floods its town's market; out of season it's scarce. */
    if (!n->traveller && w->def && w->def->seasonCount) {
        for (int i = 0; i < w->def->seasonCount; i++) {
            const SeasonDef *s = &w->def->seasons[i];
            if (strcmp(s->city, w->cities[n->city].name)) continue;
            if (world_in_season(s, world_day_of_year(w, day))) n->stock.count[s->good] += rng_range(&r, 6, 14);
            else if (n->stock.count[s->good] > 1) n->stock.count[s->good] = 1;
        }
    }
    /* Something to work with: a few days of their workshop's inputs. */
    for (int g = 0; g < GOOD_COUNT; g++)
        if (workshop_uses(w, n->profession, g) && world_has_good(w, g) && !good_has_tag(g, TAG_GEM) && n->stock.count[g] < 3 &&
            (n->traveller || !law_is_contraband(w, n->realm, g)))
            inv_add_tier(&n->stock, g, TIER_COMMON, rng_range(&r, 2, 6));
    if (inv_purse(&n->stock) < 10) n->stock.count[GOOD_PENNY] += 10; /* never flat broke */
}
