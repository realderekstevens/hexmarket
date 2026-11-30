/* trade.c - deal quotes and settlement. */
#include "trade.h"

#include <string.h>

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
    for (int g = COIN_COUNT; g < GOOD_COUNT; g++) {
        if (b->buy[g] || b->sell[g]) q.empty = false;
        q.buyTotal += b->buy[g] * npc_sell_price(w, n, g);
        q.sellTotal += b->sell[g] * npc_buy_price(w, n, g);
        if (b->sell[g] && !npc_will_buy(w, n, g)) q.refused = true;
        if (b->buy[g] < 0 || b->sell[g] < 0 || b->buy[g] > n->stock.count[g] || b->sell[g] > player->count[g]) q.available = false;
        after.count[g] += b->buy[g] - b->sell[g];
    }
    q.net = q.buyTotal - q.sellTotal;
    q.weightAfter = inv_weight(&after);
    q.capacityAfter = inv_capacity(&after);
    q.playerCanPay = q.net <= 0 || inv_purse(player) >= q.net;
    q.npcCanPay = q.net >= 0 || inv_purse(&n->stock) >= -q.net;
    q.fits = q.weightAfter <= q.capacityAfter + 0.001f;
    q.ok = !q.empty && q.available && !q.refused && q.playerCanPay && q.npcCanPay && q.fits;
    return q;
}

bool trade_execute(const struct World *w, Npc *n, Inventory *player, Basket *b, DealQuote *out)
{
    DealQuote q = trade_quote(w, n, player, b);
    return trade_execute_at(w, n, player, b, q.net, out);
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
