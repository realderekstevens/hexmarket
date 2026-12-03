/* ui_market.c - the city market: pick a trader at their stall, then trade face
 * to face on a three-column screen (their goods, the trader, your goods). */
#include "ui_internal.h"
#include "icons.h"
#include "npc.h"
#include "trade.h"
#include "law.h"

#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static const Color GOOD_BADGE = { 163, 190, 140, 255 }; /* nord14 */
static const Color BAD_BADGE  = { 191,  97, 106, 255 }; /* nord11 */

static int step_amount(void)
{
    return (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) ? 5 : 1;
}

/* The trader's bias, coloured from the player's side of the deal: when you
 * buy, a negative bias is a discount (green); when you sell, a positive bias
 * means they pay more (green). */
static void bias_badge(int bias, bool buying)
{
    if (bias == 0) return;
    bool goodForPlayer = buying ? bias < 0 : bias > 0;
    Color c = goodForPlayer ? GOOD_BADGE : BAD_BADGE;
    CLAY({ .layout = { .padding = { 6, 6, 1, 1 } }, .backgroundColor = cca(c, 40), .cornerRadius = CLAY_CORNER_RADIUS(4) }) {
        CLAY_TEXT(ui_fmt("%+d%%", bias), ui_text(FONT_MEDIUM, 13, c));
    }
}

static int g_marketRealm;   /* realm whose laws apply in the open market */

static void total_row(const char *label, Clay_String value, Color col, int size)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
        CLAY_TEXT(ui_str(label), ui_text(FONT_REGULAR, size - 1, dim(NORD4, 170)));
        ui_spacer();
        CLAY_TEXT(value, ui_text(FONT_BOLD, size, col));
    }
}

static Clay_String fmt_balance(int v)
{
    return v >= 0 ? ui_fmt("pay %s", ui_thousands(v, " d").chars) : ui_fmt("receive %s", ui_thousands(-v, " d").chars);
}

/* Selling banned goods to a snitch brings the guards. */
static void snitch_check(App *app, Npc *n, const Basket *sold)
{
    if (!n->snitch) return;
    int value = 0;
    for (int g = COIN_COUNT; g < GOOD_COUNT; g++)
        if (sold->sell[g] && law_is_contraband(g_marketRealm, g)) value += sold->sell[g] * GOODS[g].value;
    if (!value) return;
    World *w = &app->world;
    int purse = inv_purse(&app->player.inv);
    int fine = law_fine(value);
    if (fine > purse) fine = purse;
    inv_set_purse(&app->player.inv, purse - fine);
    const City *c = &w->cities[app->market.city];
    for (int i = 0; i < c->npcCount; i++) w->npcs[c->firstNpc + i].reputation -= 1;
    snprintf(app->market.status, sizeof app->market.status, "%s reported you! Guards fined you %d d for dealing in banned goods.", n->name, fine);
    app_log(app, "%s", app->market.status);
}

static void finish_deal(App *app, Npc *n, int net, bool haggled)
{
    Basket before = app->market.basket;
    DealQuote q;
    bool coins = trade_quote(&app->world, n, &app->player.inv, &before).hasCoins;
    if (coins) {   /* the coins in the offers are the payment */
        if (!trade_execute(&app->world, n, &app->player.inv, &app->market.basket, &q)) return;
        net = q.coinsIn - q.coinsOut;
    } else if (!trade_execute_at(&app->world, n, &app->player.inv, &app->market.basket, net, &q)) return;
    int items = 0;
    for (int g = COIN_COUNT; g < GOOD_COUNT; g++) items += before.buy[g] + before.sell[g];
    const char *how = haggled ? " after haggling" : "";
    if (net > 0) snprintf(app->market.status, sizeof app->market.status, "Deal%s! You paid %s %d d for %d item(s).", how, n->name, net, items);
    else if (net < 0) snprintf(app->market.status, sizeof app->market.status, "Deal%s! %s paid you %d d for %d item(s).", how, n->name, -net, items);
    else snprintf(app->market.status, sizeof app->market.status, "Deal! An even swap with %s.", n->name);
    app_log(app, "%s", app->market.status);
    snitch_check(app, n, &before);
    app_save(app);
}

static void haggle_section(App *app, Npc *n, const DealQuote *q, int price)
{
    Market *m = &app->market;
    Haggle *h = &m->haggle;
    static bool doStart, doPush, doEase, doOffer;
    int step = q->buyTotal + q->sellTotal;
    step = step * 3 / 100 > 1 ? step * 3 / 100 : 1;

    if (doStart) {
        doStart = false;
        haggle_begin(h, n, q->net, q->buyTotal + q->sellTotal);
        m->offer = q->net - step;
        m->npcLine[0] = 0;
    }
    if (doPush) { doPush = false; m->offer -= step; }
    if (doEase) { doEase = false; m->offer += (step + 1) / 2; if (m->offer > h->counter) m->offer = h->counter; }
    if (doOffer) {
        doOffer = false;
        HaggleOutcome o = haggle_offer(h, n, m->offer);
        switch (o) {
        case HAGGLE_COUNTER:
            snprintf(m->npcLine, sizeof m->npcLine, "\"Hm. I could %s.\"", h->counter >= 0 ? "let it go for that" : "manage that");
            break;
        case HAGGLE_INSULTED:
            snprintf(m->npcLine, sizeof m->npcLine, "\"You insult me! But fine, a little less.\"");
            break;
        case HAGGLE_ACCEPT:
            snprintf(m->npcLine, sizeof m->npcLine, "\"Done. Shake on it.\"");
            finish_deal(app, n, h->agreed, true);
            return;
        case HAGGLE_WALK_AWAY:
            snprintf(m->npcLine, sizeof m->npcLine, "\"Enough! My price stands. Come back tomorrow if you want to haggle.\"");
            n->haggleLockDay = app->player.day;
            app_log(app, "%s is tired of haggling with you today.", n->name);
            break;
        default: break;
        }
    }

    ui_divider();
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
        ui_section_title("HAGGLE");
        ui_spacer();
        if (h->active) {
            CLAY_TEXT(ui_fmt("patience %d", h->patience), ui_text(FONT_MEDIUM, 14, h->patience <= 1 ? BAD_BADGE : dim(NORD4, 170)));
        }
    }
    if (!haggle_willing(n)) {
        CLAY_TEXT(ui_fmt("%s keeps fixed prices.", n->name), ui_text(FONT_REGULAR, 15, dim(NORD4, 160)));
    } else if (n->haggleLockDay == app->player.day) {
        CLAY_TEXT(ui_fmt("%s won't haggle again today.", n->name), ui_text(FONT_MEDIUM, 15, BAD_BADGE));
    } else if (!h->active) {
        ui_control("HaggleStart", 0, CTRL_BUTTON, "Haggle", &doStart, 0, 42, q->empty || !q->available || q->refused);
    } else {
        total_row("Your offer", fmt_balance(m->offer), NORD8, 17);
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 8 } }) {
            ui_control("HagglePush", 0, CTRL_BUTTON, "Push harder", &doPush, 0, 40, false);
            ui_control("HaggleEase", 0, CTRL_BUTTON, "Ease off", &doEase, 0, 40, m->offer >= h->counter);
        }
        ui_control("HaggleOffer", 0, CTRL_BUTTON, "Make the offer", &doOffer, 0, 42, false);
    }
    (void)price;   /* the trader's words show in the speech box */
}

/* ------------------------------------------------------------ goods tiles */

#define TILE_CELL 64
#define TILE_GAP  8
#define GRID_COLS 5
#define GRID_W    (GRID_COLS * TILE_CELL + (GRID_COLS - 1) * TILE_GAP)
#define BOX_PAD   14
#define SIDE_W    (GRID_W + 2 * BOX_PAD)

/* Which tile the mouse is over, for the tooltip drawn on top at the end. */
typedef enum { ZONE_THEIR_OFFER, ZONE_THEIR_GOODS, ZONE_YOUR_OFFER, ZONE_YOUR_GOODS, ZONE_COUNT } Zone;
static const char *ZONE_IDS[ZONE_COUNT] = { "TheirOfferTile", "TheirGoodsTile", "YourOfferTile", "YourGoodsTile" };
static struct { bool active; int good; Zone zone; } g_hover;

typedef struct TileClick { int good; int delta; } TileClick;   /* delta: +n left, -n right */

static void tile(Zone zone, int g, int count, bool refused, TileClick *click)
{
    Clay_ElementId id = Clay_GetElementIdWithIndex(ui_str(ZONE_IDS[zone]), (uint32_t)g);
    bool hover = ui_hovered(id);
    if (hover) { g_hover.active = true; g_hover.good = g; g_hover.zone = zone; }
    ui_good_tile(id, g, count, TILE_CELL, TILE_GAP, refused ? TILE_REFUSED : (hover ? TILE_HOVER : TILE_NORMAL));
    if (ui_clicked(id)) *click = (TileClick){ g, step_amount() };
    else if (ui_right_clicked(id)) *click = (TileClick){ g, -step_amount() };
}

/* A grid of goods tiles: 2x2 goods first, two to a row, then 1x1 goods in
 * rows of GRID_COLS (coins first). counts[g] > 0 shows the good. */
static TileClick tile_grid(Zone zone, const int *counts, const bool *refused)
{
    TileClick click = { -1, 0 };
    int big[GOOD_COUNT], small[GOOD_COUNT], nb = 0, ns = 0;
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (counts[g] <= 0) continue;
        if (icon_tile_cells(g) > 1) big[nb++] = g; else small[ns++] = g;
    }
    const int bigPerRow = GRID_COLS / 2;
    CLAY({ .layout = { .childGap = TILE_GAP, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        for (int i = 0; i < nb; i += bigPerRow) {
            CLAY({ .layout = { .childGap = TILE_GAP } }) {
                for (int j = i; j < nb && j < i + bigPerRow; j++) tile(zone, big[j], counts[big[j]], refused && refused[big[j]], &click);
            }
        }
        for (int i = 0; i < ns; i += GRID_COLS) {
            CLAY({ .layout = { .childGap = TILE_GAP } }) {
                for (int j = i; j < ns && j < i + GRID_COLS; j++) tile(zone, small[j], counts[small[j]], refused && refused[small[j]], &click);
            }
        }
    }
    return click;
}

static bool any_goods(const int *counts)
{
    for (int g = 0; g < GOOD_COUNT; g++) if (counts[g] > 0) return true;
    return false;
}

static void box_header(const char *title, Clay_String right, Color rightColor)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
        ui_section_title(title);
        ui_spacer();
        CLAY_TEXT(right, ui_text(FONT_MEDIUM, 14, rightColor));
    }
}

static void hint(const char *text)
{
    CLAY_TEXT(ui_str(text), ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 130)));
}

/* An offer box: a framed tray of tiles with its value in the trader's eyes. */
static TileClick offer_box(const char *idName, const char *title, Zone zone, const int *counts, int value, const char *empty)
{
    TileClick click = { -1, 0 };
    CLAY({ .id = Clay_GetElementId(ui_str(idName)),
           .layout = { .sizing = { CLAY_SIZING_FIXED(SIDE_W), CLAY_SIZING_FIT(2 * TILE_CELL + TILE_GAP + 2 * BOX_PAD + 30) },
                       .padding = CLAY_PADDING_ALL(BOX_PAD), .childGap = 10, .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10),
           .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
        box_header(title, ui_fmt("worth %s", ui_thousands(value, " d").chars), NORD13);
        if (any_goods(counts)) click = tile_grid(zone, counts, NULL);
        else hint(empty);
    }
    return click;
}

/* An inventory: a scrolling grid. */
static TileClick goods_box(const char *idName, const char *title, Clay_String right, Zone zone, const int *counts, const bool *refused,
                           const char *empty)
{
    TileClick click = { -1, 0 };
    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(SIDE_W), CLAY_SIZING_GROW(0) }, .padding = { BOX_PAD, BOX_PAD, 4, 0 }, .childGap = 10,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        box_header(title, right, dim(NORD4, 160));
        CLAY({ .id = Clay_GetElementId(ui_str(idName)),
               .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = { 0, 0, 2, 8 }, .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
            if (any_goods(counts)) click = tile_grid(zone, counts, refused);
            else hint(empty);
        }
    }
    return click;
}

/* ------------------------------------------------------------ deal state */

typedef struct Deal {
    DealQuote q;
    bool haggling;
    int price;          /* their current price: > 0 you pay, < 0 they pay */
    bool canPay, npcCanPay, ok;
    const char *problem;
} Deal;

static Deal deal_state(App *app, Npc *n)
{
    Market *m = &app->market;
    Deal d = { 0 };
    /* Haggling is about this basket with this trader; any change resets it. */
    uint32_t sig = trade_basket_sig(&m->basket);
    if (sig != m->basketSig || m->haggleNpc != m->npc) {
        bool wasActive = m->haggle.active;
        memset(&m->haggle, 0, sizeof(m->haggle));
        m->basketSig = sig;
        m->haggleNpc = m->npc;
        if (wasActive) m->npcLine[0] = 0;
    }
    d.haggling = m->haggle.active;
    d.q = trade_quote(&app->world, n, &app->player.inv, &m->basket);
    d.price = d.haggling ? m->haggle.counter : d.q.net;
    d.canPay = d.price <= 0 || inv_purse(&app->player.inv) >= d.price;
    d.npcCanPay = d.price >= 0 || inv_purse(&n->stock) >= -d.price;
    d.ok = !d.q.empty && d.q.available && !d.q.refused && d.q.fits && d.canPay && d.npcCanPay;
    if (d.q.hasCoins) {
        d.ok = d.q.ok;
        if (d.q.empty) d.problem = "Add some goods: coins alone aren't a deal.";
        else if (d.q.refused) d.problem = "They refuse goods they dislike.";
        else if (!d.q.available) d.problem = "You can't offer more than you have.";
        else if (!d.q.fits) d.problem = "Too heavy. A packhorse would help.";
        return d;
    }
    if (!d.q.empty) {
        if (d.q.refused) d.problem = "They refuse goods they dislike.";
        else if (!d.canPay) d.problem = "You don't have enough coin.";
        else if (!d.npcCanPay) d.problem = "They can't afford that much.";
        else if (!d.q.fits) d.problem = "Too heavy. A packhorse would help.";
    }
    return d;
}

/* ------------------------------------------------------------ the three columns */

static void their_column(App *app, Npc *n, const Deal *d)
{
    World *w = &app->world;
    Basket *b = &app->market.basket;
    int left[GOOD_COUNT];
    for (int g = 0; g < GOOD_COUNT; g++) left[g] = n->stock.count[g] - b->buy[g];

    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0) }, .childGap = 14, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        TileClick c = offer_box("TheirOffer", "THEIR OFFER", ZONE_THEIR_OFFER, b->buy, d->q.buyTotal + d->q.coinsOut, "Click their goods below to add them.");
        if (c.good >= 0) { b->buy[c.good] -= abs(c.delta); if (b->buy[c.good] < 0) b->buy[c.good] = 0; }

        c = goods_box("TheirGoods", "THEIR GOODS", ui_fmt("purse %s", ui_thousands(inv_purse(&n->stock), " d").chars),
                      ZONE_THEIR_GOODS, left, NULL, "Sold out.");
        if (c.good >= 0) {
            b->buy[c.good] += c.delta;
            if (b->buy[c.good] < 0) b->buy[c.good] = 0;
            if (b->buy[c.good] > n->stock.count[c.good]) b->buy[c.good] = n->stock.count[c.good];
        }
    }
    (void)w;
}

static void your_column(App *app, Npc *n, const Deal *d)
{
    World *w = &app->world;
    Basket *b = &app->market.basket;
    Inventory *inv = &app->player.inv;
    int left[GOOD_COUNT];
    bool refused[GOOD_COUNT];
    for (int g = 0; g < GOOD_COUNT; g++) { left[g] = inv->count[g] - b->sell[g]; refused[g] = !good_is_coin(g) && !npc_will_buy(w, n, g); }

    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0) }, .childGap = 14, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        TileClick c = offer_box("YourOffer", "YOUR OFFER", ZONE_YOUR_OFFER, b->sell, d->q.sellTotal + d->q.coinsIn, "Click your goods or coins below to offer them.");
        if (c.good >= 0) { b->sell[c.good] -= abs(c.delta); if (b->sell[c.good] < 0) b->sell[c.good] = 0; }

        /* Load after the deal, as a bar. */
        float frac = d->q.capacityAfter > 0 ? d->q.weightAfter / d->q.capacityAfter : 0;
        Color barCol = d->q.fits ? NORD8 : BAD_BADGE;
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(SIDE_W), CLAY_SIZING_FIT(0) }, .padding = { BOX_PAD, BOX_PAD, 0, 0 }, .childGap = 6,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
            box_header("LOAD", ui_fmt("%.0f / %d after the deal", d->q.weightAfter, d->q.capacityAfter), d->q.fits ? dim(NORD4, 170) : BAD_BADGE);
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(10) } }, .backgroundColor = cc(NORD1),
                   .cornerRadius = CLAY_CORNER_RADIUS(5) }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_PERCENT(fminf(1.0f, frac)), CLAY_SIZING_GROW(0) } }, .backgroundColor = cc(barCol),
                       .cornerRadius = CLAY_CORNER_RADIUS(5) }) {}
            }
        }

        c = goods_box("YourGoods", "YOUR GOODS", ui_fmt("purse %s", ui_thousands(inv_purse(inv), " d").chars),
                      ZONE_YOUR_GOODS, left, refused, "Your pack is empty.");
        if (c.good >= 0 && (!refused[c.good] || c.delta < 0)) {
            b->sell[c.good] += c.delta;
            if (b->sell[c.good] < 0) b->sell[c.good] = 0;
            if (b->sell[c.good] > inv->count[c.good]) b->sell[c.good] = inv->count[c.good];
        }

        /* Concealed: goods kept out of the trader's sight (drag and drop, step 5). */
        CLAY({ .id = CLAY_ID("Concealed"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(SIDE_W), CLAY_SIZING_FIXED(TILE_CELL + 2 * BOX_PAD + 30) },
                           .padding = CLAY_PADDING_ALL(BOX_PAD), .childGap = 8, .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cca(NORD1, 140), .cornerRadius = CLAY_CORNER_RADIUS(10),
               .border = { .color = cca(NORD3, 160), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            box_header("CONCEALED", CLAY_STRING("out of sight"), dim(NORD4, 130));
            hint("Goods you hide here stay in your pack but out of the trader's view.");
        }
    }
}

/* The placeholder bust until the portrait art exists: head and shoulders in
 * flat shapes over a backdrop in the realm's colour. */
static void portrait(App *app, Npc *n)
{
    const Realm *realm = &app->world.realms[n->realm];
    char ini[3] = { n->name[0], 0, 0 };
    const char *sp = strchr(n->name, ' ');
    if (sp && sp[1]) ini[1] = sp[1];
    CLAY({ .id = CLAY_ID("Portrait"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(240) },
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_BOTTOM }, .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = cca(realm->color, 45), .cornerRadius = CLAY_CORNER_RADIUS(12),
           .border = { .color = cca(realm->color, 120), .width = CLAY_BORDER_OUTSIDE(1) },
           .clip = { .vertical = true } }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(124), CLAY_SIZING_FIXED(124) },
                           .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
               .backgroundColor = cc(NORD3), .cornerRadius = CLAY_CORNER_RADIUS(62),
               .border = { .color = cc(NORD2), .width = CLAY_BORDER_OUTSIDE(3) } }) {
            CLAY_TEXT(ui_fmt("%s", ini), ui_text(FONT_BOLD, 52, NORD6));
        }
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(1), CLAY_SIZING_FIXED(10) } } }) {}
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(260), CLAY_SIZING_FIXED(96) } },
               .backgroundColor = cc(NORD2), .cornerRadius = { 60, 60, 0, 0 } }) {}
    }
}

static void middle_column(App *app, Npc *n, Deal *d)
{
    World *w = &app->world;
    Market *m = &app->market;
    static bool doDeal, doClear, doBalance;
    if (doClear) { doClear = false; memset(&m->basket, 0, sizeof(m->basket)); m->status[0] = 0; m->npcLine[0] = 0; }
    if (doBalance) {
        doBalance = false;
        if (!trade_balance(w, n, &app->player.inv, &m->basket))
            snprintf(m->status, sizeof m->status, "The coins on hand can't even this out (yours for paying, theirs for change).");
        *d = deal_state(app, n);
    }
    if (doDeal) {
        doDeal = false;
        if (d->ok) finish_deal(app, n, d->price, d->haggling);
        *d = deal_state(app, n);
    }

    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 12, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        /* Name banner */
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 16, 16, 10, 10 }, .childGap = 12,
                           .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
               .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10) }) {
            CLAY_TEXT(ui_str(n->name), ui_text(FONT_BOLD, 26, NORD6));
            CLAY_TEXT(ui_str(profession_name(n->profession)), ui_text(FONT_MEDIUM, 18, NORD8));
            ui_spacer();
            int bonus = npc_rate_bonus(n);
            if (bonus > 0) CLAY_TEXT(ui_fmt("Reputation %d · rates %d%% better", n->reputation, bonus), ui_text(FONT_MEDIUM, 15, GOOD_BADGE));
            else CLAY_TEXT(CLAY_STRING("New customer"), ui_text(FONT_REGULAR, 15, dim(NORD4, 170)));
        }

        portrait(app, n);

        /* Speech box: their last words, or a greeting that says what they like. */
        CLAY({ .id = CLAY_ID("Speech"),
               .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(64) }, .padding = { 18, 18, 12, 12 }, .childGap = 4,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10),
               .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            if (m->npcLine[0]) {
                CLAY_TEXT(ui_str(m->npcLine), ui_text_wrap(FONT_MEDIUM, 17, NORD13));
            } else {
                char likes[96], dislikes[96];
                npc_likes_text(w, n, likes, sizeof likes, dislikes, sizeof dislikes);
                if (likes[0]) CLAY_TEXT(ui_fmt("\"Welcome, friend. I'm always glad of %s.\"", likes), ui_text_wrap(FONT_MEDIUM, 17, NORD6));
                else CLAY_TEXT(CLAY_STRING("\"Welcome, friend. Have a look.\""), ui_text_wrap(FONT_MEDIUM, 17, NORD6));
                if (dislikes[0]) CLAY_TEXT(ui_fmt("No %s, mind.", dislikes), ui_text_wrap(FONT_REGULAR, 15, dim(NORD4, 170)));
            }
            if (n->lawful) CLAY_TEXT(CLAY_STRING("Law-abiding: won't touch banned goods."), ui_text_wrap(FONT_REGULAR, 14, NORD9));
        }

        /* The balance and the deal buttons. */
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 16, 16, 12, 12 }, .childGap = 10,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10) }) {
            if (d->q.hasCoins && !d->q.empty) {
                total_row("Their side", ui_thousands(d->q.buyTotal + d->q.coinsOut, " d"), NORD6, 16);
                total_row("Your side", ui_thousands(d->q.sellTotal + d->q.coinsIn, " d"), NORD6, 16);
                if (d->q.gap > 0) total_row("You're short", ui_thousands(d->q.gap, " d"), BAD_BADGE, 20);
                else if (d->q.gap < 0) total_row("You're paying extra", ui_thousands(-d->q.gap, " d"), NORD13, 20);
                else total_row("An even deal", CLAY_STRING("0 d"), GOOD_BADGE, 20);
                if (d->problem) CLAY_TEXT(ui_str(d->problem), ui_text(FONT_MEDIUM, 15, BAD_BADGE));
            } else if (d->q.empty) {
                if (d->problem) CLAY_TEXT(ui_str(d->problem), ui_text(FONT_MEDIUM, 15, BAD_BADGE));
                else hint("Click goods and coins to put them in the offers. Right-click puts one back; Shift moves five.");
            } else {
                if (d->price >= 0)
                    total_row(d->haggling ? "Their price: you pay" : "You pay", ui_thousands(d->price, " d"), d->canPay ? NORD13 : BAD_BADGE, 20);
                else
                    total_row(d->haggling ? "Their price: you get" : "You receive", ui_thousands(-d->price, " d"), d->npcCanPay ? GOOD_BADGE : BAD_BADGE, 20);
                if (d->problem) CLAY_TEXT(ui_str(d->problem), ui_text(FONT_MEDIUM, 15, BAD_BADGE));
            }
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10 } }) {
                ui_control("DealClear", 0, CTRL_BUTTON, "Nevermind", &doClear, 140, 48, d->q.empty && !d->q.hasCoins);
                ui_control("DealBalance", 0, CTRL_BUTTON, "Balance", &doBalance, 120, 48, d->q.empty || d->haggling);
                ui_control("DealGo", 0, CTRL_BUTTON, d->haggling ? "Accept their price" : "Offer", &doDeal, 0, 48, !d->ok);
            }
            if (d->q.hasCoins && !d->q.empty) hint("Haggling works on the goods alone: take the coins out to haggle.");
            else if (!d->q.empty) haggle_section(app, n, &d->q, d->price);
        }
    }
}

/* ------------------------------------------------------------ trader stalls */

static void stall(App *app, int npcIndex)
{
    World *w = &app->world;
    Npc *n = &w->npcs[npcIndex];
    Clay_ElementId id = Clay_GetElementIdWithIndex(CLAY_STRING("Stall"), (uint32_t)npcIndex);
    bool selected = app->market.npc == npcIndex;
    bool hover = ui_hovered(id);
    const Realm *realm = &w->realms[n->realm];
    char ini[2] = { n->name[0], 0 };
    CLAY({ .id = id,
           .layout = { .sizing = { CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(64) }, .padding = { 10, 16, 0, 0 }, .childGap = 10,
                       .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = cc(selected ? NORD2 : (hover ? NORD1 : dim(NORD1, 120))), .cornerRadius = CLAY_CORNER_RADIUS(10),
           .border = { .color = cca(NORD8, selected ? 255 : 0), .width = CLAY_BORDER_OUTSIDE(selected ? 2 : 0) } }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(44), CLAY_SIZING_FIXED(44) },
                           .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
               .backgroundColor = cca(realm->color, 110), .cornerRadius = CLAY_CORNER_RADIUS(22) }) {
            CLAY_TEXT(ui_fmt("%s", ini), ui_text(FONT_BOLD, 20, NORD6));
        }
        CLAY({ .layout = { .childGap = 1, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
            CLAY_TEXT(ui_str(n->name), ui_text(FONT_BOLD, 17, NORD6));
            if (n->traveller) CLAY_TEXT(ui_fmt("%s · travelling", profession_name(n->profession)), ui_text(FONT_REGULAR, 13, NORD15));
            else CLAY_TEXT(ui_str(profession_name(n->profession)), ui_text(FONT_REGULAR, 13, NORD8));
        }
    }
    if (ui_clicked(id) && !selected) {
        app->market.npc = npcIndex;
        memset(&app->market.basket, 0, sizeof(app->market.basket));
        app->market.status[0] = 0;
        app->market.npcLine[0] = 0;
    }
}

static void stall_row(App *app)
{
    World *w = &app->world;
    const City *city = &w->cities[app->market.city];
    CLAY({ .id = CLAY_ID("Stalls"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
           .clip = { .horizontal = true, .childOffset = Clay_GetScrollOffset() } }) {
        int away = 0;
        for (int i = 0; i < city->npcCount; i++) {
            int ni = city->firstNpc + i;
            if (npc_present(w, &w->npcs[ni], app->player.day)) stall(app, ni);
            else away++;
        }
        for (int ni = 0; ni < w->npcCount; ni++)
            if (w->npcs[ni].traveller && npc_trading_in(w, &w->npcs[ni], app->market.city, app->player.day)) stall(app, ni);
        if (away) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_FIT(0, 260), CLAY_SIZING_FIT(0) }, .padding = { 8, 0, 0, 0 } } }) {
                CLAY_TEXT(ui_fmt("%d trader%s away. Everyone comes on market day (%s).", away, away == 1 ? " is" : "s are",
                                 weekday_name(city->marketDay)), ui_text_wrap(FONT_REGULAR, 14, dim(NORD4, 150)));
            }
        }
    }
}

/* ------------------------------------------------------------ tooltip */

static void tooltip(App *app)
{
    if (!g_hover.active || app->market.npc < 0) return;
    World *w = &app->world;
    Npc *n = &w->npcs[app->market.npc];
    int g = g_hover.good;
    bool theirs = g_hover.zone == ZONE_THEIR_OFFER || g_hover.zone == ZONE_THEIR_GOODS;
    float s = app->uiScale;
    Vector2 mp = GetMousePosition();
    float x = mp.x / s + 18, y = mp.y / s + 18;
    float sw = GetScreenWidth() / s, sh = GetScreenHeight() / s;
    if (x + 300 > sw) x = mp.x / s - 318;
    if (y + 170 > sh) y = mp.y / s - 188;
    bool buys = theirs || npc_will_buy(w, n, g);

    CLAY({ .id = CLAY_ID("TileTip"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .offset = { x, y }, .zIndex = 40,
                         .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH },
           .layout = { .sizing = { CLAY_SIZING_FIT(220, 300), CLAY_SIZING_FIT(0) }, .padding = { 14, 14, 10, 12 }, .childGap = 5,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(8),
           .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
        CLAY_TEXT(ui_str(GOODS[g].name), ui_text(FONT_BOLD, 17, NORD6));
        CLAY({ .layout = { .childGap = 8, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            if (good_is_coin(g)) CLAY_TEXT(ui_fmt("Worth %d d each", GOODS[g].value), ui_text(FONT_MEDIUM, 15, NORD13));
            else if (!buys) CLAY_TEXT(CLAY_STRING("They won't buy this"), ui_text(FONT_MEDIUM, 15, BAD_BADGE));
            else CLAY_TEXT(ui_fmt("%s %s each", theirs ? "They sell at" : "They pay",
                                  ui_thousands(theirs ? npc_sell_price(w, n, g) : npc_buy_price(w, n, g), " d").chars),
                           ui_text(FONT_MEDIUM, 15, NORD13));
            if (!good_is_coin(g)) bias_badge(npc_bias(w, n, g), theirs);
        }
        if (!good_is_coin(g))
            CLAY_TEXT(ui_fmt("Base %d d · weight %g", GOODS[g].value, GOODS[g].weight), ui_text(FONT_REGULAR, 14, dim(NORD4, 170)));
        if (GOODS[g].carry) CLAY_TEXT(ui_fmt("Carries %d more · eats %d d a day", GOODS[g].carry, GOODS[g].upkeep), ui_text(FONT_REGULAR, 14, NORD8));
        if (law_is_contraband(g_marketRealm, g)) {
            CLAY({ .layout = { .padding = { 6, 6, 1, 1 } }, .backgroundColor = cca(BAD_BADGE, 70), .cornerRadius = CLAY_CORNER_RADIUS(4) }) {
                CLAY_TEXT(CLAY_STRING("BANNED HERE"), ui_text(FONT_BOLD, 12, NORD6));
            }
        }
    }
}

/* ------------------------------------------------------------ screen */

static void trade_area(App *app)
{
    World *w = &app->world;
    if (app->market.npc < 0) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) },
                           .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } } }) {
            CLAY_TEXT(CLAY_STRING("Choose a trader to see their wares."), ui_text(FONT_REGULAR, 20, dim(NORD4, 150)));
        }
        return;
    }
    Npc *n = &w->npcs[app->market.npc];
    Deal d = deal_state(app, n);
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 18 } }) {
        their_column(app, n, &d);
        middle_column(app, n, &d);
        your_column(app, n, &d);
    }
}

bool ui_market_blocks_pointer(App *app) { return app->market.open; }

void ui_market_layout(App *app)
{
    World *w = &app->world;
    const City *city = &w->cities[app->market.city];
    const Realm *realm = &w->realms[city->realm];
    g_marketRealm = city->realm;
    g_hover.active = false;
    float s = app->uiScale;
    float sw = GetScreenWidth() / s, sh = GetScreenHeight() / s;
    static bool doClose;
    if (doClose || IsKeyPressed(KEY_ESCAPE)) {
        doClose = false;
        app_close_market(app);
        return;
    }

    CLAY({ .id = CLAY_ID("MarketShade"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20 },
           .layout = { .sizing = { CLAY_SIZING_FIXED(sw), CLAY_SIZING_FIXED(sh) },
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = { 20, 23, 30, 150 } }) {
        CLAY({ .id = CLAY_ID("Market"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(fminf(1760, sw - 40)), CLAY_SIZING_FIXED(fminf(1000, sh - 40)) },
                           .padding = CLAY_PADDING_ALL(24), .childGap = 16, .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(14),
               .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            /* Header */
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 16, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY({ .layout = { .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    ui_section_title("MARKET");
                    CLAY_TEXT(ui_str(city->name), ui_text(FONT_BOLD, 32, NORD6));
                }
                CLAY({ .layout = { .padding = { 12, 12, 6, 6 }, .childGap = 8, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                       .backgroundColor = cca(realm->color, 40), .cornerRadius = CLAY_CORNER_RADIUS(8) }) {
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10) } },
                           .backgroundColor = cc(realm->color), .cornerRadius = CLAY_CORNER_RADIUS(5) }) {}
                    CLAY_TEXT(ui_str(realm->name), ui_text(FONT_MEDIUM, 16, realm->color));
                }
                ui_spacer();
                int toMarket = city_days_to_market(w, app->market.city, app->player.day);
                if (toMarket == 0) {
                    CLAY({ .layout = { .padding = { 10, 10, 4, 4 } }, .backgroundColor = cca(NORD13, 45), .cornerRadius = CLAY_CORNER_RADIUS(6) }) {
                        CLAY_TEXT(CLAY_STRING("Market day"), ui_text(FONT_BOLD, 15, NORD13));
                    }
                }
                CLAY_TEXT(ui_fmt("%s, day %d", weekday_name(world_weekday(app->player.day)), app->player.day), ui_text(FONT_MEDIUM, 17, NORD4));
                ui_control("MarketClose", 0, CTRL_BUTTON, "Leave market", &doClose, 170, 44, false);
            }
            stall_row(app);
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1) } }, .backgroundColor = cc(NORD2) }) {}
            trade_area(app);
            /* Footer */
            if (app->market.status[0])
                CLAY_TEXT(ui_str(app->market.status), ui_text(FONT_MEDIUM, 16, GOOD_BADGE));
        }
        tooltip(app);
    }
}
