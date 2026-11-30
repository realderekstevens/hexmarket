/* trade.h - pricing a basket of goods between the player and an NPC, and
 * settling it. Coins are goods, but in a deal they only settle the
 * difference: whoever owes pays from their purse, re-minted afterwards. */
#ifndef TRADE_H
#define TRADE_H

#include <stdbool.h>
#include "goods.h"
#include "npc.h"

struct World;

typedef struct Basket {
    int buy[GOOD_COUNT];    /* from the NPC */
    int sell[GOOD_COUNT];   /* to the NPC */
} Basket;

typedef struct DealQuote {
    int buyTotal;           /* what the NPC asks for the goods you take */
    int sellTotal;          /* what the NPC offers for the goods you give */
    int net;                /* > 0: you pay; < 0: they pay */
    float weightAfter;
    int capacityAfter;
    bool empty;
    bool playerCanPay, npcCanPay, fits, refused;
    bool available;         /* basket counts are within both inventories */
    bool ok;                /* everything above checks out */
} DealQuote;

DealQuote trade_quote(const struct World *w, const Npc *n, const Inventory *player, const Basket *b);

/* Deals worth at least this much (bought + sold) earn a reputation point. */
#define TRADE_REP_MIN_VALUE 20

/* Applies the deal if it quotes ok. Returns false (and changes nothing) otherwise. */
bool trade_execute(const struct World *w, Npc *n, Inventory *player, Basket *b, DealQuote *out);
/* Fingerprint of a basket, to notice when it changes. */
uint32_t trade_basket_sig(const Basket *b);

/* Same, but settles at a haggled balance instead of the quoted one. */
bool trade_execute_at(const struct World *w, Npc *n, Inventory *player, Basket *b, int net, DealQuote *out);

#endif
