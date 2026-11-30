/* main.c - Hexmarket entry point: window, main loop, frame order. */
#include "app.h"
#include "ui.h"
#include "theme.h"
#include "earth.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

void app_log(App *app, const char *fmt, ...)
{
    char *dst = app->log.lines[app->log.count % LOG_LINES];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(dst, sizeof(app->log.lines[0]), fmt, ap);
    va_end(ap);
    app->log.count++;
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

    static App app; /* large; keep it off the stack */
    if (!world_build_earth(&app.world, 5, 1.0f)) {
        TraceLog(LOG_ERROR, "Failed to build the world");
        CloseWindow();
        return 1;
    }
    globe_init(&app.globe, &app.world);
    ui_init(&app);

    app.player = (Player){ .gold = 500, .day = 1, .cargo = 0, .cargoMax = 20, .tile = -1 };
    for (int c = 0; c < app.world.cityCount; c++)
        if (TextIsEqual(app.world.cities[c].name, "Constantinople")) app.player.tile = app.world.cities[c].tile;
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
    int frame = 0;

    while (!WindowShouldClose()) {
        if (shotPath && ++frame == 30) {
            TakeScreenshot(shotPath);
            break;
        }
        float dt = GetFrameTime();
        if (IsKeyPressed(KEY_F11)) ToggleBorderlessWindowed();
        if (IsKeyPressed(KEY_TAB)) app.sidePanelOpen = !app.sidePanelOpen;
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
