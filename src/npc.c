/* npc.c - professions, NPC generation, stock rolls and pricing. */
#include "npc.h"
#include "world.h"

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
        { TG(TOOL, 1, 4), TG(WEAPON, 0, 2), G(IRON, 1, 4), TG(ARMOR, 0, 1),
          G(PENNY, 20, 80), G(GROAT, 4, 20), G(DUCAT, 0, 1), END_RULE }, 2500 },
    [PROF_WEAVER] = { "Weaver",
        { B(CLOTH, 30), B(DYE, 40), B(METAL, -20), B(WEAPON, -30), END_BIAS },
        { TG(CLOTH, 2, 7), TG(DYE, 0, 2),
          G(PENNY, 20, 80), G(GROAT, 4, 20), G(DUCAT, 0, 1), END_RULE }, 2200 },
    [PROF_FARMER] = { "Farmer",
        { B(FOOD, 20), B(TOOL, 30), B(ANIMAL, 20), B(LUXURY, -40), B(BOOK, -50), END_BIAS },
        { G(GRAIN, 2, 8), TG(FOOD, 2, 6), TG(ANIMAL, 0, 1),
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

const char *profession_name(int p) { return PROFESSIONS[p].name; }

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

/* Realm culture: what each realm is short of, so pays more for (+20%). */
static const TagBias CULTURE[R_COUNT][3] = {
    [R_ENGLAND]   = { B(DRINK, 20), B(SPICE, 20), END_BIAS },
    [R_FRANCE]    = { B(SPICE, 20), B(FUR, 20), END_BIAS },
    [R_HRE]       = { B(SPICE, 20), B(DRINK, 15), END_BIAS },
    [R_ITALY]     = { B(SPICE, 15), B(DYE, 20), END_BIAS },
    [R_BYZANTIUM] = { B(FUR, 20), B(METAL, 20), END_BIAS },
    [R_MAMLUK]    = { B(TIMBER, 40), B(METAL, 25), END_BIAS },
    [R_ILKHANATE] = { B(CLOTH, 20), B(WEAPON, 20), END_BIAS },
    [R_HORDE]     = { B(CLOTH, 25), B(LUXURY, 15), END_BIAS },
    [R_CHAGATAI]  = { B(CERAMIC, 20), B(METAL, 20), END_BIAS },
    [R_YUAN]      = { B(GEM, 25), B(FUR, 20), END_BIAS },
};

static const char *NAMES[R_COUNT][12] = {
    [R_ENGLAND]   = { "Walter", "Alice", "Geoffrey", "Matilda", "Hugh", "Agnes", "Roger", "Joan", "Simon", "Isabel", "Ralph", "Margery" },
    [R_FRANCE]    = { "Guillaume", "Jeanne", "Pierre", "Marguerite", "Jehan", "Isabeau", "Thibaut", "Blanche", "Renaud", "Agnes", "Etienne", "Perrette" },
    [R_HRE]       = { "Konrad", "Gertrud", "Heinrich", "Adelheid", "Ulrich", "Kunigunde", "Dietrich", "Mechthild", "Albrecht", "Elisabeth", "Wenzel", "Jutta" },
    [R_ITALY]     = { "Marco", "Caterina", "Giovanni", "Beatrice", "Niccolo", "Lucia", "Pietro", "Giovanna", "Bartolomeo", "Chiara", "Enrico", "Agnese" },
    [R_BYZANTIUM] = { "Andronikos", "Irene", "Theodoros", "Anna", "Michael", "Eudokia", "Nikephoros", "Theodora", "Ioannes", "Maria", "Konstantinos", "Zoe" },
    [R_MAMLUK]    = { "Baybars", "Fatima", "Qalawun", "Aisha", "Yusuf", "Khadija", "Ibrahim", "Zaynab", "Hasan", "Maryam", "Ahmad", "Shajar" },
    [R_ILKHANATE] = { "Rashid", "Shirin", "Bahram", "Gulnar", "Farrukh", "Mahbanu", "Arghun", "Dokuz", "Jalal", "Turan", "Saadi", "Abaqa" },
    [R_HORDE]     = { "Nogai", "Toqta", "Mstislav", "Yelena", "Batu", "Anastasia", "Uzbeg", "Vasilisa", "Yaroslav", "Kutlu", "Boris", "Tamar" },
    [R_CHAGATAI]  = { "Duwa", "Qaidu", "Esen", "Khutulun", "Kebek", "Altan", "Timur", "Nilufar", "Buqa", "Saray", "Tarmashirin", "Ozbek" },
    [R_YUAN]      = { "Wenzhong", "Meilin", "Guo", "Shou", "Yun", "Lan", "Bao", "Hua", "Ming", "Ling", "Jian", "Xiu" },
};

/* ------------------------------------------------------------ preferences */

static int profession_tag_bias(int prof, int tag)
{
    for (int i = 0; i < 8 && PROFESSIONS[prof].bias[i].tag >= 0; i++)
        if (PROFESSIONS[prof].bias[i].tag == tag) return PROFESSIONS[prof].bias[i].pct;
    return 0;
}

static int culture_tag_bias(int realm, int tag)
{
    if (realm < 0 || realm >= R_COUNT) return 0;
    for (int i = 0; i < 3 && CULTURE[realm][i].tag >= 0; i++)
        if (CULTURE[realm][i].tag == tag) return CULTURE[realm][i].pct;
    return 0;
}

static int tag_bias(const Npc *n, int tag)
{
    int base = (n->personalSet & TAGBIT(tag)) ? n->personal[tag] : profession_tag_bias(n->profession, tag);
    return base + culture_tag_bias(n->realm, tag);
}

int npc_bias(const struct World *w, const Npc *n, int good)
{
    (void)w;
    if (good_is_coin(good)) return 0;
    int best = 0;
    for (int t = 0; t < TAG_COUNT; t++) {
        if (!good_has_tag(good, (Tag)t)) continue;
        int b = tag_bias(n, t);
        if (abs(b) > abs(best)) best = b;
    }
    if (GOODS[good].origin == n->realm) best -= 25;
    if (best < -80) best = -80;
    if (best > 150) best = 150;
    return best;
}

bool npc_will_buy(const struct World *w, const Npc *n, int good)
{
    return !good_is_coin(good) && npc_bias(w, n, good) > -50;
}

static float npc_value(const struct World *w, const Npc *n, int good)
{
    return GOODS[good].value * (1.0f + npc_bias(w, n, good) / 100.0f);
}

int npc_rate_bonus(const Npc *n)
{
    return n->reputation < 0 ? 0 : (n->reputation > NPC_MAX_REP_BONUS ? NPC_MAX_REP_BONUS : n->reputation);
}

int npc_sell_price(const struct World *w, const Npc *n, int good)
{
    if (good_is_coin(good)) return GOODS[good].value;
    int p = (int)ceilf(npc_value(w, n, good) * (1.15f - npc_rate_bonus(n) / 100.0f));
    return p < 1 ? 1 : p;
}

int npc_buy_price(const struct World *w, const Npc *n, int good)
{
    if (good_is_coin(good)) return GOODS[good].value;
    int p = (int)floorf(npc_value(w, n, good) * (0.85f + npc_rate_bonus(n) / 100.0f));
    return p < 1 ? 1 : p;
}

void npc_likes_text(const struct World *w, const Npc *n, char *likes, int likesLen, char *dislikes, int dislikesLen)
{
    (void)w;
    int bias[TAG_COUNT];
    for (int t = 0; t < TAG_COUNT; t++) bias[t] = (t == TAG_COIN) ? 0 : tag_bias(n, t);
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
            n->realm = city->realm;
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
            snprintf(n->name, sizeof(n->name), "%s", NAMES[city->realm][ni]);

            /* One or two personal quirks that override the profession. */
            static const int QUIRK[4] = { -50, -30, 30, 50 };
            int quirks = rng_range(&r, 1, 2);
            for (int q = 0; q < quirks; q++) {
                int tag;
                do tag = rng_range(&r, 0, TAG_COUNT - 1); while (tag == TAG_COIN);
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
static int pick_good_with_tag(Rng *r, int tag, int realm)
{
    float weights[GOOD_COUNT], sum = 0;
    for (int g = COIN_COUNT; g < GOOD_COUNT; g++) {
        weights[g] = 0;
        if (!good_has_tag(g, (Tag)tag)) continue;
        if (tag != TAG_ANIMAL && good_has_tag(g, TAG_ANIMAL)) continue;
        float wgt = GOODS[g].origin == realm ? 5.0f : (GOODS[g].origin == NO_REALM ? 3.0f : 1.0f);
        wgt *= 60.0f / (60.0f + GOODS[g].value);
        weights[g] = wgt;
        sum += wgt;
    }
    if (sum <= 0) return -1;
    float x = rng_float(r) * sum;
    for (int g = COIN_COUNT; g < GOOD_COUNT; g++) {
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

void npc_restock(const struct World *w, Npc *n, int day)
{
    bool marketDay = city_days_to_market(w, n->city, day) == 0;
    if (n->stockDay == day) return;
    if (n->stockDay >= 0 && day - n->stockDay < npc_restock_every(n) && !marketDay) return;
    n->stockDay = day;
    memset(&n->stock, 0, sizeof(n->stock));

    const Profession *p = &PROFESSIONS[n->profession];
    Rng r = { mix(n->seed, (uint32_t)day) };
    int budget = (int)(p->wealth * (0.7f + 0.6f * rng_float(&r)) * (marketDay ? 1.4f : 1.0f));

    /* Goods first, then coin with what the budget leaves. */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < 10 && (p->rules[i].good >= 0 || p->rules[i].tag >= 0); i++) {
            const StockRule *rule = &p->rules[i];
            bool coin = rule->good >= 0 && good_is_coin(rule->good);
            if (coin != (pass == 1)) continue;

            /* Liked categories are stocked more heavily. */
            int bias = rule->good >= 0 ? npc_bias(w, n, rule->good) : tag_bias(n, rule->tag);
            int maxQ = coin ? rule->max : (int)roundf(rule->max * (1.0f + bias / 100.0f));
            if (maxQ < rule->min) maxQ = rule->min;
            int qty = rng_range(&r, rule->min, maxQ);

            for (int u = 0; u < qty; u++) {
                int g = rule->good >= 0 ? rule->good : pick_good_with_tag(&r, rule->tag, n->realm);
                if (g < 0 || GOODS[g].value > budget) continue;
                n->stock.count[g]++;
                budget -= GOODS[g].value;
            }
        }
    }
    if (inv_purse(&n->stock) < 10) n->stock.count[GOOD_PENNY] += 10; /* never flat broke */
}
