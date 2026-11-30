/* app.h - top-level game state shared by the screens and the UI. */
#ifndef APP_H
#define APP_H

#include <stdbool.h>
#include "raylib.h"
#include "world.h"
#include "globe.h"
#include "goods.h"
#include "trade.h"

#define LOG_LINES 32

typedef struct Player {
    Inventory inv;          /* goods and coins */
    int day;
    int tile;               /* where the caravan is */
} Player;

typedef struct MessageLog {
    char lines[LOG_LINES][128];
    int count;              /* total ever written; newest at (count-1) % LOG_LINES */
} MessageLog;

typedef struct Market {
    bool open;
    int city;               /* index into World.cities */
    int npc;                /* index into World.npcs, -1 = none chosen */
    Basket basket;
    char status[160];       /* last deal result / hint */
} Market;

typedef struct App {
    World world;            /* the active world; more can be added later */
    Globe globe;
    Player player;
    MessageLog log;
    Market market;

    bool sidePanelOpen;
    bool logOpen;

    Font fontRegular, fontMedium, fontBold;
    float uiScale;          /* window size relative to 1920x1080 */
} App;

void app_log(App *app, const char *fmt, ...);
int  app_player_city(const App *app);       /* city index the caravan is in, or -1 */
void app_open_market(App *app, int city);
void app_close_market(App *app);

#endif
