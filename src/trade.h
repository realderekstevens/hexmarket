/* trade.h - pricing a basket of goods between the player and an NPC, and
 * settling it.
 *
 * Coins are goods and can be put in the basket like any other: buy[] holds
 * the trader's coins coming to you, sell[] yours going to them. A basket with
 * no coins settles automatically (whoever owes pays from their purse,
 * re-minted afterwards). Once coins are in it, they move exactly as placed
 * and the deal goes through only if your side is worth at least theirs;
 * trade_balance fills in the coins for an even deal. */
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
    int net;                /* goods only: > 0 you pay, < 0 they pay */
    int coinsIn, coinsOut;  /* value of the coins you offer / they offer */
    bool hasCoins;          /* coins are in the basket: no automatic settling */
    int gap;                /* their side minus yours; > 0 you're short, < 0 you overpay */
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
/* Replaces the basket's coins with ones that make the deal even at the
 * quoted prices: the payer's fewest coins covering the amount, and change
 * from the other side if they overshoot. Returns false, with no coins in the
 * basket, if the coins on hand can't do it. */
bool trade_balance(const struct World *w, const Npc *n, const Inventory *player, Basket *b);

/* Fingerprint of a basket, to notice when it changes. */
uint32_t trade_basket_sig(const Basket *b);

/* Same, but settles at a haggled balance instead of the quoted one. */
bool trade_execute_at(const struct World *w, Npc *n, Inventory *player, Basket *b, int net, DealQuote *out);

#endif
