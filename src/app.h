/* app.h - top-level game state shared by the screens and the UI. */
#ifndef APP_H
#define APP_H

#include <stdbool.h>
#include "dig.h"
#include "law.h"
#include "raylib.h"
#include "world.h"
#include "globe.h"
#include "goods.h"
#include "trade.h"
#include "travel.h"
#include "ride.h"
#include "base.h"
#include "fleet.h"
#include "scavenge.h"
#include "player.h"
#include "haggle.h"

#define LOG_LINES 32

typedef struct MessageLog {
    char lines[LOG_LINES][128];
    int count;              /* total ever written; newest at (count-1) % LOG_LINES */
} MessageLog;

typedef struct Market {
    bool open;
    int city;               /* index into World.cities */
    int npc;                /* index into World.npcs, -1 = none chosen */
    Basket basket;
    char status[320];       /* last deal result / hint */

    Haggle haggle;          /* haggling over the current basket */
    int offer;              /* what you'd pay (negative = receive) */
    uint32_t basketSig;     /* haggling resets when the basket changes */
    int haggleNpc;
    char npcLine[320];      /* the trader's last words */
    double npcLineAt;       /* when they said it (GetTime), for the speech flash */
    int haggleLog[8];       /* this haggle's offers and counters, alternating (you first) */
    int haggleLogN;
    int patienceMax;        /* their patience when this haggle began */
    Inventory concealed;    /* your goods kept out of sight this visit */
#define MARKET_FROM_BASE MAX_SHIPS
    int from;               /* trading from: -1 the caravan, else this ship's hold, or your place in Austin */
    Inventory store;        /* from a hold: its goods and your purse (app_market_inventory) */
} Market;

typedef struct Journey {
    Route plan;             /* preview from the caravan to the selected tile */
    int planTarget;         /* tile the plan was computed for, -1 = none */
    bool planOk;
    Route hotPlan;          /* the wasteland: the way through the hot zones, if that's shorter */
    bool hotOk;
    bool pushing;           /* the hex being crossed is pushed or walked */
    float gasStart;         /* gas in the tank and cans at departure */

    bool active;            /* caravan is on the move */
    Route trip;
    int index;              /* trip.tiles[index] is the last tile reached */
    float progress;         /* 0..1 towards the next tile */
    float daysSpent;
    int startDay;
    int perDay;             /* provisions per day, fixed at departure */
    int paid;               /* provisions paid so far */
    int ship;               /* sailing aboard this ship of yours, -1 = by land */
    int wagesPaid;          /* crew wages paid on this voyage */

    /* Voyages from here to planTarget, one per ship lying where you are. */
    Route shipPlan[MAX_SHIPS];
    bool shipPlanOk[MAX_SHIPS];
} Journey;

typedef enum Screen { SCREEN_SPLASH, SCREEN_TITLE, SCREEN_GAME, SCREEN_OPTIONS, SCREEN_MAPS, SCREEN_NEWGAME } Screen;

/* Saved in settings.ini next to the saves. */
typedef struct Settings {
    int earthLevel;         /* detail of the trading map: 5..8 */
    int textSize;           /* 0 normal, 1 large, 2 larger */
    bool showFps;
    bool fullscreen;
    bool intro;             /* play the raylib / Clay / raygui intro at startup */
    bool traders3d;         /* 3D traders in the market, else the pixel portraits */
    int world;              /* map index of the last world played (default: the Hanse) */
    int palette;            /* PaletteId: Nord (default), Blue, Green, Black */
    bool sound;             /* sound effects */
} Settings;

/* Maps on the title screen. The first is the trading game; the others are
 * explore-only terrain maps for testing how far the hex grid scales. */
typedef struct MapDef {
    const char *name;
    const char *blurb;
    int level;
    WorldDetail detail;
    const MapRegion *region;    /* regional map: camera stays over this area */
    const struct WorldDef *world;   /* a regional world to build on this map (towns, realms, traders) */
} MapDef;

extern MapDef MAPS[];
extern const int MAP_COUNT;
extern const MapRegion REGION_HRE, REGION_HANSE, REGION_JAPAN, REGION_TEXAS, REGION_WASTELAND;   /* regions.c */

typedef struct App {
    Screen screen;
    bool quit;
    bool noSave;            /* screenshot runs never touch the real save */
    bool hasSave;           /* a saved game exists (enables Continue) */
    char saveSummary[96];   /* "Day 42 in Venice" */

    Settings settings;
    int mapLoaded;          /* index into MAPS of the world in memory */
    int loadedLevel;        /* its level (the trading map's level is a setting) */
    int mapSelected;        /* highlighted on the title screen */
    bool viewOnly;          /* exploring a test map: no trading, no saves */
    float buildSeconds, meshSeconds;  /* how long the loaded map took */

    World world;            /* the active world; more can be added later */
    Globe globe;
    Player player;
    MessageLog log;
    Market market;
    Journey journey;
    int startCity;          /* New game: the wasteland town to begin in (0 = its first, Austin) */
    int cargoShip;          /* the Cargo window is open for this ship, -1 = closed */
    int seasonDay;          /* seasons announced up to this day */
    int tradeNews;          /* the last shipment told of (shipping_news), -1 = none */
    int priceNews[16];      /* each realm's price index announced, in steps of 5 */
    int8_t roadNews[16];    /* each realm's road state announced (RoadState, -1 = no roads) */
    bool fleetOpen;         /* the Vehicle window (ui_fleet.c) */
    bool homeOpen;          /* your place in Austin (ui_home.c) */
    bool packOpen;          /* the Pack window (ui_pack.c) */
    bool haulOpen;          /* the finds from a search are laid out (haulSite) */
    int haulSite;
    bool digOpen;           /* digging by hand at haulSite; finds go into haul as they turn up */
    Dig dig;
    Inventory haul;         /* what's still on the ground */
    bool realmsOpen;        /* the Realms window */
    bool collectionOpen;    /* the Collection book */
    bool townOpen;          /* the Town screen, for the selected town */
    /* The market day's traders, in the random order they come to you; kept
     * for the day, so leaving and coming back picks up where you were. */
    int queueCity;          /* city + 1, 0 = none */
    int queueDay;
    int queue[48];
    int queueN, queuePos;
    bool sceneOpen;         /* a cutscene is playing (ui_scene.c) */
    int sceneSkip;          /* screenshots: lines to click through (first options) */
    int harvestYear;        /* the year whose good and poor works were announced */

    bool sidePanelOpen;
    bool logOpen;
    float splashTime;       /* seconds into the intro */
    float fade;             /* 1 = black, fading to 0 after the intro */

    Font fontRegular, fontMedium, fontBold;
    float uiScale;          /* window size relative to 1920x1080 */
} App;

void app_log(App *app, const char *fmt, ...);
void app_new_game(App *app);
void app_continue_game(App *app);
void app_to_title(App *app);
void app_load_map(App *app, int index);     /* rebuild world + globe (slow for big maps) */
void app_explore(App *app);                 /* enter the selected test map */
void app_open_options(App *app);
void app_close_options(App *app);           /* applies and saves settings */
void app_apply_settings(App *app);
void app_set_trading_level(App *app, int level);   /* pick the trading map's detail (5..8) */
void app_save(App *app);                    /* autosave; no-op outside a game */
void app_refresh_save_summary(App *app);   /* for the selected map */
bool app_map_playable(int index);           /* a trading world (Earth or a regional world), not a test map */
/* "Day 42 in Venice, with 900 d in your purse" for that map's save, if it has one. */
bool app_save_summary(const App *app, int index, char *out, int len);
int  app_player_city(const App *app);       /* city index the caravan is in, or -1 */
void app_open_market(App *app, int city);
void app_close_market(App *app);
/* The next trader in today's queue steps up (none left: market.npc = -1). */
void app_market_next(App *app);
/* What the market trades from: your caravan, or a ship's hold with your purse. */
Inventory *app_market_inventory(App *app);
void app_market_set_source(App *app, int ship);  /* -1 = the caravan; a ship lying in this town */
void app_market_commit(App *app);           /* write a hold's trades back (before saving) */
void app_open_cargo(App *app, int ship);    /* move goods between caravan and hold */
void app_start_journey(App *app);
void app_start_voyage(App *app, int ship);  /* sail the planned voyage aboard this ship */
/* Customs on setting out from the caravan's town for tile `dest`, aboard
 * `ship` (-1 = by land: the caravan only). */
struct Customs app_customs(const App *app, int dest, int ship);
void app_start_hot_journey(App *app);       /* the planned way through the green, taking iodine */
void app_search_site(App *app);             /* a day picking over the site you're at */
void app_dig_site(App *app);                /* the same day, digging by hand */
void app_finish_dig(App *app);              /* on to the finds */
void app_close_haul(App *app);              /* leave what's still on the ground */
void app_buy_base(App *app);                /* the lockup, then the garage */
void app_fill_tank(App *app);               /* at this town's pump */
void app_rest_day(App *app);
void app_buy_ship(App *app, int city, int type);    /* at the town's shipyard (VesselType) */
void app_sell_ship(App *app, int index);            /* to the yard where she lies */                /* wait a day where you are, paying provisions */
Vector3 app_caravan_position(const App *app);

#endif
