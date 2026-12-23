/* main.c - Hexmarket entry point: window, main loop, frame order. */
#include "figure3d.h"
#include "mint.h"
#include "people.h"
#include "shipping.h"
#include "works.h"
#include "coins.h"
#include "supply.h"
#include "app.h"
#include "vessel.h"
#include "dialogue.h"
#include "looks.h"
#include "ui.h"
#include "theme.h"
#include "sfx.h"
#include "collection.h"
#include "earth.h"
#include "hydro.h"
#include "raymath.h"
#include "save.h"
#include "law.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void app_log(App *app, const char *fmt, ...)
{
    char *dst = app->log.lines[app->log.count % LOG_LINES];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(dst, sizeof(app->log.lines[0]), fmt, ap);
    va_end(ap);
    app->log.count++;
    if (getenv("HEXMARKET_ECHO")) fprintf(stderr, "LOG: %s\n", dst);   /* testing: the log on stderr */
}

int app_player_city(const App *app)
{
    int t = app->player.tile;
    return t >= 0 ? app->world.city[t] : -1;
}

void app_open_market(App *app, int city)
{
    World *w = &app->world;
    const City *c = &w->cities[city];
    for (int i = 0; i < w->npcCount; i++)
        if (npc_trading_in(w, &w->npcs[i], city, app->player.day) || w->npcs[i].city == city) {
            memset(&w->npcs[i].log, 0, sizeof w->npcs[i].log);   /* their days since your last visit */
            npc_restock(w, &w->npcs[i], app->player.day);
        }
    memset(&app->market, 0, sizeof(app->market));
    app->market.open = true;
    app->market.city = city;
    app->market.from = -1;
    app->cargoShip = -1;
    /* Today's traders come to you one by one, in an order that's random but
     * fixed for the day (leave and return, and you're where you were). */
    int day = app->player.day;
    if (app->queueCity != city + 1 || app->queueDay != day) {
        app->queueCity = city + 1;
        app->queueDay = day;
        app->queueN = app->queuePos = 0;
        int cap = (int)(sizeof app->queue / sizeof app->queue[0]);
        for (int i = 0; i < c->npcCount && app->queueN < cap; i++)
            if (npc_present(w, &w->npcs[c->firstNpc + i], day)) app->queue[app->queueN++] = c->firstNpc + i;
        for (int i = 0; i < w->npcCount && app->queueN < cap; i++)
            if (w->npcs[i].traveller && npc_trading_in(w, &w->npcs[i], city, day)) app->queue[app->queueN++] = i;
        uint32_t r = ((uint32_t)city * 2654435761u) ^ ((uint32_t)day * 40503u) ^ w->seed;
        for (int i = app->queueN - 1; i > 0; i--) {   /* Fisher-Yates */
            r ^= r << 13; r ^= r >> 17; r ^= r << 5;
            int j = (int)(r % (uint32_t)(i + 1)), t = app->queue[i];
            app->queue[i] = app->queue[j];
            app->queue[j] = t;
        }
    }
    app->market.npc = app->queuePos < app->queueN ? app->queue[app->queuePos] : -1;
    for (int i = 0; i < w->npcCount; i++)   /* yesterday's quarrels fade */
        if (npc_trading_in(w, &w->npcs[i], city, app->player.day) || w->npcs[i].city == city) npc_mood_settle(&w->npcs[i], app->player.day);
    if (app->market.npc >= 0)
        app_log(app, "You enter the market of %s. %s comes to you first.", c->name, w->npcs[app->market.npc].name);
    else
        app_log(app, "You enter the market of %s. You've seen everyone today.", c->name);
}

void app_market_next(App *app)
{
    Market *m = &app->market;
    if (app->queuePos < app->queueN) app->queuePos++;
    m->npc = app->queuePos < app->queueN ? app->queue[app->queuePos] : -1;
    memset(&m->basket, 0, sizeof m->basket);
    memset(&m->haggle, 0, sizeof m->haggle);
    m->haggleLogN = 0;
    m->npcLine[0] = 0;
}

void app_close_market(App *app)
{
    app_market_commit(app);
    app->market.open = false;
    app->market.from = -1;
}

Inventory *app_market_inventory(App *app)
{
    Market *m = &app->market;
    if (m->open && m->from == MARKET_FROM_BASE) return &m->store;
    return m->open && m->from >= 0 && m->from < app->player.shipCount ? &m->store : &app->player.inv;
}

void app_market_commit(App *app)
{
    Market *m = &app->market;
    if (m->open && m->from == MARKET_FROM_BASE) base_trade_commit(&app->player, &m->store);
    if (m->open && m->from >= 0 && m->from < app->player.shipCount) cargo_trade_commit(&app->player, m->from, &m->store);
}

void app_market_set_source(App *app, int ship)
{
    Market *m = &app->market;
    app_market_commit(app);
    memset(&m->basket, 0, sizeof m->basket);
    memset(&m->concealed, 0, sizeof m->concealed);
    memset(&m->haggle, 0, sizeof m->haggle);
    m->status[0] = 0;
    const Player *p = &app->player;
    if (ship == MARKET_FROM_BASE && p->base.level && base_here(&app->world, p)) {
        m->from = ship;
        m->store = base_trade_store(p);
    } else if (ship >= 0 && ship < p->shipCount && p->ships[ship].tile == app->world.cities[m->city].tile) {
        m->from = ship;
        m->store = cargo_trade_store(p, ship);
    } else {
        m->from = -1;
    }
}

void app_open_cargo(App *app, int ship)
{
    const Player *p = &app->player;
    if (ship < 0 || ship >= p->shipCount || p->ships[ship].tile != p->tile || app->journey.active) return;
    app_close_market(app);
    app->cargoShip = ship;
}

/* ------------------------------------------------------------ journeys */

static void journey_free(Journey *j)
{
    route_free(&j->plan);
    route_free(&j->hotPlan);
    j->hotOk = false;
    route_free(&j->trip);
    for (int i = 0; i < MAX_SHIPS; i++) { route_free(&j->shipPlan[i]); j->shipPlanOk[i] = false; }
}

static void update_plan(App *app)
{
    Journey *j = &app->journey;
    int t = app->globe.selectedTile;
    if (j->active || t == j->planTarget) return;
    route_free(&j->plan);
    int out = fleet_truck(&app->player) ? TRAVEL_OUT : 0;      /* other states let trucks over the line */
    j->planTarget = t;
    j->planOk = t >= 0 && t != app->player.tile && travel_find_route_ex(&app->world, app->player.tile, t, out, &j->plan);
    /* The wasteland: is there a quicker way (or the only one) through the green? */
    route_free(&j->hotPlan);
    j->hotOk = world_is_wasteland(&app->world) && t >= 0 && t != app->player.tile &&
               travel_find_route_ex(&app->world, app->player.tile, t, TRAVEL_HOT | out, &j->hotPlan) &&
               (!j->planOk || j->hotPlan.days < j->plan.days * 0.93f);
    /* Voyages to a town, for each ship lying where the caravan is. */
    const Player *p = &app->player;
    for (int i = 0; i < MAX_SHIPS; i++) {
        route_free(&j->shipPlan[i]);
        j->shipPlanOk[i] = i < p->shipCount && t >= 0 && t != p->tile && app->world.city[t] >= 0 && p->ships[i].tile == p->tile &&
                           vessel_find_route(&app->world, (VesselType)p->ships[i].type, p->tile, t, &j->shipPlan[i]);
    }
}

/* Days to enter the next tile of the trip, by land or aboard ship. */
static float trip_step_days(const App *app, int tile)
{
    const World *w = &app->world;
    int s = app->journey.ship;
    if (s >= 0 && s < app->player.shipCount) return voyage_step_days(w, (VesselType)app->player.ships[s].type, tile);
    if (world_is_wasteland(w)) { RideState r = ride_state(&app->player); return ride_step(w, &r, tile); }
    return travel_tile_step(w, tile);
}

/* Is the next hex pushed or walked? */
static bool trip_pushing(const App *app, int tile)
{
    if (!world_is_wasteland(&app->world)) return false;
    RideState r = ride_state(&app->player);
    ride_step(&app->world, &r, tile);
    return r.pushing;
}

Customs app_customs(const App *app, int dest, int ship)
{
    const World *w = &app->world;
    const Player *p = &app->player;
    int here = p->tile >= 0 ? w->city[p->tile] : -1;
    int from = here >= 0 ? w->cities[here].realm : -1;
    int to = dest >= 0 && dest < w->tileCount ? (w->city[dest] >= 0 ? w->cities[w->city[dest]].realm : w->realm[dest]) : -1;
    return law_customs(w, from, to, &p->inv, ship >= 0 && ship < p->shipCount ? &p->ships[ship].hold : NULL);
}

/* Customs at the gate or the quay: refuse a ban, take the duty. False if
 * you can't go. `cost` is what else the trip needs from the purse. */
static bool clear_customs(App *app, int dest, int ship, int cost)
{
    Customs c = app_customs(app, dest, ship);
    const World *w = &app->world;
    int from = w->cities[w->city[app->player.tile]].realm;
    char text[200];
    law_customs_text(w, from, c, text, sizeof text);
    if (c.banned >= 0) { app_log(app, "%s", text); return false; }
    if (c.duty <= 0) return true;
    if (inv_purse(&app->player.inv) < c.duty + cost) {
        app_log(app, "You can't pay the %d d customs duty as well as the journey.", c.duty);
        return false;
    }
    inv_pay(&app->player.inv, c.duty);
    app_log(app, "Paid %d d customs in %s, mostly on %s.", c.duty, w->cities[w->city[app->player.tile]].name, TextToLower(GOODS[c.dutyGood].name));
    return true;
}

void app_start_voyage(App *app, int ship)
{
    Journey *j = &app->journey;
    Player *p = &app->player;
    if (j->active || ship < 0 || ship >= MAX_SHIPS || !j->shipPlanOk[ship]) return;
    SailCheck why = voyage_check(p, ship, &j->shipPlan[ship]);
    if (why != SAIL_OK) { app_log(app, "%s.", voyage_check_text(why)); return; }
    VoyageCost vc = voyage_cost(p, ship, &j->shipPlan[ship]);
    if (!clear_customs(app, j->shipPlan[ship].tiles[j->shipPlan[ship].count - 1], ship, vc.wages + vc.owed + vc.provisions)) return;
    Ship *s = &p->ships[ship];
    int owed = ship_pay_wages(&p->inv, s, p->day);
    if (owed) app_log(app, "Paid the crew of the %s the %d d they were owed.", ship_name(s), owed);
    route_free(&j->trip);
    j->trip = j->shipPlan[ship];
    memset(&j->shipPlan[ship], 0, sizeof(Route));
    for (int i = 0; i < MAX_SHIPS; i++) { route_free(&j->shipPlan[i]); j->shipPlanOk[i] = false; }
    route_free(&j->plan);
    j->planOk = false;
    j->planTarget = -1;
    j->active = true;
    j->ship = ship;
    j->index = 0;
    j->progress = 0;
    j->daysSpent = 0;
    j->startDay = p->day;
    j->perDay = fleet_upkeep(p);
    j->paid = 0;
    j->wagesPaid = 0;
    app_close_market(app);
    int dest = j->trip.tiles[j->trip.count - 1];
    app_log(app, "The %s %s sails for %s, about %.0f days away.", TextToLower(VESSELS[s->type].name), ship_name(s),
            app->world.cities[app->world.city[dest]].name, ceilf(j->trip.days));
}

void app_start_journey(App *app)
{
    Journey *j = &app->journey;
    if (j->active || !j->planOk || j->plan.count < 2) return;
    int perDay = fleet_upkeep(&app->player);
    bool waste = world_is_wasteland(&app->world);
    RidePlan ride = { 0 };
    if (waste) {
        ride = ride_plan(&app->world, &app->player, &j->plan);
        j->plan.days = ride.days;
        if (app->player.inv.count[GOOD_IODINE] < ride.iodine) {
            app_log(app, "You need %d box%s of iodine pills to ride through the green.", ride.iodine, ride.iodine == 1 ? "" : "es");
            return;
        }
    }
    int cost = travel_provisions(j->plan.days, perDay);
    if (!waste && inv_purse(&app->player.inv) < cost) {
        app_log(app, "You can't afford %d d of provisions for that journey.", cost);
        return;
    }
    int tolls = travel_route_tolls(&app->world, &j->plan);
    if (!waste && inv_purse(&app->player.inv) < cost + tolls) {
        app_log(app, "You can't afford %d d of provisions and %d d of road tolls.", cost, tolls);
        return;
    }
    if (!clear_customs(app, j->plan.tiles[j->plan.count - 1], -1, waste ? 0 : cost + tolls)) return;
    if (waste && ride.iodine > 0) {
        inv_take_any(&app->player.inv, GOOD_IODINE, ride.iodine, NULL);
        app_log(app, "You take %d box%s of iodine pills for the green.", ride.iodine, ride.iodine == 1 ? "" : "es");
    }
    if (tolls > inv_purse(&app->player.inv)) {      /* only in the wasteland: nobody is stranded for want of a toll */
        inv_pay(&app->player.inv, inv_purse(&app->player.inv));
        app_log(app, "You can't cover the %d d in tolls. The crews take what you've got and wave you on.", tolls);
    } else if (tolls > 0) {
        inv_pay(&app->player.inv, tolls);
        app_log(app, "Paid %d d in road tolls for the way ahead.", tolls);
    }
    j->trip = j->plan;
    memset(&j->plan, 0, sizeof(j->plan));
    route_free(&j->hotPlan);
    j->hotOk = false;
    j->gasStart = app->player.fuel + app->player.inv.count[GOOD_GASOLINE] * RIDE_CAN;
    j->pushing = false;
    j->planOk = false;
    j->planTarget = -1;
    j->active = true;
    j->index = 0;
    j->progress = 0;
    j->daysSpent = 0;
    j->startDay = app->player.day;
    j->perDay = perDay;
    j->paid = 0;
    j->ship = -1;
    app_close_market(app);

    int dest = j->trip.tiles[j->trip.count - 1];
    int city = app->world.city[dest];
    const char *who = world_is_wasteland(&app->world) ? "You ride" : "The caravan sets";
    if (city >= 0) app_log(app, "%s out for %s, %s away.", who, app->world.cities[city].name, travel_days_text(j->trip.days));
    else app_log(app, "%s out into the %s, %s away.", who, TextToLower(world_terrain_name(&app->world, app->world.terrain[dest])), travel_days_text(j->trip.days));
}

void app_start_hot_journey(App *app)
{
    Journey *j = &app->journey;
    if (j->active || !j->hotOk || j->hotPlan.count < 2) return;
    /* Swap it in for the safe way; if the start is refused, plan afresh. */
    route_free(&j->plan);
    j->plan = j->hotPlan;
    memset(&j->hotPlan, 0, sizeof j->hotPlan);
    j->hotOk = false;
    j->planOk = true;
    app_start_journey(app);
    if (!j->active) j->planTarget = -1;
}

/* What you can see from here goes on the map. */
static void look_around(App *app)
{
    const World *w = &app->world;
    int which = -1;
    int n = w->siteCount ? scavenge_look(w, &app->player, app->player.tile, &which) : 0;
    if (n == 1) app_log(app, "You spot %s: %s.", w->sites[which].name, TextToLower(site_kind_name(w->sites[which].kind)));
    else if (n > 1) app_log(app, "You spot %d places worth a look, %s among them.", n, w->sites[which].name);
}

/* A day at the site you're on, one way or the other. */
static bool site_day(App *app, bool byHand)
{
    const World *w = &app->world;
    Player *p = &app->player;
    int i = scavenge_site_at(w, p->tile);
    if (app->journey.active || app->haulOpen || app->digOpen || i < 0 || scavenge_left(w, p, i, p->day) <= 0) return false;
    memset(&app->haul, 0, sizeof app->haul);
    if (byHand) {
        Inventory buried = { 0 };
        if (!scavenge_bury(w, p, i, &buried)) return false;
        dig_start(&app->dig, &buried, w->sites[i].seed ^ (uint32_t)p->day * 40503u, DIG_HOURS + (p->inv.count[GOOD_HAND_TOOLS] ? DIG_TOOL_HOURS : 0));
    } else if (!scavenge_search(w, p, i, &app->haul)) return false;
    int cost = fleet_upkeep(p), purse = inv_purse(&p->inv);
    inv_pay(&p->inv, cost < purse ? cost : purse);
    p->day++;
    app->haulSite = i;
    app_log(app, byHand ? "A day digging at %s." : "A day picking over %s.", w->sites[i].name);
    return true;
}

void app_search_site(App *app) { if (site_day(app, false)) app->haulOpen = true; }
void app_dig_site(App *app)    { if (site_day(app, true)) app->digOpen = true; }

void app_finish_dig(App *app)
{
    if (!app->digOpen) return;
    app->digOpen = false;
    app->haulOpen = true;
    if (!app->dig.found) app_close_haul(app);       /* nothing to load */
}

void app_close_haul(App *app)
{
    if (!app->haulOpen) return;
    app->haulOpen = false;
    memset(&app->haul, 0, sizeof app->haul);
    app->journey.planTarget = -1;
    app_save(app);
}

void app_buy_base(App *app)
{
    if (app->journey.active || !base_buy(&app->world, &app->player)) return;
    const BaseDef *b = &BASES[app->player.base.level];
    app_log(app, app->player.base.level == BASE_LOCKUP ? "The lockup in Austin is yours for %d d. It smells of cats." : "The garage in Austin is yours for %d d. Three bays, all paid for.", b->price);
    app_save(app);
}

void app_fill_tank(App *app)
{
    int city = app_player_city(app);
    if (app->journey.active || city < 0 || !world_is_wasteland(&app->world)) return;
    float gallons;
    int cost = ride_fill_cost(&app->world, &app->player, city, &gallons);
    if (!ride_fill(&app->world, &app->player, city)) return;
    app_log(app, "%.1f gallons at the pump in %s for %d d.", gallons, app->world.cities[city].name, cost);
    app_save(app);
}

/* Ships in the port where the caravan is get their crews paid (as far as
 * the purse goes). Ships elsewhere wait until you come by. */
static void settle_wages(App *app)
{
    Player *p = &app->player;
    for (int i = 0; i < p->shipCount; i++) {
        Ship *s = &p->ships[i];
        if (s->tile != p->tile) continue;
        int paid = ship_pay_wages(&p->inv, s, p->day);
        int owed = ship_wages_owed(s, p->day);
        if (paid) app_log(app, "Paid the crew of the %s %s %d d in wages.", TextToLower(VESSELS[s->type].name), ship_name(s), paid);
        if (owed) app_log(app, "The crew of the %s is still owed %d d.", ship_name(s), owed);
    }
}

void app_buy_ship(App *app, int city, int type)
{
    ShipBuy why = ship_can_buy(&app->world, &app->player, city, (VesselType)type);
    int i = ship_buy(&app->world, &app->player, city, (VesselType)type);
    if (i < 0) { app_log(app, "%s.", ship_buy_text(why)); return; }
    const Ship *s = &app->player.ships[i];
    app->journey.planTarget = -1;   /* plan voyages for her too */
    app_log(app, "You bought the %s %s for %d d. She lies in %s; her crew costs %d d a day.", TextToLower(VESSELS[type].name), ship_name(s),
            VESSELS[type].price, app->world.cities[city].name, VESSELS[type].wage);
    app_save(app);
}

void app_sell_ship(App *app, int index)
{
    if (index < 0 || index >= app->player.shipCount) return;
    char name[64];
    snprintf(name, sizeof name, "%s %s", TextToLower(VESSELS[app->player.ships[index].type].name), ship_name(&app->player.ships[index]));
    int got = ship_sell(&app->player, index);
    if (got < 0) { app_log(app, "The yard won't take the %s until her crew is paid and her hold is empty.", name); return; }
    app->journey.planTarget = -1;
    app_log(app, "You sold the %s to the yard for %d d.", name, got);
    app_save(app);
}

void app_rest_day(App *app)
{
    if (app->journey.active) return;
    int cost = fleet_upkeep(&app->player);
    if (inv_purse(&app->player.inv) < cost) {
        if (!world_is_wasteland(&app->world)) {
            app_log(app, "You can't afford a day's provisions.");
            return;
        }
        cost = inv_purse(&app->player.inv);     /* a hungry day, but the wasteland never strands you */
    }
    inv_pay(&app->player.inv, cost);
    app->player.day++;
    int city = app_player_city(app);
    if (city >= 0 && city_days_to_market(&app->world, city, app->player.day) == 0)
        app_log(app, "You rest a day (%d d). It's market day in %s!", cost, app->world.cities[city].name);
    else
        app_log(app, "You rest a day (%d d). It is now %s, day %d.", cost, weekday_name(world_weekday(app->player.day)), app->player.day);
    settle_wages(app);
    app_save(app);
}

Vector3 app_caravan_position(const App *app)
{
    const Journey *j = &app->journey;
    const World *w = &app->world;
    if (j->active && j->index < j->trip.count - 1) {
        Vector3 a = w->tiles[j->trip.tiles[j->index]].center;
        Vector3 b = w->tiles[j->trip.tiles[j->index + 1]].center;
        float lift = Lerp(globe_tile_lift(w, j->trip.tiles[j->index]), globe_tile_lift(w, j->trip.tiles[j->index + 1]), j->progress);
        return Vector3Scale(Vector3Normalize(Vector3Lerp(a, b, j->progress)), w->radius * lift);
    }
    return app->player.tile >= 0 ? Vector3Scale(w->tiles[app->player.tile].center, globe_tile_lift(w, app->player.tile)) : (Vector3){ 0, 0, 1 };
}

static void update_journey(App *app, float dt)
{
    Journey *j = &app->journey;
    if (!j->active) return;
    World *w = &app->world;

    float cost = trip_step_days(app, j->trip.tiles[j->index + 1]);
    /* Same real time per day travelled, whatever the tile size. Voyages are
     * few and short in days, so they play slower to be watched. A long frame
     * (loading, a dragged window) never skips half a journey. */
    dt = fminf(dt, 0.1f);
    bool sailing = j->ship >= 0;
    float secondsPerTile = sailing ? cost * 0.6f : 0.10f * w->travelScale + cost * 0.035f;
    /* Regional maps have small tiles: at least a steady walk per tile, so the
     * trader and pack animals are seen to travel rather than blink there. */
    if (w->regional && !sailing && secondsPerTile < 0.2f) secondsPerTile = 0.2f;
    bool waste = world_is_wasteland(w);
    j->pushing = waste && trip_pushing(app, j->trip.tiles[j->index + 1]);
    if (waste) secondsPerTile = world_tile_km(w) * (j->pushing ? 0.095f : 0.042f);     /* the same pace over the ground on any hexes */
    j->progress += dt / secondsPerTile;
    while (j->progress >= 1.0f && j->active) {
        j->progress -= 1.0f;
        j->index++;
        app->player.tile = j->trip.tiles[j->index];
        if (waste && (j->index % 4 == 0 || j->index >= j->trip.count - 1)) look_around(app);
        j->daysSpent += cost;
        if (waste) {    /* burn the gas for that hex */
            RideState r = ride_state(&app->player);
            int cans = r.cans;
            bool dry = r.bike && r.fuel > 0;
            ride_step(w, &r, app->player.tile);
            app->player.fuel = r.fuel;
            int which = 0, slot = r.pushing ? -1 : fleet_wear(&app->player, world_tile_km(w), ride_road(w->terrain[app->player.tile]), &which);
            if (slot >= 0) {
                const Vehicle *v = &app->player.vehicles[which];
                app_log(app, v->cond[slot] <= 0 ? "%s: %s gave out. You limp on, slowly." : "%s: %s nearly worn through. See to it soon.", MODELS[v->model].name, TextToLower(PARTS[slot].name));
            }
            inv_take_any(&app->player.inv, GOOD_GASOLINE, cans - r.cans, NULL);
            if (r.pushing && dry) app_log(app, fleet_truck(&app->player) ? "Out of gas. It's a long walk with a can." : "The tank's dry. You get off and push.");
        }
        app->player.day = j->startDay + (int)roundf(j->daysSpent);
        /* Pay provisions as the days pass. */
        int owed = travel_provisions(j->daysSpent, j->perDay) - j->paid;
        if (owed > 0 && !inv_pay(&app->player.inv, owed)) inv_pay(&app->player.inv, inv_purse(&app->player.inv));   /* all you have */
        j->paid += owed;
        Ship *ship = j->ship >= 0 && j->ship < app->player.shipCount ? &app->player.ships[j->ship] : NULL;
        if (ship) {   /* she carries you; her crew is paid day by day */
            ship->tile = app->player.tile;
            j->wagesPaid += ship_pay_wages(&app->player.inv, ship, app->player.day);
        }
        if (j->index >= j->trip.count - 1) {
            j->active = false;
            j->pushing = false;
            j->progress = 0;
            int city = w->city[app->player.tile];
            if (ship && city >= 0)
                app_log(app, "The %s made port in %s on day %d after %.0f days: wages %d d, provisions %d d.", ship_name(ship),
                        w->cities[city].name, app->player.day, ceilf(j->daysSpent), j->wagesPaid, j->paid);
            else if (city >= 0 && waste)
                app_log(app, "You make %s on day %d: %.1f gallons, %d d for food and a bed.", w->cities[city].name, app->player.day,
                        j->gasStart - app->player.fuel - app->player.inv.count[GOOD_GASOLINE] * RIDE_CAN, j->paid);
            else if (city >= 0) app_log(app, "Arrived in %s on day %d after %.0f days; provisions cost %d d.", w->cities[city].name, app->player.day, j->daysSpent, j->paid);
            if (city >= 0) app->townOpen = true;   /* arriving, you see the town first */
            else if (scavenge_site_at(w, app->player.tile) >= 0)
                app_log(app, "You pull up at %s on day %d.", w->sites[scavenge_site_at(w, app->player.tile)].name, app->player.day);
            else app_log(app, "%s in the %s on day %d.", world_is_wasteland(w) ? "You pull up" : "The caravan halts",
                         TextToLower(world_terrain_name(w, w->terrain[app->player.tile])), app->player.day);
            route_free(&j->trip);
            globe_select_tile(&app->globe, &app->world, app->player.tile);
            j->planTarget = -1;
            settle_wages(app);
            app_save(app);
        } else {
            cost = trip_step_days(app, j->trip.tiles[j->index + 1]);
        }
    }
    globe_follow(&app->globe, app_caravan_position(app), dt);
}

/* ------------------------------------------------------------ the player on the map */

/* Your trader and pack animals, built for the loaded world (your looks
 * follow its first town's style) and the animals in your inventory. */
static struct {
    bool built;
    const Npc *style;
    uint32_t seed;
    Figure3D you;
    Animal3D pack[MAX_CONVOY];
    int packCount;
    AnimalKind kinds[MAX_CONVOY];
} g_trav;

static void traveller_sync(const App *app)
{
    const World *w = &app->world;
    const Npc *style = w->npcCount > 0 ? &w->npcs[0] : NULL;
    if (g_trav.built && (g_trav.style != style || g_trav.seed != w->seed)) {
        figure3d_free(&g_trav.you);
        for (int i = 0; i < g_trav.packCount; i++) figure3d_free_animal(&g_trav.pack[i]);
        g_trav.built = false;
        g_trav.packCount = 0;
    }
    if (!g_trav.built) {
        Npc you = { .profession = PROF_MERCHANT, .seed = w->seed ^ 0x5EEDCAFEu, .look = style ? style->look : 0, .moodDay = -1, .city = -1,
                    .book = style ? style->book : 0 };   /* no home town: that's how the wasteland's wardrobe knows you */
        g_trav.you = figure3d_build_npc(&you);
        g_trav.style = style;
        g_trav.seed = w->seed;
        g_trav.built = true;
    }
    /* One animal per packhorse or camel you own, up to three: horses first. */
    AnimalKind want[MAX_CONVOY];
    int n = 0;
    int lead = fleet_lead(&app->player);
    for (int k = -1; k < app->player.vehicleCount && n < MAX_CONVOY; k++) {      /* yours first, then the drivers' */
        int v = k < 0 ? lead : k;
        if (v < 0 || (k >= 0 && k == lead) || app->player.vehicles[v].parked) continue;
        want[n++] = (AnimalKind)(VEHICLE_BIKE + app->player.vehicles[v].model);
    }
    for (int i = 0; i < app->player.inv.count[GOOD_PACKHORSE] && n < 3; i++) want[n++] = ANIMAL_HORSE;
    for (int i = 0; i < app->player.inv.count[GOOD_CAMEL] && n < 3; i++) want[n++] = ANIMAL_CAMEL;
    bool same = n == g_trav.packCount;
    for (int i = 0; same && i < n; i++) same = want[i] == g_trav.kinds[i];
    if (same) return;
    for (int i = 0; i < g_trav.packCount; i++) figure3d_free_animal(&g_trav.pack[i]);
    for (int i = 0; i < n; i++) {
        g_trav.kinds[i] = want[i];
        g_trav.pack[i] = figure3d_build_animal(want[i], w->seed + 7919u * (uint32_t)i);
    }
    g_trav.packCount = n;
}

static void traveller_draw(App *app)
{
    traveller_sync(app);
    const Journey *j = &app->journey;
    const World *w = &app->world;
    Vector3 heading = { 0 };
    if (j->active && j->index < j->trip.count - 1)
        heading = Vector3Subtract(w->tiles[j->trip.tiles[j->index + 1]].center, w->tiles[j->trip.tiles[j->index]].center);
    globe_draw_traveller(&app->globe, w, &g_trav.you, g_trav.pack, g_trav.packCount, app_caravan_position(app), heading,
                         j->active, j->pushing, (float)GetTime(), app->uiScale);
}

/* ------------------------------------------------------------ maps */

MapDef MAPS[] = {
    { "Earth, Anno 1300", "The trading game.", 5, WORLD_FULL },
    { "Hex stress test: level 10", "10,485,762 tiles, ~7.8 km each. Streamed.", 10, WORLD_IMPLICIT },
    { "Hex stress test: level 11", "41,943,042 tiles, ~3.9 km each. Streamed.", 11, WORLD_IMPLICIT },
    { "Hex stress test: level 12", "167,772,162 tiles, ~1.9 km each. Streamed.", 12, WORLD_IMPLICIT },
    { "Holy Roman Empire: level 10", "Central Europe, Anno 1300, on ~7 km hexes. Flanders to Silesia, the Po to the Baltic.",
      10, WORLD_IMPLICIT, &REGION_HRE },
    { "Holy Roman Empire: level 11", "The same region on ~3.4 km hexes: 4x the detail, valleys and coasts in finer steps.",
      11, WORLD_IMPLICIT, &REGION_HRE },
    { "The Hanse, Anno 1400", "The trading game in the Baltic and North Sea, on ~14 km hexes. Lübeck, Hamburg, Danzig, Riga and the Kontore from London to Novgorod.",
      9, WORLD_IMPLICIT, &REGION_HANSE, &WORLD_HANSE_1400 },
    { "Japan: level 9", "The islands of Japan on their own, floating in the dark: ~14 km hexes, and five hexes of sea around the coasts.",
      9, WORLD_IMPLICIT, &REGION_JAPAN },
    { "Japan: level 10", "The same islands on ~7 km hexes, from the 1-arcminute elevation data (tier 2) where it's installed.",
      10, WORLD_IMPLICIT, &REGION_JAPAN },
    { "Japan: level 11", "Japan on ~3.5 km hexes: valleys, basins and the Inland Sea's islands one by one.",
      11, WORLD_IMPLICIT, &REGION_JAPAN },
    { "Texas: level 9", "Texas on its own, floating in the dark, cut at its border: ~14 km hexes, the Gulf coast's sea and its 100 largest cities.",
      9, WORLD_IMPLICIT, &REGION_TEXAS },
    { "Texas: level 10", "Texas on ~7 km hexes, from the 1-arcminute elevation data, with its 100 largest cities.",
      10, WORLD_IMPLICIT, &REGION_TEXAS },
    { "Apocalypse Trader Tycoon", "Texas and the states next door about 25 years after the bombs, on ~1.7 km hexes: craters, hot zones, ruins and the roads that are left. Trade scrap and parts from town to town by dirt bike.",
      12, WORLD_IMPLICIT, &REGION_WASTELAND, &WORLD_WASTELAND },
};

static const float TEXT_SCALES[3] = { 1.0f, 1.18f, 1.3f };

/* The world a first start opens on: the Hanse (the first regional world),
 * else Earth. */
static int default_world_map(void)
{
    for (int i = 0; i < MAP_COUNT; i++) if (MAPS[i].world) return i;
    return 0;
}

static void settings_load(Settings *s)
{
    *s = (Settings){ .earthLevel = 5, .textSize = 1, .showFps = false, .fullscreen = false, .intro = true, .traders3d = true, .sound = true,
                     .world = default_world_map() };
    FILE *f = fopen(settings_path(), "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        int v;
        if (sscanf(line, "earth_level=%d", &v) == 1 && v >= 5 && v <= 8) s->earthLevel = v;
        else if (sscanf(line, "text_size=%d", &v) == 1 && v >= 0 && v <= 2) s->textSize = v;
        else if (sscanf(line, "show_fps=%d", &v) == 1) s->showFps = v != 0;
        else if (sscanf(line, "fullscreen=%d", &v) == 1) s->fullscreen = v != 0;
        else if (sscanf(line, "intro=%d", &v) == 1) s->intro = v != 0;
        else if (sscanf(line, "traders_3d=%d", &v) == 1) s->traders3d = v != 0;
        else if (sscanf(line, "world=%d", &v) == 1 && app_map_playable(v)) s->world = v;
        else if (sscanf(line, "sound=%d", &v) == 1) s->sound = v != 0;
        else if (sscanf(line, "palette=%d", &v) == 1 && v >= 0 && v < PALETTE_COUNT) s->palette = v;
    }
    fclose(f);
}

static void settings_save(const Settings *s)
{
    save_make_dirs(settings_path());
    FILE *f = fopen(settings_path(), "w");
    if (!f) return;
    fprintf(f, "earth_level=%d\ntext_size=%d\nshow_fps=%d\nfullscreen=%d\nintro=%d\ntraders_3d=%d\nworld=%d\npalette=%d\nsound=%d\n", s->earthLevel, s->textSize, s->showFps,
            s->fullscreen, s->intro, s->traders3d, s->world, s->palette, s->sound);
    fclose(f);
}

static void update_map_blurbs(App *app)
{
    static char blurb[128];
    int lv = app->settings.earthLevel;
    static const char *COUNTS[] = { "10,242", "40,962", "163,842", "655,362" };
    snprintf(blurb, sizeof blurb, "The trading game. Level %d, %s tiles.", lv, COUNTS[lv - 5]);
    MAPS[0].level = lv;
    MAPS[0].blurb = blurb;
}

void app_apply_settings(App *app)
{
    ui_textScale = TEXT_SCALES[app->settings.textSize];
    update_map_blurbs(app);
    if (app->settings.fullscreen != IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE)) ToggleBorderlessWindowed();
}

void app_open_options(App *app)
{
    app->screen = SCREEN_OPTIONS;
}

void app_set_trading_level(App *app, int level)
{
    app->settings.earthLevel = level;
    if (!app->noSave) settings_save(&app->settings);
    app_apply_settings(app);
    app->mapSelected = 0;
    if (app->mapLoaded != 0 || app->loadedLevel != MAPS[0].level) app_load_map(app, 0);
    app_refresh_save_summary(app);
}

void app_close_options(App *app)
{
    if (!app->noSave) settings_save(&app->settings);
    app_apply_settings(app);
    app->screen = SCREEN_TITLE;
    /* Changing the trading map's detail rebuilds it now, so Continue works. */
    if (app->mapLoaded == 0 && app->loadedLevel != MAPS[0].level) app_load_map(app, 0);
    app_refresh_save_summary(app);
}
const int MAP_COUNT = (int)(sizeof(MAPS) / sizeof(MAPS[0]));

static bool g_fontsReady;

static void draw_loading(App *app, const char *text)
{
    if (!g_fontsReady) return;
    BeginDrawing();
    ClearBackground(THEME_SPACE);
    float s = fmaxf(0.72f, fminf(GetScreenHeight() / UI_REF_HEIGHT, GetScreenWidth() / 1440.0f));
    Vector2 sz = MeasureTextEx(app->fontBold, text, 30 * s, 1);
    DrawTextEx(app->fontBold, text, (Vector2){ (GetScreenWidth() - sz.x) / 2, GetScreenHeight() / 2 - sz.y }, 30 * s, 1, NORD6);
    const char *sub = "This can take a few seconds for very large maps.";
    Vector2 s2 = MeasureTextEx(app->fontRegular, sub, 20 * s, 0);
    DrawTextEx(app->fontRegular, sub, (Vector2){ (GetScreenWidth() - s2.x) / 2, GetScreenHeight() / 2 + 12 * s }, 20 * s, 0, NORD4);
    EndDrawing();
}

void app_load_map(App *app, int index)
{
    const MapDef *m = &MAPS[index];
    char msg[128];
    snprintf(msg, sizeof msg, "Building %s hexagons...", TextFormat("%lld", 10LL * (1LL << (2 * m->level)) + 2));
    draw_loading(app, msg);
    if (g_fontsReady) {
        journey_free(&app->journey);
        memset(&app->journey, 0, sizeof(app->journey));
        app->journey.planTarget = -1;
        app->journey.ship = -1;
        globe_unload(&app->globe);
        world_free(&app->world);
    }
    double t0 = GetTime();
    if (m->world) world_build_regional(&app->world, m->world, 1.0f, 1300u);
    else if (m->detail == WORLD_IMPLICIT) {
        world_build_implicit(&app->world, m->level, 1.0f, 1300u);
        const MapRegion *r = m->region;
        if (r && r->keep) {
            /* A margin around the box, so the sea ring isn't cut at its edges. */
            float pad = r->seaRing * world_tile_spacing(&app->world) / app->world.radius * RAD2DEG + 0.5f;
            float box[4] = { r->lat0 - pad, r->lat1 + pad, r->lon0 - pad, r->lon1 + pad };
            world_add_island_tiles(&app->world, box, r->keep, r->seaRing, !r->cutLand);
        }
    }
    else world_build_earth_ex(&app->world, m->level, 1.0f, 1300u, m->detail);
    app->world.name = m->name;
    goods_use_world(&app->world);
    double t1 = GetTime();
    float yaw = app->globe.yaw, pitch = app->globe.pitch;
    globe_init(&app->globe, &app->world);
    if (g_fontsReady) { app->globe.yaw = yaw; app->globe.pitch = pitch; }
    double t2 = GetTime();
    app->buildSeconds = (float)(t1 - t0);
    app->meshSeconds = (float)(t2 - t1);
    app->mapLoaded = index;
    app->loadedLevel = m->level;
    TraceLog(LOG_INFO, "MAP: %s: %d tiles, world %.2f s, mesh %.2f s (%d chunks)", m->name, app->world.tileCount,
             t1 - t0, t2 - t1, app->globe.chunkCount);
}

void app_explore(App *app)
{
    if (app->mapLoaded != app->mapSelected) app_load_map(app, app->mapSelected);
    memset(&app->log, 0, sizeof(app->log));
    app->viewOnly = true;
    app->screen = SCREEN_GAME;
    app->player.tile = -1;
    app->globe.selectedTile = -1;
    app->sidePanelOpen = true;
    app->globe.targetDistance = app->world.radius * 2.2f;
    globe_set_region(&app->globe, &app->world, MAPS[app->mapLoaded].region);
    app_log(app, "%s: %lld tiles. Ready in %.1f s; detail streams in as you look around.", MAPS[app->mapLoaded].name,
            (long long)app->world.cellCount, app->buildSeconds + app->meshSeconds);
    if (app->world.island)
        app_log(app, "%d hexes of land and the sea around it; nothing else.", app->world.tileCount);
    else if (app->globe.region)
        app_log(app, "The camera stays over the dashed box (%.0f-%.0f N, %.0f-%.0f E). Major cities are gold.",
                app->globe.region->lat0, app->globe.region->lat1, app->globe.region->lon0, app->globe.region->lon1);
    app_log(app, "Scroll in close: tiles here are about %.1f km across.", world_tile_spacing(&app->world) * 6371.0f);
}

/* ------------------------------------------------------------ screens */

static void reset_session(App *app)
{
    World *w = &app->world;
    /* Fresh traders: stock and reputation reset. */
    for (int i = 0; i < w->npcCount; i++) {
        w->npcs[i].reputation = 0;
        w->npcs[i].stockDay = -1;
        memset(&w->npcs[i].stock, 0, sizeof(w->npcs[i].stock));
    }
    journey_free(&app->journey);
    memset(&app->journey, 0, sizeof(app->journey));
    app->journey.planTarget = -1;
    app->journey.ship = -1;
    memset(&app->market, 0, sizeof(app->market));
    memset(&app->log, 0, sizeof(app->log));
}

/* News of the year: a season opening or closing somewhere is told in the
 * log on the day it happens. */
static void announce_seasons(App *app)
{
    const World *w = &app->world;
    if (!w->def) return;
    bool monthly = false;
    for (int d = app->seasonDay + 1; d <= app->player.day; d++) {
        int doy = world_day_of_year(w, d);
        if (w->linkCount && doy == SHIPPING_ICE_FROM)
            app_log(app, "News: it's Martinmas, and the League's cogs lay up for the winter. None sail again until St Peter's Chair (22 Feb).");
        else if (w->linkCount && doy == SHIPPING_ICE_TO + 1)
            app_log(app, "News: St Peter's Chair is past, and the League's cogs put to sea again.");
        if (d % 30 == 0) monthly = true;
        for (int i = 0; i < w->def->seasonCount; i++) {
            const SeasonDef *s = &w->def->seasons[i];
            char date[16];
            if (doy == s->from) {
                world_doy_text(s->to, date, sizeof date);
                app_log(app, "News from %s: the season for %s has begun (%s). Cheap there until %s.", s->city, s->what, s->about, date);
            } else if (doy == s->to % 365 + 1) {
                app_log(app, "News from %s: the season for %s is over, and prices are up again.", s->city, s->what);
            }
        }
    }
    char news[200];
    if (monthly && shipping_news(w, &app->tradeNews, news, sizeof news)) app_log(app, "%s", news);
    app->seasonDay = app->player.day;
}

/* At the turn of the year (and when play begins): news of the works
 * having a fine or a poor year. */
static void announce_years(App *app)
{
    World *w = &app->world;
    int year = world_year(w, app->player.day);
    if (!year || year == app->harvestYear || !w->def) return;
    if (w->workYearOf != year) works_roll_year(w, year);
    app->harvestYear = year;
    char news[200];
    for (int i = 0; i < w->def->workCount; i++) {
        works_year_news(w, i, news, sizeof news);
        if (news[0]) app_log(app, "%s", news);
    }
}

/* Prices rising in a realm's coin: news every 5 points of its index. */
static void announce_prices(App *app)
{
    const World *w = &app->world;
    for (int r = 0; r < w->realmCount && r < 16; r++) {
        int step = mint_index(w, r) / 5;
        if (step <= app->priceNews[r]) continue;
        app->priceNews[r] = step;
        int coin = coin_of_realm(w, r);
        if (coin < 0 || !w->def) continue;
        app_log(app, "News: prices counted in %s are up %d%% since %d, with new silver at the mints.",
                GOODS[coin].name, mint_index(w, r) - 100, w->def->startYear);   /* proper names keep their capitals */
    }
}

static int8_t realm_road_state(const World *w, int r)
{
    float c = travel_realm_road_cond(w, r);
    return c < 0 ? -1 : (int8_t)travel_road_state(c);
}

/* News when a realm's roads get worse, or are mended. */
static void announce_roads(App *app)
{
    const World *w = &app->world;
    for (int r = 0; r < w->realmCount && r < 16; r++) {
        int8_t st = realm_road_state(w, r);
        if (st == app->roadNews[r] || st < 0) continue;
        bool worse = st > app->roadNews[r];
        app->roadNews[r] = st;
        const char *from = w->realms[r].capital >= 0 ? w->cities[w->realms[r].capital].name : w->realms[r].name;
        if (worse) app_log(app, "News from %s: the roads hereabouts are %s now, and slower to travel.", from, travel_road_state_name(st));
        else app_log(app, "News from %s: the roads hereabouts are mended, and %s again.", from, travel_road_state_name(st));
    }
}

/* Enter the game view at the caravan's position. */
/* New entries in the collection book make the news, the finest with a chime. */
static void announce_collection(App *app)
{
    int best;
    int fresh = collection_note(&app->world, &app->player, app->player.day, app_player_city(app), &best);
    if (!fresh || best < 0) return;
    int g = best % GOOD_COUNT, t = best / GOOD_COUNT;
    char name[48];
    good_in_text(g, name, sizeof name);
    if (good_has_tiers(g) && t > 0) app_log(app, "New in your collection: %s %s%s.", tier_name(t), name, fresh > 1 ? TextFormat(", and %d more", fresh - 1) : "");
    else app_log(app, "New in your collection: %s%s.", name, fresh > 1 ? TextFormat(", and %d more", fresh - 1) : "");
    if (t >= TIER_RARE) sfx_play(SFX_CHIME, 0.4f, 0.9f + 0.1f * t);
}

static void begin_play(App *app)
{
    World *w = &app->world;
    if (app->settings.world != app->mapLoaded) {   /* open on this world next time */
        app->settings.world = app->mapLoaded;
        if (!app->noSave) settings_save(&app->settings);
    }
    app->seasonDay = app->player.day;
    app->tradeNews = -1;
    people_warm(w, app->player.day);   /* not saved: settle their moods at today's prices */
    for (int r = 0; r < 16; r++) app->priceNews[r] = r < w->realmCount ? mint_index(w, r) / 5 : 0;
    for (int r = 0; r < 16; r++) app->roadNews[r] = r < w->realmCount ? realm_road_state(w, r) : -1;
    if (world_is_wasteland(w)) for (int i = 0; i < w->npcCount; i++) w->npcs[i].stock.count[GOOD_DIRT_BIKE] = 0;   /* old saves' traders sold them */
    fleet_fit(w, &app->player);
    app->packOpen = app->homeOpen = app->fleetOpen = false;
    look_around(app);
    app->realmsOpen = false;
    app->collectionOpen = false;
    app->haulOpen = app->digOpen = false;
    app->townOpen = app_player_city(app) >= 0 && !getenv("HEXMARKET_SCREENSHOT");   /* start in town, on its screen */
    app->queueCity = 0;   /* a fresh day's queue at the next market */
    /* What you set out with is in the book from the start, without news. */
    collection_note(w, &app->player, app->player.day, app_player_city(app), NULL);
    app->harvestYear = 0;   /* this year's news when play begins */
    globe_select_tile(&app->globe, &app->world, app->player.tile); /* so "Enter market" is right there */
    app->sidePanelOpen = true;
    app->logOpen = true;
    app->screen = SCREEN_GAME;
    globe_set_region(&app->globe, w, MAPS[app->mapLoaded].region);   /* regional worlds: low, tilted camera */
    globe_look_at(&app->globe, w->lat[app->player.tile], w->lon[app->player.tile]);
    if (!app->globe.region) app->globe.targetDistance = w->radius * 2.4f;
    else if (world_is_wasteland(w)) app->globe.targetDistance = w->radius * 1.08f;   /* close over your town; scroll out for the state */
}

bool app_map_playable(int index)
{
    return index >= 0 && index < MAP_COUNT && (MAPS[index].detail == WORLD_FULL || MAPS[index].world);
}

/* Earth keeps a save per level; a regional world has one save of its own. */
static const char *save_path_for_map(int index)
{
    return MAPS[index].world ? save_path_for_world(MAPS[index].world->key) : save_path_for_level(MAPS[index].level);
}

/* Load the selected world for play (Earth if a test map is selected). */
static void ensure_world(App *app)
{
    int i = app_map_playable(app->mapSelected) ? app->mapSelected : 0;
    if (app->mapLoaded != i || app->loadedLevel != MAPS[i].level) app_load_map(app, i);
    app->viewOnly = false;
    app->mapSelected = i;
}

void app_new_game(App *app)
{
    ensure_world(app);
    World *w = &app->world;
    reset_session(app);
    const char *start = w->def && w->def->start ? w->def->start : "Constantinople";

    /* Start with a packhorse, some coin and a little wool to sell. */
    app->player = (Player){ .day = 1, .tile = -1, .fuel = RIDE_TANK };
    if (w->def && w->def->outfit[0].count) {
        for (int i = 0; i < 4; i++) app->player.inv.count[w->def->outfit[i].good] += w->def->outfit[i].count;
    } else {
        app->player.inv.count[GOOD_PACKHORSE] = 1;
        app->player.inv.count[GOOD_RAW_WOOL] = 3;
    }
    if (world_is_wasteland(w)) fleet_add(&app->player, vehicle_used(VEH_XR400, w->seed, 0.7f));    /* a Honda with a past */
    if (world_is_wasteland(w) && app->startCity > 0 && app->startCity < w->cityCount) start = w->cities[app->startCity].name;
    int startCity = -1;
    for (int c = 0; c < w->cityCount; c++)
        if (TextIsEqual(w->cities[c].name, start)) { app->player.tile = w->cities[c].tile; startCity = c; }
    /* 600 d in the home town's coin (Earth: ducats, groats, pennies). */
    if (startCity >= 0 && coin_of_realm(w, w->cities[startCity].realm) >= 0) inv_receive(&app->player.inv, 600, coin_local(w, startCity));
    else if (world_has_good(w, GOOD_DUCAT)) inv_set_purse(&app->player.inv, 600);
    else {      /* a mix of what passes for money */
        inv_receive(&app->player.inv, 480, GOOD_SILVER_DOLLAR);
        inv_receive(&app->player.inv, 120, GOOD_BATTERY);
    }
    if (app->player.tile < 0) app->player.tile = w->cities[0].tile;

    begin_play(app);
    app_log(app, "Welcome to %s. %d towns, %d %s, %d traders.", MAPS[app->mapLoaded].name, w->cityCount, w->realmCount, world_is_wasteland(w) ? "factions" : "realms", w->npcCount);
    app_log(app, world_is_wasteland(w) ? "You roll into %s on a dirt bike. Buy low, ride, sell high." : "Your caravan rests in %s. Buy low, travel, sell high.", w->cities[w->city[app->player.tile]].name);
    app_save(app);
}

void app_continue_game(App *app)
{
    ensure_world(app);
    reset_session(app);
    if (!save_read(save_path_for_map(app->mapLoaded), &app->world, &app->player)) {
        app_new_game(app);
        app_log(app, "The saved game could not be read, so a new one was started.");
        return;
    }
    begin_play(app);
    int city = app_player_city(app);
    app_log(app, "Welcome back. Day %d, %s.", app->player.day,
            city >= 0 ? app->world.cities[city].name : "on the road");
}

void app_save(App *app)
{
    app_market_commit(app);   /* trades from a hold go back to the ship first */
    if (app->haulOpen || app->digOpen) scavenge_take_all(&app->player.inv, &app->haul);     /* quitting over a pile of finds: take what fits */
    if (app->screen != SCREEN_GAME || app->noSave || app->viewOnly) return;
    if (!save_write(save_path_for_map(app->mapLoaded), &app->world, &app->player))
        app_log(app, "Could not save the game to %s.", save_path_for_map(app->mapLoaded));
}

bool app_save_summary(const App *app, int index, char *out, int len)
{
    SaveInfo info;
    if (!app_map_playable(index) || !save_info(save_path_for_map(index), &info)) return false;
    if (info.world != (MAPS[index].world ? MAPS[index].world->id : WORLD_ID_EARTH)) return false;
    const char *place = info.place[0] ? info.place : "the wilds";
    /* Saves before version 4 don't name the town: look it up if that world is loaded. */
    const World *w = &app->world;
    if (info.version < 4 && app->mapLoaded == index && app->loadedLevel == MAPS[index].level && info.tile >= 0 &&
        info.tile < w->tileCount && w->city[info.tile] >= 0)
        place = w->cities[w->city[info.tile]].name;
    snprintf(out, (size_t)len, "Day %d in %s, with %d d in your purse", info.day, place, info.purse);
    return true;
}

void app_refresh_save_summary(App *app)
{
    app->hasSave = app_save_summary(app, app->mapSelected, app->saveSummary, sizeof app->saveSummary);
}

void app_to_title(App *app)
{
    app_save(app);
    app_close_market(app);
    app->screen = SCREEN_TITLE;
    globe_set_region(&app->globe, &app->world, NULL);
    app->globe.targetDistance = app->world.radius * 4.0f;
    app_refresh_save_summary(app);
}

static void on_selection(App *app)
{
    const World *w = &app->world;
    int t = app->globe.selectedTile;
    if (t < 0) return;
    app->sidePanelOpen = true;
    int ci = w->city[t];
    if (ci >= 0) {
        const City *c = &w->cities[ci];
        app_log(app, "Inspecting %s, %s%s.", c->name, c->capital ? "capital of the " : "", w->realms[c->realm].name);
    }
}

int main(void)
{
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI | FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT);
    InitWindow((int)UI_REF_WIDTH, (int)UI_REF_HEIGHT, "Hexmarket");
    SetWindowMinSize(1024, 600);
    SetTargetFPS(60);
    SetExitKey(KEY_NULL); /* Esc closes dialogs; quit with the window's close button */

    static App app; /* large; keep it off the stack */
    /* Terrain data: the shipped 0.125 degree file, plus the optional HD tiles. */
    char tier1[1100];
    snprintf(tier1, sizeof tier1, "%sassets/earth/earth_0125.bin", GetApplicationDirectory());
    if (!FileExists(tier1)) snprintf(tier1, sizeof tier1, "%s/earth/earth_0125.bin", ASSETS_DIR);
    earth_init(tier1, earth_hd_dir());
    char hydro[1100];
    snprintf(hydro, sizeof hydro, "%sassets/earth/hydro.bin", GetApplicationDirectory());
    if (!FileExists(hydro)) snprintf(hydro, sizeof hydro, "%s/earth/hydro.bin", ASSETS_DIR);
    TraceLog(LOG_INFO, "HYDRO: %s (%d rivers)", hydro_load(hydro) ? "loaded" : "missing", hydro_river_count());
    TraceLog(LOG_INFO, "EARTH: tier 1 %s, HD tiles %s (%s)", earth_has_tier1() ? "loaded" : "missing (built-in 0.5 deg)",
             earth_has_hd() ? "found" : "not installed", earth_hd_dir());
    settings_load(&app.settings);
    theme_set(app.settings.palette);
    sfx_init();
    sfx_set_enabled(app.settings.sound && !getenv("HEXMARKET_SCREENSHOT"));
    if (getenv("HEXMARKET_PALETTE")) theme_set(app.settings.palette = atoi(getenv("HEXMARKET_PALETTE")) % PALETTE_COUNT);   /* testing */
    if (getenv("HEXMARKET_PIXEL")) app.settings.traders3d = false;   /* testing: the pixel portraits */
    if (getenv("HEXMARKET_LEVEL")) app.settings.earthLevel = atoi(getenv("HEXMARKET_LEVEL"));   /* testing */
    update_map_blurbs(&app);
    /* The title's Continue and New game start in the last world played;
     * screenshot runs always in the default, so they repeat. */
    bool testRun = getenv("HEXMARKET_SCREENSHOT") || getenv("HEXMARKET_RECORD");
    app.mapSelected = testRun ? default_world_map() : app.settings.world;
    if (getenv("HEXMARKET_WORLD") && app_map_playable(atoi(getenv("HEXMARKET_WORLD")))) app.mapSelected = atoi(getenv("HEXMARKET_WORLD"));
    app_load_map(&app, app.mapSelected);
    ui_init(&app);
    g_fontsReady = true;
    app_apply_settings(&app);

    app.journey.planTarget = -1;
    app.journey.ship = -1;
    app.cargoShip = -1;
    app.noSave = getenv("HEXMARKET_SCREENSHOT") && !getenv("HEXMARKET_SAVE");
    bool shotRun = getenv("HEXMARKET_SCREENSHOT") != NULL || getenv("HEXMARKET_RECORD") != NULL;
    app_to_title(&app);
    app.globe.distance = app.globe.targetDistance;
    app.globe.selectedTile = -1;
    /* Screenshot/debug hooks below start straight in the game. */
    /* HEXMARKET_WORLD=<map index> picks the world those hooks start in. */
    if (getenv("HEXMARKET_WORLD") && app_map_playable(atoi(getenv("HEXMARKET_WORLD")))) app.mapSelected = atoi(getenv("HEXMARKET_WORLD"));
    app_refresh_save_summary(&app);
    if (getenv("HEXMARKET_NEWGAME")) app.screen = SCREEN_NEWGAME;
    if (!getenv("HEXMARKET_MAP") && (getenv("HEXMARKET_LOOK") || getenv("HEXMARKET_MARKET") || getenv("HEXMARKET_REALMS") || getenv("HEXMARKET_TRAVEL") || getenv("HEXMARKET_SCENE"))) app_new_game(&app);
    /* HEXMARKET_START=<city> moves the caravan there (testing). */
    if (getenv("HEXMARKET_START") && app.screen == SCREEN_GAME) {
        for (int c = 0; c < app.world.cityCount; c++)
            if (TextIsEqual(app.world.cities[c].name, getenv("HEXMARKET_START"))) {
                app.player.tile = app.world.cities[c].tile;
                globe_select_tile(&app.globe, &app.world, app.player.tile);
                globe_look_at(&app.globe, app.world.lat[app.player.tile], app.world.lon[app.player.tile]);
            }
    }
    /* HEXMARKET_BUY=cb buys a cog (c) and/or barge (b) where the caravan is,
     * with the coin to pay for them (testing). */
    if (getenv("HEXMARKET_BUY") && app.screen == SCREEN_GAME && app_player_city(&app) >= 0)
        for (const char *c = getenv("HEXMARKET_BUY"); *c; c++) {
            int v = *c == 'c' ? VESSEL_COG : (*c == 'b' ? VESSEL_BARGE : -1);
            if (v < 0) continue;
            inv_receive(&app.player.inv, VESSELS[v].price, coin_local(&app.world, app_player_city(&app)));
            app_buy_ship(&app, app_player_city(&app), v);
        }
    /* HEXMARKET_GIVE=<good index>:<count> adds goods to your pack (testing). */
    if (getenv("HEXMARKET_GIVE") && app.screen == SCREEN_GAME) {
        int g = -1, cnt = 0;
        if (sscanf(getenv("HEXMARKET_GIVE"), "%d:%d", &g, &cnt) == 2 && g >= 0 && g < GOOD_COUNT) app.player.inv.count[g] += cnt;
    }
    /* HEXMARKET_LOAD=<good index>:<count> puts goods in ship 0's hold, and
     * HEXMARKET_CARGO=<ship> opens the Cargo window (testing). */
    if (getenv("HEXMARKET_LOAD") && app.player.shipCount) {
        int g = -1, cnt = 0;
        if (sscanf(getenv("HEXMARKET_LOAD"), "%d:%d", &g, &cnt) == 2 && g >= 0 && g < GOOD_COUNT) app.player.ships[0].hold.count[g] += cnt;
    }
    /* HEXMARKET_DAY=<n> sets the day (testing seasons). */
    if (getenv("HEXMARKET_DAY") && app.screen == SCREEN_GAME) { app.player.day = atoi(getenv("HEXMARKET_DAY")); supply_settle(&app.world, app.player.day); }
    bool cargoHook = getenv("HEXMARKET_CARGO") != NULL;   /* opened once any voyage is over */
    /* The intro plays on a normal start (HEXMARKET_SPLASH=<seconds> shows one frame of it). */
    if (app.screen == SCREEN_TITLE && ((app.settings.intro && !shotRun) || getenv("HEXMARKET_SPLASH"))) {
        app.screen = SCREEN_SPLASH;
        app.splashTime = getenv("HEXMARKET_SPLASH") ? (float)atof(getenv("HEXMARKET_SPLASH")) : 0.0f;
    }
    /* HEXMARKET_FIGURE=<npc index>: a turntable of 3D traders from the world
     * HEXMARKET_WORLD picks (default Earth), then quit. */
    if (getenv("HEXMARKET_FIGURE")) {
        ensure_world(&app);
        int frames = getenv("HEXMARKET_FRAMES") ? atoi(getenv("HEXMARKET_FRAMES")) : 30;
        figure3d_viewer(&app.world, atoi(getenv("HEXMARKET_FIGURE")), app.fontBold, getenv("HEXMARKET_SCREENSHOT"), frames);
        app.quit = true;
    }
    if (getenv("HEXMARKET_OPTIONS")) app_open_options(&app);
    if (getenv("HEXMARKET_MAPS")) app.screen = SCREEN_MAPS;
    /* HEXMARKET_MAP=<index> explores that map straight away (testing). */
    if (getenv("HEXMARKET_MAP")) {
        app.mapSelected = atoi(getenv("HEXMARKET_MAP"));
        if (app.mapSelected > 0 && app.mapSelected < MAP_COUNT) app_explore(&app);
        if (getenv("HEXMARKET_LOOK")) {
            float la = 40, lo = 30, zoom = 2.2f;
            sscanf(getenv("HEXMARKET_LOOK"), "%f,%f,%f", &la, &lo, &zoom);
            globe_look_at(&app.globe, la, lo);
            app.globe.distance = app.globe.targetDistance = zoom * app.world.radius;
        }
    }

    /* HEXMARKET_SCREENSHOT=out.png [HEXMARKET_LOOK=lat,lon,zoom,tile] renders a
     * few frames, saves a screenshot and exits (for docs and visual checks). */
    const char *shotPath = getenv("HEXMARKET_SCREENSHOT");
    const char *look = getenv("HEXMARKET_LOOK");
    if (look) {
        float la = 40, lo = 30, zoom = 2.6f;
        int tile = -1;
        sscanf(look, "%f,%f,%f,%d", &la, &lo, &zoom, &tile);
        globe_look_at(&app.globe, la, lo);
        app.globe.distance = app.globe.targetDistance = zoom * app.world.radius;
        if (tile == -2) tile = world_tile_nearest(&app.world, earth_latlon_to_unit(la, lo));
        if (tile >= 0 && tile < app.world.tileCount) { globe_select_tile(&app.globe, &app.world, tile); on_selection(&app); }
    }
    /* HEXMARKET_SITE=<n> stands you at that scavenging site, with every site
     * known; HEXMARKET_SEARCH=1 then searches it. */
    if (getenv("HEXMARKET_SITE") && app.screen == SCREEN_GAME && app.world.siteCount) {
        int i = atoi(getenv("HEXMARKET_SITE")) % app.world.siteCount;
        for (int k = 0; k < app.world.siteCount; k++) app.player.sites[k].seen = 1;
        app.player.tile = app.world.sites[i].tile;
        globe_select_tile(&app.globe, &app.world, app.player.tile);
        if (!look) globe_look_at(&app.globe, app.world.lat[app.player.tile], app.world.lon[app.player.tile]);
        if (getenv("HEXMARKET_SEARCH")) app_search_site(&app);
        if (getenv("HEXMARKET_DIG")) {      /* =<n>: dig by hand, with n hexes cleared */
            app_dig_site(&app);
            for (int k = 0, n = atoi(getenv("HEXMARKET_DIG")); k < DIG_CELLS && n > 0; k++) n -= dig_clear(&app.dig, k * 10 % DIG_CELLS, &app.haul);
        }
    }
    /* HEXMARKET_TO=<town> selects a town (the journey and voyage plans to it). */
    if (getenv("HEXMARKET_TO") && app.screen == SCREEN_GAME)
        for (int c = 0; c < app.world.cityCount; c++)
            if (TextIsEqual(app.world.cities[c].name, getenv("HEXMARKET_TO"))) { globe_select_tile(&app.globe, &app.world, app.world.cities[c].tile); on_selection(&app); }
    /* HEXMARKET_ROUTE=lat,lon,lat,lon plans a route on a stored-tile map and
     * draws it (testing regional tiles before the map has towns). */
    Route testRoute = { 0 };
    if (getenv("HEXMARKET_ROUTE") && app.world.tiles) {
        float a, b, c, d;
        if (sscanf(getenv("HEXMARKET_ROUTE"), "%f,%f,%f,%f", &a, &b, &c, &d) == 4) {
            int from = world_tile_nearest(&app.world, earth_latlon_to_unit(a, b));
            int to = world_tile_nearest(&app.world, earth_latlon_to_unit(c, d));
            if (travel_find_route(&app.world, from, to, &testRoute))
                app_log(&app, "Test route: %d tiles, %.1f days.", testRoute.count - 1, testRoute.days);
        }
    }
    /* HEXMARKET_SUPPLY=<good>:<units> records units sold into the start town (testing supply). */
    if (getenv("HEXMARKET_SUPPLY") && app.screen == SCREEN_GAME) {
        int g = 0, units = 0;
        if (sscanf(getenv("HEXMARKET_SUPPLY"), "%d:%d", &g, &units) == 2 && g >= 0 && g < GOOD_COUNT && app.player.tile >= 0)
            supply_record(&app.world, app.world.city[app.player.tile], g, units);
    }
    /* HEXMARKET_DRIVE=<model> puts you in that vehicle, HEXMARKET_FLEET=1 opens its window. */
    if (getenv("HEXMARKET_DRIVE") && app.screen == SCREEN_GAME) {
        app.player.vehicles[0] = vehicle_new((VehicleModel)(atoi(getenv("HEXMARKET_DRIVE")) % VEH_MODELS));
        app.player.fuel = fleet_tank(&app.player);
        fleet_fit(&app.world, &app.player);
    }
    if (getenv("HEXMARKET_CONVOY") && app.screen == SCREEN_GAME)    /* =<model>: another behind you, with a driver */
        for (const char *c = getenv("HEXMARKET_CONVOY"); *c && fleet_rolling(&app.player) < MAX_CONVOY; c++) {
            Vehicle v = vehicle_new((VehicleModel)((*c - '0') % VEH_MODELS));
            v.driver = true;
            fleet_add(&app.player, v);
            fleet_fit(&app.world, &app.player);
        }
    if (getenv("HEXMARKET_FLEET") && app.screen == SCREEN_GAME) app.fleetOpen = true;
    /* HEXMARKET_HOME=<level> opens your place in Austin, bought up to that level. */
    if (getenv("HEXMARKET_HOME") && app.screen == SCREEN_GAME) {
        app.player.base.level = atoi(getenv("HEXMARKET_HOME")) % BASE_LEVELS;
        if (app.player.base.level) { app.player.base.store.count[GOOD_TIRES] = 6; app.player.base.store.count[GOOD_SCRAP] = 9; inv_add_tier(&app.player.base.store, GOOD_GUITAR, TIER_EPIC, 1); }
        app.homeOpen = true;
    }
    if (getenv("HEXMARKET_PACK") && app.screen == SCREEN_GAME) app.packOpen = true;
    /* HEXMARKET_REALMS=1 opens the Realms window. */
    if (getenv("HEXMARKET_REALMS") && app.screen == SCREEN_GAME) app.realmsOpen = true;
    if (getenv("HEXMARKET_COLLECTION") && app.screen == SCREEN_GAME) app.collectionOpen = true;
    if (getenv("HEXMARKET_TOWN") && app.screen == SCREEN_GAME) app.townOpen = true;   /* the Town screen for the selected town */
    if (getenv("HEXMARKET_SCENE") && app.screen == SCREEN_GAME) {   /* name[:clicks] plays it, clicked on that many times */
        char name[64];
        snprintf(name, sizeof name, "%s", getenv("HEXMARKET_SCENE"));
        char *colon = strchr(name, ':');
        int clicks = colon ? atoi(colon + 1) : 0;
        if (colon) *colon = 0;
        if (!cutscene_play(&app, name)) fprintf(stderr, "HEXMARKET_SCENE: no scene %s\n", name);
        app.sceneSkip = clicks;
    }
    /* HEXMARKET_MARKET=1 opens the market where the caravan stands, with a
     * sample basket, for screenshots. */
    if (getenv("HEXMARKET_MARKET") && app_player_city(&app) >= 0) {
        app_open_market(&app, app_player_city(&app));
        if (getenv("HEXMARKET_SEEN")) {   /* =n: the first n of today's traders already seen */
            for (int k = atoi(getenv("HEXMARKET_SEEN")); k > 0; k--) app_market_next(&app);
        }
        /* HEXMARKET_REVISIT=<days>: come back that many days later, to see what changed. */
        if (getenv("HEXMARKET_REVISIT")) {
            app.player.day += atoi(getenv("HEXMARKET_REVISIT"));
            supply_settle(&app.world, app.player.day);
            app_open_market(&app, app_player_city(&app));
        }
        /* HEXMARKET_FROM=<ship> trades from that ship's hold. */
        if (getenv("HEXMARKET_FROM")) app_market_set_source(&app, atoi(getenv("HEXMARKET_FROM")));
        Npc *n = &app.world.npcs[app.market.npc];
        for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g))
            if (n->stock.count[g]) { app.market.basket.buy[g] = 1; break; }
        if (app.market.from < 0) app.market.basket.sell[world_is_wasteland(&app.world) ? GOOD_SPARK_PLUGS : GOOD_RAW_WOOL] = 2;
        /* HEXMARKET_TALK=0..4 asks the trader something (who, needs, advice, goodbye, trade). */
        if (getenv("HEXMARKET_TALK")) {
            n->reputation = getenv("HEXMARKET_REP") ? atoi(getenv("HEXMARKET_REP")) : n->reputation;
            dialogue_say(&app.world, n, &app.player.inv, app.market.city, app.player.day, (TalkTopic)atoi(getenv("HEXMARKET_TALK")),
                         app.market.npcLine, sizeof app.market.npcLine);
        }
        /* HEXMARKET_REACT=n shows expression n, HEXMARKET_TRADER=i picks the i-th trader in town. */
        if (getenv("HEXMARKET_TRADER")) app.market.npc = app.world.cities[app.market.city].firstNpc + atoi(getenv("HEXMARKET_TRADER"));
        if (getenv("HEXMARKET_REACT")) ui_market_fake_react(&app, atoi(getenv("HEXMARKET_REACT")));
        /* HEXMARKET_DRAG=spot,good holds a tile as if dragged (with HEXMARKET_MOUSE). */
        if (getenv("HEXMARKET_DRAG")) {
            int spot = 0, good = 0;
            sscanf(getenv("HEXMARKET_DRAG"), "%d,%d", &spot, &good);
            ui_market_fake_drag(&app, spot, good);
        }
        /* HEXMARKET_BALANCE=1 balances the sample deal with coins; =short then asks a penny too many. */
        if (getenv("HEXMARKET_REP")) n->reputation = atoi(getenv("HEXMARKET_REP"));   /* standing with the trader */
        if (getenv("HEXMARKET_BALANCE")) {
            trade_balance(&app.world, n, &app.player.inv, &app.market.basket);
            if (!strcmp(getenv("HEXMARKET_BALANCE"), "short")) app.market.basket.buy[GOOD_PENNY]++;   /* ask a penny too many */
        }
        if (getenv("HEXMARKET_HAGGLE")) {   /* also offer 85% of the price in coins, once */
            app.market.basket.sell[world_is_wasteland(&app.world) ? GOOD_SPARK_PLUGS : GOOD_RAW_WOOL] = 0;
            for (int g = GOOD_COUNT - 1; g >= 0; g--)
                if (!good_is_coin(g) && n->stock.count[g] && GOODS[g].value >= 40) { memset(&app.market.basket, 0, sizeof(Basket)); app.market.basket.buy[g] = 1; break; }
            DealQuote q = trade_quote(&app.world, n, &app.player.inv, &app.market.basket);
            trade_balance_to(&app.world, n, &app.player.inv, &app.market.basket, q.net * 85 / 100);
            /* Match the goods-only signature the market keys haggles on, so it isn't reset on the first frame. */
            Basket goods = app.market.basket;
            for (int c = 0; c < GOOD_COUNT; c++) if (good_is_coin(c)) goods.buy[c] = goods.sell[c] = 0;
            app.market.basketSig = trade_basket_sig(&goods);
            app.market.haggleNpc = app.market.npc;
            ui_market_offer(&app);
        }
    }
    /* HEXMARKET_FUEL=<gallons> sets what's in the tank. */
    if (getenv("HEXMARKET_FUEL")) app.player.fuel = Clamp((float)atof(getenv("HEXMARKET_FUEL")), 0, fleet_tank(&app.player));
    /* HEXMARKET_TRAVEL=1 sets out towards the selected tile straight away. */
    if (getenv("HEXMARKET_TRAVEL")) { update_plan(&app); app_start_journey(&app); }
    /* HEXMARKET_SAIL=<ship> sails the voyage to the selected town (testing). */
    if (getenv("HEXMARKET_SAIL")) { update_plan(&app); app_start_voyage(&app, atoi(getenv("HEXMARKET_SAIL"))); }
    int frame = 0;

    /* HEXMARKET_MOUSE=x,y holds the mouse at a window position (screenshots of hover states). */
    Vector2 heldMouse = { -1, -1 };
    if (getenv("HEXMARKET_MOUSE")) sscanf(getenv("HEXMARKET_MOUSE"), "%f,%f", &heldMouse.x, &heldMouse.y);
    /* HEXMARKET_RECORD=<dir> writes frames <dir>/f0000.png... at a fixed 30 fps
     * timestep (HEXMARKET_RECORD_FRAMES=n, default 150, after 20 warm-up
     * frames) and exits: for README GIFs, independent of real frame rate.
     * HEXMARKET_SPIN=<rad/s> turns the globe in the game as it records. */
    const char *recordDir = getenv("HEXMARKET_RECORD");
    int recordFrames = getenv("HEXMARKET_RECORD_FRAMES") ? atoi(getenv("HEXMARKET_RECORD_FRAMES")) : 150;
    float spin = getenv("HEXMARKET_SPIN") ? (float)atof(getenv("HEXMARKET_SPIN")) : 0.0f;
    if (recordDir) { app.noSave = !getenv("HEXMARKET_SAVE"); MakeDirectory(recordDir); }
    /* HEXMARKET_ZOOM_FROM=<zoom> eases the camera in from that zoom (in globe
     * radii) to HEXMARKET_LOOK's over the recording. */
    float zoomFrom = getenv("HEXMARKET_ZOOM_FROM") ? (float)atof(getenv("HEXMARKET_ZOOM_FROM")) * app.world.radius : 0.0f;
    float zoomTo = app.globe.targetDistance;
    int loopFrame = 0;
    while (!WindowShouldClose() && !app.quit) {
        /* testing: HEXMARKET_CLICKS=x,y,frame;... presses at frame, releases the next (screen px, raygui only) */
        if (getenv("HEXMARKET_CLICKS")) {
            extern bool test_click_mode; extern Vector2 test_click_pos; extern int test_click_state;
            test_click_mode = true; test_click_state = 0;
            for (const char *c = getenv("HEXMARKET_CLICKS"); c && *c; c = strchr(c, ';') ? strchr(c, ';') + 1 : NULL) {
                float x, y; int f;
                if (sscanf(c, "%f,%f,%d", &x, &y, &f) != 3) break;
                if (loopFrame == f || loopFrame == f + 1) { test_click_pos = (Vector2){ x, y }; test_click_state = loopFrame == f ? 1 : 2; }
            }
            loopFrame++;
        }
        if (recordDir && frame >= 20) {
            Image img = LoadImageFromScreen();
            ExportImage(img, TextFormat("%s/f%04d.png", recordDir, frame - 20));
            UnloadImage(img);
            if (frame - 20 + 1 >= recordFrames) break;
        }
        if (recordDir) frame++;
        if (recordDir && zoomFrom > 0) {
            float t = Clamp((frame - 20) / (float)recordFrames, 0.0f, 1.0f);
            t = t * t * (3.0f - 2.0f * t);
            app.globe.distance = app.globe.targetDistance = Lerp(zoomFrom, zoomTo, t);
        }
        if (heldMouse.x >= 0) { SetMousePosition((int)heldMouse.x, (int)heldMouse.y); app.globe.cursorHeld = true; }
        int shotFrame = getenv("HEXMARKET_FRAMES") ? atoi(getenv("HEXMARKET_FRAMES")) : 30;
        if (shotPath && ++frame == shotFrame) {
            TraceLog(LOG_INFO, "BENCH: %d fps, %.2f ms/frame, %d/%d chunks, %.2fM triangles drawn", GetFPS(),
                     GetFrameTime() * 1000.0f, app.globe.chunksDrawn, app.globe.chunkCount, app.globe.trianglesDrawn / 1e6f);
            TakeScreenshot(shotPath);
            break;
        }
        float dt = recordDir ? 1.0f / 30.0f : GetFrameTime();
        if (IsKeyPressed(KEY_F11)) {
            app.settings.fullscreen = !app.settings.fullscreen;
            app_apply_settings(&app);
            if (!app.noSave) settings_save(&app.settings);
        }
        if (IsKeyPressed(KEY_TAB) && !app.market.open) app.sidePanelOpen = !app.sidePanelOpen;
        /* Designed at 1920x1080. Height drives the scale; width only shrinks it for
         * narrow (tiled) windows, and never below a readable floor. */
        app.uiScale = fmaxf(0.72f, fminf(GetScreenHeight() / UI_REF_HEIGHT, GetScreenWidth() / 1440.0f));

        if (app.screen == SCREEN_SPLASH) {
            bool frozen = shotPath && getenv("HEXMARKET_SPLASH");
            if (!frozen) app.splashTime += dt;
            if (IsKeyPressed(KEY_ESCAPE)) app.splashTime = 1e9f;
            else if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER))
                app.splashTime = ui_splash_skip(app.splashTime);
            BeginDrawing();
            ClearBackground(THEME_SPACE);
            bool done = ui_splash(&app, app.splashTime);
            EndDrawing();
            if (done) { app.screen = SCREEN_TITLE; app.fade = 1.0f; }
            continue;
        }

        bool pointerOnUi = ui_begin_frame(&app);
        if (app.screen == SCREEN_TITLE || app.screen == SCREEN_OPTIONS || app.screen == SCREEN_MAPS || app.screen == SCREEN_NEWGAME) {
            app.globe.yaw += (0.07f + spin) * dt; /* slow drift on the title screen */
            float shift = app.screen == SCREEN_TITLE ? 0.22f * fminf(1.0f, GetScreenWidth() / (float)GetScreenHeight() / 1.5f) : 0.0f;
            app.globe.shiftX = Lerp(app.globe.shiftX, shift, 1.0f - expf(-5.0f * dt));
            globe_update(&app.globe, &app.world, true, dt);
        } else {
            app.globe.shiftX = Lerp(app.globe.shiftX, 0.0f, 1.0f - expf(-8.0f * dt));
            if (IsKeyPressed(KEY_ESCAPE) && !app.market.open && app.cargoShip < 0 && !app.realmsOpen && !app.haulOpen && !app.digOpen && !app.packOpen && !app.homeOpen && !app.fleetOpen && !app.collectionOpen && !app.townOpen && !app.sceneOpen) app_to_title(&app);
            app.globe.yaw += spin * dt;
            globe_update(&app.globe, &app.world, pointerOnUi, dt);
            if (!app.viewOnly) {
                if (app.globe.selectionChanged) on_selection(&app);
                update_plan(&app);
                update_journey(&app, dt);
                if (app.player.inv.pack) pack_sync(&app.player.pack, &app.player.inv);     /* whatever changed hands */
                announce_seasons(&app);
    supply_settle(&app.world, app.player.day);
    for (const char *news; (news = mint_policy(&app.world)); ) app_log(&app, "%s", news);
    announce_prices(&app);
    announce_roads(&app);
    announce_years(&app);
                announce_collection(&app);
                if (cargoHook && !app.journey.active) { cargoHook = false; app_open_cargo(&app, atoi(getenv("HEXMARKET_CARGO"))); }
            }
        }

        {   /* HEXMARKET_MOVE=from,good,to,count,frame: a move in the market on that frame */
            static int frame;
            int f, sp, g, to, c;
            if (getenv("HEXMARKET_MOVE") && sscanf(getenv("HEXMARKET_MOVE"), "%d,%d,%d,%d,%d", &sp, &g, &to, &c, &f) == 5 && ++frame == f)
                ui_market_fake_move(&app, sp, g, to, c);
        }
        BeginDrawing();
        ClearBackground(THEME_SPACE);
        if (!app.market.open && !app.townOpen) {   /* the market and town cover the window: no need to draw the world under it */
            globe_draw_background(&app.globe, &app.world);
            globe_draw(&app.globe, &app.world);
        }
        if (app.screen == SCREEN_GAME && !app.viewOnly) {
        if (app.journey.active)
            globe_draw_route(&app.globe, &app.world, app.journey.trip.tiles, app.journey.trip.count, app.journey.index,
                             app_caravan_position(&app), app.uiScale, NORD13);
        else {
            /* Where the gas runs out, the route turns red. */
            RidePlan ride = { .pushFrom = -1 };
            if (app.journey.planOk && world_is_wasteland(&app.world)) ride = ride_plan(&app.world, &app.player, &app.journey.plan);
            if (app.journey.hotOk)
                globe_draw_route(&app.globe, &app.world, app.journey.hotPlan.tiles, app.journey.hotPlan.count, 0,
                                 app.world.tiles[app.player.tile].center, app.uiScale, NORD14);
            if (ride.pushFrom > 0) {
                const Route *r = &app.journey.plan;
                int last = r->tiles[ride.pushFrom - 1];
                globe_draw_route(&app.globe, &app.world, r->tiles, ride.pushFrom, 0, app.world.tiles[app.player.tile].center, app.uiScale, NORD6);
                globe_draw_route(&app.globe, &app.world, r->tiles, r->count, ride.pushFrom - 1,
                                 Vector3Scale(app.world.tiles[last].center, globe_tile_lift(&app.world, last)), app.uiScale, NORD11);
            } else if (app.journey.planOk)
                globe_draw_route(&app.globe, &app.world, app.journey.plan.tiles, app.journey.plan.count, 0,
                                 app.world.tiles[app.player.tile].center, app.uiScale, NORD6);
            for (int i = 0; i < MAX_SHIPS; i++)   /* voyages in sea blue */
                if (app.journey.shipPlanOk[i])
                    globe_draw_route(&app.globe, &app.world, app.journey.shipPlan[i].tiles, app.journey.shipPlan[i].count, 0,
                                     app.world.tiles[app.player.tile].center, app.uiScale, NORD8);
        }
        if (app.world.siteCount) {
            unsigned char state[MAX_SITES];
            for (int i = 0; i < app.world.siteCount; i++)
                state[i] = !app.player.sites[i].seen ? 0 : scavenge_left(&app.world, &app.player, i, app.player.day) > 0 ? 1 : 2;
            globe_draw_sites(&app.globe, &app.world, state, app.fontMedium, app.uiScale);
        }
        globe_draw_labels(&app.globe, &app.world, app.fontMedium, app.fontBold, app.uiScale);
        int aboard = app.journey.active ? app.journey.ship : -1;
        for (int i = 0; i < app.player.shipCount; i++) {
            if (i == aboard) continue;
            int slot = 0;
            for (int k = 0; k < i; k++) slot += k != aboard && app.player.ships[k].tile == app.player.ships[i].tile;
            globe_draw_ship(&app.globe, &app.world, app.world.tiles[app.player.ships[i].tile].center, slot,
                            app.player.ships[i].type == VESSEL_COG, app.uiScale);
        }
        if (aboard >= 0 && aboard < app.player.shipCount)   /* under sail: the ship is your marker */
            globe_draw_ship(&app.globe, &app.world, app_caravan_position(&app), -1, app.player.ships[aboard].type == VESSEL_COG, app.uiScale);
        else if (app.settings.traders3d)
            traveller_draw(&app);
        else
            globe_draw_caravan(&app.globe, &app.world, app_caravan_position(&app), app.uiScale);
        }
        if (app.screen == SCREEN_GAME) globe_draw_roads(&app.globe, &app.world, app.uiScale);
        if (app.screen == SCREEN_GAME) globe_draw_trade(&app.globe, &app.world, app.uiScale, (float)GetTime());
        if (app.screen == SCREEN_GAME && app.world.grid) globe_draw_rivers(&app.globe, &app.world, app.uiScale);
        if (testRoute.count)
            globe_draw_route(&app.globe, &app.world, testRoute.tiles, testRoute.count, 0,
                             app.world.tiles[testRoute.tiles[0]].center, app.uiScale, NORD13);
        if (app.screen == SCREEN_GAME && app.globe.region)
            globe_draw_region(&app.globe, &app.world, app.fontMedium, app.fontBold, app.uiScale,
                              app.viewOnly || (app.globe.region && app.globe.region->placesInPlay));   /* in play the towns label themselves */
        ui_draw(&app);
        if (app.fade > 0) {   /* ease in from the intro */
            DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), Fade(THEME_SPACE, app.fade));
            app.fade = fmaxf(0.0f, app.fade - dt * 1.4f);
        }
        EndDrawing();
    }

    if (!shotPath) app_save(&app);
    ui_shutdown();
    globe_unload(&app.globe);
    world_free(&app.world);
    sfx_close();
    CloseWindow();
    return 0;
}
