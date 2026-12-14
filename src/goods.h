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
    GOOD_COUNT
} GoodId;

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

extern const Good GOODS[GOOD_COUNT];

const char *tag_name(Tag t);
bool good_has_tag(int good, Tag t);
bool good_is_coin(int good);

/* What the merchant eats per day on the road, in pennies. */
#define MERCHANT_UPKEEP 1

/* Base capacity of a merchant on foot, before pack animals. */
#define BASE_CARRY 20

typedef struct Inventory {
    int count[GOOD_COUNT];
    int fixedCapacity;      /* > 0: a ship's hold, whose capacity is this whatever
                             * animals it holds (0 for a caravan) */
} Inventory;

int   inv_purse(const Inventory *inv);          /* total coin value, pennies */
void  inv_set_purse(Inventory *inv, int value); /* re-mint as ducats/groats/pennies */
float inv_weight(const Inventory *inv);
int   inv_capacity(const Inventory *inv);
int   inv_goods_value(const Inventory *inv);    /* base value of non-coin goods */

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
