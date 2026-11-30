/* ui_market.c - the city market: pick a trader, build a basket, strike a deal. */
#include "ui_internal.h"
#include "npc.h"
#include "trade.h"

#include <math.h>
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

/* One clickable row in a goods list. Returns +n / -n when clicked. */
static int good_row(const char *idName, int g, int qty, Clay_String price, Color priceColor, int bias, int inBasket, bool enabled, bool buying)
{
    Clay_ElementId id = Clay_GetElementIdWithIndex(ui_str(idName), (uint32_t)g);
    bool hover = enabled && ui_hovered(id);
    Color bg = inBasket ? dim(NORD10, 70) : (hover ? NORD1 : dim(NORD1, 0));
    CLAY({ .id = id,
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(58) }, .padding = { 12, 12, 0, 0 }, .childGap = 10,
                       .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = cc(bg), .cornerRadius = CLAY_CORNER_RADIUS(6),
           .border = { .color = cca(NORD8, inBasket ? 200 : 0), .width = CLAY_BORDER_OUTSIDE(inBasket ? 1 : 0) } }) {
        /* Name on top; quantity and base value underneath. */
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 1, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
            CLAY({ .layout = { .childGap = 8, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY_TEXT(ui_str(GOODS[g].name), ui_text(FONT_MEDIUM, 16, enabled ? NORD6 : dim(NORD4, 110)));
                if (inBasket) CLAY_TEXT(ui_fmt("+%d", inBasket), ui_text(FONT_BOLD, 14, NORD8));
            }
            CLAY_TEXT(ui_fmt("× %d   ·   base %d d", qty, GOODS[g].value), ui_text(FONT_REGULAR, 13, dim(NORD4, 140)));
        }
        bias_badge(bias, buying);
        CLAY_TEXT(price, ui_text(FONT_BOLD, 17, priceColor));
    }
    if (!enabled) return 0;
    if (ui_clicked(id)) return step_amount();
    if (ui_right_clicked(id)) return -step_amount();
    return 0;
}

static void list_header(const char *title, Clay_String right)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
        ui_section_title(title);
        ui_spacer();
        CLAY_TEXT(right, ui_text(FONT_REGULAR, 14, dim(NORD4, 150)));
    }
}

static void trader_card(App *app, int npcIndex)
{
    World *w = &app->world;
    Npc *n = &w->npcs[npcIndex];
    Clay_ElementId id = Clay_GetElementIdWithIndex(CLAY_STRING("Trader"), (uint32_t)npcIndex);
    bool selected = app->market.npc == npcIndex;
    bool hover = ui_hovered(id);
    char likes[96], dislikes[96];
    npc_likes_text(w, n, likes, sizeof likes, dislikes, sizeof dislikes);

    CLAY({ .id = id,
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 14, 14, 12, 12 }, .childGap = 4,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = cc(selected ? NORD2 : (hover ? NORD1 : dim(NORD1, 120))), .cornerRadius = CLAY_CORNER_RADIUS(8),
           .border = { .color = cca(NORD8, selected ? 255 : 0), .width = CLAY_BORDER_OUTSIDE(selected ? 1 : 0) } }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            CLAY_TEXT(ui_str(n->name), ui_text(FONT_BOLD, 18, NORD6));
            ui_spacer();
            CLAY_TEXT(ui_str(profession_name(n->profession)), ui_text(FONT_REGULAR, 14, NORD8));
        }
        if (n->reputation > 0)
            CLAY_TEXT(ui_fmt("Reputation %d (%d%% better rates)", n->reputation, npc_rate_bonus(n)), ui_text(FONT_REGULAR, 13, NORD13));
        if (likes[0]) CLAY_TEXT(ui_fmt("Likes %s", likes), ui_text_wrap(FONT_REGULAR, 13, GOOD_BADGE));
        if (dislikes[0]) CLAY_TEXT(ui_fmt("Dislikes %s", dislikes), ui_text_wrap(FONT_REGULAR, 13, BAD_BADGE));
    }
    if (ui_clicked(id) && !selected) {
        app->market.npc = npcIndex;
        memset(&app->market.basket, 0, sizeof(app->market.basket));
        app->market.status[0] = 0;
    }
}

static void wares_column(App *app, Npc *n)
{
    World *w = &app->world;
    Basket *b = &app->market.basket;
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 8, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        list_header("THEIR WARES", CLAY_STRING("click to buy"));
        CLAY({ .id = CLAY_ID("WaresList"),
               .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
            int shown = 0;
            for (int g = COIN_COUNT; g < GOOD_COUNT; g++) {
                if (!n->stock.count[g]) continue;
                shown++;
                int d = good_row("Ware", g, n->stock.count[g] - b->buy[g], ui_thousands(npc_sell_price(w, n, g), " d"), NORD13,
                                 npc_bias(w, n, g), b->buy[g], true, true);
                b->buy[g] += d;
                if (b->buy[g] < 0) b->buy[g] = 0;
                if (b->buy[g] > n->stock.count[g]) b->buy[g] = n->stock.count[g];
            }
            if (!shown) CLAY_TEXT(CLAY_STRING("Sold out."), ui_text(FONT_REGULAR, 16, dim(NORD4, 140)));
        }
    }
}

static void pack_column(App *app, Npc *n)
{
    World *w = &app->world;
    Basket *b = &app->market.basket;
    Inventory *inv = &app->player.inv;
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 8, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        list_header("YOUR PACK", ui_fmt("load %.0f / %d", inv_weight(inv), inv_capacity(inv)));
        CLAY({ .id = CLAY_ID("PackList"),
               .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
            int shown = 0;
            for (int g = COIN_COUNT; g < GOOD_COUNT; g++) {
                if (!inv->count[g]) continue;
                shown++;
                bool buys = npc_will_buy(w, n, g);
                int d = good_row("Pack", g, inv->count[g] - b->sell[g],
                                 buys ? ui_thousands(npc_buy_price(w, n, g), " d") : CLAY_STRING("won't buy"),
                                 buys ? NORD13 : BAD_BADGE, npc_bias(w, n, g), b->sell[g], buys, false);
                b->sell[g] += d;
                if (b->sell[g] < 0) b->sell[g] = 0;
                if (b->sell[g] > inv->count[g]) b->sell[g] = inv->count[g];
            }
            if (!shown) CLAY_TEXT(CLAY_STRING("Your pack is empty."), ui_text(FONT_REGULAR, 16, dim(NORD4, 140)));
        }
    }
}

static void basket_lines(const char *title, const int *counts, const World *w, const Npc *n, bool buying, int *counts_mut)
{
    bool any = false;
    for (int g = COIN_COUNT; g < GOOD_COUNT; g++) if (counts[g]) any = true;
    if (!any) return;
    ui_section_title(title);
    for (int g = COIN_COUNT; g < GOOD_COUNT; g++) {
        if (!counts[g]) continue;
        int each = buying ? npc_sell_price(w, n, g) : npc_buy_price(w, n, g);
        Clay_ElementId id = Clay_GetElementIdWithIndex(ui_str(buying ? "BasketBuy" : "BasketSell"), (uint32_t)g);
        CLAY({ .id = id, .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 4, 4, 2, 2 } },
               .backgroundColor = cc(ui_hovered(id) ? NORD1 : dim(NORD1, 0)), .cornerRadius = CLAY_CORNER_RADIUS(4) }) {
            CLAY_TEXT(ui_fmt("%d × %s", counts[g], GOODS[g].name), ui_text(FONT_REGULAR, 15, NORD4));
            ui_spacer();
            CLAY_TEXT(ui_thousands(counts[g] * each, " d"), ui_text(FONT_MEDIUM, 15, NORD6));
        }
        if (ui_clicked(id) || ui_right_clicked(id)) counts_mut[g] = counts[g] > step_amount() ? counts[g] - step_amount() : 0;
    }
}

static void total_row(const char *label, Clay_String value, Color col, int size)
{
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
        CLAY_TEXT(ui_str(label), ui_text(FONT_REGULAR, size - 1, dim(NORD4, 170)));
        ui_spacer();
        CLAY_TEXT(value, ui_text(FONT_BOLD, size, col));
    }
}

static void deal_column(App *app, Npc *n)
{
    World *w = &app->world;
    Basket *b = &app->market.basket;
    static bool doDeal, doClear;

    if (doClear) { doClear = false; memset(b, 0, sizeof(*b)); app->market.status[0] = 0; }
    if (doDeal) {
        doDeal = false;
        Basket before = *b;
        DealQuote q;
        if (trade_execute(w, n, &app->player.inv, b, &q)) {
            int items = 0;
            for (int g = COIN_COUNT; g < GOOD_COUNT; g++) items += before.buy[g] + before.sell[g];
            if (q.net > 0) snprintf(app->market.status, sizeof app->market.status, "Deal! You paid %s %d d for %d item(s).", n->name, q.net, items);
            else if (q.net < 0) snprintf(app->market.status, sizeof app->market.status, "Deal! %s paid you %d d for %d item(s).", n->name, -q.net, items);
            else snprintf(app->market.status, sizeof app->market.status, "Deal! An even swap with %s.", n->name);
            app_log(app, "%s", app->market.status);
            app_save(app);
        }
    }

    DealQuote q = trade_quote(w, n, &app->player.inv, b);
    CLAY({ .id = CLAY_ID("DealColumn"),
           .layout = { .sizing = { CLAY_SIZING_GROW(260, 390), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(18), .childGap = 10,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10) }) {
        ui_section_title("YOUR OFFER");
        if (q.empty) {
            CLAY_TEXT(CLAY_STRING("Click their wares to buy and your pack to sell. Right-click puts one back; Shift moves five."),
                      CLAY_TEXT_CONFIG({ .fontId = FONT_REGULAR, .fontSize = 15, .lineHeight = 26, .textColor = cca(NORD4, 160) }));
        }
        basket_lines("BUYING", b->buy, w, n, true, b->buy);
        basket_lines("SELLING", b->sell, w, n, false, b->sell);
        ui_spacer();
        ui_divider();
        total_row("They ask", ui_thousands(q.buyTotal, " d"), NORD6, 16);
        total_row("They offer", ui_thousands(q.sellTotal, " d"), NORD6, 16);
        if (q.net >= 0) total_row("You pay", ui_thousands(q.net, " d"), q.playerCanPay ? NORD13 : BAD_BADGE, 20);
        else total_row("You receive", ui_thousands(-q.net, " d"), q.npcCanPay ? GOOD_BADGE : BAD_BADGE, 20);
        total_row("Load after", ui_fmt("%.0f / %d", q.weightAfter, q.capacityAfter), q.fits ? NORD4 : BAD_BADGE, 15);

        const char *problem = NULL;
        if (!q.empty) {
            if (q.refused) problem = "They refuse goods they dislike.";
            else if (!q.playerCanPay) problem = "You don't have enough coin.";
            else if (!q.npcCanPay) problem = "They can't afford that much.";
            else if (!q.fits) problem = "Too heavy. A packhorse would help.";
        }
        if (problem) CLAY_TEXT(ui_str(problem), ui_text(FONT_MEDIUM, 15, BAD_BADGE));

        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 10 } }) {
            ui_control("DealClear", 0, CTRL_BUTTON, "Clear", &doClear, 110, 48, q.empty);
            ui_control("DealGo", 0, CTRL_BUTTON, "Strike the deal", &doDeal, 0, 48, !q.ok);
        }
    }
}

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
    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 14, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 14, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            CLAY_TEXT(ui_str(n->name), ui_text(FONT_BOLD, 26, NORD6));
            CLAY_TEXT(ui_str(profession_name(n->profession)), ui_text(FONT_MEDIUM, 18, NORD8));
            ui_spacer();
            CLAY_TEXT(ui_fmt("Their purse %s", ui_thousands(inv_purse(&n->stock), " d").chars), ui_text(FONT_MEDIUM, 16, NORD13));
            int bonus = npc_rate_bonus(n);
            if (bonus > 0)
                CLAY_TEXT(ui_fmt("Reputation %d · rates %d%% better", n->reputation, bonus), ui_text(FONT_MEDIUM, 16, GOOD_BADGE));
            else
                CLAY_TEXT(CLAY_STRING("New customer"), ui_text(FONT_REGULAR, 16, dim(NORD4, 170)));
        }
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 16 } }) {
            wares_column(app, n);
            deal_column(app, n);
            pack_column(app, n);
        }
    }
}

bool ui_market_blocks_pointer(App *app) { return app->market.open; }

void ui_market_layout(App *app)
{
    World *w = &app->world;
    const City *city = &w->cities[app->market.city];
    const Realm *realm = &w->realms[city->realm];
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
               .layout = { .sizing = { CLAY_SIZING_FIXED(fminf(1640, sw - 40)), CLAY_SIZING_FIXED(fminf(920, sh - 40)) },
                           .padding = CLAY_PADDING_ALL(24), .childGap = 18, .layoutDirection = CLAY_TOP_TO_BOTTOM },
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
                CLAY_TEXT(ui_fmt("Day %d", app->player.day), ui_text(FONT_MEDIUM, 17, NORD4));
                CLAY_TEXT(ui_fmt("Your purse %s", ui_thousands(inv_purse(&app->player.inv), " d").chars), ui_text(FONT_BOLD, 17, NORD13));
                ui_control("MarketClose", 0, CTRL_BUTTON, "Leave market", &doClose, 170, 44, false);
            }
            /* Body */
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 18 } }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(220, 340), CLAY_SIZING_GROW(0) }, .childGap = 8, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    ui_section_title("TRADERS");
                    CLAY({ .id = CLAY_ID("TraderList"),
                           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childGap = 8, .layoutDirection = CLAY_TOP_TO_BOTTOM },
                           .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() } }) {
                        for (int i = 0; i < city->npcCount; i++) trader_card(app, city->firstNpc + i);
                    }
                }
                CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(1), CLAY_SIZING_GROW(0) } }, .backgroundColor = cc(NORD2) }) {}
                trade_area(app);
            }
            /* Footer */
            if (app->market.status[0])
                CLAY_TEXT(ui_str(app->market.status), ui_text(FONT_MEDIUM, 16, GOOD_BADGE));
        }
    }
}
