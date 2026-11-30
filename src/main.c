/* main.c - Hexmarket entry point: window, main loop, frame order. */
#include "app.h"
#include "ui.h"
#include "theme.h"
#include "earth.h"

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
    for (int i = 0; i < c->npcCount; i++) npc_restock(w, &w->npcs[c->firstNpc + i], app->player.day);
    memset(&app->market, 0, sizeof(app->market));
    app->market.open = true;
    app->market.city = city;
    app->market.npc = c->firstNpc;   /* start with the merchant */
    app_log(app, "You enter the market of %s.", c->name);
}

void app_close_market(App *app)
{
    app->market.open = false;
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
    } else {
        app_log(app, "Inspecting %s at %.1f°, %.1f°.", terrain_name(w->terrain[t]), w->lat[t], w->lon[t]);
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
    if (!world_build_earth(&app.world, 5, 1.0f, 1300u)) {
        TraceLog(LOG_ERROR, "Failed to build the world");
        CloseWindow();
        return 1;
    }
    globe_init(&app.globe, &app.world);
    ui_init(&app);

    /* Start with a packhorse, some coin and a little wool to sell. */
    app.player = (Player){ .day = 1, .tile = -1 };
    inv_set_purse(&app.player.inv, 600);
    app.player.inv.count[GOOD_PACKHORSE] = 1;
    app.player.inv.count[GOOD_RAW_WOOL] = 3;
    for (int c = 0; c < app.world.cityCount; c++)
        if (TextIsEqual(app.world.cities[c].name, "Constantinople")) app.player.tile = app.world.cities[c].tile;
    app.globe.selectedTile = app.player.tile; /* so "Enter market" is right there */
    app.sidePanelOpen = true;
    app.logOpen = true;
    app_log(&app, "Welcome to Hexmarket. %d tiles, %d cities, %d realms.", app.world.tileCount, app.world.cityCount, app.world.realmCount);
    app_log(&app, "Your caravan rests in Constantinople.");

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
        if (tile >= 0 && tile < app.world.tileCount) { app.globe.selectedTile = tile; on_selection(&app); }
    }
    /* HEXMARKET_MARKET=1 opens the market where the caravan stands, with a
     * sample basket, for screenshots. */
    if (getenv("HEXMARKET_MARKET") && app_player_city(&app) >= 0) {
        app_open_market(&app, app_player_city(&app));
        Npc *n = &app.world.npcs[app.market.npc];
        for (int g = COIN_COUNT; g < GOOD_COUNT; g++)
            if (n->stock.count[g]) { app.market.basket.buy[g] = 1; break; }
        app.market.basket.sell[GOOD_RAW_WOOL] = 2;
    }
    int frame = 0;

    while (!WindowShouldClose()) {
        if (shotPath && ++frame == 30) {
            TakeScreenshot(shotPath);
            break;
        }
        float dt = GetFrameTime();
        if (IsKeyPressed(KEY_F11)) ToggleBorderlessWindowed();
        if (IsKeyPressed(KEY_TAB) && !app.market.open) app.sidePanelOpen = !app.sidePanelOpen;
        /* Designed at 1920x1080. Height drives the scale; width only shrinks it for
         * narrow (tiled) windows, and never below a readable floor. */
        app.uiScale = fmaxf(0.62f, fminf(GetScreenHeight() / UI_REF_HEIGHT, GetScreenWidth() / 1440.0f));

        bool pointerOnUi = ui_begin_frame(&app);
        globe_update(&app.globe, &app.world, pointerOnUi, dt);
        if (app.globe.selectionChanged) on_selection(&app);

        BeginDrawing();
        ClearBackground(THEME_SPACE);
        globe_draw_background(&app.globe, &app.world);
        globe_draw(&app.globe, &app.world);
        globe_draw_labels(&app.globe, &app.world, app.fontMedium, app.fontBold, app.uiScale);
        ui_draw(&app);
        EndDrawing();
    }

    ui_shutdown();
    globe_unload(&app.globe);
    world_free(&app.world);
    CloseWindow();
    return 0;
}
