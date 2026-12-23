/* ui_home.c - the lockup and garage window: buying them, and moving goods
 * between them and what you carry. */
#include "ui_home.h"
#include "icons.h"
#include "sfx.h"

#include <math.h>

static void store_side(App *app, bool store, float width, float height)
{
    Player *p = &app->player;
    const Inventory *inv = store ? &p->base.store : &p->inv;
    float weight = inv_weight(inv);
    int cap = store ? BASES[p->base.level].store : inv_capacity(inv);
    CLAY({ .id = Clay_GetElementId(ui_str(store ? "HomeStore" : "HomePack")),
           .layout = { .sizing = { CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height) }, .padding = CLAY_PADDING_ALL(16), .childGap = 6,
                       .layoutDirection = CLAY_TOP_TO_BOTTOM },
           .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() },
           .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10) }) {
        CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 0, 0, 0, 6 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
            ui_section_title(store ? "IN STORE" : "WITH YOU");
            ui_spacer();
            CLAY_TEXT(ui_fmt("%.0f of %d lb", weight, cap), ui_text(FONT_MEDIUM, 15, weight > cap ? NORD11 : dim(NORD4, 180)));
        }
        int shown = 0;
        for (int g = 0; g < GOOD_COUNT; g++) {
            if (inv->count[g] <= 0 || good_is_coin(g) || GOODS[g].carry > 0) continue;
            shown++;
            Clay_ElementId id = Clay_GetElementIdWithIndex(ui_str(store ? "HomeOut" : "HomeIn"), (uint32_t)g);
            bool hover = ui_hovered(id);
            int best = 0;
            for (int t = 1; t < TIER_COUNT; t++) if (inv_tier(inv, g, t) > 0) best = t;
            CLAY({ .id = id,
                   .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = { 8, 10, 4, 4 }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                   .backgroundColor = cc(hover ? NORD2 : NORD1), .cornerRadius = CLAY_CORNER_RADIUS(6) }) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_FIXED(34), CLAY_SIZING_FIXED(34) } }, .image = { .imageData = (void *)icon_image(g) } }) {}
                CLAY_TEXT(ui_str(GOODS[g].name), ui_text(FONT_MEDIUM, 15, best ? tier_color(best) : NORD6));
                ui_spacer();
                CLAY_TEXT(ui_fmt("%d", inv->count[g]), ui_text(FONT_BOLD, 15, NORD6));
            }
            if (ui_clicked(id)) {
                int n = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) ? inv->count[g] : IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT) ? 5 : 1;
                if (base_move(p, g, n, !store)) sfx_play_good(g, 0.7f, 1.0f);
                else { sfx_play(SFX_REFUSE, 0.7f, 1.0f); app_log(app, store ? "No room for that with you." : "The %s is full.", TextToLower(BASES[p->base.level].name)); }
                if (p->inv.pack) pack_sync(&p->pack, &p->inv);
            }
        }
        if (!shown) CLAY_TEXT(store ? CLAY_STRING("Bare shelves.") : CLAY_STRING("Nothing in your pack."), ui_text(FONT_REGULAR, 15, dim(NORD4, 130)));
    }
}

void ui_home_layout(App *app)
{
    Player *p = &app->player;
    static bool buy;
    if (buy) { buy = false; app_buy_base(app); }
    if (IsKeyPressed(KEY_ESCAPE) || !base_here(&app->world, p) || app->journey.active) app->homeOpen = false;
    if (!app->homeOpen) { app_save(app); return; }
    float sw = GetScreenWidth() / app->uiScale, sh = GetScreenHeight() / app->uiScale;
    float cardW = fminf(1040, sw - 40), sideW = (cardW - 48 - 16) / 2;
    const BaseDef *has = &BASES[p->base.level], *next = p->base.level < BASE_GARAGE ? &BASES[p->base.level + 1] : NULL;
    CLAY({ .id = CLAY_ID("HomeShade"),
           .floating = { .attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = 20 },
           .layout = { .sizing = { CLAY_SIZING_FIXED(sw), CLAY_SIZING_FIXED(sh) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
           .backgroundColor = { 14, 13, 14, 150 } }) {
        CLAY({ .id = CLAY_ID("Home"),
               .layout = { .sizing = { CLAY_SIZING_FIXED(cardW), CLAY_SIZING_FIT(0) }, .padding = CLAY_PADDING_ALL(24), .childGap = 16, .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cc(NORD0), .cornerRadius = CLAY_CORNER_RADIUS(14),
               .border = { .color = cc(NORD3), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
                CLAY({ .layout = { .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                    ui_section_title("AUSTIN");
                    CLAY_TEXT(p->base.level ? ui_fmt("Your %s", TextToLower(has->name)) : CLAY_STRING("A place of your own"), ui_text(FONT_BOLD, 28, NORD6));
                }
                ui_spacer();
                ui_control("HomeClose", 0, CTRL_TOGGLE, "Close", &app->homeOpen, 110, 40, false);
            }
            if (p->base.level) {
                CLAY({ .layout = { .childGap = 16 } }) {
                    store_side(app, false, sideW, fminf(440, sh - 380));
                    store_side(app, true, sideW, fminf(440, sh - 380));
                }
                CLAY_TEXT(CLAY_STRING("Click to move one, Shift for five, Ctrl for all. In the Austin market you can sell straight from here."),
                          ui_text(FONT_REGULAR, 14, dim(NORD4, 140)));
            }
            if (next) {
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .padding = CLAY_PADDING_ALL(16), .childGap = 16, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                       .backgroundColor = cc(NORD1), .cornerRadius = CLAY_CORNER_RADIUS(10) }) {
                    CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childGap = 4, .layoutDirection = CLAY_TOP_TO_BOTTOM } }) {
                        CLAY_TEXT(ui_str(next->name), ui_text(FONT_BOLD, 18, NORD6));
                        CLAY_TEXT(ui_str(next->about), ui_text_wrap(FONT_REGULAR, 15, NORD4));
                        CLAY_TEXT(ui_fmt("Stores %s · parks %d", ui_thousands(next->store, " lb").chars, next->spaces), ui_text(FONT_MEDIUM, 15, NORD8));
                    }
                    bool poor = inv_purse(&p->inv) < next->price;
                    ui_control("HomeBuy", 0, CTRL_BUTTON, ui_fmt("%s (%s)", poor ? "Costs" : "Buy it", ui_thousands(next->price, " d").chars).chars, &buy, 210, 46, poor);
                }
            }
        }
    }
}
