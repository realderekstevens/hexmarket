/* test_wasteland.c - the world of Apocalypse Trader Tycoon: its map, towns,
 * traders, goods, prices and saves. "--prices" prints the trade it offers. */
#include "coins.h"
#include "earth.h"
#include "law.h"
#include "npc.h"
#include "ride.h"
#include "save.h"
#include "scavenge.h"
#include "dig.h"
#include "base.h"
#include "fleet.h"
#include "raymath.h"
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

/* A player who reads the numbers: the likeliest hex for its hours. */
static int careful_pick(const Dig *d)
{
    int best = -1, closed = 0;
    float top = -1;
    for (int i = 0; i < DIG_CELLS; i++) closed += !d->cells[i].open;
    for (int i = 0; i < DIG_CELLS; i++) {
        if (d->cells[i].open || d->cells[i].cost > d->hours) continue;
        float sum = 0, odds = (float)(d->piles - d->found) / (float)closed;
        int seen = 0;
        bool none = false, sure = false;
        for (int k = 0; k < DIG_CELLS; k++) {
            if (!d->cells[k].open || !dig_adjacent(d, i, k)) continue;
            int shut = 0, near = dig_beside(d, k);
            for (int j = 0; j < DIG_CELLS; j++) shut += !d->cells[j].open && dig_adjacent(d, k, j);
            if (!near) none = true;
            if (near == shut) sure = true;
            sum += (float)near / (float)shut;
            seen++;
        }
        if (seen) odds = none ? 0 : sure ? 1 : sum / (float)seen;
        odds /= d->cells[i].cost;
        if (odds > top) { top = odds; best = i; }
    }
    return best;
}

int main(int argc, char **argv)
{
    bool prices = argc > 1 && !strcmp(argv[1], "--prices");
    static World w;
    CHECK(world_build_regional(&w, &WORLD_WASTELAND, 1.0f, 1300u), "the wasteland builds");
    if (failures) return 1;
    CHECK(world_is_wasteland(&w) && w.island && w.realmCount == 10 && w.cityCount == 46, "10 factions, 46 towns");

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
        bool ok = travel_find_route_ex(&w, w.cities[austin].tile, city->tile, TRAVEL_OUT, &r);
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
    for (int g = GOOD_WASTE_FIRST; g <= GOOD_GUITAR; g++) {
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

    /* Riding: gas by the hex, more off the road. */
    CHECK(ride_gas_km(TERRAIN_HIGHWAY) < ride_gas_km(TERRAIN_DIRT_ROAD) && ride_gas_km(TERRAIN_DIRT_ROAD) < ride_gas_km(TERRAIN_PLAINS) &&
          ride_gas_km(TERRAIN_PLAINS) < ride_gas_km(TERRAIN_HILLS) && ride_gas_km(TERRAIN_HILLS) < ride_gas_km(TERRAIN_MOUNTAINS), "rougher ground burns more gas");
    CHECK(ride_gas_km(TERRAIN_MOUNTAINS) < 3 * ride_gas_km(TERRAIN_HIGHWAY), "but not wildly more");
    Player rider = { .day = 60, .tile = w.cities[austin].tile, .fuel = RIDE_TANK };
    rider.vehicleCount = 0;
    fleet_add(&rider, vehicle_new(VEH_XR400));
    for (int c = 0; c < w.cityCount; c++) {     /* every town has another within a tank of it */
        float best = 1e9f; int near = -1;
        #pragma omp parallel for schedule(dynamic)
        for (int e = 0; e < w.cityCount; e++) {
            Route r;
            if (e == c || Vector3Distance(w.tiles[w.cities[c].tile].center, w.tiles[w.cities[e].tile].center) / w.radius * 6371 > 430) continue;     /* beyond any tank */
            if (!travel_find_route_ex(&w, w.cities[c].tile, w.cities[e].tile, TRAVEL_OUT, &r)) continue;
            RidePlan rp = ride_plan(&w, &rider, &r);
            #pragma omp critical
            if (!rp.pushed && (rp.gas < best || (rp.gas == best && e < near))) { best = rp.gas; near = e; }
            route_free(&r);
        }
        CHECK(near >= 0, "%s has a town within a tank", w.cities[c].name);
        int pump = ride_pump_price(&w, c);
        CHECK(pump >= 5 && pump <= 25, "gas in %s is %d d", w.cities[c].name, pump);
        if (prices && near >= 0) printf("  %-15s pump %2d d, %.1f gal to %s\n", w.cities[c].name, pump, best, w.cities[near].name);
    }
    Route far;
    CHECK(travel_find_route_ex(&w, rider.tile, w.cities[town(&w, "Dalheart")].tile, TRAVEL_OUT, &far), "Austin to Dalheart");
    RidePlan full = ride_plan(&w, &rider, &far);
    CHECK(full.pushed > 0 && full.pushFrom > 40 && full.days > far.days * 1.5f, "Dalheart is beyond one tank: push from hex %d", full.pushFrom);
    rider.inv.count[GOOD_GASOLINE] = 12;
    RidePlan canned = ride_plan(&w, &rider, &far);
    CHECK(!canned.pushed && canned.cans > 0 && canned.cans <= 12 && fabsf(canned.days - far.days) < 0.05f, "cans get you there (%d of them)", canned.cans);
    /* Stepping it hex by hex comes to what the plan said. */
    RideState st = ride_state(&rider);
    float days = 0;
    for (int i = 1; i < far.count; i++) days += ride_step(&w, &st, far.tiles[i]);
    CHECK(fabsf(days - canned.days) < 0.01f && 12 - st.cans == canned.cans &&
          fabsf(RIDE_TANK + canned.cans * RIDE_CAN - st.fuel - canned.gas) < 0.01f, "the ride burns what was planned");
    rider.inv.count[GOOD_GASOLINE] = 0;
    rider.vehicleCount = 0;
    RidePlan walk = ride_plan(&w, &rider, &far);
    CHECK(walk.pushed == far.count - 1 && walk.gas == 0 && walk.days > full.days, "without a bike you walk");
    rider.vehicleCount = 0;
    fleet_add(&rider, vehicle_new(VEH_XR400));
    int tolls = travel_route_tolls(&w, &far);
    CHECK(tolls > 0 && tolls < 80, "tolls to Dalheart: %d d", tolls);
    route_free(&far);

    /* The pump. */
    rider.fuel = 1.0f;
    inv_receive(&rider.inv, 24, GOOD_BATTERY);
    float gal = 0;
    int cost = ride_fill_cost(&w, &rider, austin, &gal);
    CHECK(cost == 24 && gal > 0 && gal < 4 && ride_fill(&w, &rider, austin) && inv_purse(&rider.inv) == 0 && rider.fuel > 1.0f, "a short purse buys some gas");
    CHECK(!ride_fill(&w, &rider, austin), "an empty one buys none");
    inv_receive(&rider.inv, 600, GOOD_SILVER_DOLLAR);
    CHECK(ride_fill(&w, &rider, austin) && fabsf(rider.fuel - RIDE_TANK) < 0.01f && !ride_fill(&w, &rider, austin), "a full one fills up, once");

    /* Hot zones: only on purpose, with iodine, and never a trap. */
    int hot = -1;
    for (int t = 0; t < w.tileCount && hot < 0; t++) {
        bool ring = w.terrain[t] == TERRAIN_HOT_ZONE;
        for (int k = 0; ring && k < w.tiles[t].cornerCount; k++) ring = w.terrain[w.tiles[t].neighbors[k]] == TERRAIN_HOT_ZONE;
        if (ring) hot = t;
    }
    Route in, out;
    CHECK(hot >= 0 && !travel_find_route_ex(&w, rider.tile, hot, TRAVEL_OUT, &in), "nobody rides into the green by accident");
    CHECK(travel_find_route_ex(&w, rider.tile, hot, TRAVEL_HOT | TRAVEL_OUT, &in), "but you can on purpose");
    RidePlan inPlan = ride_plan(&w, &rider, &in);
    CHECK(inPlan.hot >= 4 && inPlan.iodine >= 1 && inPlan.iodine <= 4, "in and out: %d hot hexes, %d boxes", inPlan.hot, inPlan.iodine);
    CHECK(travel_find_route_ex(&w, hot, rider.tile, TRAVEL_HOT | TRAVEL_OUT, &out) && ride_plan(&w, &rider, &out).iodine == 0, "coming out needs none");
    route_free(&in); route_free(&out);
    int cuts = 0;
    #pragma omp parallel for schedule(dynamic)
    for (int a = 0; a < w.cityCount; a++)
        for (int b = 0; b < a; b++) {
            Route safe, green;
            if (!travel_find_route_ex(&w, w.cities[a].tile, w.cities[b].tile, TRAVEL_OUT, &safe)) continue;
            if (travel_find_route_ex(&w, w.cities[a].tile, w.cities[b].tile, TRAVEL_HOT | TRAVEL_OUT, &green)) {
                #pragma omp critical
                {
                CHECK(green.days < safe.days + 0.02f, "the green way is never the longer one");
                if (green.days < safe.days * 0.93f) {
                    cuts++;
                    if (prices) printf("  %s to %s: %.1f days, %.1f through the green (%d iodine)\n", w.cities[a].name, w.cities[b].name,
                                       safe.days, green.days, ride_plan(&w, &rider, &green).iodine);
                }
                }
                route_free(&green);
            }
            route_free(&safe);
        }
    CHECK(cuts > 0, "some rides are shorter through the green (%d)", cuts);

    /* The state line: closed without a truck, open with one, and always open from outside. */
    int abroad = 0, santa = town(&w, "Santa Fade");
    for (int c = 0; c < w.cityCount; c++) {
        CHECK((w.abroad[w.cities[c].tile] != 0) == (c >= WASTE_TEXAS_TOWNS), "%s is on its side of the line", w.cities[c].name);
        CHECK((w.cities[c].realm >= WASTE_TEXAS_FACTIONS) == (c >= WASTE_TEXAS_TOWNS), "%s has a faction from there", w.cities[c].name);
        abroad += c >= WASTE_TEXAS_TOWNS;
    }
    CHECK(abroad >= 20, "%d towns over the line", abroad);
    Route line;
    CHECK(!travel_find_route_ex(&w, w.cities[austin].tile, w.cities[santa].tile, 0, &line), "no bikes over the line");
    CHECK(travel_find_route_ex(&w, w.cities[santa].tile, w.cities[austin].tile, 0, &line), "but you can always come home");
    route_free(&line);
    #pragma omp parallel for schedule(dynamic)
    for (int c = 0; c < WASTE_TEXAS_TOWNS; c++) {
        Route in;
        bool ok = travel_find_route_ex(&w, w.cities[austin].tile, w.cities[c].tile, 0, &in);
        #pragma omp critical
        CHECK(ok, "%s can be reached without leaving Texas", w.cities[c].name);
        if (ok) route_free(&in);
    }

    /* Scavenging: sites everywhere, all reachable, and a dump near every town. */
    int kinds2[SITE_KIND_COUNT] = { 0 }, hotSites = 0;
    CHECK(w.siteCount > 400 && w.siteCount <= MAX_SITES, "%d sites", w.siteCount);
    int blocked = 0;
    #pragma omp parallel for schedule(dynamic) reduction(+:blocked)
    for (int i = 0; i < w.siteCount; i++) {
        Route r;
        if (!travel_find_route_ex(&w, w.cities[austin].tile, w.sites[i].tile, TRAVEL_OUT | (w.sites[i].hot ? TRAVEL_HOT : 0), &r)) blocked++;
        else route_free(&r);
    }
    CHECK(blocked == 0, "%d sites can't be reached", blocked);
    for (int i = 0; i < w.siteCount; i++) {
        kinds2[w.sites[i].kind]++;
        hotSites += w.sites[i].hot;
        CHECK(w.city[w.sites[i].tile] < 0 && scavenge_site_at(&w, w.sites[i].tile) == i, "site %d stands alone", i);
    }
    for (int k = 0; k < SITE_KIND_COUNT; k++) CHECK(kinds2[k] > 0, "there is a %s", site_kind_name((SiteKind)k));
    CHECK(hotSites >= 10, "%d sites in the green", hotSites);
    rider.fuel = RIDE_TANK;
    for (int c = 0; c < w.cityCount; c++) {
        int d = -1;
        for (int i = 0; i < w.siteCount; i++) if (w.sites[i].town == c) d = i;
        Route go;
        CHECK(d >= 0 && travel_find_route_ex(&w, w.cities[c].tile, w.sites[d].tile, TRAVEL_OUT, &go), "%s has a dump", w.cities[c].name);
        RidePlan rp = ride_plan(&w, &rider, &go);
        CHECK(!rp.pushed && rp.gas < RIDE_TANK / 2, "%s's dump is there and back on a tank", w.cities[c].name);
        route_free(&go);
        Player fresh = { .day = 1 };
        int which;
        CHECK(scavenge_look(&w, &fresh, w.cities[c].tile, &which) > 0 && fresh.sites[d].seen, "and can be seen from town");
        CHECK(scavenge_look(&w, &fresh, w.cities[c].tile, &which) == 0, "once");
    }
    long long sum[SITE_KIND_COUNT] = { 0 };
    int searches[SITE_KIND_COUNT] = { 0 }, fine = 0, units = 0;
    for (int i = 0; i < w.siteCount; i++) {     /* a year of searching each site the day it's ready */
        Player dig = { .day = 1 };
        while (dig.day < 366) {
            int left = scavenge_left(&w, &dig, i, dig.day);
            Inventory haul = { 0 };
            if (!left) {
                int ready = scavenge_ready_day(&w, &dig, i), wait = ready - dig.sites[i].day;
                CHECK(!scavenge_search(&w, &dig, i, &haul), "a stripped site gives nothing");
                CHECK(w.sites[i].kind == SITE_DUMP ? wait == SCAV_DUMP_RESTOCK : wait >= 30 && wait <= 60, "back after %d days", wait);
                dig.day = ready;
                continue;
            }
            CHECK(scavenge_search(&w, &dig, i, &haul), "a search finds something");
            for (int g = 0; g < GOOD_COUNT; g++) {
                if (haul.count[g]) CHECK(world_has_good(&w, g) && !good_is_coin(g) && !GOODS[g].carry, "%s is a wasteland find", GOODS[g].name);
                units += haul.count[g];
                fine += haul.count[g] - inv_tier(&haul, g, TIER_COMMON);
            }
            CHECK(inv_goods_value(&haul) > 0, "worth something");
            sum[w.sites[i].kind] += inv_goods_value(&haul);
            searches[w.sites[i].kind]++;
            dig.day++;
        }
    }
    for (int k = 0; k < SITE_KIND_COUNT; k++) {
        int avg = searches[k] ? (int)(sum[k] / searches[k]) : 0;
        if (prices) printf("  %-14s %2d on the map, %4d d a day's search\n", site_kind_name((SiteKind)k), kinds2[k], avg);
        CHECK(avg >= (k == SITE_DUMP ? 15 : 35) && avg < 700, "%s pays %d d a day", site_kind_name((SiteKind)k), avg);
    }
    CHECK(sum[SITE_HOSPITAL] / searches[SITE_HOSPITAL] > 2 * (sum[SITE_DINER] / searches[SITE_DINER]), "the green pays better");
    CHECK(fine > units / 50 && fine < units / 4, "finer finds are the exception (%d of %d)", fine, units);
    /* Digging by hand: everything is buried, thinking pays, and flailing doesn't. */
    long long quick = 0, careful = 0, careless = 0, handy = 0, buried = 0;
    int digs = 0, better = 0;
    for (int i = 0; i < w.siteCount; i++)
        for (int day = 1; day < 5; day++) {
            Player a = { .day = day }, b = a;
            Inventory q = { 0 }, all = { 0 };
            CHECK(scavenge_search(&w, &a, i, &q) && scavenge_bury(&w, &b, i, &all), "a day either way");
            CHECK(!memcmp(&a.sites[i], &b.sites[i], sizeof a.sites[i]), "and it uses the site up the same");
            Inventory got[3] = { 0 };
            for (int way = 0; way < 3; way++) {     /* careful, careful with tools, any old hex */
                Dig d;
                uint32_t r = w.sites[i].seed + (uint32_t)day;
                dig_start(&d, &all, r, DIG_HOURS + (way == 1 ? DIG_TOOL_HOURS : 0));
                int units2 = 0, want = 0, open = 0;
                for (int c = 0; c < DIG_CELLS; c++) { units2 += d.cells[c].good >= 0 ? d.cells[c].n : 0; open += d.cells[c].open; }
                for (int g = 0; g < GOOD_COUNT; g++) want += all.count[g];
                CHECK(units2 == want && d.piles <= DIG_MAX_PILES && open == 1, "all of it is buried (%d of %d, %d piles)", units2, want, d.piles);
                for (int turn = 0; !dig_over(&d); turn++) {
                    int pick = way < 2 ? careful_pick(&d) : (int)((r = r * 1664525u + 1013904223u) >> 16) % DIG_CELLS;
                    int hours = d.hours;
                    bool ok = dig_clear(&d, pick, &got[way]);
                    CHECK(ok ? d.hours == hours - d.cells[pick].cost : d.hours == hours, "it takes its hours");
                    CHECK(turn < 5000, "it ends");
                    if (turn >= 5000) break;
                }
                CHECK(d.hours >= 0 && !dig_clear(&d, 0, &got[way]), "and then it's over");
            }
            quick += inv_goods_value(&q); buried += inv_goods_value(&all);
            careful += inv_goods_value(&got[0]); handy += inv_goods_value(&got[1]); careless += inv_goods_value(&got[2]);
            better += inv_goods_value(&got[0]) >= inv_goods_value(&q);
            digs++;
        }
    if (prices) printf("  digging, against a quick search: careful %.2f, with tools %.2f, careless %.2f, everything %.2f; careful wins %d%%\n",
                       (double)careful / (double)quick, (double)handy / (double)quick, (double)careless / (double)quick, (double)buried / (double)quick, better * 100 / digs);
    CHECK(careful * 100 > quick * 115 && careful * 100 < quick * 160, "careful digging pays %.2f of a search", (double)careful / (double)quick);
    CHECK(careless < quick && careless * 2 > quick, "careless digging pays %.2f", (double)careless / (double)quick);
    CHECK(handy > careful, "tools help");

    Inventory pack = { 0 }, pile = { 0 };
    pile.count[GOOD_SCRAP] = 20;
    pile.count[GOOD_ANTIBIOTICS] = 2;
    int took = scavenge_take_all(&pack, &pile);
    CHECK(inv_fits(&pack) && pack.count[GOOD_ANTIBIOTICS] == 2 && took == pack.count[GOOD_SCRAP] + 2 && pack.count[GOOD_SCRAP] + pile.count[GOOD_SCRAP] == 20,
          "the best goes in the pack first and the rest stays");

    /* The pack: shapes, stacks, turning, and an honest "no room". */
    static Player load;
    load = (Player){ .day = 1 };
    load.vehicleCount = 0;
    fleet_add(&load, vehicle_new(VEH_XR400));
    fleet_fit(&w, &load);
    CHECK(inv_fits(&load.inv) && load.pack.count == 0, "an empty pack");
    load.inv.count[GOOD_SPARK_PLUGS] = 13;
    load.inv.count[GOOD_RIFLE] = 1;
    CHECK(pack_sync(&load.pack, &load.inv) && load.pack.count == 4, "13 plugs in three stacks and a rifle (%d)", load.pack.count);
    int gun = -1;
    for (int i = 0; i < load.pack.count; i++) if (load.pack.items[i].good == GOOD_RIFLE) gun = i;
    CHECK(pack_move(&load.pack, gun, 0, 5, 0, true) && !pack_move(&load.pack, gun, 0, 5, 0, false), "it stands along the edge, but won't lie across it");
    PackItem was = load.pack.items[gun];
    load.inv.count[GOOD_CORN] = 4;
    CHECK(pack_sync(&load.pack, &load.inv) && load.pack.items[gun].x == was.x && load.pack.items[gun].turned, "new goods leave your arrangement alone");
    load.inv.count[GOOD_GUITAR] = 3;
    CHECK(!inv_fits(&load.inv) && inv_weight(&load.inv) < inv_capacity(&load.inv), "three guitars are light, but there's no room");
    Pack before2 = load.pack;
    CHECK(!pack_sync(&load.pack, &load.inv) && !memcmp(&before2, &load.pack, sizeof before2), "a failed stow changes nothing");
    load.inv.count[GOOD_GUITAR] = 0;
    load.inv.count[GOOD_SPARK_PLUGS] = 2;
    CHECK(pack_sync(&load.pack, &load.inv) && load.pack.count == 3, "and out again");
    uint32_t roll = 7;
    for (int n = 0; n < 4000; n++) {    /* random loads: never overlapping, always what the inventory says */
        roll = roll * 1664525u + 1013904223u;
        int g = GOOD_SCRAP + (int)((roll >> 8) % (GOOD_GUITAR - GOOD_SCRAP + 1));
        if (roll & 0x40000000u) inv_add_tier(&load.inv, g, (int)(roll >> 27) % 3, 1);
        else inv_take_any(&load.inv, g, 2, NULL);
        if (!pack_sync(&load.pack, &load.inv)) { inv_take_any(&load.inv, g, 1, NULL); if (!pack_sync(&load.pack, &load.inv)) memset(load.inv.count, 0, sizeof load.inv.count); }
        else {
            int cells[5][6] = { 0 }, got[GOOD_COUNT] = { 0 };
            for (int i = 0; i < load.pack.count; i++) {
                int pw, ph;
                pack_item_size(&load.pack.items[i], &pw, &ph);
                got[load.pack.items[i].good] += load.pack.items[i].n;
                for (int y = 0; y < ph; y++) for (int x = 0; x < pw; x++) CHECK(cells[load.pack.items[i].y + y][load.pack.items[i].x + x]++ == 0, "two things in one square");
            }
            CHECK(!memcmp(&got[GOOD_SCRAP], &load.inv.count[GOOD_SCRAP], sizeof(int) * (GOOD_GUITAR - GOOD_SCRAP + 1)), "the pack holds what you carry");
        }
    }
    for (int g = GOOD_WASTE_FIRST; g <= GOOD_WASTE_LAST; g++) {
        int pw, ph, ps;
        if (good_is_coin(g) || GOODS[g].carry) continue;
        CHECK(pack_shape(g, &pw, &ph, &ps) && pw <= MODELS[VEH_XR400].w && ph <= MODELS[VEH_XR400].h && ps >= 1, "%s goes in a bike's pack", GOODS[g].name);
    }

    /* A place in Austin: buying it, storing goods, selling from it. */
    static Player host;
    host = (Player){ .day = 1, .tile = w.cities[austin].tile };
    host.vehicleCount = 0;
    fleet_add(&host, vehicle_new(VEH_XR400));
    fleet_fit(&w, &host);
    CHECK(base_city(&w) == austin && !base_buy(&w, &host) && base_movable(&host, GOOD_SCRAP, true) == 0, "no money, no lockup");
    inv_receive(&host.inv, 5000, GOOD_SILVER_DOLLAR);
    CHECK(base_buy(&w, &host) && host.base.level == BASE_LOCKUP && base_buy(&w, &host) && host.base.level == BASE_GARAGE && !base_buy(&w, &host), "lockup, garage, and no further");
    host.inv.count[GOOD_SCRAP] = 6;
    inv_add_tier(&host.inv, GOOD_SCRAP, TIER_EPIC, 1);
    CHECK(base_move(&host, GOOD_SCRAP, 99, true) == 7 && !host.inv.count[GOOD_SCRAP] && inv_tier(&host.base.store, GOOD_SCRAP, TIER_EPIC) == 1, "all of it into store, tiers kept");
    host.base.store.count[GOOD_GUITAR] = 9;
    int outN = base_move(&host, GOOD_GUITAR, 99, false);
    CHECK(outN > 0 && outN < 9 && inv_fits(&host.inv) && host.inv.count[GOOD_GUITAR] + host.base.store.count[GOOD_GUITAR] == 9, "%d guitars out, as many as fit", outN);
    Inventory till = base_trade_store(&host);
    CHECK(inv_purse(&till) == inv_purse(&host.inv) && till.fixedCapacity == BASES[BASE_GARAGE].store && !till.pack, "it trades with your purse");
    inv_take_any(&till, GOOD_SCRAP, 2, NULL);
    inv_pay(&till, 50);
    int purse0 = inv_purse(&host.inv);
    base_trade_commit(&host, &till);
    CHECK(host.base.store.count[GOOD_SCRAP] == 5 && inv_purse(&host.inv) == purse0 - 50 && !host.base.store.count[GOOD_SILVER_DOLLAR], "and the deal is written back");

    /* Vehicles: parts, wear, mechanics, dealers. */
    Vehicle sound = vehicle_new(VEH_XR400), mixed = sound;
    CHECK(vehicle_performance(&sound) == 1.0f && vehicle_matching(&sound) == PART_SLOTS, "all Honda and new runs at its best");
    mixed.maker[PART_TIRES] = MAKER_DODGE;
    CHECK(vehicle_performance(&mixed) < 1 && vehicle_value(&mixed) < vehicle_value(&sound), "a stranger's part costs a little");
    mixed.cond[PART_ENGINE] = 0;
    CHECK(vehicle_performance(&mixed) < 0.7f, "a dead engine costs a lot");
    for (int i = 0; i < PART_SLOTS; i++) mixed.cond[i] = 0;
    CHECK(vehicle_performance(&mixed) >= 0.3f, "but the thing still crawls");
    static Player dr, twin;
    dr = (Player){ .day = 1, .tile = w.cities[austin].tile, .fuel = 5 };
    fleet_add(&dr, sound);
    fleet_fit(&w, &dr);
    CHECK(inv_capacity(&dr.inv) == 80 && fleet_tank(&dr) == RIDE_TANK && fleet_upkeep(&dr) == inv_upkeep_per_day(&dr.inv) + 1, "the bike carries what it always did");
    int warned = 0, gave = 0, which = 0;
    for (int n = 0; n < 6000; n++) { int s = fleet_wear(&dr, 1, true, &which); if (s >= 0) { if (dr.vehicles[0].cond[s] <= 0) gave++; else warned++; } }
    CHECK(warned >= 4 && gave >= 2 && gave < warned, "parts warn (%d) before they give out (%d)", warned, gave);
    dr.inv.count[GOOD_DUCT_TAPE] = 1;
    dr.inv.count[GOOD_TIRES] = 3;
    CHECK(part_patch(&dr, 0, PART_PLUGS) && dr.vehicles[0].cond[PART_PLUGS] == PART_PATCHED && !dr.inv.count[GOOD_DUCT_TAPE] && !part_patch(&dr, 0, PART_TIRES), "a roll of tape, once");
    CHECK(part_fit_own(&dr, 0, PART_TIRES) && dr.inv.count[GOOD_TIRES] == 1 && dr.vehicles[0].cond[PART_TIRES] == 75 && !part_fit_own(&dr, 0, PART_TIRES), "two of your own tires, and one isn't enough");
    inv_add_tier(&dr.inv, GOOD_CARBURETOR, TIER_MYTHIC, 1);
    CHECK(part_fit_own(&dr, 0, PART_CARBURETOR) && dr.vehicles[0].maker[PART_CARBURETOR] == MAKER_HONDA && dr.vehicles[0].cond[PART_CARBURETOR] == 100, "a mythic one is the real thing");
    CHECK(!mechanic_fit(&dr, 0, PART_BRAKES, MAKER_FORD), "mechanics want paying");
    bool stocked[MAKER_COUNT] = { 0 };
    int lots = 0;
    for (int c = 0; c < w.cityCount; c++) {
        int mk[2];
        mechanic_makers(&w, c, mk);
        CHECK(mk[0] != mk[1], "two makers");
        stocked[mk[0]] = stocked[mk[1]] = true;
        Vehicle lot[DEALER_LOT];
        for (int d = 1; d < 400; d += 14) {
            int n = dealer_lot(&w, c, d, lot);
            CHECK(n == (w.cities[c].capital ? DEALER_LOT : 0), "dealers sit at the seats");
            for (int i = 0; i < n; i++, lots++) CHECK(dealer_price(&lot[i]) > MODELS[lot[i].model].price / 3 && dealer_price(&lot[i]) <= MODELS[lot[i].model].price && dealer_trade_in(&lot[i]) < dealer_price(&lot[i]), "honest-ish prices");
        }
    }
    for (int i = 0; i < MAKER_COUNT; i++) CHECK(stocked[i], "somebody stocks %s", maker_name(i));
    Vehicle semi = vehicle_new(VEH_LTL9000), pickup = vehicle_new(VEH_BAJA);
    CHECK(!dealer_buy(&w, &dr, &semi, BUY_TRADE_IN) && dr.vehicles[0].model == VEH_XR400, "no money, no semi");
    inv_receive(&dr.inv, 60000, GOOD_SILVER_DOLLAR);
    int paid = inv_purse(&dr.inv), net = dealer_price(&pickup) - dealer_trade_in(&dr.vehicles[0]);
    CHECK(dealer_buy(&w, &dr, &pickup, BUY_TRADE_IN) && dr.vehicleCount == 1 && paid - inv_purse(&dr.inv) == net && inv_capacity(&dr.inv) == 620 && fleet_truck(&dr), "the bike goes in against a pickup");
    CHECK(!dealer_buy(&w, &dr, &sound, BUY_PARK) && base_buy(&w, &dr) && dealer_buy(&w, &dr, &sound, BUY_PARK) && !dealer_buy(&w, &dr, &sound, BUY_PARK), "a lockup parks one");
    dr.inv.count[GOOD_SCRAP] = 12;
    dr.fuel = 10;
    CHECK(!fleet_swap(&w, &dr, 1), "a truckload won't go on the bike");
    dr.inv.count[GOOD_SCRAP] = 1;
    CHECK(fleet_swap(&w, &dr, 1) && fleet_lead(&dr) == 1 && dr.vehicles[0].fuel == 10 && dr.fuel == 0 && inv_capacity(&dr.inv) == 80, "swapped, and the gas stays in the truck");
    CHECK(fleet_swap(&w, &dr, 0) && dr.fuel == 10, "and back");
    /* The convoy: a second vehicle with a hired driver. */
    float gas1 = fleet_gas(&dr);
    int up1 = fleet_upkeep(&dr), cap1 = inv_capacity(&dr.inv);
    CHECK(fleet_bring(&w, &dr, 1) && fleet_rolling(&dr) == 2 && fleet_lead(&dr) == 0 && dr.vehicles[1].driver, "the bike comes along behind");
    CHECK(fleet_upkeep(&dr) == up1 + DRIVER_WAGE + MODELS[VEH_XR400].upkeep && inv_capacity(&dr.inv) == cap1 + 60 && fleet_gas(&dr) > gas1 && dr.pack.binCount == 2, "it costs a wage and gas, and carries its share");
    fleet_take_wheel(&w, &dr, 1);
    CHECK(fleet_lead(&dr) == 1 && dr.vehicles[0].driver, "you can change seats");
    fleet_take_wheel(&w, &dr, 0);
    CHECK(fleet_park(&w, &dr, 1) && fleet_rolling(&dr) == 1 && !fleet_park(&w, &dr, 0), "back in the garage, but never your last one");
    CHECK(!dealer_problem(&w, &dr, &pickup, BUY_DRIVER) && dealer_buy(&w, &dr, &pickup, BUY_DRIVER) && fleet_rolling(&dr) == 2, "or buy one and hire a driver on the spot");
    int purseWas = inv_purse(&dr.inv);
    CHECK(fleet_sell(&w, &dr, 2) && inv_purse(&dr.inv) == purseWas + dealer_trade_in(&pickup) && dr.vehicleCount == 2 && !fleet_sell(&w, &dr, 0), "sold again, at a loss");
    /* A better vehicle earns its keep: a load of tires to Dalheart. */
    twin = dr;
    twin.vehicleCount = 1; twin.vehicles[0] = sound; twin.fuel = RIDE_TANK; twin.inv.count[GOOD_SCRAP] = 0;
    dr.fuel = fleet_tank(&dr);
    CHECK(travel_find_route_ex(&w, dr.tile, w.cities[town(&w, "Dalheart")].tile, TRAVEL_OUT, &far), "Austin to Dalheart again");
    RidePlan byBike = ride_plan(&w, &twin, &far), byTruck = ride_plan(&w, &dr, &far);
    route_free(&far);
    CHECK(byBike.pushed > 0 && byTruck.gas > byBike.gas && byTruck.pushed < byBike.pushed * 3 / 4 && byTruck.days < byBike.days, "the pickup drinks more but goes further (%.1f and %.1f gal)", byBike.gas, byTruck.gas);
    static Player legacy;
    legacy = (Player){ .day = 5, .fuel = 3 };
    legacy.inv.count[GOOD_DIRT_BIKE] = 1;
    fleet_fit(&w, &legacy);
    CHECK(legacy.vehicleCount == 1 && legacy.vehicles[0].model == VEH_XR400 && !legacy.inv.count[GOOD_DIRT_BIKE] && inv_capacity(&legacy.inv) == 80, "an old save's bike is a Honda now");

    /* A save comes back, and stays out of the other worlds. */
    const char *path = "test_save_wasteland.dat";
    static Player p, back;
    p = (Player){ .day = 790, .tile = w.cities[austin].tile, .fuel = 2.25f };
    p.inv.count[GOOD_DIRT_BIKE] = 1;
    inv_add_tier(&p.inv, GOOD_GUITAR, TIER_MYTHIC, 1);
    p.sites[5] = (SiteState){ 1, 2, 77 };
    p.base = host.base;
    fleet_add(&p, mixed);
    fleet_add(&p, pickup);
    p.vehicles[1].parked = true;
    p.vehicles[1].fuel = 7.5f;
    p.pack.items[p.pack.count++] = (PackItem){ GOOD_GUITAR, 1, TIER_MYTHIC, 0, 3, 1, true };
    CHECK(save_write(path, &w, &p) && save_read(path, &w, &back) && back.day == 790 && back.tile == p.tile &&
          back.inv.count[GOOD_DIRT_BIKE] == 1 && inv_tier(&back.inv, GOOD_GUITAR, TIER_MYTHIC) == 1, "a save round-trips, mythic guitar and all");
    SaveInfo info;
    CHECK(save_info(path, &info) && info.world == WORLD_ID_WASTELAND && !strcmp(info.place, "Austin"), "and says where it was");
    CHECK(back.fuel == 2.25f, "with the gas in the tank");
    CHECK(back.sites[5].seen && back.sites[5].used == 2 && back.sites[5].day == 77 && !back.sites[6].seen, "and the sites you know");
    CHECK(back.pack.count == 1 && back.pack.items[0].x == 3 && back.pack.items[0].turned, "and how you packed");
    CHECK(back.base.level == BASE_GARAGE && back.base.store.count[GOOD_SCRAP] == 5, "and what's in store");
    CHECK(back.vehicleCount == 2 && back.vehicles[0].maker[PART_TIRES] == MAKER_DODGE && back.vehicles[1].parked && back.vehicles[1].fuel == 7.5f && back.vehicles[1].cond[3] == 100, "and your vehicles");
    {   /* a save from the coarser hexes: same town, everything kept */
        FILE *f = NULL;
        CHECK(save_write(path, &w, &p) && (f = fopen(path, "r+b")) != NULL, "a save to coarsen");
        if (f) { int32_t few = 13132; fseek(f, 12, SEEK_SET); fwrite(&few, sizeof few, 1, f); fclose(f); }
        static Player moved;
        CHECK(save_read(path, &w, &moved) && moved.tile == p.tile && moved.inv.count[GOOD_DIRT_BIKE] == 1 && moved.fuel == 2.25f, "a level 10 save loads, in the same town");
    }
    CHECK(save_write_version(path, &w, &p, 12) && save_read(path, &w, &back) && back.fuel == RIDE_TANK, "a save from before gas starts with a full tank");
    remove(path);

    world_free(&w);
    printf(failures ? "%d check(s) failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
