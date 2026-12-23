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
#include "haggle.h"

struct World;

typedef struct Basket {
    int buy[GOOD_COUNT];    /* from the NPC */
    int sell[GOOD_COUNT];   /* to the NPC */
    /* Of those, the finer units by tier (>= 1; [0] unused), as in Inventory;
     * the rest are Common. Coins and animals have none. */
    int buyFine[GOOD_COUNT][TIER_COUNT];
    int sellFine[GOOD_COUNT][TIER_COUNT];
} Basket;

/* Units of a tier on one side of a basket. */
int basket_tier(const int *total, const int (*fine)[TIER_COUNT], int good, int tier);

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
    bool noRoom;            /* light enough, but there's no room in the pack */
    bool available;         /* basket counts are within both inventories */
    bool ok;                /* everything above checks out */
} DealQuote;

DealQuote trade_quote(const struct World *w, const Npc *n, const Inventory *player, const Basket *b);

/* Prices slide within a deal: the i-th unit of a good (0 = first) you buy
 * from them costs more, the i-th you sell them fetches less, by the town's
 * market depth (supply_depth), so a lot moves the price as it lands. */
int trade_unit_price(const struct World *w, const Npc *n, int good, int tier, int index, bool theySell);


/* Deals worth at least this much (bought + sold) earn a reputation point. */
#define TRADE_REP_MIN_VALUE 20

/* Applies the deal if it quotes ok. Returns false (and changes nothing) otherwise. */
bool trade_execute(const struct World *w, Npc *n, Inventory *player, Basket *b, DealQuote *out);
/* Replaces the basket's coins with ones that make the deal even at the
 * quoted prices: the payer's fewest coins covering the amount, and change
 * from the other side if they overshoot. Returns false, with no coins in the
 * basket, if the coins on hand can't do it. */
bool trade_balance(const struct World *w, const Npc *n, const Inventory *player, Basket *b);
/* Same, but even at `net` (> 0 you pay) instead of the quoted price, e.g. a
 * haggled counter-offer. */
bool trade_balance_to(const struct World *w, const Npc *n, const Inventory *player, Basket *b, int net);

/* What happens when you press Offer. */
typedef enum OfferResult {
    OFFER_ACCEPTED,     /* the deal is done */
    OFFER_COUNTER,      /* short: they come down a bit (h->counter) */
    OFFER_INSULTED,     /* far too short: they come down less, patience drops faster */
    OFFER_WALK_AWAY,    /* out of patience: no more haggling with them today */
    OFFER_FIXED,        /* short, and they never haggle */
    OFFER_TIRED,        /* short, and they've already walked away today */
    OFFER_INVALID       /* nothing to trade, refused goods, too heavy, coins you lack */
} OfferResult;

/* Puts the offer on the table to them. With no coins in the basket you offer
 * their current price, settled automatically. With coins, the coins are your
 * offer: if they cover the price (their counter while haggling) the deal is
 * done; if not, haggle_offer decides, beginning a haggle over these goods if
 * none is running. On acceptance the goods and coins move and the basket
 * empties. */
OfferResult trade_offer(const struct World *w, Npc *n, Inventory *player, Basket *b, Haggle *h, int day, DealQuote *out);

/* The places a good can sit on the trading screen. */
typedef enum TradeSpot { SPOT_THEIR_GOODS, SPOT_THEIR_OFFER, SPOT_YOUR_GOODS, SPOT_YOUR_OFFER, SPOT_CONCEALED, SPOT_COUNT } TradeSpot;

/* How many of a good at a tier sit in a spot right now. concealed holds goods kept
 * out of the trader's sight; they stay in your pack but can't be offered. */
int trade_spot_count(const Basket *b, const Inventory *concealed, const Inventory *npcStock, const Inventory *player, int good, int tier, TradeSpot spot);
/* Whether goods may move from one spot to another: each inventory with its
 * own offer, and your goods with Concealed (not coins). */
bool trade_move_allowed(int good, TradeSpot from, TradeSpot to);
/* Moves up to count of a good; returns how many moved. Clicks and drags both
 * come through here. Prices, weight and the law are checked by trade_quote. */
int trade_move(Basket *b, Inventory *concealed, const Inventory *npcStock, const Inventory *player, int good, int tier, TradeSpot from, TradeSpot to, int count);

/* Fingerprint of a basket, to notice when it changes. */
uint32_t trade_basket_sig(const Basket *b);

/* Same, but settles at a haggled balance instead of the quoted one. */
bool trade_execute_at(const struct World *w, Npc *n, Inventory *player, Basket *b, int net, DealQuote *out);
/* The town whose money values a trader's coins (see coins.h). */
int  trade_city(const Npc *n);

#endif
