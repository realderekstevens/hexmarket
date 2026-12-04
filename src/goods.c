/* goods.c - goods catalogue (c. 1300 trade goods) and inventory helpers. */
#include "goods.h"
#include "world.h"

#define T(x) TAGBIT(TAG_##x)

const Good GOODS[GOOD_COUNT] = {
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

    [GOOD_PACKHORSE]  = { "Packhorse",         300,  0.0f, T(ANIMAL),    60, 2 },
    [GOOD_CAMEL]      = { "Camel",             450,  0.0f, T(ANIMAL),    90, 1 },
};

static const char *TAG_NAMES[TAG_COUNT] = {
    "food", "drink", "spices", "cloth", "luxury", "metal", "tools", "weapons", "armour",
    "books", "medicine", "dyes", "religious", "timber", "animals", "coins", "gems", "furs",
    "ceramics", "household",
};

const char *tag_name(Tag t) { return TAG_NAMES[t]; }
bool good_has_tag(int good, Tag t) { return (GOODS[good].tags & TAGBIT(t)) != 0; }
bool good_is_coin(int good) { return good < COIN_COUNT; }

int inv_purse(const Inventory *inv)
{
    int v = 0;
    for (int g = 0; g < COIN_COUNT; g++) v += inv->count[g] * GOODS[g].value;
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

int inv_upkeep_per_day(const Inventory *inv)
{
    int u = MERCHANT_UPKEEP;
    for (int g = 0; g < GOOD_COUNT; g++) u += inv->count[g] * GOODS[g].upkeep;
    return u;
}

int inv_goods_value(const Inventory *inv)
{
    int v = 0;
    for (int g = COIN_COUNT; g < GOOD_COUNT; g++) v += inv->count[g] * GOODS[g].value;
    return v;
}
