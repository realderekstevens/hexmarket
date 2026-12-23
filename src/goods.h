/* goods.h - the goods catalogue, item tags, and inventories.
 *
 * Every good has a base value in pennies (d), a weight, and a set of tags that
 * NPC preferences key off. Where a good comes from (and is cheaper) belongs to
 * each world (WorldDef.origin). Coins are goods too: pennies, groats and ducats. */
#ifndef GOODS_H
#define GOODS_H

#include <stdbool.h>
#include <stdint.h>

typedef enum Tag {
    TAG_FOOD, TAG_DRINK, TAG_SPICE, TAG_CLOTH, TAG_LUXURY, TAG_METAL, TAG_TOOL,
    TAG_WEAPON, TAG_ARMOR, TAG_BOOK, TAG_MEDICINE, TAG_DYE, TAG_RELIGIOUS,
    TAG_TIMBER, TAG_ANIMAL, TAG_COIN, TAG_GEM, TAG_FUR, TAG_CERAMIC, TAG_HOUSEHOLD,
    TAG_OLD_COUNT,          /* the medieval worlds' tags end here (their traders' quirks are rolled from these) */
    TAG_ELECTRONICS = TAG_OLD_COUNT, TAG_CAR_PART, TAG_FUEL, TAG_VEHICLE,
    TAG_COUNT
} Tag;

#define TAGBIT(t) (1u << (t))

typedef enum GoodId {
    GOOD_PENNY, GOOD_GROAT, GOOD_DUCAT,          /* coins first */
    GOOD_GRAIN, GOOD_BREAD, GOOD_SALT, GOOD_SALT_FISH, GOOD_OLIVE_OIL, GOOD_SUGAR,
    GOOD_WINE, GOOD_ALE, GOOD_TEA,
    GOOD_PEPPER, GOOD_CINNAMON, GOOD_SAFFRON, GOOD_INCENSE,
    GOOD_RAW_WOOL, GOOD_WOOL_CLOTH, GOOD_LINEN, GOOD_COTTON, GOOD_SILK,
    GOOD_INDIGO, GOOD_ALUM,
    GOOD_FURS, GOOD_AMBER, GOOD_PEARLS,
    GOOD_IRON, GOOD_COPPER, GOOD_TOOLS, GOOD_SWORDS, GOOD_MAIL,
    GOOD_TIMBER, GOOD_GLASS, GOOD_PORCELAIN,
    GOOD_PAPER, GOOD_BOOKS, GOOD_CANDLES, GOOD_HERBS,
    GOOD_PACKHORSE, GOOD_CAMEL,
    /* Added for the Hanse world. New goods go at the end so the numbers of
     * older ones (and old saves) stay put; each world lists what it has. */
    GOOD_STOCKFISH, GOOD_WAX, GOOD_PITCH, GOOD_BEER, GOOD_FLAX, GOOD_TIN,
    /* The Hanse realms' own coins: commodities whose worth floats like any
     * good's (see coins.h). */
    GOOD_LUBECK_SCHILLING, GOOD_RHENISH_GULDEN, GOOD_PRUSSIAN_SCHILLING, GOOD_ORTUG,
    GOOD_NOVGOROD_SILVER, GOOD_ENGLISH_GROAT, GOOD_FLEMISH_GROAT,
    /* The wasteland (Apocalypse Trader Tycoon). Its small change is
     * GOOD_PENNY, under the name of loose rounds (goods_use_world). */
    GOOD_BATTERY, GOOD_SILVER_DOLLAR,
    GOOD_SCRAP, GOOD_COPPER_WIRE, GOOD_CIRCUITS, GOOD_SOLAR,
    GOOD_ALTERNATOR, GOOD_RADIATOR, GOOD_SPARK_PLUGS, GOOD_CARBURETOR, GOOD_TIRES, GOOD_STEERING_WHEEL,
    GOOD_HAND_TOOLS, GOOD_DUCT_TAPE, GOOD_GASOLINE,
    GOOD_CANNED_FOOD, GOOD_CORN, GOOD_WATER, GOOD_WHISKEY, GOOD_COFFEE,
    GOOD_ANTIBIOTICS, GOOD_IODINE, GOOD_SEEDS,
    GOOD_JEANS, GOOD_LEATHER_JACKET, GOOD_RIFLE, GOOD_PAPERBACKS, GOOD_MANUALS, GOOD_GUITAR,
    GOOD_DIRT_BIKE,
    GOOD_COUNT
} GoodId;

#define GOOD_WASTE_FIRST GOOD_BATTERY
#define GOOD_WASTE_LAST GOOD_DIRT_BIKE
#define COIN_COUNT 3     /* the first three goods are Earth's coins; realm coins come later (good_is_coin) */
#define NO_REALM (-1)

typedef struct Good {
    const char *name;
    int value;          /* base value in pennies */
    float weight;       /* per unit; capacity is in the same units */
    uint32_t tags;      /* TAGBIT mask */
    int carry;          /* extra capacity per unit (pack animals) */
    int upkeep;         /* pennies per day on the road (pack animals) */
} Good;

extern Good GOODS[GOOD_COUNT];      /* only goods_use_world changes it */
struct World;
/* Small change goes by another name in the wasteland: call when a world is loaded for play. */
void goods_use_world(const struct World *w);

const char *tag_name(Tag t);
bool good_has_tag(int good, Tag t);
bool good_is_coin(int good);

/* What the merchant eats per day on the road, in pennies. */
#define MERCHANT_UPKEEP 1

/* Base capacity of a merchant on foot, before pack animals. */
#define BASE_CARRY 20

/* Item tiers: any unit of a good (not coins or animals) may be finer than
 * usual and worth more. Inventories keep the total in count[] and the finer
 * units in fine[good][tier] (tier >= 1; [0] unused); the rest are Common.
 * Code that only adds and removes totals keeps working: when a total drops
 * below its fine units, the lowest fine tiers go first (see inv_tier). */
typedef enum Tier { TIER_COMMON, TIER_RARE, TIER_EPIC, TIER_LEGENDARY, TIER_MYTHIC, TIER_COUNT } Tier;

typedef struct Inventory {
    int count[GOOD_COUNT];
    int fixedCapacity;      /* > 0: a ship's hold, whose capacity is this whatever
                             * animals it holds (0 for a caravan) */
    int fine[GOOD_COUNT][TIER_COUNT];
    const struct Pack *pack; /* stowed on a grid (pack.h), which must hold it too; NULL = weight alone counts */
} Inventory;

const char *tier_name(int tier);
float tier_mult(int tier);                      /* value multiplier: 1 .. 10 */
int   tier_price(int price, int tier);          /* a unit price at this tier */
bool  good_has_tiers(int good);                 /* not coins, not pack animals */
/* Units of a tier held, as the total allows (Common = what's left). */
int   inv_tier(const Inventory *inv, int good, int tier);
void  inv_add_tier(Inventory *inv, int good, int tier, int n);
int   inv_take_tier(Inventory *inv, int good, int tier, int n);   /* returns how many */
/* Takes n units, Common first then the finer tiers upward; moved[] (may be
 * NULL) gets how many of each tier left. Returns how many. */
int   inv_take_any(Inventory *inv, int good, int n, int *moved);
void  inv_tiers_normalise(Inventory *inv);      /* stores what inv_tier reports */

int   inv_purse(const Inventory *inv);          /* total coin value, pennies */
void  inv_set_purse(Inventory *inv, int value); /* re-mint as ducats/groats/pennies */
float inv_weight(const Inventory *inv);
int   inv_capacity(const Inventory *inv);
bool  inv_fits(const Inventory *inv);          /* within what it can carry */
int   inv_goods_value(const Inventory *inv);    /* base value of non-coin goods, tiers counted */

/* Paying with coins. worth[g] is what each coin counts for (0 = not a coin).
 * coins_settle picks the payer's coins for `amount`: exactly if the payee
 * can give change for the overshoot, else (mint) the least overshoot, with
 * change from the payee and any shortfall in new pennies. pay[] and
 * change[] get the coins moving each way. False if the payer can't reach
 * the amount (or, without mint, there's no exact way). */
bool  coins_settle(const int *payer, const int *payee, const int *worth, int amount, bool mint, int *pay, int *change);
/* Pays `amount` d at face value (yards, crews, fines take coin by its metal):
 * the least overshoot, change in coins of kinds you hold or pennies. False
 * (nothing paid) if the purse is short. */
bool  inv_pay(Inventory *inv, int amount);
/* Receives `amount` d at face value in `coin` (and pennies); coin < 0: in the
 * largest kind of coin you hold. */
void  inv_receive(Inventory *inv, int amount, int coin);
int   inv_upkeep_per_day(const Inventory *inv); /* provisions for you and your animals */

/* A good's name inside a sentence: "salt", but "Flemish cloth". */
const char *good_in_text(int g, char *buf, int len);

#endif
