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

typedef struct Npc {
    char name[24];
    int profession;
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
    uint8_t daysMask;       /* weekdays at their stall, bit 0 = Monday */
    uint32_t seed;
    int stockDay;           /* day the stock was last rolled; -1 = never */
    Inventory stock;
} Npc;

const char *profession_name(int p);

/* Fill World.npcs and each city's NPC range. */
void npcs_generate(struct World *w, uint32_t seed);

/* The calendar: day 1 is Friday 1 January 1300. */
int  world_weekday(int day);                /* 0 = Monday .. 6 = Sunday */
const char *weekday_name(int weekday);
int  city_days_to_market(const struct World *w, int city, int day); /* 0 = today */

bool npc_present(const struct World *w, const Npc *n, int day);
int  npc_restock_every(const Npc *n);       /* days between deliveries */

/* Refresh stock when the trader's restock interval has passed, or on their
 * city's market day (with a fuller stall). Otherwise stock carries over. */
void npc_restock(const struct World *w, Npc *n, int day);

/* Reputation narrows a trader's margins: each point is 1% better on both
 * buying and selling, up to NPC_MAX_REP_BONUS. */
#define NPC_MAX_REP_BONUS 10
int  npc_rate_bonus(const Npc *n);                              /* percent */

int  npc_bias(const struct World *w, const Npc *n, int good);  /* percent */
bool npc_will_buy(const struct World *w, const Npc *n, int good);
int  npc_sell_price(const struct World *w, const Npc *n, int good); /* NPC sells to you */
int  npc_buy_price(const struct World *w, const Npc *n, int good);  /* NPC buys from you */

/* "Loves spices, dyes" / "Dislikes weapons" style summaries. */
void npc_likes_text(const struct World *w, const Npc *n, char *likes, int likesLen, char *dislikes, int dislikesLen);

#endif
