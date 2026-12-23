/* goods.c - goods catalogue (c. 1300 trade goods) and inventory helpers. */
#include "goods.h"
#include "pack.h"
#include <math.h>
#include <ctype.h>
#include <stdio.h>

#include <stdlib.h>
#include <string.h>
#include "world.h"

#define T(x) TAGBIT(TAG_##x)

Good GOODS[GOOD_COUNT] = {
    /*                     name               value  weight  tags                          carry upkeep */
    [GOOD_PENNY]      = { "Copper pennies",      1,  0.0f, T(COIN),     0 },
    [GOOD_GROAT]      = { "Silver groats",      10,  0.0f, T(COIN),     0 },
    [GOOD_DUCAT]      = { "Gold ducats",       100,  0.0f, T(COIN),     0 },

    [GOOD_GRAIN]      = { "Grain",               8, 10.0f, T(FOOD),     0 },
    [GOOD_BREAD]      = { "Bread",               2,  1.0f, T(FOOD),     0 },
    [GOOD_SALT]       = { "Salt",               10,  6.0f, T(FOOD) | T(HOUSEHOLD),     0 },
    [GOOD_SALT_FISH]  = { "Salted herring",     12,  4.0f, T(FOOD),        0 },
    [GOOD_OLIVE_OIL]  = { "Olive oil",          20,  8.0f, T(FOOD) | T(HOUSEHOLD),  0 },
    [GOOD_SUGAR]      = { "Cane sugar",         60,  4.0f, T(FOOD) | T(LUXURY),     0 },

    [GOOD_WINE]       = { "Wine",               30, 12.0f, T(DRINK),     0 },
    [GOOD_ALE]        = { "Ale",                12, 12.0f, T(DRINK),    0 },
    [GOOD_TEA]        = { "Tea",                90,  2.0f, T(DRINK) | T(LUXURY),       0 },

    [GOOD_PEPPER]     = { "Pepper",            120,  1.0f, T(SPICE) | T(LUXURY),     0 },
    [GOOD_CINNAMON]   = { "Cinnamon",          140,  1.0f, T(SPICE) | T(LUXURY),  0 },
    [GOOD_SAFFRON]    = { "Saffron",           200,  1.0f, T(SPICE) | T(DYE) | T(LUXURY),  0 },
    [GOOD_INCENSE]    = { "Frankincense",       70,  1.0f, T(RELIGIOUS) | T(SPICE),     0 },

    [GOOD_RAW_WOOL]   = { "Raw wool",           15,  8.0f, T(CLOTH),    0 },
    [GOOD_WOOL_CLOTH] = { "Flemish cloth",      45,  6.0f, T(CLOTH),     0 },
    [GOOD_LINEN]      = { "Linen",              30,  4.0f, T(CLOTH) | T(HOUSEHOLD),        0 },
    [GOOD_COTTON]     = { "Cotton",             25,  5.0f, T(CLOTH),   0 },
    [GOOD_SILK]       = { "Silk",              250,  2.0f, T(CLOTH) | T(LUXURY),       0 },

    [GOOD_INDIGO]     = { "Indigo",            110,  1.0f, T(DYE),  0 },
    [GOOD_ALUM]       = { "Alum",               25,  6.0f, T(DYE),  0 },

    [GOOD_FURS]       = { "Sable furs",         90,  3.0f, T(FUR) | T(LUXURY),      0 },
    [GOOD_AMBER]      = { "Baltic amber",       80,  1.0f, T(GEM) | T(LUXURY),        0 },
    [GOOD_PEARLS]     = { "Gulf pearls",       300,  0.5f, T(GEM) | T(LUXURY),  0 },

    [GOOD_IRON]       = { "Iron bars",          18, 10.0f, T(METAL),        0 },
    [GOOD_COPPER]     = { "Copper ingots",      30,  8.0f, T(METAL),        0 },
    [GOOD_TOOLS]      = { "Tools",              35,  5.0f, T(TOOL) | T(METAL),     0 },
    [GOOD_SWORDS]     = { "Swords",             90,  4.0f, T(WEAPON) | T(METAL),      0 },
    [GOOD_MAIL]       = { "Mail hauberk",      160, 12.0f, T(ARMOR) | T(METAL),      0 },

    [GOOD_TIMBER]     = { "Timber",             12, 20.0f, T(TIMBER),      0 },
    [GOOD_GLASS]      = { "Venetian glass",     70,  3.0f, T(CERAMIC) | T(LUXURY),      0 },
    [GOOD_PORCELAIN]  = { "Porcelain",         180,  4.0f, T(CERAMIC) | T(LUXURY),       0 },

    [GOOD_PAPER]      = { "Paper",              40,  2.0f, T(BOOK),   0 },
    [GOOD_BOOKS]      = { "Illuminated books", 150,  3.0f, T(BOOK) | T(RELIGIOUS) | T(LUXURY), 0 },
    [GOOD_CANDLES]    = { "Beeswax candles",     6,  1.0f, T(RELIGIOUS) | T(HOUSEHOLD),      0 },
    [GOOD_HERBS]      = { "Medicinal herbs",    40,  1.0f, T(MEDICINE),     0 },

    /* The Hanse trade: Bergen's dried cod, Novgorod's wax cakes, Baltic
     * naval stores, Hamburg and Wismar beer, Livonian flax, Cornish tin. */
    [GOOD_STOCKFISH]  = { "Stockfish",          14,  3.0f, T(FOOD),                       0 },
    [GOOD_WAX]        = { "Wax",                20,  3.0f, T(RELIGIOUS) | T(HOUSEHOLD),   0 },
    [GOOD_PITCH]      = { "Pitch and tar",      10, 10.0f, T(TIMBER) | T(HOUSEHOLD),      0 },
    [GOOD_BEER]       = { "Beer",                8, 12.0f, T(DRINK),                      0 },
    [GOOD_FLAX]       = { "Flax",               12,  6.0f, T(CLOTH),                      0 },
    [GOOD_TIN]        = { "Tin",                35,  8.0f, T(METAL),                      0 },

    /* Face value is the coin's silver (or gold) in pennies of account. */
    [GOOD_LUBECK_SCHILLING]   = { "Lübeck schillings",   12, 0.0f, T(COIN), 0 },
    [GOOD_RHENISH_GULDEN]     = { "Rhenish gulden",     110, 0.0f, T(COIN), 0 },
    [GOOD_PRUSSIAN_SCHILLING] = { "Prussian schillings", 10, 0.0f, T(COIN), 0 },
    [GOOD_ORTUG]              = { "Swedish örtugs",       8, 0.0f, T(COIN), 0 },
    [GOOD_NOVGOROD_SILVER]    = { "Novgorod silver bars", 240, 0.0f, T(COIN), 0 },
    [GOOD_ENGLISH_GROAT]      = { "English groats",      16, 0.0f, T(COIN), 0 },
    [GOOD_FLEMISH_GROAT]      = { "Flemish groats",      10, 0.0f, T(COIN), 0 },

    /* The wasteland. Values are in dollars (d) of account. */
    [GOOD_BATTERY]        = { "Batteries",          12,  0.0f, T(COIN), 0 },
    [GOOD_SILVER_DOLLAR]  = { "Silver dollars",     60,  0.0f, T(COIN), 0 },
    [GOOD_SCRAP]          = { "Scrap metal",         6, 10.0f, T(METAL), 0 },
    [GOOD_COPPER_WIRE]    = { "Copper wire",        24,  4.0f, T(METAL) | T(ELECTRONICS), 0 },
    [GOOD_CIRCUITS]       = { "Circuit boards",     45,  1.0f, T(ELECTRONICS), 0 },
    [GOOD_SOLAR]          = { "Solar panels",      160, 12.0f, T(ELECTRONICS), 0 },
    [GOOD_ALTERNATOR]     = { "Alternators",        85,  8.0f, T(CAR_PART), 0 },
    [GOOD_RADIATOR]       = { "Radiators",          70, 10.0f, T(CAR_PART), 0 },
    [GOOD_SPARK_PLUGS]    = { "Spark plugs",        18,  1.0f, T(CAR_PART), 0 },
    [GOOD_CARBURETOR]     = { "Carburetors",        60,  4.0f, T(CAR_PART), 0 },
    [GOOD_TIRES]          = { "Tires",              40, 10.0f, T(CAR_PART), 0 },
    [GOOD_STEERING_WHEEL] = { "Steering wheels",    22,  4.0f, T(CAR_PART), 0 },
    [GOOD_HAND_TOOLS]     = { "Hand tools",         35,  5.0f, T(TOOL), 0 },
    [GOOD_DUCT_TAPE]      = { "Duct tape",          14,  1.0f, T(TOOL) | T(HOUSEHOLD), 0 },
    [GOOD_GASOLINE]       = { "Gasoline",           10,  6.0f, T(FUEL), 0 },
    [GOOD_CANNED_FOOD]    = { "Canned food",         9,  2.0f, T(FOOD), 0 },
    [GOOD_CORN]           = { "Corn",                5,  4.0f, T(FOOD), 0 },
    [GOOD_WATER]          = { "Clean water",         6,  5.0f, T(DRINK) | T(HOUSEHOLD), 0 },
    [GOOD_WHISKEY]        = { "Whiskey",            35,  4.0f, T(DRINK), 0 },
    [GOOD_COFFEE]         = { "Coffee",             60,  1.0f, T(DRINK) | T(LUXURY), 0 },
    [GOOD_ANTIBIOTICS]    = { "Antibiotics",       120,  0.5f, T(MEDICINE), 0 },
    [GOOD_IODINE]         = { "Iodine pills",       55,  0.5f, T(MEDICINE), 0 },
    [GOOD_SEEDS]          = { "Seed packets",       40,  1.0f, T(FOOD), 0 },
    [GOOD_JEANS]          = { "Blue jeans",         30,  2.0f, T(CLOTH), 0 },
    [GOOD_LEATHER_JACKET] = { "Leather jackets",    75,  4.0f, T(CLOTH) | T(ARMOR), 0 },
    [GOOD_RIFLE]          = { "Hunting rifles",    180,  6.0f, T(WEAPON), 0 },
    [GOOD_PAPERBACKS]     = { "Paperbacks",          8,  1.0f, T(BOOK), 0 },
    [GOOD_MANUALS]        = { "Repair manuals",     65,  2.0f, T(BOOK) | T(TOOL), 0 },
    [GOOD_GUITAR]         = { "Guitars",           140,  5.0f, T(LUXURY), 0 },
    [GOOD_DIRT_BIKE]      = { "Dirt bike",         450,  0.0f, T(VEHICLE), 60, 1 },

    [GOOD_PACKHORSE]  = { "Packhorse",         300,  0.0f, T(ANIMAL),    60, 2 },
    [GOOD_CAMEL]      = { "Camel",             450,  0.0f, T(ANIMAL),    90, 1 },
};

static const char *TAG_NAMES[TAG_COUNT] = {
    "food", "drink", "spices", "cloth", "luxury", "metal", "tools", "weapons", "armour",
    "books", "medicine", "dyes", "religious", "timber", "animals", "coins", "gems", "furs",
    "ceramics", "household", "electronics", "car parts", "fuel", "vehicles",
};

void goods_use_world(const World *w)
{
    GOODS[GOOD_PENNY].name = world_is_wasteland(w) ? "Loose rounds" : "Copper pennies";
}

const char *tag_name(Tag t) { return TAG_NAMES[t]; }
bool good_has_tag(int good, Tag t) { return (GOODS[good].tags & TAGBIT(t)) != 0; }
bool good_is_coin(int good) { return good >= 0 && good < GOOD_COUNT && (GOODS[good].tags & TAGBIT(TAG_COIN)) != 0; }

int inv_purse(const Inventory *inv)
{
    int v = 0;
    for (int g = 0; g < GOOD_COUNT; g++) if (good_is_coin(g)) v += inv->count[g] * GOODS[g].value;
    return v;
}

void inv_set_purse(Inventory *inv, int value)
{
    if (value < 0) value = 0;
    inv->count[GOOD_DUCAT] = value / 100;
    inv->count[GOOD_GROAT] = (value % 100) / 10;
    inv->count[GOOD_PENNY] = value % 10;
}

float inv_weight(const Inventory *inv)
{
    float w = 0;
    for (int g = 0; g < GOOD_COUNT; g++) w += inv->count[g] * GOODS[g].weight;
    return w;
}

int inv_capacity(const Inventory *inv)
{
    if (inv->fixedCapacity > 0) return inv->fixedCapacity;
    int c = BASE_CARRY;
    for (int g = 0; g < GOOD_COUNT; g++) c += inv->count[g] * GOODS[g].carry;
    return c;
}

bool inv_fits(const Inventory *inv)
{
    return inv_weight(inv) <= (float)inv_capacity(inv) + 0.001f && (!inv->pack || pack_would_hold(inv->pack, inv));
}

int inv_upkeep_per_day(const Inventory *inv)
{
    int u = MERCHANT_UPKEEP;
    for (int g = 0; g < GOOD_COUNT; g++) u += inv->count[g] * GOODS[g].upkeep;
    return u;
}

int inv_goods_value(const Inventory *inv)
{
    int v = 0;
    for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g))
        for (int t = 0; t < TIER_COUNT; t++) v += inv_tier(inv, g, t) * tier_price(GOODS[g].value, t);
    return v;
}

/* ------------------------------------------------------------ item tiers */

static const char *TIER_NAMES[TIER_COUNT] = { "Common", "Rare", "Epic", "Legendary", "Mythic" };
static const float TIER_MULT[TIER_COUNT] = { 1.0f, 1.75f, 3.0f, 5.0f, 10.0f };

const char *tier_name(int t) { return t >= 0 && t < TIER_COUNT ? TIER_NAMES[t] : TIER_NAMES[0]; }
float tier_mult(int t) { return t >= 0 && t < TIER_COUNT ? TIER_MULT[t] : 1.0f; }
int tier_price(int price, int t) { return t <= 0 ? price : (int)lroundf(price * tier_mult(t)); }
bool good_has_tiers(int g) { return g >= 0 && g < GOOD_COUNT && !good_is_coin(g) && GOODS[g].carry <= 0; }

int inv_tier(const Inventory *inv, int g, int t)
{
    if (!good_has_tiers(g)) return t == 0 ? inv->count[g] : 0;
    int left = inv->count[g] > 0 ? inv->count[g] : 0;
    /* Finest first: a shrinking total loses Common, then Rare, and so on. */
    for (int k = TIER_COUNT - 1; k >= 1; k--) {
        int f = inv->fine[g][k] > 0 ? inv->fine[g][k] : 0;
        if (f > left) f = left;
        if (k == t) return f;
        left -= f;
    }
    return left;
}

void inv_tiers_normalise(Inventory *inv)
{
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (!good_has_tiers(g)) { memset(inv->fine[g], 0, sizeof inv->fine[g]); continue; }
        int f[TIER_COUNT];
        for (int t = 1; t < TIER_COUNT; t++) f[t] = inv_tier(inv, g, t);
        for (int t = 1; t < TIER_COUNT; t++) inv->fine[g][t] = f[t];
        inv->fine[g][0] = 0;
    }
}

void inv_add_tier(Inventory *inv, int g, int t, int n)
{
    if (n <= 0) return;
    if (!good_has_tiers(g)) t = 0;
    if (t > 0) {   /* settle first, so stale fine counts can't swallow these */
        int f[TIER_COUNT];
        for (int k = 1; k < TIER_COUNT; k++) f[k] = inv_tier(inv, g, k);
        for (int k = 1; k < TIER_COUNT; k++) inv->fine[g][k] = f[k];
        inv->fine[g][t] += n;
    }
    inv->count[g] += n;
}

int inv_take_tier(Inventory *inv, int g, int t, int n)
{
    int have = inv_tier(inv, g, t);
    if (n > have) n = have;
    if (n <= 0) return 0;
    if (t > 0) {
        int f[TIER_COUNT];
        for (int k = 1; k < TIER_COUNT; k++) f[k] = inv_tier(inv, g, k);
        for (int k = 1; k < TIER_COUNT; k++) inv->fine[g][k] = f[k];
        inv->fine[g][t] -= n;
    }
    inv->count[g] -= n;
    return n;
}

int inv_take_any(Inventory *inv, int g, int n, int *moved)
{
    int done = 0;
    if (moved) memset(moved, 0, sizeof(int) * TIER_COUNT);
    for (int t = 0; t < TIER_COUNT && done < n; t++) {
        int k = inv_take_tier(inv, g, t, n - done);
        if (moved) moved[t] = k;
        done += k;
    }
    return done;
}

/* ------------------------------------------------ paying with coins */

/* Which sums up to maxSum the coins can make exactly. Coin kinds are tried
 * largest first, so a sum keeps the way with big coins. from[s] is the kind
 * last added to reach s (walk back s -= worth[from[s]]). */
static void coins_reach(const int *have, const int *worth, int maxSum, char *reach, signed char *from)
{
    int order[GOOD_COUNT], n = 0;
    for (int g = 0; g < GOOD_COUNT; g++) if (worth[g] > 0 && have[g] > 0) order[n++] = g;
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && worth[order[j]] > worth[order[j - 1]]; j--) { int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
    int *used = calloc((size_t)maxSum + 1, sizeof(int));
    memset(reach, 0, (size_t)maxSum + 1);
    reach[0] = 1;
    for (int s = 0; s <= maxSum; s++) from[s] = -1;
    for (int i = 0; i < n; i++) {
        int g = order[i], v = worth[g];
        memset(used, 0, ((size_t)maxSum + 1) * sizeof(int));
        for (int s = v; s <= maxSum; s++)
            if (!reach[s] && reach[s - v] && used[s - v] < have[g]) {
                reach[s] = 1;
                used[s] = used[s - v] + 1;
                from[s] = (signed char)g;
            }
    }
    free(used);
}

static void coins_walk(const int *worth, const signed char *from, int s, int *out)
{
    memset(out, 0, sizeof(int) * GOOD_COUNT);
    while (s > 0 && from[s] >= 0) { out[from[s]]++; s -= worth[from[s]]; }
}

static int max_worth(const int *have, const int *worth)
{
    int m = 0;
    for (int g = 0; g < GOOD_COUNT; g++) if (have[g] > 0 && worth[g] > m) m = worth[g];
    return m;
}

bool coins_settle(const int *payer, const int *payee, const int *worth, int amount, bool mint, int *pay, int *change)
{
    memset(pay, 0, sizeof(int) * GOOD_COUNT);
    memset(change, 0, sizeof(int) * GOOD_COUNT);
    if (amount <= 0) return amount == 0;
    long total = 0;
    for (int g = 0; g < GOOD_COUNT; g++) if (worth[g] > 0) total += (long)payer[g] * worth[g];
    if (total < amount) return false;
    int mw = max_worth(payer, worth);
    int top = amount + mw;
    char *reach = malloc((size_t)top + 1), *back = malloc((size_t)mw + 1);
    signed char *from = malloc((size_t)top + 1), *backFrom = malloc((size_t)mw + 1);
    coins_reach(payer, worth, top, reach, from);
    coins_reach(payee, worth, mw, back, backFrom);
    int best = -1;
    for (int s = amount; s <= top && best < 0; s++) if (reach[s] && back[s - amount]) best = s;
    bool ok = best >= 0;
    if (ok) {
        coins_walk(worth, from, best, pay);
        coins_walk(worth, backFrom, best - amount, change);
    } else if (mint) {
        for (int s = amount; s <= top && best < 0; s++) if (reach[s]) best = s;
        if (best >= 0) {
            ok = true;
            coins_walk(worth, from, best, pay);
            int over = best - amount, give = over;
            while (give > 0 && !back[give]) give--;      /* the change they have... */
            coins_walk(worth, backFrom, give, change);
            change[GOOD_PENNY] += over - give;           /* ...and the rest in new pennies */
        }
    }
    free(reach); free(back); free(from); free(backFrom);
    return ok;
}

static void face_worth(int *worth)
{
    for (int g = 0; g < GOOD_COUNT; g++) worth[g] = good_is_coin(g) ? GOODS[g].value : 0;
}

/* Change in `amount` from the kinds of coin in `kinds` (largest first), the
 * rest in pennies. */
static void give_change(Inventory *inv, int amount, const int *kinds)
{
    for (;;) {
        int best = -1;
        for (int g = 0; g < GOOD_COUNT; g++)
            if (kinds[g] > 0 && good_is_coin(g) && GOODS[g].value <= amount && (best < 0 || GOODS[g].value > GOODS[best].value)) best = g;
        if (best < 0 || best == GOOD_PENNY) break;
        inv->count[best] += amount / GOODS[best].value;
        amount %= GOODS[best].value;
    }
    inv->count[GOOD_PENNY] += amount;
}

bool inv_pay(Inventory *inv, int amount)
{
    if (amount <= 0) return amount == 0;
    int worth[GOOD_COUNT], none[GOOD_COUNT] = { 0 }, pay[GOOD_COUNT], change[GOOD_COUNT];
    face_worth(worth);
    if (!coins_settle(inv->count, none, worth, amount, true, pay, change)) return false;
    int kinds[GOOD_COUNT];
    memcpy(kinds, inv->count, sizeof kinds);
    int over = -amount;
    for (int g = 0; g < GOOD_COUNT; g++) { inv->count[g] -= pay[g]; over += pay[g] * worth[g]; }
    give_change(inv, over, kinds);
    return true;
}

void inv_receive(Inventory *inv, int amount, int coin)
{
    if (amount <= 0) return;
    int kinds[GOOD_COUNT] = { 0 };
    if (coin >= 0 && good_is_coin(coin)) kinds[coin] = 1;
    else memcpy(kinds, inv->count, sizeof kinds);
    give_change(inv, amount, kinds);
}

const char *good_in_text(int g, char *buf, int len)
{
    snprintf(buf, len, "%s", GOODS[g].name);
    bool proper = g == GOOD_WOOL_CLOTH || g == GOOD_GLASS || g == GOOD_AMBER || g == GOOD_PEARLS;
    if (!proper) buf[0] = (char)tolower((unsigned char)buf[0]);
    return buf;
}
