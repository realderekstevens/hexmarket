/* test_economy.c - headless checks for world building, NPCs, stock and prices.
 * Run: ./build/test_economy [city]   (prints that city's market when given) */
#include "world.h"
#include "goods.h"
#include "npc.h"
#include "trade.h"
#include "workshop.h"
#include "travel.h"
#include "save.h"
#include "haggle.h"
#include "law.h"
#include "earth.h"
#include "dialogue.h"
#include "looks.h"
#include "vessel.h"
#include "hydro.h"
#include "supply.h"
#include "coins.h"
#include "mint.h"
#include "works.h"
#include "people.h"
#include "shipping.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "raymath.h"

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void dump_city(World *w, int c)
{
    City *city = &w->cities[c];
    printf("== %s (%s)\n", city->name, w->realms[city->realm].name);
    for (int i = 0; i < city->npcCount; i++) {
        Npc *n = &w->npcs[city->firstNpc + i];
        npc_restock(w, n, 1);
        char likes[128], dislikes[128];
        npc_likes_text(w, n, likes, sizeof likes, dislikes, sizeof dislikes);
        printf("  %-12s %-12s purse %5d d | likes: %s | dislikes: %s\n", n->name, profession_name(n->profession),
               inv_purse(&n->stock), likes, dislikes);
        for (int g = COIN_COUNT; g < GOOD_COUNT; g++)
            if (n->stock.count[g])
                printf("      %2d x %-18s sells %4d  buys %4d  bias %+d%%\n", n->stock.count[g], GOODS[g].name,
                       npc_sell_price(w, n, g), npc_buy_price(w, n, g), npc_bias(w, n, g));
    }
}

/* Baskets built from plain totals mean Common goods: drop the trader's finer units. */
static void untier(Inventory *inv) { memset(inv->fine, 0, sizeof inv->fine); }

int main(int argc, char **argv)
{
    /* Use the shipped 0.125 degree data when it's there. */
    earth_init(ASSETS_DIR "/earth/earth_0125.bin", NULL);
    printf("  terrain data: %s\n", earth_has_tier1() ? "tier 1 (0.125 deg)" : "built-in 0.5 deg");
    if (earth_has_tier1()) {
        EarthSample ev = earth_sample(27.988f, 86.925f), mt = earth_sample(11.35f, 142.2f), lon = earth_sample(51.5f, -0.1f);
        CHECK(ev.elevation > 4000 && ev.elevation < 8849, "tier 1 Everest cell %.0f m", ev.elevation);
        CHECK(mt.elevation < -5000, "tier 1 Mariana cell %.0f m", mt.elevation);
        CHECK(lon.land && lon.elevation > -10 && lon.elevation < 200, "tier 1 London %.0f m", lon.elevation);
    }
    /* Full-resolution tiles, when installed (HEXMARKET_EARTH_HD=<dir> to point at them). */
    if (getenv("HEXMARKET_EARTH_HD")) {
        earth_init(ASSETS_DIR "/earth/earth_0125.bin", getenv("HEXMARKET_EARTH_HD"));
        CHECK(earth_has_hd(), "HD tiles found");
        EarthSample ev = earth_sample_for(27.988f, 86.925f, 0.01f), mt = earth_sample_for(11.35f, 142.2f, 0.01f);
        EarthSample qa = earth_sample_for(29.6f, 27.0f, 0.01f), med = earth_sample_for(35.0f, 18.0f, 0.01f);
        CHECK(ev.elevation > 7000, "HD Everest %.0f m", ev.elevation);
        CHECK(mt.elevation < -9000, "HD Mariana %.0f m", mt.elevation);
        CHECK(qa.land && qa.elevation < 0, "HD Qattara is land below sea level (%.0f m, land %d)", qa.elevation, qa.land);
        CHECK(!med.land && med.elevation < -2000, "HD Ionian Sea %.0f m", med.elevation);
        printf("  HD samples: Everest %.0f m, Mariana %.0f m, Qattara %.0f m\n", ev.elevation, mt.elevation, qa.elevation);
    }
    static World w;
    CHECK(world_build_earth(&w, 5, 1.0f, 1300u), "world builds");
    CHECK(w.tileCount == 10242, "level 5 has 10242 tiles, got %d", w.tileCount);

    /* Pentagons (the first 12 tiles) are all at sea. */
    for (int i = 0; i < 12; i++) CHECK(terrain_is_water(w.terrain[i]), "pentagon %d is on land", i);

    /* Every city stands on land, has a realm, and has NPCs including a merchant. */
    for (int c = 0; c < w.cityCount; c++) {
        City *city = &w.cities[c];
        CHECK(!terrain_is_water(w.terrain[city->tile]), "%s is on water", city->name);
        CHECK(w.realm[city->tile] == city->realm, "%s tile is not in its own realm", city->name);
        CHECK(city->npcCount >= 4, "%s has %d NPCs", city->name, city->npcCount);
        CHECK(w.npcs[city->firstNpc].profession == PROF_MERCHANT, "%s has no merchant first", city->name);
    }

    /* Coins re-mint without losing value. */
    Inventory inv = { 0 };
    inv_set_purse(&inv, 1234);
    CHECK(inv_purse(&inv) == 1234 && inv.count[GOOD_DUCAT] == 12 && inv.count[GOOD_GROAT] == 3 && inv.count[GOOD_PENNY] == 4,
          "purse re-mint");
    inv.count[GOOD_PACKHORSE] = 2;
    CHECK(inv_capacity(&inv) == BASE_CARRY + 120, "packhorses add capacity");
    inv.count[GOOD_CAMEL] = 1;
    CHECK(inv_upkeep_per_day(&inv) == MERCHANT_UPKEEP + 2 * 2 + 1, "upkeep: you + 2 horses + 1 camel");
    CHECK(travel_provisions(19.0f, 3) == 57 && travel_provisions(19.5f, 3) == 60 && travel_provisions(0, 3) == 0, "provisions round part days up");

    /* Stock respects wealth, is deterministic per day, and sells above what it buys. */
    for (int i = 0; i < w.npcCount; i++) {
        Npc *n = &w.npcs[i];
        npc_restock(&w, n, 1);
        Inventory first = n->stock;
        n->stockDay = -1;
        npc_restock(&w, n, 1);
        CHECK(memcmp(&first, &n->stock, sizeof first) == 0, "%s restock not deterministic", n->name);
        CHECK(inv_purse(&n->stock) >= 10, "%s is broke", n->name);
        for (int g = COIN_COUNT; g < GOOD_COUNT; g++)
            CHECK(npc_sell_price(&w, n, g) >= npc_buy_price(&w, n, g), "%s buys %s above sell price", n->name, GOODS[g].name);
    }

    /* Local goods are cheaper at home: Venetian glass costs less in Venice than in Paris. */
    int venice = -1, paris = -1;
    for (int c = 0; c < w.cityCount; c++) {
        if (!strcmp(w.cities[c].name, "Venice")) venice = c;
        if (!strcmp(w.cities[c].name, "Paris")) paris = c;
    }
    Npc *vm = &w.npcs[w.cities[venice].firstNpc], *pm = &w.npcs[w.cities[paris].firstNpc];
    CHECK(npc_bias(&w, vm, GOOD_GLASS) < npc_bias(&w, pm, GOOD_GLASS) || vm->personalSet || pm->personalSet,
          "local discount for glass");

    /* A deal moves goods and settles the difference in coin; value is conserved. */
    {
        Npc *m = vm;
        npc_restock(&w, m, 1);
        untier(&m->stock);   /* baskets below are built from totals: all Common */
        Inventory player = { 0 };
        inv_set_purse(&player, 2000);
        player.count[GOOD_RAW_WOOL] = 2;
        int g = -1;
        for (int k = COIN_COUNT; k < GOOD_COUNT; k++) if (m->stock.count[k] && GOODS[k].weight <= 5) { g = k; break; }
        CHECK(g >= 0, "merchant has something light to sell");
        Basket b = { 0 };
        b.buy[g] = 1;
        b.sell[GOOD_RAW_WOOL] = npc_will_buy(&w, m, GOOD_RAW_WOOL) ? 1 : 0;
        int coinsBefore = inv_purse(&player) + inv_purse(&m->stock);
        int npcHad = m->stock.count[g];
        DealQuote q;
        CHECK(trade_execute(&w, m, &player, &b, &q), "deal executes");
        CHECK(player.count[g] == 1 && m->stock.count[g] == npcHad - 1, "goods moved");
        CHECK(inv_purse(&player) + inv_purse(&m->stock) == coinsBefore, "coin conserved");
        CHECK(inv_purse(&player) == 2000 - q.net, "player paid the net");
        CHECK(m->reputation == (q.buyTotal + q.sellTotal >= TRADE_REP_MIN_VALUE ? 1 : 0), "reputation rises with a real deal");

        /* Better reputation narrows the margins, but never inverts them. */
        Npc loyal = *m;
        loyal.reputation = 0;
        int sell0 = npc_sell_price(&w, &loyal, GOOD_PEPPER), buy0 = npc_buy_price(&w, &loyal, GOOD_PEPPER);
        loyal.reputation = 50;
        int sell10 = npc_sell_price(&w, &loyal, GOOD_PEPPER), buy10 = npc_buy_price(&w, &loyal, GOOD_PEPPER);
        CHECK(npc_rate_bonus(&loyal) == NPC_MAX_REP_BONUS, "bonus capped");
        CHECK(sell10 < sell0 && buy10 > buy0 && sell10 >= buy10, "rep improves both prices (%d->%d, %d->%d)", sell0, sell10, buy0, buy10);

        Basket over = { 0 };
        over.buy[g] = 999;
        CHECK(!trade_quote(&w, m, &player, &over).ok, "cannot buy more than stock");
        Inventory poor = { 0 };
        Basket tooDear = { 0 };
        tooDear.buy[g] = 1;
        CHECK(!trade_quote(&w, m, &poor, &tooDear).ok && !trade_quote(&w, m, &poor, &tooDear).playerCanPay, "empty purse cannot pay");

        /* Too heavy: timber with no pack animal. */
        Inventory onFoot = { 0 };
        inv_set_purse(&onFoot, 100000);
        Npc fake = *m;
        fake.stock.count[GOOD_TIMBER] = 5;
        Basket logs = { 0 };
        logs.buy[GOOD_TIMBER] = 5;
        DealQuote hq = trade_quote(&w, &fake, &onFoot, &logs);
        CHECK(!hq.fits && !hq.ok, "100 weight of timber does not fit a merchant on foot");
    }

    /* Coins in the offer: once coins are in the basket they move exactly as
     * placed, nothing settles automatically, and Balance evens the deal. */
    {
        Npc m = *vm;
        npc_restock(&w, &m, 1);
        untier(&m.stock);
        memset(m.stock.count, 0, sizeof(int) * COIN_COUNT);
        m.stock.count[GOOD_PENNY] = 40;
        m.stock.count[GOOD_GROAT] = 30;
        int g = -1;
        for (int k = COIN_COUNT; k < GOOD_COUNT; k++)
            if (m.stock.count[k] && npc_sell_price(&w, &m, k) % 100 && npc_sell_price(&w, &m, k) < 300) { g = k; break; }
        CHECK(g >= 0, "merchant sells something not priced in whole ducats");
        int price = npc_sell_price(&w, &m, g);

        Inventory p = { 0 };
        p.count[GOOD_DUCAT] = 5;   /* only gold: buying needs change */
        Basket b = { 0 };
        b.buy[g] = 1;
        DealQuote q0 = trade_quote(&w, &m, &p, &b);
        CHECK(!q0.hasCoins && q0.net == price, "no coins offered: settles automatically as before");

        CHECK(trade_balance(&w, &m, &p, &b), "balance finds ducats plus change");
        DealQuote q = trade_quote(&w, &m, &p, &b);
        CHECK(q.hasCoins && q.gap == 0 && q.ok, "balanced deal is even (gap %d)", q.gap);
        CHECK(b.sell[GOOD_DUCAT] == (price + 99) / 100, "pays with the fewest ducats (%d)", b.sell[GOOD_DUCAT]);
        CHECK(q.coinsIn - q.coinsOut == price, "change makes it exact (%d in, %d out, price %d)", q.coinsIn, q.coinsOut, price);

        Basket placed = b;
        int total = inv_purse(&p) + inv_purse(&m.stock);
        CHECK(trade_execute(&w, &m, &p, &b, NULL), "coin deal executes");
        CHECK(p.count[g] == 1 && inv_purse(&p) == 500 - price, "player paid the price");
        CHECK(p.count[GOOD_DUCAT] == 5 - placed.sell[GOOD_DUCAT] && p.count[GOOD_PENNY] == placed.buy[GOOD_PENNY]
              && p.count[GOOD_GROAT] == placed.buy[GOOD_GROAT], "coins moved exactly as placed, not re-minted");
        CHECK(inv_purse(&p) + inv_purse(&m.stock) == total, "coin conserved");

        /* Too little is refused; too much is accepted and the surplus is lost. */
        m.stock.count[g] = 3;
        Inventory rich = { 0 };
        rich.count[GOOD_PENNY] = 1000;
        Basket shortB = { 0 };
        shortB.buy[g] = 1;
        shortB.sell[GOOD_PENNY] = price - 1;
        DealQuote qs = trade_quote(&w, &m, &rich, &shortB);
        CHECK(qs.gap == 1 && !qs.ok, "one penny short is refused");
        Basket overB = shortB;
        overB.sell[GOOD_PENNY] = price + 5;
        DealQuote qo = trade_quote(&w, &m, &rich, &overB);
        CHECK(qo.gap == -5 && qo.ok, "overpaying is accepted (gap %d)", qo.gap);
        CHECK(trade_execute(&w, &m, &rich, &overB, NULL) && rich.count[GOOD_PENNY] == 1000 - price - 5, "overpayment is kept by the trader");

        /* Coins you don't have can't be offered. */
        Basket fake = { 0 };
        fake.sell[GOOD_DUCAT] = 9;
        fake.buy[g] = m.stock.count[g] ? 1 : 0;
        CHECK(!trade_quote(&w, &m, &p, &fake).available, "can't offer coins you don't have");

        /* Selling: the trader's coins go on their side. */
        Inventory seller = { 0 };
        seller.count[GOOD_RAW_WOOL] = 3;
        Basket sb = { 0 };
        sb.sell[GOOD_RAW_WOOL] = 3;
        if (npc_will_buy(&w, &m, GOOD_RAW_WOOL)) {
            int want = 3 * npc_buy_price(&w, &m, GOOD_RAW_WOOL);
            CHECK(trade_balance(&w, &m, &seller, &sb), "balance pays the seller");
            DealQuote qq = trade_quote(&w, &m, &seller, &sb);
            CHECK(qq.gap == 0 && qq.coinsOut - qq.coinsIn == want && qq.ok, "trader pays %d (out %d)", want, qq.coinsOut);
        }

        /* Balance fails, leaving no coins, when the payer can't cover it. */
        Inventory broke = { 0 };
        broke.count[GOOD_PENNY] = 3;
        Basket bb = { 0 };
        bb.buy[g] = 1;
        bb.sell[GOOD_PENNY] = 2;
        CHECK(!trade_balance(&w, &m, &broke, &bb) && bb.sell[GOOD_PENNY] == 0, "balance fails cleanly without enough coin");
    }

    /* Moving goods between the spots of the trading screen: a drag and a
     * click are the same trade_move, capped by what each spot holds. */
    {
        Inventory stock = { 0 }, me = { 0 };
        stock.count[GOOD_SILK] = 4;
        me.count[GOOD_SALT] = 6;
        me.count[GOOD_GROAT] = 3;
        Basket b = { 0 };
        Inventory hidden = { 0 };

        CHECK(trade_move(&b, &hidden, &stock, &me, GOOD_SILK, 0, SPOT_THEIR_GOODS, SPOT_THEIR_OFFER, 1) == 1 && b.buy[GOOD_SILK] == 1, "click adds one");
        Basket viaDrag = { 0 };
        Inventory h2 = { 0 };
        trade_move(&viaDrag, &h2, &stock, &me, GOOD_SILK, 0, SPOT_THEIR_GOODS, SPOT_THEIR_OFFER, 1);
        CHECK(!memcmp(&b, &viaDrag, sizeof b), "a drag changes the basket exactly like a click");
        CHECK(trade_move(&b, &hidden, &stock, &me, GOOD_SILK, 0, SPOT_THEIR_GOODS, SPOT_THEIR_OFFER, 99) == 3 && b.buy[GOOD_SILK] == 4,
              "a whole-stack move is capped by what's left");
        CHECK(trade_move(&b, &hidden, &stock, &me, GOOD_SILK, 0, SPOT_THEIR_OFFER, SPOT_THEIR_GOODS, 5) == 4 && b.buy[GOOD_SILK] == 0, "taking back");

        CHECK(trade_move(&b, &hidden, &stock, &me, GOOD_SALT, 0, SPOT_YOUR_GOODS, SPOT_CONCEALED, 4) == 4 && hidden.count[GOOD_SALT] == 4, "conceal");
        CHECK(trade_move(&b, &hidden, &stock, &me, GOOD_SALT, 0, SPOT_YOUR_GOODS, SPOT_YOUR_OFFER, 5) == 2 && b.sell[GOOD_SALT] == 2,
              "concealed goods can't be offered");
        CHECK(trade_move(&b, &hidden, &stock, &me, GOOD_SALT, 0, SPOT_CONCEALED, SPOT_YOUR_OFFER, 1) == 0, "concealed goes back to your goods only");
        CHECK(trade_move(&b, &hidden, &stock, &me, GOOD_SILK, 0, SPOT_THEIR_GOODS, SPOT_YOUR_OFFER, 1) == 0, "their goods can't go in your offer");
        CHECK(trade_move(&b, &hidden, &stock, &me, GOOD_GROAT, 0, SPOT_YOUR_GOODS, SPOT_CONCEALED, 1) == 0, "coins aren't concealed");
        CHECK(trade_move(&b, &hidden, &stock, &me, GOOD_SALT, 0, SPOT_CONCEALED, SPOT_YOUR_GOODS, 9) == 4 && hidden.count[GOOD_SALT] == 0, "unconceal");
        CHECK(trade_move(&b, &hidden, &stock, &me, GOOD_GROAT, 0, SPOT_YOUR_GOODS, SPOT_YOUR_OFFER, 2) == 2 && b.sell[GOOD_GROAT] == 2, "coins move too");
    }

    /* Workshops: a weaver turns raw wool into cloth while you're away, a
     * trader short of an input pays more for it. */
    {
        World ww = w;   /* a shallow copy: the NPC changes stay out of the shared world */
        static Npc keep[4096];
        memcpy(keep, w.npcs, sizeof(Npc) * (size_t)w.npcCount);
        Npc *wv = NULL;
        for (int i = 0; i < ww.npcCount && !wv; i++) if (ww.npcs[i].profession == PROF_WEAVER && !ww.npcs[i].traveller) wv = &ww.npcs[i];
        CHECK(wv != NULL, "a weaver");
        if (wv) {
            wv->stockDay = -1;
            npc_restock(&ww, wv, 10);
            inv_add_tier(&wv->stock, GOOD_RAW_WOOL, TIER_COMMON, 30);
            inv_set_purse(&wv->stock, 3000);
            int cloth0 = wv->stock.count[GOOD_WOOL_CLOTH];
            npc_restock(&ww, wv, 20);
            CHECK(wv->log.made[GOOD_WOOL_CLOTH] >= 3 && wv->log.used[GOOD_RAW_WOOL] >= 9, "the looms ran: %d cloth from %d wool (had %d cloth)",
                  wv->log.made[GOOD_WOOL_CLOTH], wv->log.used[GOOD_RAW_WOOL], cloth0);
            char news[160];
            workshop_news(&wv->log, news, sizeof news);
            CHECK(strstr(news, "cloth") != NULL, "the weaver tells you: %s", news);
            int full = npc_buy_price(&ww, wv, GOOD_RAW_WOOL);
            wv->stock.count[GOOD_RAW_WOOL] = 0;
            CHECK(npc_buy_price(&ww, wv, GOOD_RAW_WOOL) > full, "out of wool, they pay more for it (%d d vs %d d)",
                  npc_buy_price(&ww, wv, GOOD_RAW_WOOL), full);
        }
        memcpy(w.npcs, keep, sizeof(Npc) * (size_t)w.npcCount);
    }

    /* Prices slide within a deal: the tenth pepper sells for less than the first, and costs more to buy. */
    {
        const Npc *t = &w.npcs[0];
        int g = GOOD_PEPPER;
        int s0 = trade_unit_price(&w, t, g, 0, 0, false), s9 = trade_unit_price(&w, t, g, 0, 9, false);
        int b0 = trade_unit_price(&w, t, g, 0, 0, true), b9 = trade_unit_price(&w, t, g, 0, 9, true);
        CHECK(s9 < s0 && b9 > b0, "price slide: sell %d -> %d, buy %d -> %d", s0, s9, b0, b9);
        CHECK(s0 == npc_buy_price(&w, t, g) && b0 == npc_sell_price(&w, t, g), "the first unit at the quoted price");
    }

    /* Momentum: a bustling market pays more for what you bring. */
    {
        Npc *t = NULL;
        for (int i = 0; i < w.npcCount && !t; i++) if (!w.npcs[i].traveller) t = &w.npcs[i];
        int g = GOOD_PEPPER, quiet = npc_buy_price(&w, t, g), quietAsk = npc_sell_price(&w, t, g);
        supply_bustle_add(&w, t->city, 1.0f);
        int busy = npc_buy_price(&w, t, g), busyAsk = npc_sell_price(&w, t, g);
        CHECK(busy > quiet && busyAsk >= quietAsk && busy - quiet > busyAsk - quietAsk,
              "bustle: they pay %d -> %d, ask %d -> %d", quiet, busy, quietAsk, busyAsk);
        CHECK(!strcmp(supply_bustle_name(supply_bustle(&w, t->city)), "Bustling"), "a full market is Bustling");
        w.cities[t->city].bustle = 0;
    }

    /* Standing: levels from reputation, more patience with friends. */
    {
        Npc t = w.npcs[0];
        t.haggle = 80;
        t.reputation = 0;
        CHECK(npc_regard(&t) == REGARD_STRANGER, "a stranger at first");
        Haggle h0, h1;
        haggle_begin(&h0, &t, 100, 100);
        t.reputation = 15;
        haggle_begin(&h1, &t, 100, 100);
        CHECK(npc_regard(&t) == REGARD_FRIEND && h1.patience > h0.patience, "a friend at 15, with more patience (%d vs %d)", h1.patience, h0.patience);
        t.reputation = -4;
        CHECK(npc_regard(&t) == REGARD_STRANGER && npc_rate_bonus(&t) == 0, "insults sink you back to a stranger");
    }

    /* Item tiers: finer units sit apart, cost their tier's price, and move as themselves. */
    {
        Inventory inv = { 0 };
        inv_add_tier(&inv, GOOD_SILK, TIER_COMMON, 5);
        inv_add_tier(&inv, GOOD_SILK, TIER_EPIC, 2);
        CHECK(inv.count[GOOD_SILK] == 7 && inv_tier(&inv, GOOD_SILK, TIER_EPIC) == 2 && inv_tier(&inv, GOOD_SILK, TIER_COMMON) == 5, "tiers add up");
        inv.count[GOOD_SILK] -= 6;   /* old code taking totals: Common goes first, then Epic */
        CHECK(inv_tier(&inv, GOOD_SILK, TIER_EPIC) == 1 && inv_tier(&inv, GOOD_SILK, TIER_COMMON) == 0, "shrinking totals keep the finest");
        CHECK(inv_tier(&inv, GOOD_GROAT, TIER_RARE) == 0 && !good_has_tiers(GOOD_GROAT) && !good_has_tiers(GOOD_PACKHORSE), "coins and animals have no tiers");
        CHECK(tier_price(100, TIER_MYTHIC) == 1000 && tier_price(100, TIER_COMMON) == 100, "tier prices");

        Inventory stock = { 0 }, me = { 0 }, hid = { 0 };
        inv_add_tier(&stock, GOOD_SILK, TIER_COMMON, 3);
        inv_add_tier(&stock, GOOD_SILK, TIER_LEGENDARY, 1);
        Basket b = { 0 };
        CHECK(trade_move(&b, &hid, &stock, &me, GOOD_SILK, TIER_LEGENDARY, SPOT_THEIR_GOODS, SPOT_THEIR_OFFER, 5) == 1 &&
              basket_tier(b.buy, b.buyFine, GOOD_SILK, TIER_LEGENDARY) == 1 && basket_tier(b.buy, b.buyFine, GOOD_SILK, TIER_COMMON) == 0,
              "a Legendary unit moves on its own");
        CHECK(trade_spot_count(&b, &hid, &stock, &me, GOOD_SILK, TIER_LEGENDARY, SPOT_THEIR_GOODS) == 0 &&
              trade_spot_count(&b, &hid, &stock, &me, GOOD_SILK, TIER_COMMON, SPOT_THEIR_GOODS) == 3, "spots count by tier");
    }

    /* Making an offer: the coins on the table against their price, through
     * the haggling rules when it falls short. */
    {
        Npc base = *vm;
        npc_restock(&w, &base, 1);
        int g = -1;
        for (int k = COIN_COUNT; k < GOOD_COUNT; k++) if (base.stock.count[k] && npc_sell_price(&w, &base, k) >= 80) { g = k; break; }
        CHECK(g >= 0, "merchant sells something worth haggling over");
        base.stock.count[g] = 5;
        base.haggleLockDay = -1;
        int price = npc_sell_price(&w, &base, g);
        Inventory rich = { 0 };
        rich.count[GOOD_PENNY] = 5000;

        /* No coins: Offer pays their price, settled automatically. */
        {
            Npc n = base; Inventory p = rich; Haggle h = { 0 }; Basket b = { 0 };
            b.buy[g] = 1;
            CHECK(trade_offer(&w, &n, &p, &b, &h, 1, NULL) == OFFER_ACCEPTED && inv_purse(&p) == 5000 - price, "no coins: pays the price");
        }
        /* Even coins: accepted at once. */
        {
            Npc n = base; Inventory p = rich; Haggle h = { 0 }; Basket b = { 0 };
            b.buy[g] = 1;
            trade_balance(&w, &n, &p, &b);
            CHECK(trade_offer(&w, &n, &p, &b, &h, 1, NULL) == OFFER_ACCEPTED && p.count[g] == 1, "even offer accepted");
        }
        /* A fixed-price trader won't take less, and nothing changes. */
        {
            Npc n = base; Inventory p = rich; Haggle h = { 0 }; Basket b = { 0 };
            n.haggle = 5;
            b.buy[g] = 1;
            b.sell[GOOD_PENNY] = price - 10;
            CHECK(trade_offer(&w, &n, &p, &b, &h, 1, NULL) == OFFER_FIXED && p.count[g] == 0 && b.buy[g] == 1, "fixed price refuses short offer");
        }
        /* A haggler counters; matching the counter closes at that price. */
        {
            Npc n = base; Inventory p = rich; Haggle h = { 0 }; Basket b = { 0 };
            n.haggle = 90; n.frugal = 0; n.closeToDeal = 0; n.reachingDeal = 50;
            b.buy[g] = 1;
            b.sell[GOOD_PENNY] = price * 85 / 100;
            OfferResult r = trade_offer(&w, &n, &p, &b, &h, 1, NULL);
            CHECK(r == OFFER_COUNTER && h.active && h.counter < price && h.counter > price * 85 / 100, "counter between (%d, counter %d)", r, h.counter);
            int counter = h.counter;
            CHECK(trade_balance_to(&w, &n, &p, &b, counter), "balance to their counter");
            CHECK(trade_offer(&w, &n, &p, &b, &h, 1, NULL) == OFFER_ACCEPTED && p.count[g] == 1 && inv_purse(&p) == 5000 - counter,
                  "deal closes at the counter (%d paid, counter %d)", 5000 - inv_purse(&p), counter);
            CHECK(n.reputation == base.reputation + 1, "haggled deal still earns reputation");
        }
        /* Lowballing until they walk away locks haggling for the day. */
        {
            Npc n = base; Inventory p = rich; Haggle h = { 0 }; Basket b = { 0 };
            n.haggle = 30; n.frugal = 100;
            b.buy[g] = 1;
            b.sell[GOOD_PENNY] = price / 3;
            OfferResult r = OFFER_COUNTER;
            for (int i = 0; i < 6 && r != OFFER_WALK_AWAY; i++) r = trade_offer(&w, &n, &p, &b, &h, 7, NULL);
            CHECK(r == OFFER_WALK_AWAY && n.haggleLockDay == 7, "walks away after lowballs");
            CHECK(trade_offer(&w, &n, &p, &b, &h, 7, NULL) == OFFER_TIRED, "no more haggling today");
            trade_balance(&w, &n, &p, &b);
            CHECK(trade_offer(&w, &n, &p, &b, &h, 7, NULL) == OFFER_ACCEPTED, "but the full price still buys");
        }
    }

    /* Talking to traders: answers come from their own data, and advice is
     * given once per trader per day, better with reputation. */
    {
        Npc n = *vm;
        n.adviceDay = -1;
        npc_restock(&w, &n, 1);
        Inventory p = { 0 };
        p.count[GOOD_SALT] = 5;
        p.count[GOOD_IRON] = 3;
        char line[256];
        dialogue_say(&w, &n, &p, venice, 1, TALK_WHO, line, sizeof line);
        CHECK(strstr(line, n.name) && strstr(line, "Venice"), "who: name and city (%s)", line);
        dialogue_say(&w, &n, &p, venice, 1, TALK_NEEDS, line, sizeof line);
        char likes[96], dislikes[96];
        npc_likes_text(&w, &n, likes, sizeof likes, dislikes, sizeof dislikes);
        char firstLike[32] = "";
        sscanf(likes, "%31[^,]", firstLike);
        CHECK(!likes[0] || (strstr(line, "always after") && strstr(line, firstLike[0] == 'l' && !strcmp(firstLike, "luxury") ? "luxuries" : firstLike)),
              "needs: says what they like (%s)", line);

        n.reputation = 5;
        CHECK(dialogue_say(&w, &n, &p, venice, 1, TALK_ADVICE, line, sizeof line), "advice given");
        bool namesCity = false;
        for (int c = 0; c < w.cityCount; c++) if (c != venice && strstr(line, w.cities[c].name)) namesCity = true;
        CHECK(namesCity && strstr(line, " d"), "a good friend's tip names a town and a price (%s)", line);
        CHECK(!dialogue_say(&w, &n, &p, venice, 1, TALK_ADVICE, line, sizeof line), "only once a day");
        CHECK(dialogue_say(&w, &n, &p, venice, 2, TALK_ADVICE, line, sizeof line), "again the next day");

        n.reputation = 0;
        CHECK(dialogue_say(&w, &n, &p, venice, 3, TALK_ADVICE, line, sizeof line) && !strstr(line, " d."), "a newcomer gets no prices (%s)", line);
        CHECK(dialogue_say(&w, &n, &p, venice, 3, TALK_GOODBYE, line, sizeof line) && line[0], "goodbye");

        /* Travellers say where they go next. */
        for (int i = 0; i < w.npcCount; i++) {
            if (!w.npcs[i].traveller) continue;
            Npc t = w.npcs[i];
            int left, next;
            npc_city_on(&w, &t, 1, &left, &next);
            dialogue_say(&w, &t, &p, venice, 1, TALK_WHO, line, sizeof line);
            CHECK(strstr(line, w.cities[next].name), "traveller names the next stop (%s)", line);
            break;
        }
    }

    /* Looks and mood. */
    {
        Npc a = w.npcs[3];
        PortraitParts p1 = portrait_parts(&a), p2 = portrait_parts(&a);
        CHECK(!memcmp(&p1, &p2, sizeof p1), "the same seed always gives the same portrait");
        int differ = 0;
        for (int i = 0; i < 40; i++) {
            PortraitParts q = portrait_parts(&w.npcs[i]);
            if (memcmp(&q, &p1, sizeof q)) differ++;
            CHECK(q.head < LOOK_HEADS && q.skin < LOOK_SKINS && q.hair < LOOK_HAIRS && q.headwear < HW_COUNT, "parts in range");
            CHECK(q.clothing == w.npcs[i].profession && q.backdrop == w.npcs[i].realm, "clothing by profession, backdrop by realm");
            if (w.npcs[i].profession == PROF_PRIEST) CHECK(q.headwear == HW_HOOD, "priests wear a hood");
            if (w.npcs[i].realm == R_MAMLUK && w.npcs[i].profession != PROF_PRIEST && w.npcs[i].profession != PROF_SOLDIER)
                CHECK(q.headwear == HW_TURBAN, "Mamluk traders wear a turban");
        }
        CHECK(differ >= 35, "traders look different from each other (%d of 40)", differ);

        Npc m = w.npcs[0];
        m.mood = 0; m.moodDay = 10;
        npc_mood_add(&m, MOOD_WALK_AWAY);
        npc_mood_add(&m, MOOD_INSULTED);
        CHECK(m.mood == -45 && expression_for_mood(m.mood) == EXPR_STERN, "a quarrel makes them stern (%d)", m.mood);
        for (int i = 0; i < 20; i++) npc_mood_add(&m, -15);
        CHECK(m.mood == -100 && expression_for_mood(m.mood) == EXPR_ANGRY, "mood is capped");
        npc_mood_settle(&m, 13);
        CHECK(m.mood == -12 && m.moodDay == 13, "mood halves each day (%d)", m.mood);
        npc_mood_settle(&m, 20);
        CHECK(m.mood == 0, "and is forgotten within a week");
        npc_mood_add(&m, 70);
        CHECK(expression_for_mood(m.mood) == EXPR_SMILING, "a happy trader smiles");
    }

    /* Every city can reach every other city from Constantinople over land or coast. */
    {
        int from = -1;
        for (int c = 0; c < w.cityCount; c++) if (!strcmp(w.cities[c].name, "Constantinople")) from = w.cities[c].tile;
        bool verbose = argc > 1 && !strcmp(argv[1], "--routes");
        for (int c = 0; c < w.cityCount; c++) {
            Route r;
            bool ok = travel_find_route(&w, from, w.cities[c].tile, &r);
            CHECK(ok, "no route from Constantinople to %s", w.cities[c].name);
            if (ok) {
                CHECK(r.tiles[0] == from && r.tiles[r.count - 1] == w.cities[c].tile, "route endpoints");
                for (int i = 1; i < r.count; i++) {
                    const Tile *t = &w.tiles[r.tiles[i - 1]];
                    bool adj = false;
                    for (int k = 0; k < t->cornerCount; k++) if (t->neighbors[k] == r.tiles[i]) adj = true;
                    CHECK(adj, "route to %s jumps between non-neighbours", w.cities[c].name);
                    CHECK(travel_tile_days(w.terrain[r.tiles[i]]) > 0, "route to %s crosses impassable tile", w.cities[c].name);
                }
                if (verbose) printf("  Constantinople -> %-14s %3d tiles %5.0f days\n", w.cities[c].name, r.count - 1, r.days);
                route_free(&r);
            }
        }
    }

    /* Calendar and market days. */
    {
        CHECK(world_weekday(1) == 4 && world_weekday(4) == 0 && world_weekday(8) == 4, "day 1 is a Friday");
        for (int c = 0; c < w.cityCount; c++) {
            const City *city = &w.cities[c];
            int d = 1 + city_days_to_market(&w, c, 1);
            CHECK(world_weekday(d) == city->marketDay && city_days_to_market(&w, c, d) == 0, "%s market day maths", city->name);
            for (int i = 0; i < city->npcCount; i++)
                CHECK(npc_present(&w, &w.npcs[city->firstNpc + i], d), "everyone is in %s on market day", city->name);
            CHECK(npc_present(&w, &w.npcs[city->firstNpc], d + 1), "%s merchant is there every day", city->name);
        }
        /* Stock carries over and lives day by day: the townsfolk buy from it. */
        Npc *n = &w.npcs[3];
        n->stockDay = -1;
        int start = 100;
        while (city_days_to_market(&w, n->city, start) == 0 || city_days_to_market(&w, n->city, start + 1) == 0) start++;
        npc_restock(&w, n, start);
        n->stock.count[GOOD_SILK] += 20;             /* something you sold them */
        npc_restock(&w, n, start + 1);
        CHECK(n->stock.count[GOOD_SILK] >= 14 && n->stock.count[GOOD_SILK] <= 20 && n->stockDay == start + 1,
              "stock carries over to the next day, a little sold (%d silk)", n->stock.count[GOOD_SILK]);
        npc_restock(&w, n, start + 30);
        CHECK(n->stockDay == start + 30 && n->stock.count[GOOD_SILK] < 20 && n->log.days == 30,
              "a month later the townsfolk have bought silk (%d left)", n->stock.count[GOOD_SILK]);
    }

    /* Travelling traders: one per realm, valid loops, and the schedule adds up. */
    {
        int travellers = 0;
        for (int i = 0; i < w.npcCount; i++) {
            const Npc *n = &w.npcs[i];
            if (!n->traveller) continue;
            travellers++;
            CHECK(n->itinCount >= 3 && n->itin[0] == w.realms[n->realm].capital, "%s's loop starts at home", n->name);
            int inCity = 0, cycle = 0;
            for (int k = 0; k < n->itinCount; k++) { cycle += n->stay + n->legDays[k]; CHECK(n->legDays[k] >= 1, "leg length"); }
            for (int d = 1; d <= cycle; d++) {
                int left, next;
                int c = npc_city_on(&w, n, d, &left, &next);
                if (c >= 0) { inCity++; CHECK(npc_trading_in(&w, n, c, d), "%s trades where they are", n->name); }
                CHECK(left >= 1 && next >= 0, "%s schedule has a next stop", n->name);
            }
            CHECK(inCity == n->stay * n->itinCount, "%s spends %d of %d days in cities", n->name, inCity, cycle);
        }
        CHECK(travellers == w.realmCount, "one traveller per realm (%d)", travellers);
        if (argc > 1 && !strcmp(argv[1], "--travellers")) {
            for (int i = 0; i < w.npcCount; i++) {
                const Npc *n = &w.npcs[i];
                if (!n->traveller) continue;
                int left, next, c = npc_city_on(&w, n, 1, &left, &next);
                printf("  %-10s %-12s %-18s day 1: %-14s (%d days, then %s)\n", n->name, profession_name(n->profession),
                       w.realms[n->realm].name, c >= 0 ? w.cities[c].name : "on the road", left, w.cities[next].name);
            }
        }
    }

    /* Contraband: bans, black-market premium, lawful refusals, no open display. */
    {
        CHECK(law_is_contraband(&w, R_MAMLUK, GOOD_WINE) && !law_is_contraband(&w, R_FRANCE, GOOD_WINE), "wine banned in Mamluk lands only");
        int cairo = -1;
        for (int c = 0; c < w.cityCount; c++) if (!strcmp(w.cities[c].name, "Cairo")) cairo = c;
        const City *cc = &w.cities[cairo];
        bool sawLawful = false, sawFence = false;
        for (int i = 0; i < cc->npcCount; i++) {
            Npc *n = &w.npcs[cc->firstNpc + i];
            for (int d = 1; d < 60; d += 3) {
                n->stockDay = -1;
                npc_restock(&w, n, d);
                CHECK(n->stock.count[GOOD_WINE] == 0 && n->stock.count[GOOD_ALE] == 0, "%s displays banned drink", n->name);
            }
            if (n->lawful) { sawLawful = true; CHECK(!npc_will_buy(&w, n, GOOD_WINE), "lawful %s refuses wine", n->name); }
            else {
                sawFence = true;
                Npc plain = *n;
                plain.realm = R_FRANCE;   /* same trader where wine is legal */
                CHECK(npc_bias(&w, n, GOOD_WINE) > npc_bias(&w, &plain, GOOD_WINE) || npc_bias(&w, n, GOOD_WINE) == 150,
                      "black-market premium for %s", n->name);
            }
        }
        CHECK(sawFence, "someone in Cairo deals in contraband");
        (void)sawLawful;

        Inventory inv = { 0 };
        inv.count[GOOD_WINE] = 2; inv.count[GOOD_PEPPER] = 1;
        int v = 0;
        CHECK(law_contraband_units(&w, R_MAMLUK, &inv, &v) == 2 && v == 60, "contraband count/value");
        CHECK(law_fine(60) == 30 && law_fine(4) == 10, "fines");
    }

    /* Haggling: counters move towards you, never past the floor; patience runs out. */
    {
        Npc n = w.npcs[0];
        n.frugal = 50; n.haggle = 60; n.closeToDeal = 3; n.reachingDeal = 50;
        Haggle h;
        haggle_begin(&h, &n, 1000, 1000);
        CHECK(h.floor == 850 && h.patience == 3, "floor %d patience %d", h.floor, h.patience);
        CHECK(haggle_offer(&h, &n, 900) == HAGGLE_COUNTER && h.counter == 950, "first counter %d", h.counter);
        CHECK(haggle_offer(&h, &n, 925) == HAGGLE_ACCEPT && h.agreed == 925, "close offer accepted (%d)", h.agreed);

        haggle_begin(&h, &n, 1000, 1000);
        CHECK(haggle_offer(&h, &n, 600) == HAGGLE_INSULTED, "lowball insults");
        CHECK(haggle_offer(&h, &n, 600) == HAGGLE_WALK_AWAY && !h.active, "patience runs out");

        haggle_begin(&h, &n, 1000, 1000);
        for (int i = 0; i < 2; i++) haggle_offer(&h, &n, 860);
        CHECK(h.counter >= h.floor, "counter never below floor");

        /* Receiving money works the same way: -500 means you receive 500. */
        haggle_begin(&h, &n, -500, 500);
        CHECK(haggle_offer(&h, &n, -510) == HAGGLE_ACCEPT && h.agreed == -510, "asking 2%% more when selling is accepted");

        n.haggle = 5;
        haggle_begin(&h, &n, 100, 100);
        CHECK(h.last == HAGGLE_REFUSED && haggle_offer(&h, &n, 50) == HAGGLE_REFUSED, "fixed-price traders refuse");

        /* Settling at a haggled price moves exactly that much coin. */
        Npc *m = &w.npcs[w.cities[venice].firstNpc];
        npc_restock(&w, m, 3);
        Inventory p = { 0 };
        inv_set_purse(&p, 5000);
        Basket b = { 0 };
        for (int g = COIN_COUNT; g < GOOD_COUNT; g++) if (m->stock.count[g]) { b.buy[g] = 1; break; }
        DealQuote q = trade_quote(&w, m, &p, &b);
        int npcPurse = inv_purse(&m->stock);
        CHECK(trade_execute_at(&w, m, &p, &b, q.net - 3, NULL), "haggled deal executes");
        CHECK(inv_purse(&p) == 5000 - (q.net - 3) && inv_purse(&m->stock) == npcPurse + q.net - 3, "haggled coin moved");
    }

    /* Save round trip: player and trader state come back exactly. */
    {
        const char *path = "test_save.dat";
        Player p = { 0 };
        p.day = 42;
        p.tile = w.cities[venice].tile;
        inv_set_purse(&p.inv, 1234);
        p.inv.count[GOOD_SILK] = 3;
        Npc *n = &w.npcs[5];
        npc_restock(&w, n, 42);
        n->reputation = 7;
        Inventory npcStock = n->stock;
        n->mood = -40;
        n->moodDay = 41;
        CHECK(save_write(path, &w, &p), "save writes");

        n->reputation = 0;
        memset(&n->stock, 0, sizeof n->stock);
        Player back = { 0 }, peek = { 0 };
        CHECK(save_peek(path, &w, &peek) && peek.day == 42, "save peek");
        CHECK(save_read(path, &w, &back), "save reads");
        CHECK(back.day == 42 && back.tile == p.tile && memcmp(&back.inv, &p.inv, sizeof p.inv) == 0, "player restored");
        CHECK(n->reputation == 7 && memcmp(&n->stock, &npcStock, sizeof npcStock) == 0, "trader restored");
        CHECK(n->mood == -40 && n->moodDay == 41, "mood restored");

        /* An old (version 2) save still loads, with every mood at 0. */
        CHECK(save_write_version(path, &w, &p, 2), "old save writes");
        n->mood = 55;
        n->reputation = 0;
        CHECK(save_read(path, &w, &back) && n->mood == 0 && n->moodDay == -1 && n->reputation == 7, "old save loads with mood 0");
        CHECK(save_peek(path, &w, &peek) && peek.day == 42, "old save peeks");

        /* A save made before the Hanse goods existed (40 goods per record)
         * still loads; the new goods come back as zero. Written by hand in
         * the version 3 layout. */
        {
            FILE *f = fopen(path, "wb");
            struct { char magic[4]; uint32_t version, seed; int32_t tiles, npcs, goods; } h =
                { { 'H', 'X', 'M', 'S' }, 3, w.seed, w.tileCount, w.npcCount, 40 };
            fwrite(&h, sizeof h, 1, f);
            int32_t pl[2 + 40] = { 42, p.tile };
            for (int g = 0; g < 40; g++) pl[2 + g] = p.inv.count[g];
            fwrite(pl, sizeof pl, 1, f);
            for (int i = 0; i < w.npcCount; i++) {
                const Npc *m = &w.npcs[i];
                int32_t rec[4 + 40] = { i == 5 ? 9 : m->reputation, m->stockDay, m->mood, m->moodDay };
                for (int g = 0; g < 40; g++) rec[4 + g] = m->stock.count[g];
                fwrite(rec, sizeof rec, 1, f);
            }
            fclose(f);
            Inventory before = n->stock;
            back.inv.count[GOOD_TIN] = 5;
            CHECK(save_read(path, &w, &back) && back.inv.count[GOOD_SILK] == 3 && back.inv.count[GOOD_TIN] == 0 && n->reputation == 9 &&
                  memcmp(&n->stock, &before, sizeof before) == 0, "40-good save loads, new goods zero");
            n->reputation = 7;
        }

        /* Version 4 records the world and the town; the title screen reads
         * that without building the world. */
        CHECK(save_write(path, &w, &p), "v4 save writes");
        SaveInfo info;
        CHECK(save_info(path, &info) && info.version == SAVE_VERSION && info.world == WORLD_ID_EARTH && info.day == 42 &&
              info.purse == inv_purse(&p.inv) && !strcmp(info.place, "Venice"), "v4 save info: Earth, day 42 in Venice");

        /* A version 3 save still loads, as Earth, with no place recorded. */
        CHECK(save_write_version(path, &w, &p, 3), "v3 save writes");
        n->reputation = 0;
        CHECK(save_read(path, &w, &back) && n->reputation == 7 && back.day == 42, "v3 save loads");
        CHECK(save_info(path, &info) && info.version == 3 && info.world == WORLD_ID_EARTH && info.place[0] == 0 &&
              info.tile == p.tile, "v3 save info: Earth, place looked up from the tile");

        /* A save from a different world is refused and changes nothing. */
        World other = w;
        other.seed = w.seed + 1;
        Player untouched = { .day = 9 };
        CHECK(!save_read(path, &other, &untouched) && untouched.day == 9, "mismatched world refused");
        CHECK(!save_read("does_not_exist.dat", &w, &untouched), "missing file refused");
        remove(path);
    }

    if (argc > 1) {
        for (int c = 0; c < w.cityCount; c++)
            if (!strcmp(w.cities[c].name, argv[1])) dump_city(&w, c);
    }

    /* Finer maps: level 7 builds, routes stay valid and take about as many days. */
    {
        static World w7;
        CHECK(world_build_earth(&w7, 7, 1.0f, 1300u), "level 7 builds");
        CHECK(w7.tileCount == 163842, "level 7 tile count");
        const char *pairs[][2] = { { "Constantinople", "Venice" }, { "Constantinople", "Cairo" }, { "Paris", "London" }, { "Samarkand", "Khanbaliq" } };
        for (int k = 0; k < 4; k++) {
            int a5 = -1, b5 = -1;
            for (int c = 0; c < w.cityCount; c++) {
                if (!strcmp(w.cities[c].name, pairs[k][0])) a5 = c;
                if (!strcmp(w.cities[c].name, pairs[k][1])) b5 = c;
            }
            Route r5, r7;
            bool ok5 = travel_find_route(&w, w.cities[a5].tile, w.cities[b5].tile, &r5);
            bool ok7 = travel_find_route(&w7, w7.cities[a5].tile, w7.cities[b5].tile, &r7);
            CHECK(ok5 && ok7, "%s-%s routes at levels 5 and 7", pairs[k][0], pairs[k][1]);
            if (ok5 && ok7) {
                float ratio = r7.days / r5.days;
                CHECK(ratio > 0.6f && ratio < 1.5f, "%s-%s: %.0f days at L5 vs %.0f at L7", pairs[k][0], pairs[k][1], r5.days, r7.days);
                if (argc > 1 && !strcmp(argv[1], "--routes"))
                    printf("  %s -> %s: level 5 %d tiles %.0f days | level 7 %d tiles %.0f days\n", pairs[k][0], pairs[k][1],
                           r5.count - 1, r5.days, r7.count - 1, r7.days);
            }
            route_free(&r5);
            route_free(&r7);
        }
        world_free(&w7);
    }

    /* Goods per world: Earth has none of the Hanse goods, so its traders
     * never stock, buy or ask for them. */
    {
        static const int HANSE_GOODS[] = { GOOD_STOCKFISH, GOOD_WAX, GOOD_PITCH, GOOD_BEER, GOOD_FLAX, GOOD_TIN };
        CHECK(GOOD_TIN == 45 && GOOD_CAMEL == 39, "Hanse goods appended after the old 40");
        int seen = 0, buys = 0;
        for (int k = 0; k < 6; k++) {
            int g = HANSE_GOODS[k];
            CHECK(!world_has_good(&w, g) && world_good_origin(&w, g) == NO_REALM, "%s not in Earth", GOODS[g].name);
            CHECK(GOODS[g].value > 0 && GOODS[g].weight > 0 && GOODS[g].tags, "%s defined", GOODS[g].name);
        }
        for (int i = 0; i < w.npcCount; i++)
            for (int day = 100; day < 400; day += 37) {
                Npc *n = &w.npcs[i];
                n->stockDay = -1;
                npc_restock(&w, n, day);
                for (int k = 0; k < 6; k++) { seen += n->stock.count[HANSE_GOODS[k]]; buys += npc_will_buy(&w, n, HANSE_GOODS[k]); }
            }
        CHECK(seen == 0 && buys == 0, "Earth traders never stock (%d) or buy (%d) Hanse goods", seen, buys);
        CHECK(world_has_good(&w, GOOD_SALT_FISH) && world_good_origin(&w, GOOD_SALT_FISH) == R_HRE, "Earth goods unchanged");
    }

    /* The Hanse world: realms, towns and traders on the regional tiles. */
    {
        static World hw;
        /* The app loads the river data before building the Hanse; so does
         * this (after Earth's checks, which run without it). */
        CHECK(hydro_load(ASSETS_DIR "/earth/hydro.bin"), "river data loads");
        CHECK(world_build_regional(&hw, &WORLD_HANSE_1400, 1.0f, 1300u), "Hanse world builds");
        CHECK(hw.realmCount == 7 && hw.cityCount == 27, "7 realms (%d), 27 towns (%d)", hw.realmCount, hw.cityCount);
        int capitals = 0;
        for (int r = 0; r < hw.realmCount; r++) capitals += hw.realms[r].capital >= 0;
        CHECK(capitals == 7, "every realm has a capital");
        for (int c = 0; c < hw.cityCount; c++) {
            const City *city = &hw.cities[c];
            CHECK(city->tile >= 0 && !terrain_is_water(hw.terrain[city->tile]), "%s on land", city->name);
            CHECK(hw.realm[city->tile] == city->realm, "%s inside its own realm", city->name);
            CHECK(city->npcCount >= 4, "%s has traders", city->name);
            float lat = hw.lat[city->tile], lon = hw.lon[city->tile];
            CHECK(fabsf(lat - WORLD_HANSE_1400.cities[c].lat) < 0.3f && fabsf(lon - WORLD_HANSE_1400.cities[c].lon) < 0.5f,
                  "%s placed near its real position (%.2f, %.2f)", city->name, lat, lon);
            for (int d = 0; d < c; d++) CHECK(hw.cities[d].tile != city->tile, "%s and %s share a tile", city->name, hw.cities[d].name);
        }
        /* Every good the world trades turns up in some trader's stock within a month. */
        int seen[GOOD_COUNT] = { 0 };
        for (int day = 1; day <= 30; day++)
            for (int i = 0; i < hw.npcCount; i++) {
                Npc *n = &hw.npcs[i];
                npc_restock(&hw, n, day);
                for (int g = COIN_COUNT; g < GOOD_COUNT; g++) {
                    seen[g] += n->stock.count[g];
                    if (n->stock.count[g] && !world_has_good(&hw, g)) CHECK(0, "%s stocked in the Hanse", GOODS[g].name);
                }
            }
        for (int g = COIN_COUNT; g < GOOD_COUNT; g++)
            if (world_has_good(&hw, g)) CHECK(seen[g] > 0, "%s sold somewhere in the Hanse", GOODS[g].name);
        CHECK(!world_has_good(&hw, GOOD_CAMEL) && world_has_good(&hw, GOOD_STOCKFISH) &&
              world_good_origin(&hw, GOOD_STOCKFISH) == hw.cities[20].realm, "Hanse goods list (stockfish from Bergen's realm)");
        /* Routes between towns, and how far the coastal boats reach before ships. */
        const char *names[][2] = { { "Lübeck", "Hamburg" }, { "Lübeck", "Danzig" }, { "Danzig", "Riga" }, { "Riga", "Novgorod" },
                                   { "Cologne", "Lübeck" }, { "Lübeck", "Visby" }, { "Bruges", "London" }, { "Lübeck", "Bergen" } };
        for (int k = 0; k < 8; k++) {
            int a = -1, b = -1;
            for (int c = 0; c < hw.cityCount; c++) {
                if (!strcmp(hw.cities[c].name, names[k][0])) a = c;
                if (!strcmp(hw.cities[c].name, names[k][1])) b = c;
            }
            Route r;
            bool ok = a >= 0 && b >= 0 && travel_find_route(&hw, hw.cities[a].tile, hw.cities[b].tile, &r);
            if (k < 5) CHECK(ok, "%s-%s route", names[k][0], names[k][1]);
            if (argc > 1 && !strcmp(argv[1], "--routes")) {
                if (ok) printf("  Hanse %s -> %s: %d tiles, %.1f days\n", names[k][0], names[k][1], r.count - 1, r.days);
                else printf("  Hanse %s -> %s: no route\n", names[k][0], names[k][1]);
            }
            if (ok) route_free(&r);
        }
        if (argc > 2 && !strcmp(argv[1], "--hanse"))
            for (int c = 0; c < hw.cityCount; c++) if (!strcmp(hw.cities[c].name, argv[2])) dump_city(&hw, c);

        /* Ships you own: river lanes, where each vessel sails, holds, wages,
         * buying and selling, and saving a fleet. */
        {
            int city[32];
            const char *want[] = { "Lübeck", "Hamburg", "Danzig", "Visby", "Bergen", "Bruges", "London", "Magdeburg", "Thorn",
                                   "Cologne", "Novgorod", "Lüneburg", "Dortmund", "Riga", "Stockholm", "Reval" };
            enum { LUB, HAM, DAN, VIS, BER, BRU, LON, MAG, THO, COL, NOV, LUN, DOR, RIG, STO, REV, NWANT };
            for (int k = 0; k < NWANT; k++) {
                city[k] = -1;
                for (int c = 0; c < hw.cityCount; c++) if (!strcmp(hw.cities[c].name, want[k])) city[k] = c;
                CHECK(city[k] >= 0, "%s found", want[k]);
            }
            int riverTiles = 0;
            for (int t = 0; hw.river && t < hw.tileCount; t++) riverTiles += hw.river[t] >= RIVER_NAVIGABLE;
            CHECK(hw.river && riverTiles > 300, "river lanes marked (%d tiles)", riverTiles);

            /* Which tiles each vessel can enter. */
            int sea = -1, shallow = -1, lake = -1, riverLand = -1, dry = -1;
            for (int t = 0; t < hw.tileCount; t++) {
                Terrain tt = hw.terrain[t];
                bool rv = hw.river[t] >= RIVER_NAVIGABLE;
                if (tt == TERRAIN_SEA && sea < 0) sea = t;
                if (tt == TERRAIN_SHALLOWS && shallow < 0) shallow = t;
                if (tt == TERRAIN_LAKE && !rv && lake < 0) lake = t;
                if (!terrain_is_water(tt) && tt != TERRAIN_LAKE && rv && riverLand < 0) riverLand = t;
                if (!terrain_is_water(tt) && tt != TERRAIN_LAKE && !rv && hw.river[t] == 0 && dry < 0) dry = t;
            }
            CHECK(sea >= 0 && shallow >= 0 && lake >= 0 && riverLand >= 0 && dry >= 0, "sample tiles found");
            CHECK(vessel_can_enter(&hw, VESSEL_COG, sea) && vessel_can_enter(&hw, VESSEL_COG, shallow) &&
                  !vessel_can_enter(&hw, VESSEL_COG, lake) && !vessel_can_enter(&hw, VESSEL_COG, riverLand) &&
                  !vessel_can_enter(&hw, VESSEL_COG, dry), "a cog sails sea and coast, not lakes, rivers or land");
            CHECK(!vessel_can_enter(&hw, VESSEL_BARGE, sea) && vessel_can_enter(&hw, VESSEL_BARGE, shallow) &&
                  vessel_can_enter(&hw, VESSEL_BARGE, lake) && vessel_can_enter(&hw, VESSEL_BARGE, riverLand) &&
                  !vessel_can_enter(&hw, VESSEL_BARGE, dry), "a barge works rivers, lakes and shallows, not the open sea or land");
            CHECK(vessel_port_ok(&hw, VESSEL_BARGE, city[MAG]) && vessel_port_ok(&hw, VESSEL_BARGE, city[THO]) &&
                  vessel_port_ok(&hw, VESSEL_BARGE, city[COL]) && vessel_port_ok(&hw, VESSEL_BARGE, city[NOV]),
                  "river towns are barge ports (Magdeburg, Thorn, Cologne, Novgorod)");
            CHECK(vessel_port_ok(&hw, VESSEL_COG, city[HAM]) && vessel_port_ok(&hw, VESSEL_COG, city[LON]) &&
                  vessel_port_ok(&hw, VESSEL_COG, city[LUB]) && vessel_port_ok(&hw, VESSEL_COG, city[BRU]),
                  "cogs reach the estuary and harbour towns (Hamburg, London, Lübeck, Bruges)");
            CHECK(!vessel_port_ok(&hw, VESSEL_COG, city[MAG]) && !vessel_port_ok(&hw, VESSEL_COG, city[DOR]),
                  "inland towns are no ports for a cog");

            /* Voyages that must work, and ones that mustn't. */
            struct { int v, a, b; bool ok; } trips[] = {
                { VESSEL_COG, LUB, VIS, true }, { VESSEL_COG, LUB, BER, true }, { VESSEL_COG, BRU, LON, true },
                { VESSEL_COG, LUB, RIG, true }, { VESSEL_COG, DAN, STO, true }, { VESSEL_COG, LUB, LON, true },
                { VESSEL_BARGE, HAM, MAG, true }, { VESSEL_BARGE, DAN, THO, true },
                { VESSEL_COG, HAM, MAG, false }, { VESSEL_COG, DAN, THO, false },
            };
            for (int k = 0; k < (int)(sizeof trips / sizeof trips[0]); k++) {
                Route r;
                bool ok = vessel_find_route(&hw, (VesselType)trips[k].v, hw.cities[city[trips[k].a]].tile, hw.cities[city[trips[k].b]].tile, &r);
                CHECK(ok == trips[k].ok, "%s %s-%s %s", VESSELS[trips[k].v].name, want[trips[k].a], want[trips[k].b],
                      trips[k].ok ? "sails" : "has no way");
                if (argc > 1 && !strcmp(argv[1], "--routes"))
                    printf("  %s %s -> %s: %s %.1f days\n", VESSELS[trips[k].v].name, want[trips[k].a], want[trips[k].b],
                           ok ? "" : "no route", ok ? r.days : 0.0f);
                if (ok) route_free(&r);
            }
            /* No hired coastal boats in the Hanse: Visby, London and Bergen are
             * reached by ship, and the continent's towns still by road. */
            {
                Route rr;
                int shipOnly[] = { VIS, LON, BER };
                for (int k = 0; k < 3; k++) {
                    CHECK(!travel_find_route(&hw, hw.cities[city[LUB]].tile, hw.cities[city[shipOnly[k]]].tile, &rr),
                          "no caravan route from Lübeck to %s", want[shipOnly[k]]);
                    bool ok = vessel_find_route(&hw, VESSEL_COG, hw.cities[city[LUB]].tile, hw.cities[city[shipOnly[k]]].tile, &rr);
                    CHECK(ok, "but a cog sails there (%s)", want[shipOnly[k]]);
                    if (ok) route_free(&rr);
                }
                int reach = 0;
                for (int c = 0; c < hw.cityCount; c++) {
                    bool ok = travel_find_route(&hw, hw.cities[city[LUB]].tile, hw.cities[c].tile, &rr);
                    reach += ok;
                    if (ok) route_free(&rr);
                    if (argc > 1 && !strcmp(argv[1], "--routes")) printf("  by road from Lübeck to %s: %s\n", hw.cities[c].name, ok ? "yes" : "ship only");
                }
                CHECK(reach >= 15, "most towns still have a road from Lübeck (%d of %d)", reach, hw.cityCount);
                CHECK(travel_step_days(&w, TERRAIN_SHALLOWS) > 0 && travel_step_days(&hw, TERRAIN_SHALLOWS) < 0,
                      "Earth keeps its coastal boats; the Hanse has none for hire");
            }

            /* The League's trade: the Scania herring season and the Kontore. */
            {
                int sk = city[0];
                for (int c = 0; c < hw.cityCount; c++) if (!strcmp(hw.cities[c].name, "Skanör")) sk = c;
                CHECK(world_day_of_year(&hw, 1) == 121 && world_day_of_year(&w, 1) == 0, "the Hanse begins on 1 May; Earth keeps no calendar");
                char date[32];
                world_date_text(&hw, 1, true, date, sizeof date);
                CHECK(!strcmp(date, "1 May 1400"), "day 1 is %s", date);
                world_date_text(&hw, 246, true, date, sizeof date);
                CHECK(!strcmp(date, "1 Jan 1401"), "day 246 is %s", date);
                int inSeason = world_next_doy(&hw, 1, 240);     /* 28 August */
                int outSeason = world_next_doy(&hw, 1, 140);    /* 20 May */
                Npc *fisher = NULL;
                for (int i = 0; i < hw.cities[sk].npcCount && !fisher; i++) {
                    Npc *t = &hw.npcs[hw.cities[sk].firstNpc + i];
                    if (npc_will_buy(&hw, t, GOOD_SALT_FISH)) fisher = t;
                }
                CHECK(fisher != NULL, "a Skanör trader deals in herring");
                /* The salteries' output fills the market through the season. */
                supply_reset(&hw, inSeason - 30); supply_settle(&hw, inSeason);
                fisher->stockDay = -1;
                npc_restock(&hw, fisher, inSeason);
                int priceIn = npc_sell_price(&hw, fisher, GOOD_SALT_FISH), stockIn = fisher->stock.count[GOOD_SALT_FISH];
                supply_reset(&hw, 1); supply_settle(&hw, outSeason);
                fisher->stockDay = -1;
                npc_restock(&hw, fisher, outSeason);
                int priceOut = npc_sell_price(&hw, fisher, GOOD_SALT_FISH), stockOut = fisher->stock.count[GOOD_SALT_FISH];
                CHECK(priceIn * 3 < priceOut * 2, "herring is cheap at Skanör in season (the carriers take it round the Baltic) and dear out of it (%d d vs %d d)", priceIn, priceOut);
                CHECK(stockIn >= 6 && stockOut <= 1, "the season floods the market (%d in stock vs %d)", stockIn, stockOut);
                CHECK(world_season_pct(&hw, city[HAM], GOOD_SALT_FISH, inSeason) == 0, "the season is Skanör's alone");
                supply_reset(&hw, 1);

                /* Kontore: a League merchant's terms at Bergen, Novgorod, Bruges and London. */
                CHECK(hw.cities[city[BER]].kontor && hw.cities[city[NOV]].kontor && hw.cities[city[BRU]].kontor && hw.cities[city[LON]].kontor &&
                      !hw.cities[city[LUB]].kontor, "the four Kontore");
                Npc *kt = &hw.npcs[hw.cities[city[BRU]].firstNpc];
                npc_restock(&hw, kt, 3);
                int buyK = npc_sell_price(&hw, kt, GOOD_WOOL_CLOTH), sellK = npc_buy_price(&hw, kt, GOOD_WOOL_CLOTH);
                hw.cities[city[BRU]].kontor = false;
                int buyO = npc_sell_price(&hw, kt, GOOD_WOOL_CLOTH), sellO = npc_buy_price(&hw, kt, GOOD_WOOL_CLOTH);
                hw.cities[city[BRU]].kontor = true;
                CHECK(buyK < buyO && sellK > sellO, "Bruges Kontor: cloth bought at %d d (not %d), sold at %d d (not %d)", buyK, buyO, sellK, sellO);
            }

            /* Supply and demand: each town's price for a good follows how much
             * of it has come in or gone out lately, and drifts back over weeks. */
            {
                int ham = city[HAM];
                Npc *gt = NULL, *lt = NULL;
                for (int i = 0; i < hw.npcCount; i++) {
                    Npc *t = &hw.npcs[i];
                    if (t->traveller || !npc_will_buy(&hw, t, GOOD_GRAIN)) continue;
                    if (!gt && t->city == ham) gt = t;
                    if (!lt && t->city == city[LUB]) lt = t;
                }
                CHECK(gt && lt, "grain buyers in Hamburg and Lübeck");
                supply_reset(&hw, 1);
                CHECK(supply_level(&hw, ham, GOOD_GRAIN) == 1.0f && supply_level(&w, 0, GOOD_GRAIN) == 1.0f, "markets start level");
                int before = npc_buy_price(&hw, gt, GOOD_GRAIN), lubBefore = npc_buy_price(&hw, lt, GOOD_GRAIN);
                int askBefore = npc_sell_price(&hw, gt, GOOD_GRAIN);
                supply_record(&hw, ham, GOOD_GRAIN, 100);
                int after = npc_buy_price(&hw, gt, GOOD_GRAIN);
                CHECK(after * 10 <= before * 7, "100 grain sold in Hamburg drops its price (%d d -> %d d)", before, after);
                CHECK(npc_sell_price(&hw, gt, GOOD_GRAIN) < askBefore, "and what they ask for grain too");
                CHECK(npc_buy_price(&hw, lt, GOOD_GRAIN) == lubBefore, "Lübeck's grain price is untouched (%d d)", lubBefore);
                supply_settle(&hw, 11);
                int mid = npc_buy_price(&hw, gt, GOOD_GRAIN);
                CHECK(mid > after && mid <= before, "ten days on it's recovered, carried off to the neighbours (%d d -> %d d -> %d d)", before, after, mid);
                supply_settle(&hw, 36);
                int later = npc_buy_price(&hw, gt, GOOD_GRAIN);
                CHECK(later * 10 >= before * 9, "five weeks on it's back (%d d of %d d)", later, before);

                /* Scarcity: buying a town out raises the price; dear goods move faster. */
                supply_reset(&hw, 1);
                supply_record(&hw, ham, GOOD_GRAIN, -40);
                CHECK(supply_level(&hw, ham, GOOD_GRAIN) > 1.15f, "buying 40 grain out of Hamburg makes it dearer (x%.2f)", supply_level(&hw, ham, GOOD_GRAIN));
                CHECK(supply_depth(&hw, ham, GOOD_SILK) < supply_depth(&hw, ham, GOOD_GRAIN) / 10,
                      "a few bolts of silk move its price like a cartload of grain (%.0f vs %.0f)",
                      supply_depth(&hw, ham, GOOD_SILK), supply_depth(&hw, ham, GOOD_GRAIN));
                CHECK(supply_level(&hw, ham, GOOD_GRAIN) <= SUPPLY_MAX_LEVEL, "prices stay within bounds");
                supply_record(&hw, ham, GOOD_GRAIN, 100000);
                CHECK(supply_level(&hw, ham, GOOD_GRAIN) >= SUPPLY_MIN_LEVEL, "even a flood keeps a floor");

                /* A deal records what moved: sold into the town, bought out of it; coins don't count. */
                supply_reset(&hw, 1);
                Basket deal = { 0 };
                deal.sell[GOOD_GRAIN] = 20; deal.buy[GOOD_SALT] = 5; deal.sell[GOOD_GROAT] = 3;
                supply_record_deal(&hw, ham, &deal);
                CHECK(hw.cities[ham].surplus[GOOD_GRAIN] == 20 && hw.cities[ham].surplus[GOOD_SALT] == -5 &&
                      hw.cities[ham].surplus[GOOD_GROAT] == 3, "a deal shifts the town's supply, coins included");

                /* Saved with the game; older saves start level. */
                const char *spath = "test_save_supply.dat";
                Player sp = { .day = 1, .tile = hw.cities[ham].tile };
                CHECK(save_write(spath, &hw, &sp), "supply saves");
                supply_reset(&hw, 1);
                Player back = { 0 };
                CHECK(save_read(spath, &hw, &back) && hw.cities[ham].surplus[GOOD_GRAIN] == 20 && hw.supplyDay == 1, "supply restored");
                CHECK(save_write_version(spath, &hw, &sp, 5) && save_read(spath, &hw, &back) &&
                      hw.cities[ham].surplus[GOOD_GRAIN] == 0, "a v5 save loads with level markets");
                remove(spath);
                supply_reset(&hw, 1);
            }

            /* Coins as commodities: each realm mints its own, worth face value at
             * home, less abroad, and floating with the town's supply of them. */
            {
                int lub = city[LUB], col = city[COL], nov = city[NOV], dan = city[DAN];
                CHECK(good_is_coin(GOOD_LUBECK_SCHILLING) && good_is_coin(GOOD_FLEMISH_GROAT) && !good_is_coin(GOOD_TIN) &&
                      world_has_good(&hw, GOOD_RHENISH_GULDEN) && !world_has_good(&w, GOOD_RHENISH_GULDEN) &&
                      !world_has_good(&hw, GOOD_GROAT) && world_has_good(&w, GOOD_GROAT), "each world's coins");
                CHECK(coin_local(&hw, lub) == GOOD_LUBECK_SCHILLING && coin_local(&hw, dan) == GOOD_PRUSSIAN_SCHILLING &&
                      coin_local(&hw, city[LON]) == GOOD_ENGLISH_GROAT && coin_local(&hw, city[BRU]) == GOOD_FLEMISH_GROAT &&
                      coin_local(&hw, nov) == GOOD_NOVGOROD_SILVER && coin_local(&w, 0) == GOOD_DUCAT, "every realm mints its own");
                supply_reset(&hw, 1);
                mint_reset(&hw);
                int gCol = coin_worth(&hw, col, GOOD_RHENISH_GULDEN), gNov = coin_worth(&hw, nov, GOOD_RHENISH_GULDEN);
                CHECK(gCol == 110 && gNov < gCol, "gulden are worth more in Cologne (%d d) than in Novgorod (%d d)", gCol, gNov);
                CHECK(coin_worth(&hw, nov, GOOD_PENNY) == 1 && coin_worth(&w, 0, GOOD_GROAT) == 10, "pennies are the unit of account; Earth's groat is 10 d");
                supply_record(&hw, lub, GOOD_RHENISH_GULDEN, 200);
                int flooded = coin_worth(&hw, lub, GOOD_RHENISH_GULDEN);
                CHECK(flooded < 99, "200 gulden spent in Lübeck cheapen them there (%d d)", flooded);
                supply_reset(&hw, 1);

                /* Traders keep their own realm's coin. */
                int seenLocal = 0, seenGroat = 0;
                for (int i = 0; i < hw.cities[lub].npcCount; i++) {
                    Npc *t = &hw.npcs[hw.cities[lub].firstNpc + i];
                    npc_restock(&hw, t, 1);
                    seenLocal += t->stock.count[GOOD_LUBECK_SCHILLING];
                    seenGroat += t->stock.count[GOOD_GROAT] + t->stock.count[GOOD_DUCAT];
                }
                CHECK(seenLocal > 0 && seenGroat == 0, "Lübeck traders hold Lübeck schillings (%d), no Earth coins", seenLocal);

                /* A deal with mixed coins balances at the town's worth. */
                Npc *m = NULL;
                for (int i = 0; i < hw.cities[lub].npcCount && !m; i++) {
                    Npc *t = &hw.npcs[hw.cities[lub].firstNpc + i];
                    for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g) && t->stock.count[g] && npc_sell_price(&hw, t, g) >= 20) { m = t; break; }
                }
                CHECK(m != NULL, "a Lübeck trader with something to sell");
                int item = -1;
                for (int g = 0; g < GOOD_COUNT && item < 0; g++) if (!good_is_coin(g) && m->stock.count[g] && npc_sell_price(&hw, m, g) >= 20) item = g;
                Inventory mine = { 0 };
                mine.count[GOOD_RHENISH_GULDEN] = 1; mine.count[GOOD_ORTUG] = 5; mine.count[GOOD_PENNY] = 3;
                mine.count[GOOD_PACKHORSE] = 1;
                int myWorth = purse_worth(&hw, lub, &mine);
                CHECK(myWorth == 99 + 5 * 7 + 3, "a gulden, five örtugs and three pennies are worth %d d in Lübeck", myWorth);
                Basket mb = { 0 };
                mb.buy[item] = 1;
                int price = npc_sell_price(&hw, m, item);
                if (price <= myWorth && trade_balance(&hw, m, &mine, &mb)) {
                    DealQuote mq = trade_quote(&hw, m, &mine, &mb);
                    CHECK(mq.ok && mq.gap == 0, "mixed coins balance the deal for %s (%d d, gap %d)", GOODS[item].name, price, mq.gap);
                    CHECK(trade_execute(&hw, m, &mine, &mb, NULL) && purse_worth(&hw, lub, &mine) == myWorth - price,
                          "and pay exactly its price (%d d left)", purse_worth(&hw, lub, &mine));
                } else CHECK(0, "couldn't balance %s at %d d", GOODS[item].name, price);

                /* No coins in the basket: settled from the purse in coin, nothing re-minted into Earth's. */
                Inventory p2 = { 0 };
                p2.count[GOOD_LUBECK_SCHILLING] = 20; p2.count[GOOD_PACKHORSE] = 1;
                m->stock.count[item]++;
                Basket auto_ = { 0 };
                auto_.buy[item] = 1;
                int before2 = purse_worth(&hw, lub, &p2), price2 = npc_sell_price(&hw, m, item);
                CHECK(trade_execute(&hw, m, &p2, &auto_, NULL) && purse_worth(&hw, lub, &p2) == before2 - price2 &&
                      p2.count[GOOD_GROAT] == 0 && p2.count[GOOD_DUCAT] == 0, "a plain purchase pays in schillings and change (%d d left)", purse_worth(&hw, lub, &p2));

                /* Officials take coin at face, change in kinds you hold. */
                Inventory p3 = { 0 };
                p3.count[GOOD_RHENISH_GULDEN] = 1; p3.count[GOOD_LUBECK_SCHILLING] = 1;
                CHECK(inv_pay(&p3, 56) && inv_purse(&p3) == 110 + 12 - 56 && p3.count[GOOD_GROAT] == 0,
                      "paying 56 d with a gulden leaves %d d face", inv_purse(&p3));
                CHECK(p3.count[GOOD_LUBECK_SCHILLING] >= 1 && p3.count[GOOD_RHENISH_GULDEN] == 0, "change in schillings and pennies");
                CHECK(!inv_pay(&p3, 1000) && inv_purse(&p3) == 66, "a short purse pays nothing");
                inv_receive(&p3, 100, GOOD_PRUSSIAN_SCHILLING);
                CHECK(p3.count[GOOD_PRUSSIAN_SCHILLING] == 10 && inv_purse(&p3) == 166, "received in Prussian schillings");
            }

            /* Mining and minting: Rammelsberg silver goes to the Empire's mints,
             * so a year of it cheapens the Empire's coin; copper and iron from the
             * Swedish mines keep those metals cheap in Stockholm. */
            {
                int col = city[COL], lub = city[LUB], sto = city[STO];
                const MineDef *ram = NULL;
                for (int i = 0; i < hw.def->mineCount; i++) if (!strcmp(hw.def->mines[i].name, "Rammelsberg")) ram = &hw.def->mines[i];
                CHECK(ram && mine_realm(&hw, ram) == hw.cities[col].realm && ram->good == GOOD_RHENISH_GULDEN, "Rammelsberg silver feeds the Empire's mint");
                supply_reset(&hw, 1);
                mint_reset(&hw);
                CHECK(mint_power(&hw, hw.cities[col].realm) == 1.0f && mint_index(&hw, hw.cities[col].realm) == 100, "prices start at 100");
                int gulden0 = coin_worth(&hw, col, GOOD_RHENISH_GULDEN), sch0 = coin_worth(&hw, lub, GOOD_LUBECK_SCHILLING);
                Npc *gt = NULL;
                for (int i = 0; i < hw.cities[col].npcCount && !gt; i++) {
                    Npc *t = &hw.npcs[hw.cities[col].firstNpc + i];
                    if (npc_will_buy(&hw, t, GOOD_GRAIN)) gt = t;
                }
                CHECK(gt != NULL, "a grain trader in Cologne");
                gt->stockDay = -1;
                npc_restock(&hw, gt, 1);
                int coins0 = gt->stock.count[GOOD_RHENISH_GULDEN];
                float grainInGulden0 = (float)npc_sell_price(&hw, gt, GOOD_GRAIN) / gulden0;

                supply_settle(&hw, 366);   /* a year */
                int gulden1 = coin_worth(&hw, col, GOOD_RHENISH_GULDEN);
                float grainInGulden1 = (float)npc_sell_price(&hw, gt, GOOD_GRAIN) / gulden1;
                int idx = mint_index(&hw, hw.cities[col].realm);
                CHECK(gulden1 < gulden0 && gulden1 >= gulden0 * 85 / 100, "a year of Goslar silver: a gulden is worth %d d, not %d d", gulden1, gulden0);
                CHECK(grainInGulden1 > grainInGulden0, "grain costs more gulden (%.4f vs %.4f)", grainInGulden1, grainInGulden0);
                CHECK(idx >= 103 && idx <= 115, "the Empire's price index is %d after a year", idx);
                CHECK(coin_worth(&hw, lub, GOOD_LUBECK_SCHILLING) == sch0 && mint_index(&hw, hw.cities[lub].realm) == 100,
                      "Lübeck has no mine: its schilling holds (%d d)", sch0);
                gt->stockDay = -1;
                npc_restock(&hw, gt, 1);
                CHECK(gt->stock.count[GOOD_RHENISH_GULDEN] >= coins0, "more coin about: traders hold %d gulden (was %d)", gt->stock.count[GOOD_RHENISH_GULDEN], coins0);
                CHECK(supply_level(&hw, sto, GOOD_COPPER) < 0.85f && supply_level(&hw, sto, GOOD_IRON) < 0.85f,
                      "Falun copper (x%.2f) and Bergslagen iron (x%.2f) are cheap in Stockholm",
                      supply_level(&hw, sto, GOOD_COPPER), supply_level(&hw, sto, GOOD_IRON));

                /* Saved with the game. */
                const char *mpath = "test_save_mint.dat";
                Player mp = { .day = 366, .tile = hw.cities[col].tile };
                float minted = hw.realms[hw.cities[col].realm].minted;
                CHECK(minted > 0 && save_write(mpath, &hw, &mp), "mint saves");
                mint_reset(&hw);
                Player mback = { 0 };
                CHECK(save_read(mpath, &hw, &mback) && hw.realms[hw.cities[col].realm].minted == minted, "minted coin restored");
                CHECK(save_write_version(mpath, &hw, &mp, 6) && save_read(mpath, &hw, &mback) && hw.realms[hw.cities[col].realm].minted == 0,
                      "a v6 save starts the mints afresh");
                remove(mpath);
                mint_reset(&hw);
                supply_reset(&hw, 1);
                gt->stockDay = -1;
            }

            /* Export rules: customs at departure, no random searches. England takes a
             * third of wool's worth leaving the kingdom and lets none of its coin
             * out; the Teutonic Order keeps its amber. */
            {
                int lon = city[LON], bru = city[BRU], dan = city[DAN], bos = -1;
                for (int c = 0; c < hw.cityCount; c++) if (!strcmp(hw.cities[c].name, "Boston")) bos = c;
                int eng = hw.cities[lon].realm;
                CHECK(law_export_duty(&hw, eng, GOOD_RAW_WOOL) == 33 && law_export_duty(&hw, eng, GOOD_ENGLISH_GROAT) == LAW_EXPORT_BANNED &&
                      law_export_duty(&hw, hw.cities[dan].realm, GOOD_AMBER) == LAW_EXPORT_BANNED &&
                      law_export_duty(&hw, eng, GOOD_TIN) == 0 && law_export_duty(&w, 0, GOOD_RAW_WOOL) == 0, "the export rules");

                /* Buying wool in London is no trouble... */
                Npc *wt = NULL;
                for (int i = 0; i < hw.cities[lon].npcCount && !wt; i++) {
                    Npc *t = &hw.npcs[hw.cities[lon].firstNpc + i];
                    npc_restock(&hw, t, 1);
                    if (t->stock.count[GOOD_RAW_WOOL]) wt = t;
                }
                if (!wt) { wt = &hw.npcs[hw.cities[lon].firstNpc]; wt->stock.count[GOOD_RAW_WOOL] += 5; }
                Inventory cart = { 0 };
                cart.count[GOOD_PACKHORSE] = 1;
                inv_receive(&cart, 500, GOOD_ENGLISH_GROAT);
                Basket wool = { 0 };
                wool.buy[GOOD_RAW_WOOL] = 1;
                CHECK(trade_execute(&hw, wt, &cart, &wool, NULL) && cart.count[GOOD_RAW_WOOL] == 1, "buying wool in London works");
                cart.count[GOOD_RAW_WOOL] = 10;

                /* ...leaving with it is where customs come in. */
                Customs cu = law_customs(&hw, eng, hw.cities[bru].realm, &cart, NULL);
                CHECK(cu.banned == GOOD_ENGLISH_GROAT, "English groats may not leave England (banned: %d)", cu.banned);
                cart.count[GOOD_ENGLISH_GROAT] = 0;
                inv_receive(&cart, 200, GOOD_FLEMISH_GROAT);
                cu = law_customs(&hw, eng, hw.cities[bru].realm, &cart, NULL);
                CHECK(cu.banned < 0 && cu.duty == (10 * 15 * 33 + 99) / 100 && cu.dutyGood == GOOD_RAW_WOOL,
                      "ten bales of wool for Bruges pay %d d duty", cu.duty);
                Inventory hold = { 0 };
                hold.count[GOOD_RAW_WOOL] = 100;
                cu = law_customs(&hw, eng, hw.cities[bru].realm, &cart, &hold);
                CHECK(cu.duty == (110 * 15 * 33 + 99) / 100, "the ship's hold counts too (%d d)", cu.duty);
                cu = law_customs(&hw, eng, bos >= 0 ? hw.cities[bos].realm : eng, &cart, &hold);
                CHECK(bos >= 0 && cu.banned < 0 && cu.duty == 0, "London to Boston stays in England: no customs");
                Inventory amber = { 0 };
                amber.count[GOOD_AMBER] = 3;
                CHECK(law_customs(&hw, hw.cities[dan].realm, hw.cities[city[LUB]].realm, &amber, NULL).banned == GOOD_AMBER, "the Order's amber stays in Prussia");
                CHECK(law_customs(&hw, hw.cities[city[LUB]].realm, hw.cities[dan].realm, &amber, NULL).banned < 0, "amber may go to Prussia");

                /* Mining policy: a realm whose prices pass 115 shuts its silver mine,
                 * and opens it again once they're back to 105. */
                mint_reset(&hw);
                int emp = hw.cities[city[COL]].realm;
                int ram = -1;
                for (int i = 0; i < hw.def->mineCount; i++) if (!strcmp(hw.def->mines[i].name, "Rammelsberg")) ram = i;
                CHECK(ram >= 0 && mine_open(&hw, ram), "Rammelsberg is working");
                hw.realms[emp].minted = 200000.0f * 0.16f;   /* index 116 */
                const char *news = mint_policy(&hw);
                CHECK(!mine_open(&hw, ram) && news && strstr(news, "Rammelsberg"), "at index %d the Emperor shuts Rammelsberg (%s)", mint_index(&hw, emp), news ? news : "no news");
                float before = hw.realms[emp].minted;
                mint_day(&hw);
                CHECK(hw.realms[emp].minted < before && hw.realms[emp].minted > before * 0.99f, "a shut mine mints nothing; the coin only drains");
                hw.realms[emp].minted = 200000.0f * 0.04f;   /* index 104 */
                news = mint_policy(&hw);
                CHECK(mine_open(&hw, ram) && news, "back at %d it opens again", mint_index(&hw, emp));
                CHECK(mint_policy(&hw) == NULL, "no news when nothing changes");

                /* Saved with the game. */
                hw.realms[emp].minted = 200000.0f * 0.2f;
                mint_policy(&hw);
                const char *cpath = "test_save_mines.dat";
                Player cp = { .day = 1, .tile = hw.cities[lon].tile };
                CHECK(save_write(cpath, &hw, &cp), "mines save");
                mint_reset(&hw);
                Player cback = { 0 };
                CHECK(save_read(cpath, &hw, &cback) && !mine_open(&hw, ram), "a shut mine stays shut after loading");
                CHECK(save_write_version(cpath, &hw, &cp, 7) && save_read(cpath, &hw, &cback) && mine_open(&hw, ram), "v7 saves have every mine open");
                remove(cpath);
                mint_reset(&hw);
            }

            /* Historic roads: drawn town to town over the land, and twice as quick. */
            {
                int lub = city[LUB], lun = city[LUN], ham = city[HAM], dan = city[DAN], tho = city[THO];
                CHECK(hw.road && hw.roadPathCount >= 8 && w.road == NULL, "the Hanse has roads (%d stretches); Earth none yet", hw.roadPathCount);
                const WorldRoad *salt = NULL;
                for (int i = 0; i < hw.roadPathCount; i++)
                    if (!strcmp(hw.def->roads[hw.roadPaths[i].road].name, "Old Salt Road")) salt = &hw.roadPaths[i];
                CHECK(salt && salt->count >= 2 &&
                      ((salt->tiles[0] == hw.cities[lun].tile && salt->tiles[salt->count - 1] == hw.cities[lub].tile) ||
                       (salt->tiles[0] == hw.cities[lub].tile && salt->tiles[salt->count - 1] == hw.cities[lun].tile)),
                      "the Old Salt Road runs from Lüneburg to Lübeck");
                bool linked = salt != NULL;
                for (int k = 0; salt && k + 1 < salt->count; k++) {
                    bool nb = false;
                    for (int e = 0; e < hw.tiles[salt->tiles[k]].cornerCount; e++) nb |= hw.tiles[salt->tiles[k]].neighbors[e] == salt->tiles[k + 1];
                    linked &= nb && hw.road[salt->tiles[k]] && !terrain_is_water(hw.terrain[salt->tiles[k]]);
                }
                CHECK(linked, "a road is a chain of neighbouring land tiles");

                Route byRoad, across;
                CHECK(travel_find_route(&hw, hw.cities[lub].tile, hw.cities[lun].tile, &byRoad) &&
                      travel_find_route_ex(&hw, hw.cities[lub].tile, hw.cities[lun].tile, TRAVEL_NO_ROADS, &across), "Lübeck to Lüneburg both ways");
                CHECK(byRoad.days <= across.days * 0.65f, "by the Old Salt Road %.1f days, across country %.1f", byRoad.days, across.days);
                route_free(&byRoad); route_free(&across);
                CHECK(travel_tile_step(&hw, hw.cities[ham].tile) < travel_step_days(&hw, hw.terrain[hw.cities[ham].tile]), "a road tile is quicker to cross");
                Route vistula;
                CHECK(travel_find_route(&hw, hw.cities[dan].tile, hw.cities[tho].tile, &vistula), "Danzig to Thorn");
                int onRoad = 0;
                for (int k = 1; k < vistula.count; k++) onRoad += hw.road[vistula.tiles[k]] != 0;
                CHECK(onRoad * 10 >= (vistula.count - 1) * 7, "the trip to Thorn keeps to the road (%d of %d tiles)", onRoad, vistula.count - 1);
                route_free(&vistula);
            }

            /* Populations: every town has one, in a sensible order. */
            {
                bool all = true;
                for (int c = 0; c < hw.cityCount; c++) all &= hw.cities[c].population >= 300;
                CHECK(all, "every Hanse town has a population");
                int pop[NWANT];
                for (int k = 0; k < NWANT; k++) pop[k] = hw.cities[city[k]].population;
                CHECK(pop[COL] >= 30000 && pop[BRU] >= 30000 && pop[LON] >= 30000, "Cologne, Bruges and London are the great cities");
                CHECK(pop[COL] > pop[LUB] && pop[LUB] > pop[DAN] && pop[DAN] > pop[VIS] && pop[LUB] > pop[BER], "Cologne > Lübeck > Danzig > Visby; Lübeck > Bergen");
                int sko = -1;
                for (int c = 0; c < hw.cityCount; c++) if (!strcmp(hw.cities[c].name, "Skanör")) sko = c;
                CHECK(sko >= 0 && hw.cities[sko].population < pop[VIS], "Skanör is a fishing village outside the fair");
                long total = 0;
                for (int c = 0; c < hw.cityCount; c++) total += hw.cities[c].population;
                CHECK(total > 300000 && total < 600000, "the towns hold %ld people", total);
                bool earthNone = true;
                for (int c = 0; c < w.cityCount; c++) earthNone &= w.cities[c].population == 0;
                CHECK(earthNone, "Earth's cities have no figures yet");
            }

            /* Works: the town's people at the salt pans, looms and breweries. */
            {
                CHECK(hw.def->workCount >= 12 && w.def->workCount == 0, "the Hanse has %d works; Earth none", hw.def->workCount);
                bool towns = true, staffed = true;
                for (int i = 0; i < hw.def->workCount; i++) towns &= work_city(&hw, &hw.def->works[i]) >= 0;
                for (int c = 0; c < hw.cityCount; c++) staffed &= works_employed(&hw, c) * 100 <= hw.cities[c].population * 40;
                CHECK(towns, "every work belongs to a town");
                CHECK(staffed, "no town has more than 40%% of its people at the works");
                int lun = city[LUN], lub = city[LUB], sto = city[STO], bru = city[BRU], ber = city[BER];
                CHECK(works_employed(&hw, lun) > 0 && works_employed(&hw, sto) == 0, "Lüneburg's people work the pans; Falun's miners live up country (%d)", works_employed(&hw, sto));
                const WorkDef *salt = NULL, *falun = NULL;
                for (int i = 0; i < hw.def->workCount; i++) {
                    if (hw.def->works[i].good == GOOD_SALT && work_city(&hw, &hw.def->works[i]) == lun) salt = &hw.def->works[i];
                    if (!strcmp(hw.def->works[i].name, "Falun copper")) falun = &hw.def->works[i];
                }
                CHECK(salt && falun && falun->mine, "Lüneburg saltworks, and Falun is a mine");
                WorkDef twice = *salt; twice.workers *= 2;
                CHECK(fabsf(work_output(&twice) - 2 * work_output(salt)) < 1e-4f && work_output(salt) > 0, "output follows the workers");

                supply_reset(&hw, 1);
                supply_settle(&hw, 61);
                float sLun = supply_level(&hw, lun, GOOD_SALT), sLub = supply_level(&hw, lub, GOOD_SALT);
                CHECK(sLun < 0.88f && sLub > 0.99f, "two months on, salt is cheap at Lüneburg (x%.2f), not at Lübeck (x%.2f)", sLun, sLub);
                CHECK(supply_level(&hw, bru, GOOD_WOOL_CLOTH) < 0.85f && supply_level(&hw, ber, GOOD_STOCKFISH) < 0.8f, "Bruges cloth (x%.2f) and Bergen stockfish (x%.2f) are cheap at home",
                      supply_level(&hw, bru, GOOD_WOOL_CLOTH), supply_level(&hw, ber, GOOD_STOCKFISH));
                bool bounded = true;
                for (int c = 0; c < hw.cityCount; c++) for (int g = 0; g < GOOD_COUNT; g++) bounded &= supply_level(&hw, c, g) >= SUPPLY_MIN_LEVEL;
                CHECK(bounded, "levels stay within bounds");
                supply_reset(&hw, 1);
            }

            /* Townspeople (milestone 6): one Person per townsman, built from the seed. */
            {
                people_build(&hw);   /* fresh: earlier checks have run the days on */
                int lub = city[LUB], bru = city[BRU], ham = city[HAM], ska = -1;
                for (int c = 0; c < hw.cityCount; c++) if (!strcmp(hw.cities[c].name, "Skanör")) ska = c;
                int pop = 0;
                bool everyTown = true, counted = true;
                for (int c = 0; c < hw.cityCount; c++) {
                    pop += hw.cities[c].population;
                    everyTown &= hw.cities[c].personCount * PEOPLE_PER_AGENT >= hw.cities[c].population;
                    int counts[POP_CLASS_COUNT], sum = 0;
                    int total = people_town_counts(&hw, c, counts);
                    for (int k = 0; k < POP_CLASS_COUNT; k++) sum += counts[k];
                    counted &= total == hw.cities[c].population && sum == total;
                }
                CHECK(everyTown && counted, "every town has its people, and its classes add up");
                CHECK(hw.peopleCount * PEOPLE_PER_AGENT >= pop && hw.peopleCount <= pop + 6 * hw.cityCount, "%d people for %d townspeople", hw.peopleCount, pop);
                CHECK(people_count(&hw, lub, -1) == 22000, "Lübeck has %d people", people_count(&hw, lub, -1));
                CHECK(people_count(&hw, lub, POP_LABORERS) > people_count(&hw, lub, POP_BURGHERS) &&
                      people_count(&hw, lub, POP_BURGHERS) > people_count(&hw, lub, POP_NOBLES) && people_count(&hw, lub, POP_NOBLES) > 0,
                      "more laborers than burghers, more burghers than nobles");
                CHECK(people_count(&hw, ska, -1) == 800 && people_count(&hw, bru, -1) == 40000, "Skanör a village, Bruges a city");
                bool inTown = true, sane = true;
                for (int i = 0; i < hw.peopleCount; i++) {
                    const Person *p = &hw.people[i];
                    const City *c = &hw.cities[p->city];
                    inTown &= i >= c->firstPerson && i < c->firstPerson + c->personCount;
                    sane &= p->money > 0 && p->cls < POP_CLASS_COUNT && p->wage > 0 && (p->job < 0 || p->cls == POP_LABORERS);
                }
                CHECK(inTown && sane, "each person lives in their own town's range, with money and an income; only laborers hold works jobs");
                float noble = 0, laborer = 0; int nn = 0, nl = 0;
                for (int i = 0; i < hw.cities[lub].personCount; i++) {
                    const Person *p = &hw.people[hw.cities[lub].firstPerson + i];
                    if (p->cls == POP_NOBLES) { noble += p->money; nn++; }
                    if (p->cls == POP_LABORERS) { laborer += p->money; nl++; }
                }
                CHECK(nn && nl && noble / nn > 20.0f * laborer / nl, "a noble's purse (%.0f d) dwarfs a laborer's (%.1f d)", noble / nn, laborer / nl);
                CHECK(strcmp(person_name(&hw, &hw.people[hw.cities[lub].firstPerson]), "someone"), "people have names");
                /* The same seed, the same people. */
                uint32_t a = 0;
                for (int i = 0; i < hw.peopleCount; i += 97) a = a * 31u + hw.people[i].seed + (uint32_t)hw.people[i].money;
                people_build(&hw);
                uint32_t b = 0;
                for (int i = 0; i < hw.peopleCount; i += 97) b = b * 31u + hw.people[i].seed + (uint32_t)hw.people[i].money;
                CHECK(a == b, "rebuilding gives the same people");
                /* Jobs: the works hire the town's laborers. */
                int brew = -1, looms = -1, vist = -1, atBrew = 0;
                for (int i = 0; i < hw.def->workCount; i++) {
                    if (!strcmp(hw.def->works[i].name, "Hamburg breweries")) brew = i;
                    if (!strcmp(hw.def->works[i].name, "Bruges looms")) looms = i;
                    if (!strcmp(hw.def->works[i].name, "Vistula grain")) vist = i;
                }
                for (int i = 0; i < hw.cities[ham].personCount; i++) atBrew += hw.people[hw.cities[ham].firstPerson + i].job == brew;
                CHECK(brew >= 0 && work_staff(&hw, brew) == 1500 && atBrew == 1500, "Hamburg's breweries hire 1,500 of its laborers (%d)", atBrew);
                CHECK(looms >= 0 && work_staff(&hw, looms) == 2500 && works_employed(&hw, bru) == 2500, "Bruges's looms hire 2,500");
                CHECK(vist >= 0 && work_staff(&hw, vist) == hw.def->works[vist].workers, "rural works keep their headcount");
                CHECK(works_employed(&hw, lub) == 0, "Lübeck has no works, so no works jobs");
                /* A work short of hands makes less. */
                int saved = hw.workStaff[brew];
                hw.workStaff[brew] = 750;
                CHECK(work_staff(&hw, brew) == 750 && fabsf(work_made_d(&hw, ham, GOOD_BEER) - 750 * WORK_D_PER_WORKER) < 0.001f, "half the brewers, half the beer");
                hw.workStaff[brew] = saved;
                /* Pay: after a week everyone has been paid once, and nobody hoards past a month. */
                double before = 0, after = 0;
                for (int i = 0; i < hw.peopleCount; i++) before += hw.people[i].money;
                for (int d = 1; d <= PEOPLE_SHOP_DAYS; d++) people_day(&hw, d);
                bool capped = true;
                for (int i = 0; i < hw.peopleCount; i++) {
                    after += hw.people[i].money;
                    capped &= hw.people[i].money <= hw.people[i].wage * PEOPLE_SAVINGS_DAYS + 0.01f;
                }
                CHECK(after > before && capped, "a week's pay comes in (%.0f -> %.0f d), savings capped", before, after);
                /* Needs: people buy what they need from the market, as far as their money goes. */
                people_build(&hw);
                supply_reset(&hw, 1);
                for (int d = 1; d <= 28; d++) people_day(&hw, d);
                int fed = 0, labs = 0, nobleLux = 0, nobles = 0;
                for (int i = 0; i < hw.cities[lub].personCount; i++) {
                    const Person *p = &hw.people[hw.cities[lub].firstPerson + i];
                    if (p->cls == POP_LABORERS) { labs++; fed += p->met[NEED_BASIC] > 230; }
                    if (p->cls == POP_NOBLES) { nobles++; nobleLux += p->met[NEED_LUXURY] > 230; }
                }
                CHECK(fed > labs * 9 / 10, "at ordinary prices nearly every laborer eats well (%d of %d)", fed, labs);
                CHECK(nobleLux > nobles * 9 / 10, "nobles live in luxury (%d of %d)", nobleLux, nobles);
                CHECK(hw.cities[lub].surplus[GOOD_GRAIN] < 0 && hw.cities[lub].surplus[GOOD_FURS] < 0 && hw.cities[lub].surplus[GOOD_SALT] < 0,
                      "what they buy leaves Lübeck's market (grain %.2f, furs %.2f)", hw.cities[lub].surplus[GOOD_GRAIN], hw.cities[lub].surplus[GOOD_FURS]);
                /* A dear year: with every staple at its dearest, laborers go short and buy less of the rest. */
                people_build(&hw);
                supply_reset(&hw, 1);
                const int staples[] = { GOOD_GRAIN, GOOD_BEER, GOOD_SALT_FISH, GOOD_SALT, GOOD_STOCKFISH };
                float clothBefore = 0, clothAfter = 0;
                for (int d = 1; d <= 7; d++) { float s0 = hw.cities[lub].surplus[GOOD_WOOL_CLOTH]; people_day(&hw, d); clothBefore += s0 - hw.cities[lub].surplus[GOOD_WOOL_CLOTH]; }
                for (int d = 8; d <= 56; d++) {
                    for (int k = 0; k < 5; k++) hw.cities[lub].surplus[staples[k]] = -supply_depth(&hw, lub, staples[k]) * 1.2f;
                    float s0 = hw.cities[lub].surplus[GOOD_WOOL_CLOTH];
                    people_day(&hw, d);
                    if (d > 49) clothAfter += s0 - hw.cities[lub].surplus[GOOD_WOOL_CLOTH];
                }
                int hungry = 0; labs = 0;
                for (int i = 0; i < hw.cities[lub].personCount; i++) {
                    const Person *p = &hw.people[hw.cities[lub].firstPerson + i];
                    if (p->cls == POP_LABORERS) { labs++; hungry += p->met[NEED_BASIC] < 230; }
                }
                CHECK(hungry > labs / 2, "staples at x2.5: most laborers go short (%d of %d)", hungry, labs);
                {
                    PeopleSummary ps;
                    CHECK(people_summary(&hw, lub, &ps) && ps.total == 22000 && ps.hungryTotal > 0 && ps.atWorks == works_employed(&hw, lub),
                          "Lübeck's summary: %d people, %d going hungry, %d at the works", ps.total, ps.hungryTotal, ps.atWorks);
                    CHECK(people_worst_class(&ps) >= POP_PEASANTS,
                          "the hungriest are the poor (%s)", pop_class_name(people_worst_class(&ps)));
                    CHECK(ps.content[POP_LABORERS] < 160 && ps.content[POP_NOBLES] > ps.content[POP_LABORERS] + 40 && ps.dearNeed >= 0,
                          "the laborers are %s, the nobles %s; dearest need: %s", people_mood_name(ps.content[POP_LABORERS]),
                          people_mood_name(ps.content[POP_NOBLES]), GOODS[ps.dearNeed].name);
                    char said[320] = "";
                    bool told = false;
                    for (int i = 0; i < hw.cities[lub].npcCount && !told; i++)
                        for (int day = 56; day < 66 && !told; day++) {
                            dialogue_say(&hw, &hw.npcs[hw.cities[lub].firstNpc + i], NULL, lub, day, TALK_TRADE, said, sizeof said);
                            told = strstr(said, "Times are hard") != NULL;
                        }
                    CHECK(told, "a Lübeck trader talks of hard times: %s", said);
                    CHECK(!people_summary(&w, 0, &ps) && ps.dearNeed == -1, "no summary for Earth's cities");
                }
                CHECK(clothAfter < clothBefore * 0.8f, "and buy less cloth (%.3f -> %.3f a week)", clothBefore, clothAfter);
                /* Speed: a day of the whole Hanse's people. */
                people_build(&hw);
                supply_reset(&hw, 1);
                clock_t t0 = clock();
                for (int d = 1; d <= 70; d++) people_day(&hw, d);
                double ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC / 70.0;
                CHECK(ms < 2.0, "a day of %d people takes %.2f ms", hw.peopleCount, ms);
                printf("  townspeople day: %.2f ms\n", ms);
                supply_reset(&hw, 1);
                people_build(&hw);
                bool earthEmpty = w.peopleCount == 0;
                CHECK(earthEmpty, "Earth's cities have no figures, so no people");
                printf("  townspeople: %d (%.1f MB)\n", hw.peopleCount, hw.peopleCount * sizeof(Person) / 1048576.0);
            }

            /* Consumption: the towns eat, drink and dress, by their numbers. */
            {
                int bru = city[BRU], dan = city[DAN], lub = city[LUB], vis = city[VIS], lon = city[LON], ham = city[HAM];
                CHECK(town_use(&hw, bru, GOOD_GRAIN) > town_use(&hw, lub, GOOD_GRAIN) && town_use(&hw, lub, GOOD_GRAIN) > town_use(&hw, vis, GOOD_GRAIN) &&
                      town_use(&hw, bru, GOOD_PEPPER) < town_use(&hw, bru, GOOD_GRAIN) * 0.05f, "the more people, the more grain eaten; pepper is for the few");
                CHECK(fabsf(town_use(&hw, bru, GOOD_GRAIN) * GOODS[GOOD_GRAIN].value - 40.0f * TOWN_GRAIN_D) < 40.0f * TOWN_GRAIN_D * 0.06f, "Bruges eats %.1f d of grain a day", town_use(&hw, bru, GOOD_GRAIN) * GOODS[GOOD_GRAIN].value);
                bool earthIdle = true;
                for (int c = 0; c < w.cityCount; c++) earthIdle &= town_use(&w, c, GOOD_GRAIN) == 0;
                CHECK(earthIdle, "Earth's cities have no numbers, so no appetite");

                supply_reset(&hw, 1);
                supply_settle(&hw, 61);
                float gBru = supply_level(&hw, bru, GOOD_GRAIN), gDan = supply_level(&hw, dan, GOOD_GRAIN), gVis = supply_level(&hw, vis, GOOD_GRAIN),
                      gLub = supply_level(&hw, lub, GOOD_GRAIN), gLon = supply_level(&hw, lon, GOOD_GRAIN);
                CHECK(gBru > 1.25f && gDan < 0.85f, "grain is dear in Bruges (x%.2f), cheap in Danzig (x%.2f)", gBru, gDan);
                CHECK(gLon > gLub && gLub > gVis && gVis >= 1.0f, "dearer the bigger the town: London x%.2f, Lübeck x%.2f, Visby x%.2f", gLon, gLub, gVis);
                CHECK(supply_level(&hw, ham, GOOD_BEER) < 0.9f && supply_level(&hw, lon, GOOD_BEER) > 1.15f, "Hamburg brews beer for itself and more (x%.2f); London thirsts (x%.2f)", supply_level(&hw, ham, GOOD_BEER), supply_level(&hw, lon, GOOD_BEER));
                CHECK(supply_level(&hw, city[LUN], GOOD_SALT) < 0.95f, "Lüneburg still has salt to spare (x%.2f)", supply_level(&hw, city[LUN], GOOD_SALT));
                bool bounded = true;
                for (int c = 0; c < hw.cityCount; c++) for (int g = 0; g < GOOD_COUNT; g++) bounded &= supply_level(&hw, c, g) <= SUPPLY_MAX_LEVEL;
                CHECK(bounded, "no price runs past the cap");
                supply_reset(&hw, 1);
            }

            /* Underlying value: market depth follows the town's numbers, and each
             * town's worth for a good says why. */
            {
                int vis = city[VIS], lon = city[LON], lun = city[LUN], lub = city[LUB], dan = city[DAN];
                supply_reset(&hw, 1);
                supply_record(&hw, vis, GOOD_WOOL_CLOTH, 20);
                supply_record(&hw, lon, GOOD_WOOL_CLOTH, 20);
                float dVis = -logf(supply_level(&hw, vis, GOOD_WOOL_CLOTH)), dLon = -logf(supply_level(&hw, lon, GOOD_WOOL_CLOTH));
                CHECK(dVis > 2.5f * dLon && dLon > 0, "20 bolts flood Visby (x%.2f) and barely move London (x%.2f)",
                      supply_level(&hw, vis, GOOD_WOOL_CLOTH), supply_level(&hw, lon, GOOD_WOOL_CLOTH));
                CHECK(supply_depth(&hw, lon, GOOD_GRAIN) > supply_depth(&hw, lub, GOOD_GRAIN) && supply_depth(&hw, lub, GOOD_GRAIN) > supply_depth(&hw, vis, GOOD_GRAIN),
                      "deeper markets in bigger towns");
                CHECK(supply_depth(&w, 0, GOOD_GRAIN) == (w.cities[0].capital ? 1.5f : 1.0f) * supply_depth(&w, -1, GOOD_GRAIN), "Earth keeps its old depths");

                supply_reset(&hw, 1);
                supply_settle(&hw, 61);
                CHECK(fabsf(town_worth(&hw, lun, GOOD_SALT) - GOODS[GOOD_SALT].value * supply_level(&hw, lun, GOOD_SALT)) < 1e-4f, "a town's worth is the good's value at its level");
                int dear = 0, cheap = 0, worksTowns = 0, towns = 0;
                bool spread = true;
                for (int c = 0; c < hw.cityCount; c++) {
                    float lo = 9, hi = 0;
                    for (int g = 0; g < GOOD_COUNT; g++) {
                        if (good_is_coin(g) || !world_has_good(&hw, g)) continue;
                        float l = supply_level(&hw, c, g);
                        if (l < lo) lo = l;
                        if (l > hi) hi = l;
                    }
                    if (hw.cities[c].population >= 2000) { towns++; dear += hi > 1.05f; }   /* villages want little */
                    cheap += lo < 0.95f;   /* the carriers take some of it away (Wismar's beer to Lübeck) */
                    worksTowns += work_made_d(&hw, c, -1) > 0;
                    spread &= lo >= SUPPLY_MIN_LEVEL && hi <= 2.0f;
                }
                CHECK(dear == towns && towns >= 26 && cheap >= worksTowns && worksTowns >= 12 && spread,
                      "every town has something dear (%d), works towns something cheap (%d of %d), nothing extreme", dear, cheap, worksTowns);
                char why[160];
                town_price_reason(&hw, lun, GOOD_SALT, why, sizeof why);
                CHECK(strstr(why, "salt pans") != NULL, "Lüneburg salt: \"%s\"", why);
                {   /* dear goods the better-off buy say who buys them */
                    char who[160] = "";
                    for (int c = 0; c < hw.cityCount && !who[0]; c++)
                        for (int g = 0; g < GOOD_COUNT && !who[0]; g++) {
                            town_price_reason(&hw, c, g, why, sizeof why);
                            if (strstr(why, "'s nobles buy") || strstr(why, "'s burghers buy") || strstr(why, "'s clergy buy")) snprintf(who, sizeof who, "%s", why);
                        }
                    CHECK(who[0], "a dear luxury names its buyers: \"%s\"", who);
                }
                town_price_reason(&hw, lon, GOOD_GRAIN, why, sizeof why);
                CHECK(strstr(why, "London") != NULL, "London grain: \"%s\"", why);
                town_price_reason(&hw, dan, GOOD_GRAIN, why, sizeof why);
                CHECK(strstr(why, "Vistula") != NULL, "Danzig grain: \"%s\"", why);
                town_price_reason(&hw, lub, GOOD_PEPPER, why, sizeof why);
                CHECK(why[0] == 0, "nothing to say about pepper in Lübeck");
                supply_record(&hw, vis, GOOD_PEPPER, 10);
                town_price_reason(&hw, vis, GOOD_PEPPER, why, sizeof why);
                CHECK(strstr(why, "lately") != NULL, "pepper you sold in Visby: \"%s\"", why);
                supply_reset(&hw, 1);
            }

            /* How's trade? Traders talk about their town, and it matches the prices. */
            {
                supply_reset(&hw, 1);
                supply_settle(&hw, 61);
                bool allSay = true, honest = true;
                for (int c = 0; c < hw.cityCount; c++) {
                    if (!hw.cities[c].npcCount) continue;
                    Npc *t = &hw.npcs[hw.cities[c].firstNpc];
                    Inventory none = { 0 };
                    char line[320];
                    allSay &= dialogue_say(&hw, t, &none, c, 61, TALK_TRADE, line, sizeof line) && strlen(line) > 20 && line[0] == '"';
                    int cheap, dear, from;
                    dialogue_town_picks(&hw, c, (int)((t->seed ^ (61u * 2654435761u)) % 3), &cheap, &dear, &from);
                    if (cheap >= 0) honest &= supply_level(&hw, c, cheap) < 0.95f && strstr(line, GOODS[cheap].name + 1) != NULL;
                    if (dear >= 0) honest &= supply_level(&hw, c, dear) > 1.05f && strstr(line, GOODS[dear].name + 1) != NULL;
                    if (from >= 0) honest &= dear >= 0 && supply_level(&hw, from, dear) < supply_level(&hw, c, dear) && strstr(line, hw.cities[from].name) != NULL;
                    if (!honest) { printf("  %s: %s\n", hw.cities[c].name, line); break; }
                }
                CHECK(allSay, "every town's traders talk about trade");
                CHECK(honest, "what they say matches the prices");
                int cheap, dear, from;
                dialogue_town_picks(&hw, city[LON], 0, &cheap, &dear, &from);
                CHECK(dear == GOOD_GRAIN && from == city[DAN], "in London: grain is dear, bring it from Danzig");
                dialogue_town_picks(&hw, city[LUN], 0, &cheap, &dear, &from);
                CHECK(cheap == GOOD_SALT, "in Lüneburg: salt is cheap");
                Npc *lt = &hw.npcs[hw.cities[city[LUN]].firstNpc];
                Inventory none = { 0 };
                char line[320];
                dialogue_say(&hw, lt, &none, city[LUN], 61, TALK_TRADE, line, sizeof line);
                CHECK(strstr(line, "salt pans") != NULL, "Lüneburg: %s", line);
                supply_reset(&hw, 1);
            }

            /* The year at the works: seasons drive output, and each year is good or poor. */
            {
                int sko = -1, vist = -1, falun = -1;
                for (int c = 0; c < hw.cityCount; c++) if (!strcmp(hw.cities[c].name, "Skanör")) sko = c;
                for (int i = 0; i < hw.def->workCount; i++) {
                    if (!strcmp(hw.def->works[i].name, "Vistula grain")) vist = i;
                    if (!strcmp(hw.def->works[i].name, "Falun copper")) falun = i;
                }
                CHECK(world_season_pct(&hw, sko, GOOD_SALT_FISH, 107) == 0 && world_season_pct(&hw, city[LON], GOOD_RAW_WOOL, 60) != 0,
                      "Skanör's herring season works through the salteries now; London's wool keeps its price rule");
                int autumn = 227 - 121 + 1, spring = 365 - 121 + 1 + 100;   /* game days of 15 Aug and 10 Apr */
                supply_reset(&hw, autumn); supply_settle(&hw, autumn + 30);
                float hAut = supply_level(&hw, sko, GOOD_SALT_FISH);
                supply_reset(&hw, spring - 30); supply_settle(&hw, spring);
                float hSpr = supply_level(&hw, sko, GOOD_SALT_FISH);
                CHECK(hAut < 0.6f && hSpr > 0.85f, "herring at Skanör: x%.2f in the autumn fair, x%.2f in spring", hAut, hSpr);
                CHECK(work_season_k(&hw, &hw.def->works[vist], autumn) == 1.0f, "the Vistula grain keeps no season here");

                /* Years: the same world rolls the same years; fields swing more than mines. */
                bool fieldsVary = false, bounded = true;
                for (int y = 1400; y < 1420; y++) {
                    works_roll_year(&hw, y);
                    float v = hw.workYear[vist], f = hw.workYear[falun];
                    fieldsVary |= fabsf(v - 1.0f) > 0.1f;
                    bounded &= v >= 0.8f && v <= 1.2f && f >= 0.95f && f <= 1.05f;
                }
                works_roll_year(&hw, 1403);
                float v1403 = hw.workYear[vist];
                works_roll_year(&hw, 1404); works_roll_year(&hw, 1403);
                CHECK(fieldsVary && bounded && hw.workYear[vist] == v1403, "years differ, within 0.8..1.2 (mines 0.95..1.05), and the same world rolls the same years");

                /* A poor harvest on the Vistula: grain dearer at Danzig, but not wildly. */
                for (int i = 0; i < hw.def->workCount; i++) hw.workYear[i] = 1.0f;
                hw.workYearOf = 1400;
                supply_reset(&hw, 1); supply_settle(&hw, 61);
                float gNormal = supply_level(&hw, city[DAN], GOOD_GRAIN);
                hw.workYear[vist] = 0.8f;
                supply_reset(&hw, 1); supply_settle(&hw, 61);
                float gPoor = supply_level(&hw, city[DAN], GOOD_GRAIN);
                CHECK(gPoor > gNormal + 0.03f && gPoor < 0.9f, "a poor Vistula year: grain at Danzig x%.2f (x%.2f in a normal one)", gPoor, gNormal);
                char why[64];
                works_year_news(&hw, vist, why, sizeof why);
                CHECK(strstr(why, "poor") && strstr(why, "Danzig"), "the news: %s", why);

                /* Trade between the towns (shipping.h). */
                {
                    int dan = city[DAN], lon = city[LON], lub = city[LUB], ham = city[HAM], bru = city[BRU], nov = city[NOV];
                    int lh = shipping_link(&hw, lub, ham), ld = shipping_link(&hw, lub, dan);
                    CHECK(hw.linkCount >= 150 && w.linkCount == 0, "%d links between the Hanse towns; none on Earth", hw.linkCount);
                    CHECK(lh >= 0 && !hw.links[lh].sea && hw.links[lh].days < 2, "Lübeck to Hamburg overland (%.1f days)", lh >= 0 ? hw.links[lh].days : -1);
                    CHECK(ld >= 0 && hw.links[ld].sea && hw.links[ld].days < 10, "Lübeck to Danzig by cog (%.1f days)", ld >= 0 ? hw.links[ld].days : -1);
                    int novLinks = 0;
                    for (int i = 0; i < hw.linkCount; i++) novLinks += hw.links[i].a == nov || hw.links[i].b == nov;
                    CHECK(novLinks >= 2, "Novgorod trades with %d towns", novLinks);
                    /* Winter: the League's ships stay in port from Martinmas to St Peter's Chair. */
                    int nov11 = world_next_doy(&hw, 1, 316), feb1 = world_next_doy(&hw, 1, 32), jun1 = world_next_doy(&hw, 1, 152);
                    CHECK(!shipping_sea_open(&hw, nov11) && !shipping_sea_open(&hw, feb1) && shipping_sea_open(&hw, jun1), "the sea lanes close for the winter");

                    /* With and without the carriers: gaps narrow, but stay. */
                    for (int i = 0; i < hw.def->workCount; i++) hw.workYear[i] = 1.0f;
                    hw.workYearOf = 1400;
                    int links = hw.linkCount;
                    hw.linkCount = 0;
                    supply_reset(&hw, 1); supply_settle(&hw, 91);
                    float dan0 = supply_level(&hw, dan, GOOD_GRAIN), lon0 = supply_level(&hw, lon, GOOD_GRAIN), bru0 = supply_level(&hw, bru, GOOD_GRAIN);
                    hw.linkCount = links;
                    supply_reset(&hw, 1); supply_settle(&hw, 91);
                    float dan1 = supply_level(&hw, dan, GOOD_GRAIN), lon1 = supply_level(&hw, lon, GOOD_GRAIN), bru1 = supply_level(&hw, bru, GOOD_GRAIN);
                    CHECK(dan1 > dan0 + 0.02f && lon1 < lon0 - 0.02f && bru1 < bru0, "grain ships west: Danzig x%.2f -> x%.2f, London x%.2f -> x%.2f, Bruges x%.2f -> x%.2f",
                          dan0, dan1, lon0, lon1, bru0, bru1);
                    float link = shipping_link(&hw, dan, lon) >= 0 ? hw.links[shipping_link(&hw, dan, lon)].friction : 1.0f;
                    CHECK(logf(lon1 / dan1) > link, "and London's grain still pays the voyage from Danzig (x%.2f vs x%.2f)", lon1, dan1);
                    float from = 0;
                    int src = shipping_main_source(&hw, lon, GOOD_GRAIN, &from);
                    CHECK(src >= 0 && from > 0 && supply_level(&hw, src, GOOD_GRAIN) < 0.9f, "London's grain comes mostly from %s (%.0f d lately)", src >= 0 ? hw.cities[src].name : "nowhere", from);
                    float traffic = 0;
                    for (int i = 0; i < hw.linkCount; i++) traffic += shipping_link_traffic(&hw, i);
                    CHECK(traffic > 0, "the links carry %.0f d lately", traffic);
                    char news[200] = "", news2[200] = "";
                    int key = -1, key1;
                    bool told = shipping_news(&hw, &key, news, sizeof news);
                    key1 = key;
                    bool told2 = shipping_news(&hw, &key, news2, sizeof news2);
                    CHECK(told && strstr(news, "News from") && (strstr(news, "cogs") || strstr(news, "carters")), "trade news: %s", news);
                    CHECK(!told2 || (key != key1 && strcmp(news, news2)), "and not the same twice running: %s", news2);
                    char lubWhy[200];
                    town_price_reason(&hw, lub, GOOD_GRAIN, lubWhy, sizeof lubWhy);
                    CHECK(strstr(lubWhy, "comes in from") != NULL, "Lübeck grain: \"%s\"", lubWhy);
                    printf("  %s\n  %s\n  Lübeck grain: %s\n", news, news2, lubWhy);

                    /* A poor Vistula year is felt where Danzig's grain goes. */
                    int buyer = -1;
                    float most = 0;
                    for (int c = 0; c < hw.cityCount; c++) if (shipping_flow(&hw, dan, c, GOOD_GRAIN) > most) { most = shipping_flow(&hw, dan, c, GOOD_GRAIN); buyer = c; }
                    CHECK(buyer >= 0, "Danzig's grain goes to %s most", buyer >= 0 ? hw.cities[buyer].name : "nobody");
                    float buyerNormal = buyer >= 0 ? supply_level(&hw, buyer, GOOD_GRAIN) : 0;
                    hw.workYear[vist] = 0.8f;
                    supply_reset(&hw, 1); supply_settle(&hw, 91);
                    float buyerPoor = buyer >= 0 ? supply_level(&hw, buyer, GOOD_GRAIN) : 0;
                    CHECK(buyerPoor > buyerNormal + 0.004f, "a poor Vistula year is felt in %s: grain x%.3f (x%.3f in a normal one)",
                          buyer >= 0 ? hw.cities[buyer].name : "-", buyerPoor, buyerNormal);
                    hw.workYear[vist] = 1.0f;

                    /* The Order lets no amber out; flax, from the same town, goes. */
                    int amberHome = -1;
                    for (int c = 0; c < hw.cityCount; c++) if (law_export_duty(&hw, hw.cities[c].realm, GOOD_AMBER) == LAW_EXPORT_BANNED) { amberHome = c; break; }
                    CHECK(amberHome >= 0, "an Order town");
                    supply_reset(&hw, 1);
                    supply_add(&hw, amberHome, GOOD_AMBER, -supply_depth(&hw, amberHome, GOOD_AMBER) * 1.0f);   /* amber dear there: x2.7 */
                    supply_add(&hw, amberHome, GOOD_FLAX, -supply_depth(&hw, amberHome, GOOD_FLAX) * 1.0f);
                    float amberOut = 0, flaxOut = 0;
                    shipping_day(&hw, 2);
                    for (int c = 0; c < hw.cityCount; c++) {
                        if (hw.cities[c].realm == hw.cities[amberHome].realm) continue;
                        amberOut += hw.cities[c].surplus[GOOD_AMBER] < 0;
                        flaxOut += hw.cities[c].surplus[GOOD_FLAX] < 0;
                    }
                    CHECK(amberOut > 0 && flaxOut > 0, "goods flow into a dear town from abroad, amber too (%.0f, %.0f towns)", amberOut, flaxOut);
                    supply_reset(&hw, 1);
                    supply_add(&hw, amberHome, GOOD_AMBER, supply_depth(&hw, amberHome, GOOD_AMBER) * 1.0f);   /* amber cheap there: x0.37 */
                    supply_add(&hw, amberHome, GOOD_FLAX, supply_depth(&hw, amberHome, GOOD_FLAX) * 1.0f);
                    amberOut = flaxOut = 0;
                    shipping_day(&hw, 2);
                    for (int c = 0; c < hw.cityCount; c++) {
                        if (hw.cities[c].realm == hw.cities[amberHome].realm) continue;
                        amberOut += hw.cities[c].surplus[GOOD_AMBER] > 0;
                        flaxOut += hw.cities[c].surplus[GOOD_FLAX] > 0;
                    }
                    CHECK(amberOut == 0 && flaxOut > 0, "but cheap amber never leaves the Order's lands; flax does (%.0f towns)", flaxOut);

                    /* Speed. */
                    clock_t tb = clock();
                    shipping_build(&hw);
                    double buildMs = (double)(clock() - tb) * 1000.0 / CLOCKS_PER_SEC;
                    printf("  towns' trade links built in %.0f ms\n", buildMs);
                    clock_t t0 = clock();
                    for (int d = 0; d < 200; d++) shipping_day(&hw, 150);
                    double ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC / 200.0;
                    CHECK(ms < 0.5, "a day of the towns' trade takes %.3f ms", ms);
                    printf("  towns' trade day: %.3f ms, %d links\n", ms, hw.linkCount);
                    supply_reset(&hw, 1);
                }
                hw.workYearOf = 0;
                supply_reset(&hw, 1);
            }

            /* The town panel's "Short of" and "Plenty of". */
            {
                for (int i = 0; i < hw.def->workCount; i++) hw.workYear[i] = 1.0f;
                hw.workYearOf = 1400;
                supply_reset(&hw, 1); supply_settle(&hw, 61);
                int dear[2], cheap[2];
                int nd = town_extremes(&hw, city[LON], dear, cheap, 2, NULL);
                CHECK(nd >= 1 && dear[0] == GOOD_GRAIN, "London is short of grain first");
                town_extremes(&hw, city[LUN], dear, cheap, 2, &nd);
                CHECK(nd >= 1 && cheap[0] == GOOD_SALT, "Lüneburg has plenty of salt");
                int nc;
                int ndv = town_extremes(&hw, city[VIS], dear, cheap, 2, &nc);
                CHECK(ndv == 2 && nc == 0, "Visby is short of two things and has plenty of nothing (%d, %d)", ndv, nc);
                bool ordered = supply_level(&hw, city[VIS], dear[0]) >= supply_level(&hw, city[VIS], dear[1]);
                CHECK(ordered, "dearest first");
                char news[200];
                int trap = -1;
                for (int i = 0; i < hw.def->workCount; i++) if (!strcmp(hw.def->works[i].name, "Novgorod trappers")) trap = i;
                hw.workYear[trap] = 1.15f;
                works_year_news(&hw, trap, news, sizeof news);
                CHECK(strstr(news, "the Novgorod trappers") && strstr(news, "a surplus of sable furs"), "news: %s", news);
                hw.workYearOf = 0;
                supply_reset(&hw, 1);
            }

            /* Ten years of the towns' economy: works, seasons, good and poor years,
             * townsfolk at table and traders restocking. Nothing runs away; every
             * town keeps something to sell into; there's always a trade worth making. */
            {
                static const int STAPLES[] = { GOOD_GRAIN, GOOD_BEER, GOOD_SALT_FISH, GOOD_SALT, GOOD_STOCKFISH,
                                               GOOD_WOOL_CLOTH, GOOD_TIMBER, GOOD_WINE, GOOD_LINEN };
                const int NS = (int)(sizeof STAPLES / sizeof STAPLES[0]);
                mint_reset(&hw); travel_roads_reset(&hw); supply_reset(&hw, 1);
                hw.workYearOf = 0;
                float lvlMin = 9, lvlMax = 0, spreadMin = 99, npcMin = 9, npcMax = 0, herMin = 9, herMax = 0;
                int monthsNoDear = 0, news = 0, years = 0, lastYear = 0;
                float hungryMax = 0, moodMin = 255, moodMax = 0, hungrySum = 0, moodSum = 0;
                int hungryTown = 0, moodTown = 0, samples = 0;
                int sko = -1;
                for (int c = 0; c < hw.cityCount; c++) if (!strcmp(hw.cities[c].name, "Skanör")) sko = c;
                for (int day = 2; day <= 3651; day++) {
                    supply_settle(&hw, day);
                    for (const char *nw; (nw = mint_policy(&hw)); ) {}
                    int y = world_year(&hw, day);
                    if (y != lastYear) {
                        lastYear = y; years++;
                        char t[200];
                        for (int i = 0; i < hw.def->workCount; i++) { works_year_news(&hw, i, t, sizeof t); news += t[0] != 0; }
                    }
                    float h = supply_level(&hw, sko, GOOD_SALT_FISH);
                    if (h < herMin) herMin = h;
                    if (h > herMax) herMax = h;
                    if (day % 30) continue;
                    float best = 0;
                    for (int k = 0; k < NS; k++) {
                        float mn = 9, mx = 0;
                        for (int c = 0; c < hw.cityCount; c++) {
                            float l = supply_level(&hw, c, STAPLES[k]);
                            if (l < mn) mn = l;
                            if (l > mx) mx = l;
                            if (l < lvlMin) lvlMin = l;
                            if (l > lvlMax) lvlMax = l;
                        }
                        if (mx / mn > best) best = mx / mn;
                    }
                    if (best < spreadMin) spreadMin = best;
                    for (int c = 0; c < hw.cityCount; c++) {   /* the townspeople */
                        PeopleSummary ps;
                        if (!people_summary(&hw, c, &ps)) continue;
                        float hs = (float)ps.hungryTotal / (float)ps.total;
                        if (hs > hungryMax) { hungryMax = hs; hungryTown = c; }
                        if (ps.contentAll < moodMin) { moodMin = ps.contentAll; moodTown = c; }
                        if (ps.contentAll > moodMax) moodMax = ps.contentAll;
                        hungrySum += hs; moodSum += ps.contentAll; samples++;
                    }
                    for (int c = 0; c < hw.cityCount; c++) {
                        int d1[1], c1[1];
                        if (hw.cities[c].population >= 2000 && !town_extremes(&hw, c, d1, c1, 1, NULL)) monthsNoDear++;
                    }
                    if (day % 90) continue;
                    for (int i = 0; i < hw.npcCount; i++) {
                        Npc *t = &hw.npcs[i];
                        if (t->traveller) continue;
                        t->stockDay = -1;
                        npc_restock(&hw, t, day);
                        for (int k = 0; k < NS; k++) {
                            if (!npc_will_buy(&hw, t, STAPLES[k])) continue;
                            float r = (float)npc_sell_price(&hw, t, STAPLES[k]) / GOODS[STAPLES[k]].value;
                            if (r < npcMin) npcMin = r;
                            if (r > npcMax) npcMax = r;
                        }
                    }
                }
                CHECK(lvlMin >= SUPPLY_MIN_LEVEL && lvlMax <= 1.6f, "ten years: staples stay x%.2f..x%.2f", lvlMin, lvlMax);
                CHECK(monthsNoDear == 0, "every town of 2,000+ always has something dear (%d months without)", monthsNoDear);
                CHECK(spreadMin >= 1.4f, "every month some staple is %.2fx dearer in one town than another", spreadMin);
                CHECK(news >= years && news <= years * 7, "gentle news: %d remarkable years at the works in %d years", news, years);
                CHECK(npcMin >= 0.25f && npcMax <= 3.0f, "traders' staple prices stay %.2f..%.2f x value", npcMin, npcMax);
                CHECK(hungryMax < 0.02f, "ten untraded years: nobody goes hungry (at worst %.1f%% in %s)", 100 * hungryMax, hw.cities[hungryTown].name);
                CHECK(moodMin >= 195 && moodMax < 250 && moodMax - moodMin >= 10, "townsfolk moods range %.0f (%s, %s)..%.0f: never grumbling, never all alike",
                      moodMin, hw.cities[moodTown].name, people_mood_name(moodMin), moodMax);
                {
                    PeopleSummary lon, dan;
                    people_summary(&hw, city[LON], &lon); people_summary(&hw, city[DAN], &dan);
                    CHECK(lon.contentAll < dan.contentAll && lon.content[POP_LABORERS] < lon.content[POP_BURGHERS],
                          "dear London is less content than cheap Danzig (%.0f < %.0f); its laborers less than its burghers", lon.contentAll, dan.contentAll);
                }
                CHECK(herMin < 0.6f && herMax > 0.9f, "the Scania fair comes and goes (herring x%.2f..x%.2f)", herMin, herMax);
                mint_reset(&hw); travel_roads_reset(&hw); supply_reset(&hw, 1);
                hw.workYearOf = 0;
                for (int i = 0; i < hw.npcCount; i++) hw.npcs[i].stockDay = -1;
            }

            /* Ten years of the Hanse with nobody trading: mints, the drain on coin,
             * mining policy and road upkeep should settle into cycles, not run away. */
            {
                mint_reset(&hw); travel_roads_reset(&hw); supply_reset(&hw, 1);
                int ram = -1;
                for (int m = 0; m < hw.def->mineCount; m++) if (!strcmp(hw.def->mines[m].name, "Rammelsberg")) ram = m;
                int emp = mine_realm(&hw, &hw.def->mines[ram]), novR = hw.cities[city[NOV]].realm;
                int shuts = 0, opens = 0, mends = 0, idxMax = 0, idxMin = 1000;
                float worthMin = 1e9f, worthMax = 0, condMin = 1, levelMin = 10, levelMax = 0;
                bool wasMending = false;
                for (int day = 2; day <= 1 + 3650; day++) {
                    supply_settle(&hw, day);
                    for (const char *news; (news = mint_policy(&hw)); ) { if (strstr(news, "shuts")) shuts++; else opens++; }
                    bool mending = hw.realms[novR].mendDays > 0;
                    if (mending && !wasMending) mends++;
                    wasMending = mending;
                    for (int r = 0; r < hw.realmCount; r++) {
                        int idx = mint_index(&hw, r);
                        if (idx > idxMax) idxMax = idx;
                        if (idx < idxMin) idxMin = idx;
                    }
                    float wv = (float)coin_worth(&hw, city[LUB], GOOD_RHENISH_GULDEN) / GOODS[GOOD_RHENISH_GULDEN].value;
                    if (wv < worthMin) worthMin = wv;
                    if (wv > worthMax) worthMax = wv;
                    for (int t = 0; t < hw.tileCount; t++) if (hw.road[t] && hw.roadCond[t] < condMin) condMin = hw.roadCond[t];
                    for (int c = 0; c < hw.cityCount; c++)
                        for (int g = 40; g < GOOD_COUNT; g++) {
                            float l = supply_level(&hw, c, g);
                            if (l < levelMin) levelMin = l;
                            if (l > levelMax) levelMax = l;
                        }
                }
                CHECK(emp >= 0 && idxMin >= 100 && idxMax <= MINT_SHUT_INDEX + 2, "ten years: price indices stay %d..%d", idxMin, idxMax);
                CHECK(shuts >= 1 && opens >= 1, "the Rammelsberg is shut and opened again (%d shut, %d opened)", shuts, opens);
                CHECK(mint_index(&hw, emp) < MINT_SHUT_INDEX && hw.realms[emp].minted > 0, "the gulden ends the run steady (index %d)", mint_index(&hw, emp));
                CHECK(worthMin > 0.65f && worthMax <= 1.0f, "the gulden at Lübeck stays %.2f..%.2f of face", worthMin, worthMax);
                CHECK(mends >= 2 && condMin >= 0.3f, "Novgorod mends its road (%d times); no road falls below %.2f", mends, condMin);
                CHECK(levelMin >= 0.35f && levelMax <= 2.5f, "town supply stays within %.2f..%.2f", levelMin, levelMax);
                mint_reset(&hw); travel_roads_reset(&hw); supply_reset(&hw, 1);
            }

            /* Tolls and upkeep: each realm tolls its roads and keeps them up, or doesn't. */
            {
                int lub = city[LUB], lun = city[LUN], col = city[COL], mag = city[MAG], rig = city[RIG], nov = city[NOV];
                Route salt, hell, across;
                CHECK(travel_find_route(&hw, hw.cities[lub].tile, hw.cities[lun].tile, &salt) &&
                      travel_find_route(&hw, hw.cities[col].tile, hw.cities[mag].tile, &hell), "routes for tolls");
                int tSalt = travel_route_tolls(&hw, &salt), tHell = travel_route_tolls(&hw, &hell);
                CHECK(tSalt > 0 && tHell > tSalt && tHell <= 30, "tolls: Old Salt Road %d d, Hellweg %d d", tSalt, tHell);
                CHECK(travel_find_route_ex(&hw, hw.cities[lub].tile, hw.cities[lun].tile, TRAVEL_NO_ROADS, &across), "cross-country route");
                int roadTiles = 0;
                for (int k = 1; k < across.count; k++) roadTiles += hw.road[across.tiles[k]] != 0;
                CHECK(roadTiles > 0 || travel_route_tolls(&hw, &across) == 0, "no road, no toll");
                Route earthRoute;
                CHECK(travel_find_route(&w, w.cities[0].tile, w.cities[1].tile, &earthRoute) && travel_route_tolls(&w, &earthRoute) == 0, "no tolls on Earth");
                route_free(&earthRoute); route_free(&across); route_free(&salt); route_free(&hell);

                /* Upkeep: roads start sound; Novgorod lets its road go, Lübeck keeps its own. */
                travel_roads_reset(&hw);
                Route nr0;
                CHECK(travel_find_route(&hw, hw.cities[rig].tile, hw.cities[nov].tile, &nr0), "Riga to Novgorod");
                float days0 = nr0.days;
                int novTile = -1, lubTile = -1;
                for (int k = 1; k + 1 < nr0.count; k++) if (hw.road[nr0.tiles[k]] && hw.realm[nr0.tiles[k]] == hw.cities[nov].realm) novTile = nr0.tiles[k];
                route_free(&nr0);
                for (int i = 0; i < hw.roadPathCount && lubTile < 0; i++)
                    if (!strcmp(hw.def->roads[hw.roadPaths[i].road].name, "Old Salt Road")) lubTile = hw.roadPaths[i].tiles[1];
                CHECK(novTile >= 0 && lubTile >= 0 && hw.roadCond[novTile] == 1.0f, "roads start in good repair");
                for (int d = 0; d < 365; d++) travel_roads_day(&hw);
                CHECK(hw.roadCond[novTile] < 0.6f && hw.roadCond[lubTile] > 0.95f, "a year on: Novgorod's road %.2f, the Old Salt Road %.2f",
                      hw.roadCond[novTile], hw.roadCond[lubTile]);
                Route nr1;
                CHECK(travel_find_route(&hw, hw.cities[rig].tile, hw.cities[nov].tile, &nr1) && nr1.days > days0 * 1.1f,
                      "the decayed road is slower: %.1f days, was %.1f", nr1.days, days0);
                route_free(&nr1);

                /* A realm's roads on the whole, for the Realms window and the news. */
                int novR = hw.cities[nov].realm, lubR = hw.cities[lub].realm, kalR = hw.cities[city[STO]].realm;
                float novAvg = travel_realm_road_cond(&hw, novR), lubAvg = travel_realm_road_cond(&hw, lubR);
                CHECK(novAvg > 0 && novAvg < 0.6f && lubAvg > 0.95f, "realm roads: Novgorod %.2f, Wendish %.2f", novAvg, lubAvg);
                CHECK(travel_realm_road_cond(&hw, kalR) < 0, "Kalmar has no roads on the map");
                CHECK(travel_road_state(1.0f) == ROAD_SOUND && travel_road_state(0.7f) == ROAD_WORN &&
                      travel_road_state(0.5f) == ROAD_RUTTED && travel_road_state(0.2f) == ROAD_RUINED &&
                      !strcmp(travel_road_state_name(travel_road_state(novAvg)), "rutted"), "road states");

                /* Saved with the game. */
                const char *rpath = "test_save_roads.dat";
                Player rp = { .day = 1, .tile = hw.cities[lub].tile };
                float cond = hw.roadCond[novTile];
                CHECK(save_write(rpath, &hw, &rp), "roads save");
                travel_roads_reset(&hw);
                Player rback = { 0 };
                CHECK(save_read(rpath, &hw, &rback) && hw.roadCond[novTile] == cond, "road repair restored");
                CHECK(save_write_version(rpath, &hw, &rp, 8) && save_read(rpath, &hw, &rback) && hw.roadCond[novTile] == 1.0f, "v8 saves start with sound roads");
                hw.realms[novR].mendDays = 77;
                CHECK(save_write(rpath, &hw, &rp) && (hw.realms[novR].mendDays = 0, save_read(rpath, &hw, &rback)) && hw.realms[novR].mendDays == 77, "road mending saved");
                CHECK(save_write_version(rpath, &hw, &rp, 9) && save_read(rpath, &hw, &rback) && hw.realms[novR].mendDays == 0, "v9 saves: nobody mending");
                remove(rpath);
                travel_roads_reset(&hw);

                /* Travelling traders use the roads too. */
                bool anyTraveller = false;
                for (int i = 0; i < hw.npcCount; i++) if (hw.npcs[i].traveller) anyTraveller = true;
                CHECK(anyTraveller, "the Hanse has travelling traders");
            }

            /* Buying. */
            Player p = { .day = 1, .tile = hw.cities[city[LUB]].tile };
            inv_set_purse(&p.inv, 2100);
            CHECK(ship_can_buy(&hw, &p, city[HAM], VESSEL_COG) == BUY_NOT_HERE, "buy only where you are");
            CHECK(ship_can_buy(&hw, &p, city[DOR], VESSEL_BARGE) == BUY_NO_YARD &&
                  ship_can_buy(&hw, &p, city[LUN], VESSEL_COG) == BUY_NO_YARD, "only towns whose yards build that vessel");
            int si = ship_buy(&hw, &p, city[LUB], VESSEL_COG);
            CHECK(si == 0 && p.shipCount == 1 && inv_purse(&p.inv) == 100 && p.ships[0].tile == p.tile && p.ships[0].paidDay == 1,
                  "a cog bought in Lübeck lies in its port (purse %d)", inv_purse(&p.inv));
            CHECK(ship_can_buy(&hw, &p, city[LUB], VESSEL_BARGE) == BUY_NO_COIN, "not enough coin for a barge now");
            Ship *s = &p.ships[0];

            /* The hold. */
            CHECK(ship_can_load(s, GOOD_BEER, 100) && !ship_can_load(s, GOOD_BEER, 101), "a cog holds 100 barrels of beer, not 101");
            CHECK(!ship_can_load(s, GOOD_PACKHORSE, 1), "no horses in the hold");
            s->hold.count[GOOD_BEER] = 60;
            CHECK(fabsf(ship_hold_space(s) - 480.0f) < 0.01f && !ship_can_load(s, GOOD_BEER, 41), "hold space after loading 60 beer");

            /* Wages: 8 d a day; paid for the whole days the purse covers. */
            p.day = 11;
            CHECK(ship_wages_owed(s, p.day) == 80, "ten days owed 80 d");
            CHECK(ship_pay_wages(&p.inv, s, p.day) == 80 && inv_purse(&p.inv) == 20 && s->paidDay == 11 && ship_wages_owed(s, 11) == 0,
                  "wages paid");
            p.day = 20;
            CHECK(ship_pay_wages(&p.inv, s, p.day) == 16 && inv_purse(&p.inv) == 4 && s->paidDay == 13 && ship_wages_owed(s, 20) == 56,
                  "a short purse pays two days and owes the rest");

            /* Selling: the crew must be paid and the hold empty. */
            CHECK(ship_sell(&p, 0) == -1, "a ship with wages owed can't be sold");
            inv_set_purse(&p.inv, 1000);
            ship_pay_wages(&p.inv, s, p.day);
            CHECK(ship_sell(&p, 0) == -1, "nor with goods in the hold");
            s->hold.count[GOOD_BEER] = 0;

            /* A fleet survives a save; a version 4 save loads with no ships. */
            const char *path = "test_save_fleet.dat";
            Player before = p;
            CHECK(save_write(path, &hw, &p), "fleet saves");
            Player back = { 0 };
            CHECK(save_read(path, &hw, &back) && back.shipCount == 1 && back.ships[0].type == VESSEL_COG &&
                  back.ships[0].tile == before.ships[0].tile && back.ships[0].paidDay == 20 &&
                  !strcmp(ship_name(&back.ships[0]), ship_name(&before.ships[0])), "fleet restored");
            CHECK(save_write_version(path, &hw, &p, 4), "v4 save writes");
            CHECK(save_read(path, &hw, &back) && back.shipCount == 0 && back.day == 20, "v4 save loads with no ships");
            remove(path);

            int got = ship_sell(&p, 0);
            CHECK(got == 1200 && p.shipCount == 0 && inv_purse(&p.inv) == 1000 - 56 + 1200, "the yard pays 60%% of the price (%d)", got);

            /* Up to four ships, each with a name of its own. */
            inv_set_purse(&p.inv, 5000);
            for (int k = 0; k < 4; k++) CHECK(ship_buy(&hw, &p, city[LUB], VESSEL_BARGE) == k, "barge %d bought", k + 1);
            CHECK(ship_can_buy(&hw, &p, city[LUB], VESSEL_BARGE) == BUY_FLEET_FULL, "a fifth ship is too many");
            for (int a = 0; a < 4; a++)
                for (int b = 0; b < a; b++) CHECK(p.ships[a].name != p.ships[b].name, "ships %d and %d share a name", a, b);

            /* Sailing: Lübeck to Visby by cog, stepped the way the game steps
             * a voyage (a day passes as the days add up; wages and provisions
             * paid as they go). */
            Player v = { .day = 1, .tile = hw.cities[city[LUB]].tile };
            inv_set_purse(&v.inv, 2500);
            v.inv.count[GOOD_PACKHORSE] = 1;
            CHECK(ship_buy(&hw, &v, city[LUB], VESSEL_COG) == 0, "cog bought for the voyage");
            Route r;
            CHECK(vessel_find_route(&hw, VESSEL_COG, v.tile, hw.cities[city[VIS]].tile, &r), "voyage to Visby planned");
            float sum = 0;
            for (int k = 1; k < r.count; k++) sum += voyage_step_days(&hw, VESSEL_COG, r.tiles[k]);
            CHECK(fabsf(sum - r.days) < 0.01f, "voyage steps add up to the route (%.2f vs %.2f days)", sum, r.days);
            VoyageCost vc = voyage_cost(&v, 0, &r);
            int whole = (int)ceilf(r.days);
            CHECK(vc.wages == whole * 8 && vc.provisions == whole * inv_upkeep_per_day(&v.inv) && vc.owed == 0,
                  "voyage cost: %d d wages, %d d provisions for %.1f days", vc.wages, vc.provisions, r.days);
            CHECK(voyage_check(&v, 0, &r) == SAIL_OK, "ready to sail");
            v.day = 6;
            vc = voyage_cost(&v, 0, &r);
            CHECK(vc.owed == 40 && voyage_check(&v, 0, &r) == SAIL_OK, "wages owed are paid when she sails (40 d)");
            int purse = inv_purse(&v.inv);
            inv_set_purse(&v.inv, vc.owed + vc.wages + vc.provisions - 1);
            CHECK(voyage_check(&v, 0, &r) == SAIL_NO_COIN, "too little coin for the voyage");
            inv_set_purse(&v.inv, purse);
            v.ships[0].tile = hw.cities[city[HAM]].tile;
            CHECK(voyage_check(&v, 0, &r) == SAIL_NOT_HERE, "the ship must lie where you are");
            v.ships[0].tile = v.tile;
            CHECK(voyage_check(&v, 1, &r) == SAIL_NO_SHIP, "no second ship");

            ship_pay_wages(&v.inv, &v.ships[0], v.day);
            int purseBefore = inv_purse(&v.inv), start = v.day, perDay = inv_upkeep_per_day(&v.inv), paidFood = 0;
            float spent = 0;
            for (int k = 1; k < r.count; k++) {
                spent += voyage_step_days(&hw, VESSEL_COG, r.tiles[k]);
                v.tile = v.ships[0].tile = r.tiles[k];
                v.day = start + (int)roundf(spent);
                int owe = travel_provisions(spent, perDay) - paidFood;
                inv_set_purse(&v.inv, inv_purse(&v.inv) - owe);
                paidFood += owe;
                ship_pay_wages(&v.inv, &v.ships[0], v.day);
            }
            CHECK(v.tile == hw.cities[city[VIS]].tile && v.ships[0].tile == v.tile, "caravan and cog arrive in Visby together");
            CHECK(v.day == start + (int)roundf(r.days) && ship_wages_owed(&v.ships[0], v.day) == 0, "arrived on day %d, crew paid", v.day);
            CHECK(purseBefore - inv_purse(&v.inv) <= vc.wages + vc.provisions, "the voyage cost no more than planned (%d d)", purseBefore - inv_purse(&v.inv));
            route_free(&r);

            /* Ships and caravans together: load a cog in Lübeck, buy from the
             * market straight into her hold, sail to Danzig, unload what the
             * caravan can carry and take it inland to Thorn. */
            Player c = { .day = 1, .tile = hw.cities[city[LUB]].tile };
            inv_set_purse(&c.inv, 3000);
            c.inv.count[GOOD_PACKHORSE] = 1;
            c.inv.count[GOOD_GRAIN] = 10;
            CHECK(ship_buy(&hw, &c, city[LUB], VESSEL_COG) == 0, "cog bought in Lübeck");
            CHECK(cargo_move(&c, 0, GOOD_GRAIN, 99, true) == 10 && c.inv.count[GOOD_GRAIN] == 0 && c.ships[0].hold.count[GOOD_GRAIN] == 10,
                  "grain loaded aboard");
            CHECK(cargo_move(&c, 0, GOOD_DUCAT, 1, true) == 0 && cargo_move(&c, 0, GOOD_PACKHORSE, 1, true) == 0,
                  "coins stay in the purse, horses on the quay");
            c.ships[0].hold.count[GOOD_BEER] = 100;   /* 1,200 of 1,200 */
            c.inv.count[GOOD_GRAIN] = 1;
            CHECK(cargo_move(&c, 0, GOOD_GRAIN, 1, true) == 0, "a full hold takes no more");
            c.inv.count[GOOD_GRAIN] = 0;
            c.ships[0].hold.count[GOOD_BEER] = 0;

            /* Trading from the hold: its goods, your purse, its capacity. */
            Npc *seller = &hw.npcs[hw.cities[city[LUB]].firstNpc];
            npc_restock(&hw, seller, 1);
            untier(&seller->stock);
            int heavy = -1;
            for (int g = COIN_COUNT; g < GOOD_COUNT; g++)
                if (seller->stock.count[g] && GOODS[g].weight > 0 && !GOODS[g].carry &&
                    (heavy < 0 || GOODS[g].weight * seller->stock.count[g] > GOODS[heavy].weight * seller->stock.count[heavy])) heavy = g;
            CHECK(heavy >= 0, "the Lübeck merchant sells something heavy");
            Inventory store = cargo_trade_store(&c, 0);
            CHECK(inv_capacity(&store) == 1200 && inv_purse(&store) == inv_purse(&c.inv) && store.count[GOOD_GRAIN] == 10 &&
                  store.count[GOOD_PACKHORSE] == 0, "the hold's store: its goods, your purse, its capacity");
            Basket bk = { 0 };
            bk.buy[heavy] = seller->stock.count[heavy];
            store.count[GOOD_BEER] = 100;
            CHECK(!trade_quote(&hw, seller, &store, &bk).fits, "a full hold can't take a purchase");
            store.count[GOOD_BEER] = 0;
            int purse0 = inv_purse(&c.inv), bought = bk.buy[heavy];
            DealQuote dq;
            CHECK(trade_execute(&hw, seller, &store, &bk, &dq), "bought %d %s into the hold", bought, GOODS[heavy].name);
            cargo_trade_commit(&c, 0, &store);
            CHECK(c.ships[0].hold.count[heavy] == bought && c.inv.count[heavy] == 0 && inv_purse(&c.inv) == purse0 - dq.net &&
                  inv_purse(&store) == inv_purse(&c.inv), "the goods are in the hold and the coin left your purse");
            store.count[GOOD_PACKHORSE] = 1;
            cargo_trade_commit(&c, 0, &store);
            CHECK(c.inv.count[GOOD_PACKHORSE] == 2 && c.ships[0].hold.count[GOOD_PACKHORSE] == 0 && store.count[GOOD_PACKHORSE] == 0,
                  "a horse bought from the hold joins the caravan");
            c.inv.count[GOOD_PACKHORSE] = 1;

            /* Sail to Danzig (the voyage itself is checked above). */
            int danzig = hw.cities[city[DAN]].tile;
            CHECK(cargo_movable(&c, 0, GOOD_GRAIN, false) > 0, "unloading works in port");
            c.tile = danzig;
            CHECK(cargo_movable(&c, 0, GOOD_GRAIN, false) == 0, "but not while she lies elsewhere");
            c.ships[0].tile = danzig;
            float room = (float)inv_capacity(&c.inv) - inv_weight(&c.inv);
            int fitGrain = (int)floorf(room / GOODS[GOOD_GRAIN].weight + 1e-4f);
            int unloaded = cargo_move(&c, 0, GOOD_GRAIN, 10, false);
            CHECK(unloaded == (fitGrain < 10 ? fitGrain : 10) && unloaded > 0, "unloaded %d grain in Danzig (room for %d)", unloaded, fitGrain);
            cargo_move(&c, 0, heavy, bought, false);
            CHECK(inv_weight(&c.inv) <= inv_capacity(&c.inv) + 1e-3f, "the caravan takes no more than it can carry (%.0f / %d)",
                  inv_weight(&c.inv), inv_capacity(&c.inv));
            Route inland;
            CHECK(travel_find_route(&hw, danzig, hw.cities[city[THO]].tile, &inland) && c.inv.count[GOOD_GRAIN] > 0,
                  "and carries it inland to Thorn (%.1f days)", inland.days);
            route_free(&inland);
        }

        /* Save and load in the Hanse world; a Hanse save never loads into
         * Earth, nor an Earth save into the Hanse. */
        {
            const char *path = "test_save_hanse.dat";
            int lubeck = -1;
            for (int c = 0; c < hw.cityCount; c++) if (!strcmp(hw.cities[c].name, "Lübeck")) lubeck = c;
            Player p = { .day = 17, .tile = hw.cities[lubeck].tile };
            inv_set_purse(&p.inv, 777);
            p.inv.count[GOOD_STOCKFISH] = 4;
            Npc *n = &hw.npcs[hw.cities[lubeck].firstNpc];
            n->reputation = 11;
            n->mood = 30;
            n->moodDay = 16;
            Inventory stock = n->stock;
            CHECK(save_write(path, &hw, &p), "Hanse save writes");
            SaveInfo info;
            CHECK(save_info(path, &info) && info.world == WORLD_ID_HANSE && info.day == 17 && !strcmp(info.place, "Lübeck"),
                  "Hanse save info: day 17 in Lübeck");
            n->reputation = 0;
            n->mood = 0;
            memset(&n->stock, 0, sizeof n->stock);
            Player back = { 0 };
            CHECK(save_read(path, &hw, &back) && back.day == 17 && back.tile == p.tile && back.inv.count[GOOD_STOCKFISH] == 4 &&
                  inv_purse(&back.inv) == 777, "Hanse player restored");
            CHECK(n->reputation == 11 && n->mood == 30 && n->moodDay == 16 && memcmp(&n->stock, &stock, sizeof stock) == 0,
                  "Hanse trader restored");
            Player untouched = { .day = 9 };
            CHECK(!save_read(path, &w, &untouched) && !save_peek(path, &w, &untouched) && untouched.day == 9,
                  "Hanse save refused by Earth");
            /* Same sizes but recorded as Earth (a v3 file has no world): refused. */
            CHECK(save_write_version(path, &hw, &p, 3), "Hanse-sized v3 save writes");
            CHECK(!save_read(path, &hw, &untouched) && untouched.day == 9, "a v3 save is Earth's, refused by the Hanse");
            remove(path);
        }
        world_free(&hw);
    }

    /* Hanse map: an implicit level 9 grid with the region box stored as tiles. */
    {
        static World wh;
        struct timespec ts0, ts1; clock_gettime(CLOCK_MONOTONIC, &ts0);
        CHECK(world_build_implicit(&wh, 9, 1.0f, 1300u), "level 9 implicit builds");
        CHECK(world_add_region_tiles(&wh, 50.5f, 61.5f, -2.0f, 34.0f), "Hanse box stored");
        clock_gettime(CLOCK_MONOTONIC, &ts1); double secs = (ts1.tv_sec - ts0.tv_sec) + (ts1.tv_nsec - ts0.tv_nsec) / 1e9;
        CHECK(wh.tileCount > 10000 && wh.tileCount < 25000, "Hanse tile count %d", wh.tileCount);
        int asym = 0, edge = 0, water = 0;
        for (int t = 0; t < wh.tileCount; t++) {
            const Tile *tl = &wh.tiles[t];
            water += terrain_is_water(wh.terrain[t]);
            for (int k = 0; k < tl->cornerCount; k++) {
                int nb = tl->neighbors[k];
                if (nb == t) { edge++; continue; }
                bool back = false;
                for (int m = 0; m < wh.tiles[nb].cornerCount; m++) back |= wh.tiles[nb].neighbors[m] == t;
                asym += !back;
            }
            /* The cell lookup round-trips. */
            if (t % 97 == 0) {
                GeoCell c = geogrid_locate(wh.grid, Vector3Normalize(tl->center));
                if (world_tile_of_cell(&wh, c) != t) asym++;
            }
        }
        CHECK(asym == 0, "Hanse neighbours symmetric and lookups round-trip (%d bad)", asym);
        CHECK(edge > 0 && edge < wh.tileCount, "box edge stops walks (%d edge sides)", edge);
        CHECK(water > wh.tileCount / 4 && water < wh.tileCount * 3 / 4, "Baltic and North Sea present (%d of %d water)", water, wh.tileCount);
        int lub = world_tile_nearest(&wh, earth_latlon_to_unit(53.87f, 10.69f));
        int ham = world_tile_nearest(&wh, earth_latlon_to_unit(53.55f, 9.99f));
        CHECK(!terrain_is_water(wh.terrain[lub]) && !terrain_is_water(wh.terrain[ham]), "Lübeck and Hamburg on land");
        Route r;
        bool ok = travel_find_route(&wh, lub, ham, &r);
        printf("  Lübeck-Hamburg: %d tiles, %.1f days\n", ok ? r.count - 1 : -1, ok ? r.days : 0);
        CHECK(ok && r.count > 3 && r.days > 0.5f && r.days < 6.0f, "Lübeck-Hamburg route: %d tiles, %.1f days", ok ? r.count - 1 : -1, ok ? r.days : 0);
        if (ok) route_free(&r);
        printf("  Hanse box: %d tiles (%d water) in %.2f s\n", wh.tileCount, water, secs);
        world_free(&wh);
    }

    world_free(&w);
    printf(failures ? "%d check(s) failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
