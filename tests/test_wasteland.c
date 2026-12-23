/* test_wasteland.c - the world of Apocalypse Trader Tycoon: its map, towns,
 * traders, goods, prices and saves. "--prices" prints the trade it offers. */
#include "coins.h"
#include "earth.h"
#include "law.h"
#include "npc.h"
#include "save.h"
#include "supply.h"
#include "travel.h"
#include "workshop.h"
#include "world.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int town(const World *w, const char *name)
{
    for (int c = 0; c < w->cityCount; c++) if (!strcmp(w->cities[c].name, name)) return c;
    CHECK(false, "%s exists", name);
    return 0;
}

int main(int argc, char **argv)
{
    bool prices = argc > 1 && !strcmp(argv[1], "--prices");
    static World w;
    CHECK(world_build_regional(&w, &WORLD_WASTELAND, 1.0f, 1300u), "the wasteland builds");
    if (failures) return 1;
    CHECK(world_is_wasteland(&w) && w.island && w.realmCount == 6 && w.cityCount == 24, "6 factions, 24 towns");

    /* The map: every terrain it uses has a cost, and the landmarks are there. */
    int kinds[TERRAIN_COUNT] = { 0 };
    for (int t = 0; t < w.tileCount; t++) kinds[w.terrain[t]]++;
    CHECK(kinds[TERRAIN_HIGHWAY] > 300 && kinds[TERRAIN_DIRT_ROAD] > 200 && kinds[TERRAIN_HOT_ZONE] > 100 && kinds[TERRAIN_CRATER] > 20,
          "roads (%d paved, %d dirt), hot zones (%d) and craters (%d)", kinds[TERRAIN_HIGHWAY], kinds[TERRAIN_DIRT_ROAD], kinds[TERRAIN_HOT_ZONE], kinds[TERRAIN_CRATER]);
    for (int k = 0; k < TERRAIN_COUNT; k++) CHECK(WORLD_WASTELAND.tileDays[k] != 0, "terrain %d has a travel cost", k);
    const float *d = WORLD_WASTELAND.tileDays;
    CHECK(d[TERRAIN_HIGHWAY] < d[TERRAIN_DIRT_ROAD] && d[TERRAIN_DIRT_ROAD] < d[TERRAIN_PLAINS] && d[TERRAIN_PLAINS] < d[TERRAIN_HILLS] &&
          d[TERRAIN_HILLS] < d[TERRAIN_MOUNTAINS], "paved, dirt, plains, hills, mountains: each slower than the last");

    int austin = town(&w, "Austin");
    for (int c = 0; c < w.cityCount; c++) {
        const City *city = &w.cities[c];
        Terrain tt = w.terrain[city->tile];
        CHECK(!terrain_is_water(tt) && tt != TERRAIN_HOT_ZONE && tt != TERRAIN_CRATER, "%s stands on good ground (%s)", city->name, terrain_name(tt));
        CHECK(w.realm[city->tile] == city->realm, "%s is in its own faction's land", city->name);
        CHECK(world_tile_of_cell(&w, geogrid_locate(w.grid, earth_latlon_to_unit(city->lat, city->lon))) == city->tile ||
              fabsf(w.lat[city->tile] - city->lat) + fabsf(w.lon[city->tile] - city->lon) < 0.5f, "%s is where it should be", city->name);
        for (int e = 0; e < c; e++) CHECK(w.cities[e].tile != city->tile, "%s and %s share a hex", city->name, w.cities[e].name);
        Route r;
        bool ok = travel_find_route(&w, w.cities[austin].tile, city->tile, &r);
        CHECK(ok, "you can ride from Austin to %s", city->name);
        if (!ok) continue;
        for (int i = 1; i < r.count; i++) {
            Terrain rt = w.terrain[r.tiles[i]];
            CHECK(rt != TERRAIN_HOT_ZONE && rt != TERRAIN_CRATER && !terrain_is_water(rt), "the ride to %s keeps out of the green", city->name);
        }
        CHECK(r.days < 8, "%s is within a week or so (%.1f days)", city->name, r.days);
        if (prices) printf("  Austin to %-15s %3d hexes %.1f days\n", city->name, r.count - 1, r.days);
        route_free(&r);
    }

    /* Traders: wasteland trades only, every good turns up, nothing medieval. */
    static int seen[GOOD_COUNT];
    for (int day = 1; day <= 60; day++)
        for (int i = 0; i < w.npcCount; i++) {
            npc_restock(&w, &w.npcs[i], day);
            for (int g = 0; g < GOOD_COUNT; g++) {
                seen[g] += w.npcs[i].stock.count[g];
                if (w.npcs[i].stock.count[g]) CHECK(world_has_good(&w, g), "%s carries %s", w.npcs[i].name, GOODS[g].name);
            }
        }
    for (int g = 0; g < GOOD_COUNT; g++) if (world_has_good(&w, g)) CHECK(seen[g] > 0, "%s turns up somewhere in two months", GOODS[g].name);
    for (int g = GOOD_WASTE_FIRST; g <= GOOD_WASTE_LAST; g++) {
        CHECK(world_has_good(&w, g), "%s is a wasteland good", GOODS[g].name);
        CHECK(WORLD_EARTH_1300.origin[g] == NOT_IN_WORLD && WORLD_HANSE_1400.origin[g] == NOT_IN_WORLD, "%s stays out of the old worlds", GOODS[g].name);
    }
    for (int i = 0; i < w.npcCount; i++) {
        CHECK(w.npcs[i].book == TRADES_WASTELAND, "%s follows a wasteland trade", w.npcs[i].name);
        for (int t = 0; t < TAG_COUNT; t++)
            if (w.npcs[i].personalSet & TAGBIT(t)) {
                bool any = false;
                for (int g = 0; g < GOOD_COUNT && !any; g++) any = world_has_good(&w, g) && good_has_tag(g, (Tag)t);
                CHECK(any, "%s has a taste for %s, which nobody sells", w.npcs[i].name, tag_name((Tag)t));
            }
    }

    /* Money: three kinds, and paying with it works. */
    Inventory purse = { 0 };
    inv_receive(&purse, 480, GOOD_SILVER_DOLLAR);
    inv_receive(&purse, 120, GOOD_BATTERY);
    CHECK(inv_purse(&purse) == 600 && purse.count[GOOD_SILVER_DOLLAR] == 8 && purse.count[GOOD_BATTERY] == 10, "600 d in silver and batteries");
    CHECK(inv_pay(&purse, 35) && inv_purse(&purse) == 565, "small change comes in loose rounds");
    int before = coin_worth(&w, austin, GOOD_BATTERY);
    supply_record(&w, austin, GOOD_BATTERY, 2500);
    CHECK(coin_worth(&w, austin, GOOD_BATTERY) < before, "a flood of batteries is worth less each");
    supply_reset(&w, 60);

    /* Trade pays: buying where a good is made and selling elsewhere, at a
     * stranger's prices, beats the spread for plenty of goods. */
    int paying = 0;
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (!world_has_good(&w, g) || good_is_coin(g) || GOODS[g].carry) continue;
        int lo = 1 << 30, hi = 0, from = 0, to = 0;
        for (int i = 0; i < w.npcCount; i++) {
            const Npc *n = &w.npcs[i];
            if (n->traveller) continue;
            int ask = npc_sell_price(&w, n, g), bid = npc_will_buy(&w, n, g) ? npc_buy_price(&w, n, g) : 0;
            if (n->stock.count[g] && ask < lo) { lo = ask; from = n->city; }
            if (bid > hi) { hi = bid; to = n->city; }
        }
        if (lo < 1 << 30 && hi > lo) paying++;
        if (prices && lo < 1 << 30) printf("  %-16s buy %4d d in %-15s sell %4d d in %s\n", GOODS[g].name, lo, w.cities[from].name, hi, w.cities[to].name);
    }
    CHECK(paying >= 18, "most goods have a paying run (%d)", paying);

    /* Two years on, the traders are neither broke nor swimming in money. */
    long long worth0 = 0, worth1 = 0;
    for (int i = 0; i < w.npcCount; i++) worth0 += inv_purse(&w.npcs[i].stock) + inv_goods_value(&w.npcs[i].stock);
    for (int day = 90; day <= 790; day += 10) for (int i = 0; i < w.npcCount; i++) npc_restock(&w, &w.npcs[i], day);
    int broke = 0;
    for (int i = 0; i < w.npcCount; i++) {
        worth1 += inv_purse(&w.npcs[i].stock) + inv_goods_value(&w.npcs[i].stock);
        broke += inv_purse(&w.npcs[i].stock) < 20;
    }
    if (prices) printf("  traders' worth %lld d on day 60, %lld d on day 790; %d of %d broke\n", worth0, worth1, broke, w.npcCount);
    CHECK(worth1 > worth0 / 3 && worth1 < worth0 * 5, "traders' wealth holds together (%lld d to %lld d)", worth0, worth1);
    CHECK(broke < w.npcCount / 4, "few traders are broke (%d of %d)", broke, w.npcCount);

    /* Customs: gas out of the Gulf is taxed, panels don't leave the plains. */
    CHECK(law_export_duty(&w, w.cities[town(&w, "Corpse Christi")].realm, GOOD_GASOLINE) == 20, "gas pays the Gulf Crews");
    CHECK(law_export_duty(&w, w.cities[town(&w, "Dustbock")].realm, GOOD_SOLAR) == LAW_EXPORT_BANNED, "solar panels stay home");

    /* A save comes back, and stays out of the other worlds. */
    const char *path = "test_save_wasteland.dat";
    Player p = { .day = 790, .tile = w.cities[austin].tile }, back = { 0 };
    p.inv.count[GOOD_DIRT_BIKE] = 1;
    inv_add_tier(&p.inv, GOOD_GUITAR, TIER_MYTHIC, 1);
    CHECK(save_write(path, &w, &p) && save_read(path, &w, &back) && back.day == 790 && back.tile == p.tile &&
          back.inv.count[GOOD_DIRT_BIKE] == 1 && inv_tier(&back.inv, GOOD_GUITAR, TIER_MYTHIC) == 1, "a save round-trips, mythic guitar and all");
    SaveInfo info;
    CHECK(save_info(path, &info) && info.world == WORLD_ID_WASTELAND && !strcmp(info.place, "Austin"), "and says where it was");
    remove(path);

    world_free(&w);
    printf(failures ? "%d check(s) failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
