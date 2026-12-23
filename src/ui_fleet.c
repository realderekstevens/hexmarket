/* ui_fleet.c - the Vehicle window: what you drive part by part, the town's
 * mechanic, the vehicles in your garage and the dealer's lot. */
#include "ui_fleet.h"
#include "sfx.h"

#include <math.h>

static int g_show = -1;     /* the vehicle on show */

static Color cond_color(float c) { return c < PART_WORN ? NORD11 : c < 55 ? NORD13 : NORD14; }

static void bar(float width, float share, Color c)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(8) } }, .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(4) }) {
        if (share > 0.01f) CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(width * fminf(1, share)), CLAY_SIZING_GROW(0) } }, .backgroundColor = cc(c), .cornerRadius = CLAY_CORNER_RADIUS(4) }) {}
    }
}

static void fact(const char *label, Clay_String value)
{
    CLAY({ .layout = { .childGap = 2, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        CLAY_TEXT(ui_str(label), ui_text(FONT_REGULAR, 13, dim(NORD4, 150)));
        CLAY_TEXT(value, ui_text(FONT_BOLD, 16, NORD6));
    }
}


enum { DO_SWAP = 1, DO_BRING, DO_PARK, DO_SELL, DO_WHEEL };
static struct { int what, i; } g_do;

static void card_button(const char *id, int i, const char *label, int what, bool off)
{
    static bool hit[8][MAX_VEHICLES];
    if (hit[what][i]) { hit[what][i] = false; g_do.what = what; g_do.i = i; }
    ui_control(id, i, CTRL_BUTTON, label, &hit[what][i], 0, 32, off);
}

static void vehicle_card(App *app, int i)
{
    Player *p = &app->player;
    const Vehicle *v = &p->vehicles[i];
    Clay_ElementId id = Clay_GetElementIdWithIndex(CLAY_STRING("FleetCard"), (uint32_t)i);
    if (ui_clicked(id)) g_show = i;
    bool on = g_show == i;
    CLAY({ .id = id,
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = CLAY_PADDING_ALL(12), .childGap = 6, .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = cc(on ? NORD2 : NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10),
           .border = { .color = cc(on ? NORD8 : NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
        CLAY_TEXT(ui_str(MODELS[v->model].name), ui_text(FONT_BOLD, 17, NORD6));
        CLAY_TEXT(ui_str(v->parked ? "In the garage" : v->driver ? "With a hired driver" : "You're driving it"), ui_text(FONT_REGULAR, 14, v->parked ? dim(NORD4, 160) : NORD13));
        bar(200, vehicle_performance(v), cond_color(vehicle_condition(v) * 100));
        if (on) {
            bool home = base_here(&app->world, p);
            if (v->parked && home) {
                card_button("FleetSwap", i, fleet_rolling(p) ? "Take this one instead" : "Take this one", DO_SWAP, false);
                if (fleet_rolling(p)) card_button("FleetBring", i, ui_fmt("Bring it too (%d d a day)", DRIVER_WAGE).chars, DO_BRING, fleet_rolling(p) >= MAX_CONVOY);
            }
            if (!v->parked && v->driver) card_button("FleetWheel", i, "Drive this one", DO_WHEEL, false);
            if (!v->parked && home && fleet_rolling(p) > 1 && p->base.level) card_button("FleetPark", i, fleet_parked(p) < BASES[p->base.level].spaces ? "Park it" : "No room to park it", DO_PARK, fleet_parked(p) >= BASES[p->base.level].spaces);
            if (fleet_can_sell(&app->world, p, i)) card_button("FleetSell", i, ui_fmt("Sell it (%s)", ui_thousands(dealer_trade_in(v), " d").chars).chars, DO_SELL, false);
        }
    }
}

static void part_row(App *app, int slot, int city, const int makers[2], int *act)
{
    static bool own[PART_SLOTS], fit[PART_SLOTS][2], tape[PART_SLOTS];
    Player *p = &app->player;
    const Vehicle *v = &p->vehicles[g_show];
    if (own[slot]) { own[slot] = false; *act = slot; }
    if (tape[slot]) { tape[slot] = false; *act = 100 + slot; }
    for (int k = 0; k < 2; k++) if (fit[slot][k]) { fit[slot][k] = false; *act = 1000 + slot * 2 + k; }
    bool match = v->maker[slot] == MODELS[v->model].maker;
    int price = part_price(v, slot), units = part_units(v, slot), g = PARTS[slot].good;
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(42) }, .padding = { 12, 6, 0, 0 }, .childGap = 12, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(8) }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(110), CLAY_SIZING_FIT(0) } } }) CLAY_TEXT(ui_str(PARTS[slot].name), ui_text(FONT_MEDIUM, 15, NORD6));
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(82), CLAY_SIZING_FIT(0) } } }) CLAY_TEXT(ui_str(maker_name(v->maker[slot])), ui_text(FONT_MEDIUM, 15, match ? NORD8 : NORD12));
        bar(90, v->cond[slot] / 100, cond_color(v->cond[slot]));
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(56), CLAY_SIZING_FIT(0) } } })
            CLAY_TEXT(v->cond[slot] <= 0 ? CLAY_STRING("broken") : ui_fmt("%.0f%%", ceilf(v->cond[slot])), ui_text(FONT_REGULAR, 14, cond_color(v->cond[slot])));
        ui_spacer();
        if (v->cond[slot] < PART_WORN && p->inv.count[GOOD_DUCT_TAPE] >= patch_tape(v)) ui_control("PartTape", slot, CTRL_BUTTON, "Tape it", &tape[slot], 78, 32, false);
        if (g >= 0 && p->inv.count[g] >= units) ui_control("PartOwn", slot, CTRL_BUTTON, units > 1 ? ui_fmt("Fit %d of yours", units).chars : "Fit yours", &own[slot], 118, 32, false);
        if (city >= 0)
            for (int k = 0; k < 2; k++)
                ui_control(k ? "PartB" : "PartA", slot, CTRL_BUTTON, ui_fmt("%s %d d", maker_name(makers[k]), price).chars, &fit[slot][k], 132, 32, inv_purse(&p->inv) < price);
    }
}

static void dealer_card(App *app, const Vehicle *v, int k, int *act)
{
    static bool trade[DEALER_LOT], parkIt[DEALER_LOT], hire[DEALER_LOT];
    if (hire[k]) { hire[k] = false; *act = 3; }
    if (trade[k]) { trade[k] = false; *act = 1; }
    if (parkIt[k]) { parkIt[k] = false; *act = 2; }
    Player *p = &app->player;
    const ModelDef *m = &MODELS[v->model];
    int lead = fleet_lead(p), price = dealer_price(v), net = price - (lead >= 0 ? dealer_trade_in(&p->vehicles[lead]) : 0);
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = CLAY_PADDING_ALL(12), .childGap = 6, .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10) }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) } } }) {
            CLAY_TEXT(ui_str(m->name), ui_text(FONT_BOLD, 16, NORD6));
            ui_spacer();
            CLAY_TEXT(ui_thousands(price, " d"), ui_text(FONT_BOLD, 16, NORD13));
        }
        CLAY_TEXT(ui_fmt("%s · %s, %d by %d · %.0f gal", m->kind, ui_thousands(m->carry, " lb").chars, m->w, m->h, m->tank), ui_text_wrap(FONT_REGULAR, 14, NORD4));
        CLAY_TEXT(ui_fmt("Condition %.0f%% · %d of 10 parts match", vehicle_condition(v) * 100, vehicle_matching(v)), ui_text(FONT_REGULAR, 14, cond_color(vehicle_condition(v) * 100)));
        const char *no = dealer_problem(&app->world, p, v, BUY_TRADE_IN);
        ui_control("DealTrade", k, CTRL_BUTTON, no ? no : net >= 0 ? ui_fmt("Trade yours in, pay %s", ui_thousands(net, " d").chars).chars : ui_fmt("Trade yours in, get %s", ui_thousands(-net, " d").chars).chars,
                   &trade[k], 0, 36, no != NULL);
        if (lead >= 0) {
            no = dealer_problem(&app->world, p, v, BUY_DRIVER);
            ui_control("DealHire", k, CTRL_BUTTON, no ? no : ui_fmt("Buy it and hire a driver (%d d a day)", DRIVER_WAGE).chars, &hire[k], 0, 36, no != NULL);
        }
        if (base_here(&app->world, p) && p->base.level) {
            no = dealer_problem(&app->world, p, v, BUY_PARK);
            ui_control("DealPark", k, CTRL_BUTTON, no ? no : "Buy it and park it", &parkIt[k], 0, 36, no != NULL);
        }
    }
}

void ui_fleet_layout(App *app)
{
    Player *p = &app->player;
    const World *w = &app->world;
    if (g_do.what) {
        int i = g_do.i, what = g_do.what;
        g_do.what = 0;
        const char *name = i < p->vehicleCount ? MODELS[p->vehicles[i].model].name : "";
        bool ok = what == DO_SWAP ? fleet_swap(w, p, i) : what == DO_BRING ? fleet_bring(w, p, i) : what == DO_PARK ? fleet_park(w, p, i) : what == DO_SELL ? fleet_sell(w, p, i) : true;
        if (what == DO_WHEEL) fleet_take_wheel(w, p, i);
        if (!ok) { app_log(app, "Your load won't fit without it. Put something in store first."); sfx_play(SFX_REFUSE, 0.7f, 1.0f); }
        else {
            app_log(app, what == DO_SWAP ? "You take the %s." : what == DO_BRING ? "The %s comes along, with a driver." : what == DO_PARK ? "The %s is in the garage." : what == DO_SELL ? "The %s is sold." : "You take the wheel of the %s.", name);
            sfx_play(SFX_METAL, 0.6f, 0.9f);
            app->journey.planTarget = -1;
            app_save(app);
        }
    }
    if (IsKeyPressed(KEY_ESCAPE) || app->journey.active) { app->fleetOpen = false; return; }
    if (g_show < 0 || g_show >= p->vehicleCount || false) g_show = fleet_lead(p);
    int city = app_player_city(app), makers[2] = { 0, 0 }, act = -1;
    if (city >= 0) mechanic_makers(w, city, makers);
    Vehicle lot[DEALER_LOT];
    int lots = city >= 0 ? dealer_lot(w, city, p->day, lot) : 0;
    float sw = GetScreenWidth() / app->uiScale, sh = GetScreenHeight() / app->uiScale;
    float cardW = fminf(lots ? 1380 : 1040, sw - 30);
    static bool atLot;      /* too narrow for everything: the lot takes the parts' place */
    bool tight = lots && p->vehicleCount > 1 && cardW < 1300;
    CLAY({ .id = CLAY_ID("FleetShade"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20 },
           .layout = { .sizing = { CLAY_SIZING_FIXED(sw), CLAY_SIZING_FIXED(sh) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = { 14, 13, 14, 150 } }) {
        CLAY({ .id = CLAY_ID("Fleet"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(cardW), CLAY_SIZING_FIT(0, sh - 30) }, .padding = CLAY_PADDING_ALL(22), .childGap = 14, .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(14), .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY({ .layout = { .childGap = 2, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    ui_section_title(g_show >= 0 ? ui_fmt("%s", TextToUpper(MODELS[p->vehicles[g_show].model].kind)).chars : "ON FOOT");
                    CLAY_TEXT(g_show >= 0 ? ui_str(MODELS[p->vehicles[g_show].model].name) : CLAY_STRING("Nothing to drive"), ui_text(FONT_BOLD, 28, NORD6));
                }
                ui_spacer();
                if (tight) ui_control("FleetLot", 0, CTRL_TOGGLE, atLot ? "Back to the parts" : "The dealer's lot", &atLot, 180, 40, false);
                ui_control("FleetClose", 0, CTRL_TOGGLE, "Close", &app->fleetOpen, 110, 40, false);
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 16 } }) {
                if (p->vehicleCount > 1)
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(224), CLAY_SIZING_FIT(0) }, .childGap = 8, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                        ui_section_title(fleet_rolling(p) > 1 ? ui_fmt("YOUR CONVOY · %d D A DAY", fleet_upkeep(p)).chars : "YOURS");
                        for (int i = 0; i < p->vehicleCount; i++) vehicle_card(app, i);
                    }
                if (g_show >= 0 && !(tight && atLot)) {
                    const Vehicle *v = &p->vehicles[g_show];
                    const ModelDef *m = &MODELS[v->model];
                    float perf = vehicle_performance(v);
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 6, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                        CLAY({ .layout = { .padding = { 0, 0, 0, 8 }, .childGap = 26 } }) {
                            fact("Runs at", ui_fmt("%.0f%%", perf * 100));
                            fact("On pavement", ui_fmt("%.0f mpg", perf / (m->gas * ride_gas_km(TERRAIN_HIGHWAY) * KM_PER_MILE)));
                            fact("Tank", ui_fmt("%.0f gal", m->tank));
                            fact("Carries", ui_thousands(m->carry, " lb"));
                            fact("Maker's own parts", ui_fmt("%d of 10", vehicle_matching(v)));
                        }
                        for (int s = 0; s < PART_SLOTS; s++) part_row(app, s, city, makers, &act);
                        CLAY_TEXT(city >= 0 ? ui_fmt("The mechanic in %s stocks %s and %s. %s parts suit it best.", w->cities[city].name, maker_name(makers[0]), maker_name(makers[1]), maker_name(m->maker))
                                            : ui_fmt("%s parts suit it best. Towns have mechanics, and parts you find can be fitted anywhere.", maker_name(m->maker)),
                                  ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 150)));
                    }
                }
                if (lots && (!tight || atLot))
                    CLAY({ .layout = { .sizing = { tight ? CLAY_SIZING_GROW(0) : CLAY_SIZING_FIXED(320), CLAY_SIZING_FIT(0) }, .childGap = 8, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                        ui_section_title("THE DEALER'S LOT");
                        for (int k = 0; k < lots; k++) {
                            int how = 0;
                            dealer_card(app, &lot[k], k, &how);
                            if (how && dealer_buy(w, p, &lot[k], how == 1 ? BUY_TRADE_IN : how == 3 ? BUY_DRIVER : BUY_PARK)) {
                                app_log(app, how == 1 ? "You drive off in a %s." : how == 3 ? "The %s falls in behind you, with a hired driver." : "The %s is parked at your place.", MODELS[lot[k].model].name);
                                sfx_play(SFX_COIN, 0.8f, 0.8f);
                                app->journey.planTarget = -1;
                                app_save(app);
                            }
                        }
                    }
            }
        }
    }
    if (act >= 0 && g_show >= 0) {
        int slot = act >= 1000 ? (act - 1000) / 2 : act % 100;
        bool ok = act >= 1000 ? mechanic_fit(p, g_show, slot, makers[(act - 1000) % 2]) : act >= 100 ? part_patch(p, g_show, slot) : part_fit_own(p, g_show, slot);
        if (ok) {
            const Vehicle *v = &p->vehicles[g_show];
            if (act < 100) app_log(app, v->maker[slot] == MODELS[v->model].maker ? "%s fitted. A real %s one, too." : "%s fitted. It turns out to be a %s.", PARTS[slot].name, maker_name(v->maker[slot]));
            sfx_play(SFX_METAL, 0.8f, 1.0f);
            app->journey.planTarget = -1;
            app_save(app);
        } else sfx_play(SFX_REFUSE, 0.7f, 1.0f);
    }
}
