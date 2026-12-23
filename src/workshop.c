/* workshop.c - traders' trades, day by day. */
#include "workshop.h"
#include "world.h"
#include "coins.h"
#include "supply.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* A run turns inputs into an output; runs happen `perDay` times a day on
 * average (fractions roll). Inputs < 0 end the list. */
typedef struct Recipe { int in[2], inQty[2]; int out, outQty; float perDay; } Recipe;
/* Goods the trade uses up without making anything (an inn's guests, a
 * church's candles), per day; they earn `earn` pennies a day doing it. */
typedef struct Use { int good; float perDay; } Use;
typedef struct Trade {
    const char *line;
    Recipe r[2];
    Use use[2];
    int earn;
    bool polish;        /* jeweller: makes stones finer */
} Trade;

#define NONE { -1, -1 }, { 0, 0 }
#define R1(a, qa, out, qo, pd) { { GOOD_##a, -1 }, { qa, 0 }, GOOD_##out, qo, pd }
#define R2(a, qa, b, qb, out, qo, pd) { { GOOD_##a, GOOD_##b }, { qa, qb }, GOOD_##out, qo, pd }
#define R0(out, qo, pd) { { -1, -1 }, { 0, 0 }, GOOD_##out, qo, pd }
#define NO_R { { -1, -1 }, { 0, 0 }, -1, 0, 0 }
#define U(g, pd) { GOOD_##g, pd }
#define NO_U { -1, 0 }

static const Trade TRADES[PROF_COUNT] = {
    [PROF_MERCHANT]     = { "", { NO_R, NO_R }, { NO_U, NO_U }, 0, false },
    [PROF_BLACKSMITH]   = { "I work iron into tools and blades.",
                            { R2(IRON, 2, TIMBER, 1, TOOLS, 1, 0.5f), R1(IRON, 3, SWORDS, 1, 0.15f) }, { NO_U, NO_U }, 0, false },
    [PROF_WEAVER]       = { "My looms turn raw wool and flax into cloth.",
                            { R1(RAW_WOOL, 3, WOOL_CLOTH, 1, 0.5f), R1(FLAX, 3, LINEN, 1, 0.4f) }, { NO_U, NO_U }, 0, false },
    [PROF_FARMER]       = { "Grain from my fields, and wool off my sheep.",
                            { R0(GRAIN, 2, 1.0f), R0(RAW_WOOL, 1, 0.3f) }, { U(TOOLS, 0.03f), NO_U }, 0, false },
    [PROF_INNKEEPER]    = { "I brew from grain, and my guests eat and drink well.",
                            { R1(GRAIN, 2, ALE, 3, 0.5f), R1(GRAIN, 2, BEER, 3, 0.5f) }, { U(BREAD, 1.0f), U(ALE, 0.8f) }, 14, false },
    [PROF_APOTHECARY]   = { "Herbs and sugar go into my remedies.",
                            { NO_R, NO_R }, { U(HERBS, 0.8f), U(SUGAR, 0.2f) }, 10, false },
    [PROF_PRIEST]       = { "The church burns candles, and I make them from wax.",
                            { R1(WAX, 2, CANDLES, 3, 0.3f), NO_R }, { U(CANDLES, 0.5f), U(WINE, 0.2f) }, 6, false },
    [PROF_SCRIBE]       = { "Paper in, books out, by candlelight.",
                            { R1(PAPER, 3, BOOKS, 1, 0.25f), NO_R }, { U(CANDLES, 0.3f), NO_U }, 4, false },
    [PROF_SOLDIER]      = { "", { NO_R, NO_R }, { U(ALE, 0.5f), U(BEER, 0.5f) }, 0, false },
    [PROF_JEWELLER]     = { "I cut and polish stones: a fine one fetches ten times a plain one.",
                            { NO_R, NO_R }, { NO_U, NO_U }, 0, true },
    [PROF_HORSE_TRADER] = { "My horses eat grain, and now and then there's a foal.",
                            { R1(GRAIN, 6, PACKHORSE, 1, 0.05f), NO_R }, { U(GRAIN, 1.0f), NO_U }, 0, false },
};

static const Trade WASTELAND[PROF_COUNT] = {
    [PROF_MERCHANT]     = { "", { NO_R, NO_R }, { NO_U, NO_U }, 0, false },
    [PROF_BLACKSMITH]   = { "I turn scrap back into parts that run.",
                            { R2(SCRAP, 3, COPPER_WIRE, 1, ALTERNATOR, 1, 0.2f), R1(SCRAP, 4, RADIATOR, 1, 0.2f) }, { U(DUCT_TAPE, 0.2f), NO_U }, 0, false },
    [PROF_WEAVER]       = { "I stitch old clothes into better ones.",
                            { R0(JEANS, 1, 0.3f), NO_R }, { U(DUCT_TAPE, 0.2f), NO_U }, 0, false },
    [PROF_FARMER]       = { "Corn, mostly. It grows where nothing else will.",
                            { R0(CORN, 3, 1.0f), R0(SEEDS, 1, 0.1f) }, { U(GASOLINE, 0.3f), U(HAND_TOOLS, 0.03f) }, 0, false },
    [PROF_INNKEEPER]    = { "I run a still out back, and folks come in hungry.",
                            { R1(CORN, 5, WHISKEY, 1, 0.4f), NO_R }, { U(CANNED_FOOD, 1.0f), U(WATER, 0.8f) }, 16, false },
    [PROF_APOTHECARY]   = { "I patch people up, when there's anything to do it with.",
                            { NO_R, NO_R }, { U(ANTIBIOTICS, 0.15f), U(IODINE, 0.25f) }, 32, false },
    [PROF_PRIEST]       = { "I keep a library and a soup kitchen, in that order.",
                            { NO_R, NO_R }, { U(CANNED_FOOD, 0.6f), U(WATER, 0.6f) }, 10, false },
    [PROF_SCRIBE]       = { "I solder old boards into panels, and listen for anybody out there.",
                            { R2(CIRCUITS, 2, COPPER_WIRE, 1, SOLAR, 1, 0.12f), NO_R }, { NO_U, NO_U }, 4, false },
    [PROF_SOLDIER]      = { "", { NO_R, NO_R }, { U(WHISKEY, 0.2f), U(CANNED_FOOD, 0.6f) }, 12, false },
    [PROF_JEWELLER]     = { "I buy the old world, one piece at a time.", { NO_R, NO_R }, { NO_U, NO_U }, 0, false },
    [PROF_HORSE_TRADER] = { "I build bikes out of what other folks give up on.",
                            { R2(SCRAP, 6, TIRES, 2, DIRT_BIKE, 1, 0.04f), NO_R }, { U(GASOLINE, 0.5f), NO_U }, 30, false },
};

static const Trade *trade_in(const World *w, int prof)
{
    return w->def && w->def->tradeBook == TRADES_WASTELAND ? &WASTELAND[prof] : &TRADES[prof];
}

static uint32_t hash3(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
static float roll(uint32_t a, uint32_t b, uint32_t c) { return (hash3(a, b, c) >> 8) / 16777216.0f; }

/* A recipe whose goods this world doesn't have is skipped (ale in the Hanse). */
static bool recipe_ok(const World *w, const Recipe *r)
{
    if (r->out < 0 || !world_has_good(w, r->out)) return false;
    for (int i = 0; i < 2; i++) if (r->in[i] >= 0 && !world_has_good(w, r->in[i])) return false;
    return true;
}

bool workshop_uses(const World *w, int prof, int g)
{
    if (prof < 0 || prof >= PROF_COUNT) return false;
    const Trade *t = trade_in(w, prof);
    for (int k = 0; k < 2; k++) {
        if (recipe_ok(w, &t->r[k])) for (int i = 0; i < 2; i++) if (t->r[k].in[i] == g) return true;
        if (t->use[k].good == g && world_has_good(w, g)) return true;
    }
    return t->polish && (good_has_tag(g, TAG_GEM));
}

bool workshop_makes(const World *w, int prof, int g)
{
    if (prof < 0 || prof >= PROF_COUNT) return false;
    for (int k = 0; k < 2; k++) if (recipe_ok(w, &trade_in(w, prof)->r[k]) && trade_in(w, prof)->r[k].out == g) return true;
    return false;
}

const char *workshop_line(const World *w, int prof)
{
    return prof >= 0 && prof < PROF_COUNT ? trade_in(w, prof)->line : "";
}

/* How many of an input they like to keep: a week of work. */
static int input_target(const World *w, const Npc *n, int g)
{
    const Trade *t = trade_in(w, n->profession);
    float need = 0;
    for (int k = 0; k < 2; k++) {
        const Recipe *r = &t->r[k];
        if (recipe_ok(w, r)) for (int i = 0; i < 2; i++) if (r->in[i] == g) need += r->inQty[i] * r->perDay * 7;
        if (t->use[k].good == g && world_has_good(w, g)) need += t->use[k].perDay * 7;
    }
    if (t->polish && good_has_tag(g, TAG_GEM)) need += 3;
    return (int)ceilf(need);
}

/* How many of an output they can sell from a stall before it piles up. */
static int output_cap(const World *w, const Npc *n, int g)
{
    const Trade *t = trade_in(w, n->profession);
    float made = 0;
    for (int k = 0; k < 2; k++) if (recipe_ok(w, &t->r[k]) && t->r[k].out == g) made += t->r[k].outQty * t->r[k].perDay;
    return made > 0 ? 4 + (int)ceilf(made * 10) : 0;
}

float workshop_price_k(const World *w, const Npc *n, int g, bool theySell)
{
    if (good_is_coin(g) || n->profession < 0 || n->profession >= PROF_COUNT) return 1.0f;
    int have = n->stock.count[g];
    int target = input_target(w, n, g);
    if (!theySell && target > 0) {   /* short of something their trade needs: they'll pay up */
        float r = fminf(1.0f, (float)have / target);
        return 1.0f + 0.35f * (1.0f - r);
    }
    int cap = output_cap(w, n, g);
    if (theySell && cap > 0) {       /* their own make piling up: cheaper */
        float r = (float)have / cap;
        float glut = fmaxf(0.0f, fminf(1.0f, (r - 0.5f) / 1.5f));
        return 1.0f - 0.25f * glut;
    }
    return 1.0f;
}

/* Town price of a good for a trader's dealings with the townsfolk. */
static int town_price(const World *w, const Npc *n, int g)
{
    int city = n->city >= 0 && n->city < w->cityCount ? n->city : -1;
    float v = city >= 0 ? town_worth(w, city, g) : (float)GOODS[g].value;
    int p = (int)lroundf(v);
    return p < 1 ? 1 : p;
}

static int coin_for(const World *w, const Npc *n) { return coin_of_realm(w, n->realm); }

/* Units made of an output at a tier: a master's hand now and then. */
static int craft_tier(const Npc *n, int day, int unit, int g)
{
    if (!good_has_tiers(g)) return TIER_COMMON;
    float x = roll(n->seed, (uint32_t)day, (uint32_t)(unit * 131 + g));
    if (x < 0.002f) return TIER_LEGENDARY;
    if (x < 0.012f) return TIER_EPIC;
    if (x < 0.09f) return TIER_RARE;
    return TIER_COMMON;
}

static int take(Npc *n, int g, int k, WorkLog *log)
{
    int moved[TIER_COUNT];
    int got = inv_take_any(&n->stock, g, k, moved);
    if (log) log->used[g] += got;
    return got;
}

/* Whole units from an average rate: 0.3 a day is 1 unit on about 3 days in 10. */
static int units(float perDay, const Npc *n, int day, int salt)
{
    int whole = (int)perDay;
    return whole + (roll(n->seed, (uint32_t)day, (uint32_t)salt) < perDay - whole ? 1 : 0);
}

void workshop_day(const World *w, Npc *n, int day, bool deliver, WorkLog *log)
{
    if (n->profession < 0 || n->profession >= PROF_COUNT) return;
    const Trade *t = trade_in(w, n->profession);
    if (log) log->days++;

    /* 1. The workshop runs as far as its inputs allow. */
    for (int k = 0; k < 2; k++) {
        const Recipe *r = &t->r[k];
        if (!recipe_ok(w, r)) continue;
        int runs = units(r->perDay, n, day, 11 + k);
        for (int run = 0; run < runs; run++) {
            bool can = true;
            for (int i = 0; i < 2; i++) if (r->in[i] >= 0 && n->stock.count[r->in[i]] < r->inQty[i]) can = false;
            if (!can) break;
            for (int i = 0; i < 2; i++) if (r->in[i] >= 0) take(n, r->in[i], r->inQty[i], log);
            for (int u = 0; u < r->outQty; u++) inv_add_tier(&n->stock, r->out, craft_tier(n, day, run * 8 + u, r->out), 1);
            if (log) log->made[r->out] += r->outQty;
        }
    }
    /* 2. What the trade uses up, and what it earns doing so. */
    for (int k = 0; k < 2; k++) {
        const Use *u = &t->use[k];
        if (u->good < 0 || !world_has_good(w, u->good)) continue;
        int q = units(u->perDay, n, day, 21 + k);
        if (q > 0) take(n, u->good, q, log);
    }
    if (t->earn > 0) { inv_receive(&n->stock, t->earn, coin_for(w, n)); if (log) log->sold += t->earn; }
    /* 3. A jeweller polishes a plain stone now and then: sometimes it comes out finer. */
    if (t->polish && roll(n->seed, (uint32_t)day, 31) < 0.35f) {
        for (int g = 0; g < GOOD_COUNT; g++) {
            if (!good_has_tag(g, TAG_GEM) || inv_tier(&n->stock, g, TIER_COMMON) <= 0) continue;
            float x = roll(n->seed, (uint32_t)day, (uint32_t)(41 + g));
            int tier = x < 0.02f ? TIER_LEGENDARY : x < 0.10f ? TIER_EPIC : x < 0.40f ? TIER_RARE : TIER_COMMON;
            if (tier > TIER_COMMON) {
                inv_take_tier(&n->stock, g, TIER_COMMON, 1);
                inv_add_tier(&n->stock, g, tier, 1);
                if (log) log->finer++;
            }
            break;
        }
    }
    /* 4. Townsfolk buy from the stall: a share of what's on it each day. */
    float share = 0.04f + n->turnover / 1000.0f;   /* 4-14% a day */
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (good_is_coin(g) || n->stock.count[g] <= 0 || GOODS[g].carry > 0) continue;
        if (input_target(w, n, g) > 0 && !workshop_makes(w, n->profession, g)) continue;   /* their inputs aren't for sale */
        int cap = output_cap(w, n, g);
        float s = share * (cap > 0 && n->stock.count[g] > cap ? 2.0f : 1.0f);
        int q = units(n->stock.count[g] * s, n, day, 1000 + g);
        if (q <= 0) continue;
        int moved[TIER_COUNT];
        q = inv_take_any(&n->stock, g, q, moved);
        int earned = 0;
        for (int tr = 0; tr < TIER_COUNT; tr++) earned += moved[tr] * tier_price(town_price(w, n, g), tr);
        inv_receive(&n->stock, earned, coin_for(w, n));
        if (log) log->sold += earned;
    }
    /* 5. Inputs running short: they buy from the town, as far as the purse goes. */
    for (int g = 0; g < GOOD_COUNT; g++) {
        int target = input_target(w, n, g);
        if (target <= 0 || !world_has_good(w, g) || n->stock.count[g] >= target / 2) continue;
        int want = target - n->stock.count[g], price = town_price(w, n, g);
        int afford = price > 0 ? inv_purse(&n->stock) / 3 / price : 0;   /* never more than a third of the purse */
        if (want > afford) want = afford;
        if (want <= 0 || !inv_pay(&n->stock, want * price)) continue;
        inv_add_tier(&n->stock, g, TIER_COMMON, want);
        if (log) log->bought += want * price;
    }
    /* 6. Deliveries every few days: their usual wares topped up (see npc_restock). */
    (void)deliver;
}

void workshop_news(const WorkLog *log, char *buf, int len)
{
    buf[0] = 0;
    if (!log || log->days <= 0) return;
    int best = -1, used = -1;
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (log->made[g] > 0 && (best < 0 || log->made[g] * GOODS[g].value > log->made[best] * GOODS[best].value)) best = g;
        if (log->used[g] > 0 && (used < 0 || log->used[g] * GOODS[g].value > log->used[used] * GOODS[used].value)) used = g;
    }
    char a[48], b[48];
    if (log->finer > 0) snprintf(buf, len, "Since you were here I've polished %d stone%s finer.", log->finer, log->finer == 1 ? "" : "s");
    else if (best >= 0 && used >= 0 && used != best)
        snprintf(buf, len, "Since you were here I've made %d %s, and used %d %s.", log->made[best], good_in_text(best, a, sizeof a),
                 log->used[used], good_in_text(used, b, sizeof b));
    else if (best >= 0) snprintf(buf, len, "Since you were here I've made %d %s.", log->made[best], good_in_text(best, a, sizeof a));
    else if (used >= 0) snprintf(buf, len, "Since you were here we've gone through %d %s.", log->used[used], good_in_text(used, b, sizeof b));
}
