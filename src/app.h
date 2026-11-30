/* app.h - top-level game state shared by the screens and the UI. */
#ifndef APP_H
#define APP_H

#include <stdbool.h>
#include "raylib.h"
#include "world.h"
#include "globe.h"

#define LOG_LINES 32

typedef struct Player {
    int gold;
    int day;
    int cargo, cargoMax;
    int tile;               /* where the caravan is */
} Player;

typedef struct MessageLog {
    char lines[LOG_LINES][128];
    int count;              /* total ever written; newest at (count-1) % LOG_LINES */
} MessageLog;

typedef struct App {
    World world;            /* the active world; more can be added later */
    Globe globe;
    Player player;
    MessageLog log;

    bool sidePanelOpen;
    bool logOpen;

    Font fontRegular, fontMedium, fontBold;
    float uiScale;          /* window size relative to 1920x1080 */
} App;

void app_log(App *app, const char *fmt, ...);

#endif
