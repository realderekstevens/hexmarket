/* trade.c - deal quotes and settlement. */
#include "trade.h"

#include <string.h>

int trade_spot_count(const Basket *b, const int *concealed, const Inventory *npcStock, const Inventory *player, int good, TradeSpot spot)
{
    switch (spot) {
    case SPOT_THEIR_GOODS: return npcStock->count[good] - b->buy[good];
    case SPOT_THEIR_OFFER: return b->buy[good];
    case SPOT_YOUR_GOODS:  return player->count[good] - b->sell[good] - concealed[good];
    case SPOT_YOUR_OFFER:  return b->sell[good];
    case SPOT_CONCEALED:   return concealed[good];
    default: return 0;
    }
}

bool trade_move_allowed(int good, TradeSpot from, TradeSpot to)
{
    switch (from) {
    case SPOT_THEIR_GOODS: return to == SPOT_THEIR_OFFER;
    case SPOT_THEIR_OFFER: return to == SPOT_THEIR_GOODS;
    case SPOT_YOUR_GOODS:  return to == SPOT_YOUR_OFFER || (to == SPOT_CONCEALED && !good_is_coin(good));
    case SPOT_YOUR_OFFER:  return to == SPOT_YOUR_GOODS;
    case SPOT_CONCEALED:   return to == SPOT_YOUR_GOODS;
    default: return false;
    }
}

int trade_move(Basket *b, int *concealed, const Inventory *npcStock, const Inventory *player, int good, TradeSpot from, TradeSpot to, int count)
{
    if (count <= 0 || !trade_move_allowed(good, from, to)) return 0;
    int have = trade_spot_count(b, concealed, npcStock, player, good, from);
    int n = count < have ? count : have;
    if (n <= 0) return 0;
    /* Each spot except the two inventories is a counter; the inventories are
     * whatever the counters leave. */
    int *slot[SPOT_COUNT] = { NULL, &b->buy[good], NULL, &b->sell[good], &concealed[good] };
    if (slot[from]) *slot[from] -= n;
    if (slot[to]) *slot[to] += n;
    return n;
}

uint32_t trade_basket_sig(const Basket *b)
{
    uint32_t h = 2166136261u;
    const unsigned char *p = (const unsigned char *)b;
    for (size_t i = 0; i < sizeof(*b); i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

DealQuote trade_quote(const struct World *w, const Npc *n, const Inventory *player, const Basket *b)
{
    DealQuote q = { 0 };
    q.empty = true;
    q.available = true;
    Inventory after = *player;
    for (int g = 0; g < COIN_COUNT; g++) {
        if (b->buy[g] || b->sell[g]) q.hasCoins = true;
        q.coinsIn += b->sell[g] * GOODS[g].value;
        q.coinsOut += b->buy[g] * GOODS[g].value;
        if (b->buy[g] < 0 || b->sell[g] < 0 || b->buy[g] > n->stock.count[g] || b->sell[g] > player->count[g]) q.available = false;
        after.count[g] += b->buy[g] - b->sell[g];
    }
    for (int g = COIN_COUNT; g < GOOD_COUNT; g++) {
        if (b->buy[g] || b->sell[g]) q.empty = false;
        q.buyTotal += b->buy[g] * npc_sell_price(w, n, g);
        q.sellTotal += b->sell[g] * npc_buy_price(w, n, g);
        if (b->sell[g] && !npc_will_buy(w, n, g)) q.refused = true;
        if (b->buy[g] < 0 || b->sell[g] < 0 || b->buy[g] > n->stock.count[g] || b->sell[g] > player->count[g]) q.available = false;
        after.count[g] += b->buy[g] - b->sell[g];
    }
    q.net = q.buyTotal - q.sellTotal;
    q.gap = (q.buyTotal + q.coinsOut) - (q.sellTotal + q.coinsIn);
    q.weightAfter = inv_weight(&after);
    q.capacityAfter = inv_capacity(&after);
    if (q.hasCoins) {
        /* The coins are the payment: availability covers both purses, and
         * the trader takes the deal only if your side is worth at least theirs. */
        q.playerCanPay = q.gap <= 0;
        q.npcCanPay = true;
    } else {
        q.playerCanPay = q.net <= 0 || inv_purse(player) >= q.net;
        q.npcCanPay = q.net >= 0 || inv_purse(&n->stock) >= -q.net;
    }
    q.fits = q.weightAfter <= q.capacityAfter + 0.001f;
    q.ok = !q.empty && q.available && !q.refused && q.playerCanPay && q.npcCanPay && q.fits;
    return q;
}

/* Coins as placed; the deal goes through if it is short by at most
 * allowedGap (0 at their price, more after a haggle). */
static bool execute_coins(const struct World *w, Npc *n, Inventory *player, Basket *b, int allowedGap, DealQuote *out)
{
    DealQuote q = trade_quote(w, n, player, b);
    q.playerCanPay = q.gap <= allowedGap;
    q.ok = !q.empty && q.available && !q.refused && q.playerCanPay && q.fits;
    if (out) *out = q;
    if (!q.ok) return false;
    for (int g = 0; g < GOOD_COUNT; g++) {   /* goods and coins exactly as placed */
        int d = b->buy[g] - b->sell[g];
        player->count[g] += d;
        n->stock.count[g] -= d;
    }
    if (q.buyTotal + q.sellTotal >= TRADE_REP_MIN_VALUE) n->reputation++;
    memset(b, 0, sizeof(*b));
    return true;
}

bool trade_execute(const struct World *w, Npc *n, Inventory *player, Basket *b, DealQuote *out)
{
    DealQuote q = trade_quote(w, n, player, b);
    if (!q.hasCoins) return trade_execute_at(w, n, player, b, q.net, out);
    return execute_coins(w, n, player, b, 0, out);
}

OfferResult trade_offer(const struct World *w, Npc *n, Inventory *player, Basket *b, Haggle *h, int day, DealQuote *out)
{
    DealQuote q = trade_quote(w, n, player, b);
    if (out) *out = q;
    if (q.empty || !q.available || q.refused || !q.fits) return OFFER_INVALID;
    int price = h->active ? h->counter : q.net;
    int offer = q.hasCoins ? q.coinsIn - q.coinsOut : price;

    if (offer >= price) {   /* covers their price */
        bool done = q.hasCoins ? execute_coins(w, n, player, b, q.net - price, out) : trade_execute_at(w, n, player, b, price, out);
        if (!done) return OFFER_INVALID;
        h->active = false;
        return OFFER_ACCEPTED;
    }
    if (!haggle_willing(n)) return OFFER_FIXED;
    if (n->haggleLockDay == day) return OFFER_TIRED;
    if (!h->active) haggle_begin(h, n, q.net, q.buyTotal + q.sellTotal);
    switch (haggle_offer(h, n, offer)) {
    case HAGGLE_ACCEPT:
        if (!execute_coins(w, n, player, b, q.net - h->agreed, out)) return OFFER_INVALID;
        return OFFER_ACCEPTED;
    case HAGGLE_INSULTED: return OFFER_INSULTED;
    case HAGGLE_WALK_AWAY:
        n->haggleLockDay = day;
        return OFFER_WALK_AWAY;
    default: return OFFER_COUNTER;
    }
}

/* Pays exactly `amount` from coins[] (1, 10, 100 d) using the largest coins
 * first; with denominations that divide each other this finds an exact
 * payment whenever one exists. */
static bool pay_exact(const int *have, int amount, int *out)
{
    for (int g = COIN_COUNT - 1; g >= 0; g--) {
        int v = GOODS[g].value;
        out[g] = amount / v < have[g] ? amount / v : have[g];
        amount -= out[g] * v;
    }
    return amount == 0;
}

bool trade_balance(const struct World *w, const Npc *n, const Inventory *player, Basket *b)
{
    Basket goods = *b;
    for (int g = 0; g < COIN_COUNT; g++) goods.buy[g] = goods.sell[g] = 0;
    return trade_balance_to(w, n, player, b, trade_quote(w, n, player, &goods).net);
}

bool trade_balance_to(const struct World *w, const Npc *n, const Inventory *player, Basket *b, int net)
{
    (void)w;
    for (int g = 0; g < COIN_COUNT; g++) b->buy[g] = b->sell[g] = 0;
    if (net == 0) return true;
    bool playerPays = net > 0;
    int amount = playerPays ? net : -net;
    const int *payer = playerPays ? player->count : n->stock.count;
    const int *payee = playerPays ? n->stock.count : player->count;

    /* The payer's coins: least overpayment that the payee can make change
     * for, then fewest coins. Ducats and groats are enumerated, pennies fill. */
    const int D = GOOD_DUCAT, G = GOOD_GROAT, P = GOOD_PENNY;
    int maxD = payer[D] < amount / 100 + 1 ? payer[D] : amount / 100 + 1;
    int maxG = payer[G] < amount / 10 + 1 ? payer[G] : amount / 10 + 1;
    int best[COIN_COUNT] = { 0 }, bestChange[COIN_COUNT] = { 0 }, bestOver = -1, bestCoins = 0;
    for (int d = 0; d <= maxD; d++) {
        for (int gr = 0; gr <= maxG; gr++) {
            int rest = amount - d * 100 - gr * 10;
            int p = rest > 0 ? rest : 0;
            if (p > payer[P]) continue;
            int over = d * 100 + gr * 10 + p - amount;
            int change[COIN_COUNT] = { 0 };
            if (over > 0 && !pay_exact(payee, over, change)) continue;
            int coins = d + gr + p + change[0] + change[1] + change[2];
            if (bestOver < 0 || over < bestOver || (over == bestOver && coins < bestCoins)) {
                bestOver = over;
                bestCoins = coins;
                best[D] = d; best[G] = gr; best[P] = p;
                memcpy(bestChange, change, sizeof change);
            }
        }
    }
    if (bestOver < 0) return false;
    int *payerSide = playerPays ? b->sell : b->buy;
    int *payeeSide = playerPays ? b->buy : b->sell;
    for (int g = 0; g < COIN_COUNT; g++) { payerSide[g] = best[g]; payeeSide[g] = bestChange[g]; }
    return true;
}

bool trade_execute_at(const struct World *w, Npc *n, Inventory *player, Basket *b, int net, DealQuote *out)
{
    DealQuote q = trade_quote(w, n, player, b);
    q.net = net;
    q.playerCanPay = net <= 0 || inv_purse(player) >= net;
    q.npcCanPay = net >= 0 || inv_purse(&n->stock) >= -net;
    q.ok = !q.empty && q.available && !q.refused && q.playerCanPay && q.npcCanPay && q.fits;
    if (out) *out = q;
    if (!q.ok) return false;

    for (int g = COIN_COUNT; g < GOOD_COUNT; g++) {
        int d = b->buy[g] - b->sell[g];
        player->count[g] += d;
        n->stock.count[g] -= d;
    }
    inv_set_purse(player, inv_purse(player) - q.net);
    inv_set_purse(&n->stock, inv_purse(&n->stock) + q.net);
    if (q.buyTotal + q.sellTotal >= TRADE_REP_MIN_VALUE) n->reputation++;
    memset(b, 0, sizeof(*b));
    return true;
}
