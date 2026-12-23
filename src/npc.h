/* npc.h - townsfolk: professions, personal preferences, stock and prices.
 *
 * What an NPC will pay for a good is layered:
 *   1. their profession's bias per tag (a blacksmith likes metal)
 *   2. their own quirks, which override the profession for that tag
 *   3. their realm's culture (Mamluk Egypt is short of timber)
 *   4. goods made in their own realm are cheaper (-25%)
 * The strongest bias among the good's tags wins. */
#ifndef NPC_H
#define NPC_H

#include <stdbool.h>
#include <stdint.h>
#include "goods.h"

struct World;

typedef enum ProfessionId {
    PROF_MERCHANT, PROF_BLACKSMITH, PROF_WEAVER, PROF_FARMER, PROF_INNKEEPER,
    PROF_APOTHECARY, PROF_PRIEST, PROF_SCRIBE, PROF_SOLDIER, PROF_JEWELLER,
    PROF_HORSE_TRADER, PROF_COUNT
} ProfessionId;

/* Which set of professions a world's traders follow. Both use the same
 * eleven places (a blacksmith's place is the wasteland's mechanic), so
 * portraits, figures and saves work the same way. */
typedef enum TradeBook { TRADES_MEDIEVAL, TRADES_WASTELAND } TradeBook;

#define NPC_MAX_ITIN 5

/* What happened at a stall since you last looked (see workshop.h; not saved). */
typedef struct WorkLog {
    int days;
    int made[GOOD_COUNT], used[GOOD_COUNT];
    int sold, bought;       /* pennies taken from and paid to the townsfolk */
    int finer;              /* units a jeweller polished up a tier */
} WorkLog;

typedef struct Npc {
    char name[24];
    int profession;
    uint8_t book;           /* TradeBook, from the world */
    int city;               /* index into World.cities */
    int realm;
    int8_t personal[TAG_COUNT];
    uint32_t personalSet;   /* TAGBIT mask of tags with a personal quirk */
    int reputation;         /* goes up with every deal */
    float politics_x, politics_y; /* reserved for the political grid, -1..1 */

    /* Trading temperament (percentages), in the spirit of the design sheet:
     *   frugal       - how far below their asking price they'll ever go
     *   haggle       - patience for back-and-forth (0 = fixed prices)
     *   closeToDeal  - offers this close to their price are simply accepted
     *   reachingDeal - how far they move towards you with each counter
     *   turnover     - how quickly their stock sells through and refreshes */
    uint8_t frugal, haggle, closeToDeal, reachingDeal, turnover;
    int haggleLockDay;      /* walked away from haggling on this day; -1 = none */
    int adviceDay;          /* gave you advice on this day; -1 = none (not saved) */
    uint8_t look;           /* portrait style, from the realm (RealmDef.look) */
    int8_t mood;            /* -100..100, see looks.h; fades by half each day */
    int moodDay;            /* day the mood was last settled; -1 = never */
    uint8_t daysMask;       /* weekdays at their stall, bit 0 = Monday */

    /* Travelling traders tour a loop of cities: `stay` days in each, then
     * the road to the next. `city` is their home capital; `realm` their home,
     * so they carry (and sell cheaply) their homeland's goods. */
    bool lawful;            /* won't touch contraband */
    bool snitch;            /* buys contraband, then reports you */
    bool traveller;
    int itinCount;
    int itin[NPC_MAX_ITIN];     /* city indices */
    int legDays[NPC_MAX_ITIN];  /* road days from itin[i] to itin[i+1] (wrapping) */
    int stay;
    int phase;
    uint32_t seed;
    int stockDay;           /* day the stock was last rolled; -1 = never */
    Inventory stock;
    WorkLog log;            /* their days since you last looked */
} Npc;

const char *profession_name(int p);             /* the medieval name (art files go by it) */
const char *npc_trade_name(const Npc *n);       /* what they call themselves: "Blacksmith", "Mechanic" */

/* Fill World.npcs and each city's NPC range. */
void npcs_generate(struct World *w, uint32_t seed);

/* The calendar: day 1 is Friday 1 January 1300. */
int  world_weekday(int day);                /* 0 = Monday .. 6 = Sunday */
const char *weekday_name(int weekday);
int  city_days_to_market(const struct World *w, int city, int day); /* 0 = today */

bool npc_present(const struct World *w, const Npc *n, int day);  /* stall open (city traders) */

/* Where a trader is on `day`: a city index, or -1 on the road. For travellers,
 * *daysLeft is how long they'll stay and *next where they go after. */
int  npc_city_on(const struct World *w, const Npc *n, int day, int *daysLeft, int *next);
/* Is this trader trading in `city` today? Covers both kinds. */
bool npc_trading_in(const struct World *w, const Npc *n, int city, int day);

/* Append one travelling trader per realm (call after npcs_generate). */
void travellers_generate(struct World *w, uint32_t seed);
int  npc_restock_every(const Npc *n);       /* days between deliveries */

/* Refresh stock when the trader's restock interval has passed, or on their
 * city's market day (with a fuller stall). Otherwise stock carries over. */
void npc_restock(const struct World *w, Npc *n, int day);

/* Reputation narrows a trader's margins: each point is 1% better on both
 * buying and selling, up to NPC_MAX_REP_BONUS. */
#define NPC_MAX_REP_BONUS 10

/* Standing with a trader, from reputation: deals raise it, insults and
 * walk-aways lower it. Each level brings better rates (above), more patience
 * for haggling, finer stock, and a gift when you reach it. */
typedef enum Regard { REGARD_STRANGER, REGARD_CUSTOMER, REGARD_REGULAR, REGARD_FRIEND, REGARD_CONFIDANT, REGARD_COUNT } Regard;
int npc_regard(const Npc *n);
const char *regard_name(int regard);
int regard_threshold(int regard);   /* reputation where it begins */
int  npc_rate_bonus(const Npc *n);                              /* percent */

int  npc_bias(const struct World *w, const Npc *n, int good);  /* percent */
bool npc_will_buy(const struct World *w, const Npc *n, int good);
int  npc_sell_price(const struct World *w, const Npc *n, int good); /* NPC sells to you */
int  npc_buy_price(const struct World *w, const Npc *n, int good);  /* NPC buys from you */
/* Percent better terms you get from a trader at a Hanse Kontor (0 elsewhere). */
int  npc_kontor_bonus(const struct World *w, const Npc *n);
/* A traveller's road days between the stops of its round (after roads are laid). */
void npc_plan_legs(const struct World *w, Npc *n);

/* "Loves spices, dyes" / "Dislikes weapons" style summaries. */
void npc_likes_text(const struct World *w, const Npc *n, char *likes, int likesLen, char *dislikes, int dislikesLen);

#endif
