#include <math.h>
/* trade.c - deal quotes and settlement. */
#include "trade.h"
#include "supply.h"
#include "coins.h"

#include <string.h>

int basket_tier(const int *total, const int (*fine)[TIER_COUNT], int g, int t)
{
    if (!good_has_tiers(g)) return t == 0 ? total[g] : 0;
    int sum = 0;
    for (int k = 1; k < TIER_COUNT; k++) sum += fine[g][k];
    return t == 0 ? total[g] - sum : fine[g][t];
}

int trade_spot_count(const Basket *b, const Inventory *concealed, const Inventory *npcStock, const Inventory *player, int good, int tier, TradeSpot spot)
{
    int buy = basket_tier(b->buy, b->buyFine, good, tier), sell = basket_tier(b->sell, b->sellFine, good, tier);
    switch (spot) {
    case SPOT_THEIR_GOODS: return inv_tier(npcStock, good, tier) - buy;
    case SPOT_THEIR_OFFER: return buy;
    case SPOT_YOUR_GOODS:  return inv_tier(player, good, tier) - sell - inv_tier(concealed, good, tier);
    case SPOT_YOUR_OFFER:  return sell;
    case SPOT_CONCEALED:   return inv_tier(concealed, good, tier);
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

int trade_move(Basket *b, Inventory *concealed, const Inventory *npcStock, const Inventory *player, int good, int tier, TradeSpot from, TradeSpot to, int count)
{
    if (!good_has_tiers(good)) tier = 0;
    if (count <= 0 || !trade_move_allowed(good, from, to)) return 0;
    int have = trade_spot_count(b, concealed, npcStock, player, good, tier, from);
    int n = count < have ? count : have;
    if (n <= 0) return 0;
    /* Each spot except the two inventories is a counter; the inventories are
     * whatever the counters leave. */
    for (int side = 0; side < 2; side++) {
        TradeSpot sp = side == 0 ? from : to;
        int d = side == 0 ? -n : n;
        if (sp == SPOT_THEIR_OFFER) { b->buy[good] += d; if (tier > 0) b->buyFine[good][tier] += d; }
        else if (sp == SPOT_YOUR_OFFER) { b->sell[good] += d; if (tier > 0) b->sellFine[good][tier] += d; }
        else if (sp == SPOT_CONCEALED) { if (d > 0) inv_add_tier(concealed, good, tier, d); else inv_take_tier(concealed, good, tier, -d); }
    }
    return n;
}

uint32_t trade_basket_sig(const Basket *b)
{
    uint32_t h = 2166136261u;
    const unsigned char *p = (const unsigned char *)b;
    for (size_t i = 0; i < sizeof(*b); i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

int trade_city(const Npc *n)
{
    return n->city;   /* residents' town; travellers value money as at home */
}

int trade_unit_price(const struct World *w, const Npc *n, int good, int tier, int index, bool theySell)
{
    int base = tier_price(theySell ? npc_sell_price(w, n, good) : npc_buy_price(w, n, good), tier);
    if (index <= 0 || good_is_coin(good)) return base;
    float k = expf((theySell ? 1.0f : -1.0f) * index / supply_depth(w, trade_city(n), good));
    int p = theySell ? (int)ceilf(base * k) : (int)floorf(base * k);
    return p < 1 && base >= 1 ? 1 : p;
}

DealQuote trade_quote(const struct World *w, const Npc *n, const Inventory *player, const Basket *b)
{
    DealQuote q = { 0 };
    q.empty = true;
    q.available = true;
    Inventory after = *player;
    int worth[GOOD_COUNT];
    coin_worths(w, trade_city(n), worth);
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (!good_is_coin(g)) continue;
        if (b->buy[g] || b->sell[g]) q.hasCoins = true;
        q.coinsIn += b->sell[g] * worth[g];
        q.coinsOut += b->buy[g] * worth[g];
        if (b->buy[g] < 0 || b->sell[g] < 0 || b->buy[g] > n->stock.count[g] || b->sell[g] > player->count[g]) q.available = false;
        after.count[g] += b->buy[g] - b->sell[g];
    }
    for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g)) {
        if (b->buy[g] || b->sell[g]) q.empty = false;
        int bi = 0, si = 0;   /* units so far: each slides the price on (finest first) */
        for (int t = TIER_COUNT - 1; t >= 0; t--) {   /* finer units at their tier's price */
            int bt = basket_tier(b->buy, b->buyFine, g, t), st = basket_tier(b->sell, b->sellFine, g, t);
            for (int u = 0; u < bt; u++) q.buyTotal += trade_unit_price(w, n, g, t, bi++, true);
            for (int u = 0; u < st; u++) q.sellTotal += trade_unit_price(w, n, g, t, si++, false);
            if (bt < 0 || st < 0 || bt > inv_tier(&n->stock, g, t) || st > inv_tier(player, g, t)) q.available = false;
        }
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
        q.playerCanPay = q.net <= 0 || purse_worth(w, trade_city(n), player) >= q.net;
        q.npcCanPay = q.net >= 0 || purse_worth(w, trade_city(n), &n->stock) >= -q.net;
    }
    q.fits = q.weightAfter <= q.capacityAfter + 0.001f;
    if (after.pack) {   /* the wasteland: it has to be stowed; giving things up is always fine */
        bool more = false;
        for (int g = 0; g < GOOD_COUNT; g++) more |= b->buy[g] > 0 && !good_is_coin(g);
        if (!more) q.fits = true;
        else if (q.fits && !inv_fits(&after)) { q.fits = false; q.noRoom = true; }
    }
    q.ok = !q.empty && q.available && !q.refused && q.playerCanPay && q.npcCanPay && q.fits;
    return q;
}

/* Moves the basket's goods (not coins unless withCoins) between the two
 * inventories, tier by tier. */
static void move_goods(Npc *n, Inventory *player, const Basket *b, bool withCoins)
{
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (good_is_coin(g)) {
            if (!withCoins) continue;
            int d = b->buy[g] - b->sell[g];
            player->count[g] += d;
            n->stock.count[g] -= d;
            continue;
        }
        for (int t = 0; t < TIER_COUNT; t++) {
            int bt = basket_tier(b->buy, b->buyFine, g, t), st = basket_tier(b->sell, b->sellFine, g, t);
            inv_add_tier(player, g, t, inv_take_tier(&n->stock, g, t, bt));
            inv_add_tier(&n->stock, g, t, inv_take_tier(player, g, t, st));
        }
    }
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
    move_goods(n, player, b, true);   /* goods and coins exactly as placed */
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

bool trade_balance(const struct World *w, const Npc *n, const Inventory *player, Basket *b)
{
    Basket goods = *b;
    for (int g = 0; g < GOOD_COUNT; g++) if (good_is_coin(g)) goods.buy[g] = goods.sell[g] = 0;
    return trade_balance_to(w, n, player, b, trade_quote(w, n, player, &goods).net);
}

bool trade_balance_to(const struct World *w, const Npc *n, const Inventory *player, Basket *b, int net)
{
    for (int g = 0; g < GOOD_COUNT; g++) if (good_is_coin(g)) b->buy[g] = b->sell[g] = 0;
    if (net == 0) return true;
    bool playerPays = net > 0;
    int worth[GOOD_COUNT], pay[GOOD_COUNT], change[GOOD_COUNT];
    coin_worths(w, trade_city(n), worth);
    /* The payer's coins with the least overpayment the payee can give change for. */
    if (!coins_settle(playerPays ? player->count : n->stock.count, playerPays ? n->stock.count : player->count,
                      worth, playerPays ? net : -net, false, pay, change)) return false;
    int *payerSide = playerPays ? b->sell : b->buy;
    int *payeeSide = playerPays ? b->buy : b->sell;
    for (int g = 0; g < GOOD_COUNT; g++) if (good_is_coin(g)) { payerSide[g] = pay[g]; payeeSide[g] = change[g]; }
    return true;
}

bool trade_execute_at(const struct World *w, Npc *n, Inventory *player, Basket *b, int net, DealQuote *out)
{
    DealQuote q = trade_quote(w, n, player, b);
    q.net = net;
    q.playerCanPay = net <= 0 || purse_worth(w, trade_city(n), player) >= net;
    q.npcCanPay = net >= 0 || purse_worth(w, trade_city(n), &n->stock) >= -net;
    q.ok = !q.empty && q.available && !q.refused && q.playerCanPay && q.npcCanPay && q.fits;
    if (out) *out = q;
    if (!q.ok) return false;

    move_goods(n, player, b, false);
    /* Settle in coin: the payer's coins, change from the other side (and new
     * pennies if they're short of change). */
    if (q.net != 0) {
        int worth[GOOD_COUNT], pay[GOOD_COUNT], change[GOOD_COUNT];
        coin_worths(w, trade_city(n), worth);
        Inventory *payer = q.net > 0 ? player : &n->stock, *payee = q.net > 0 ? &n->stock : player;
        coins_settle(payer->count, payee->count, worth, q.net > 0 ? q.net : -q.net, true, pay, change);
        for (int g = 0; g < GOOD_COUNT; g++) {
            if (!good_is_coin(g)) continue;
            payer->count[g] += change[g] - pay[g];
            payee->count[g] += pay[g] - change[g];
            if (payee->count[g] < 0) payee->count[g] = 0;   /* minted change */
        }
    }
    if (q.buyTotal + q.sellTotal >= TRADE_REP_MIN_VALUE) n->reputation++;
    memset(b, 0, sizeof(*b));
    return true;
}
