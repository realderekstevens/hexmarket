/* world_wasteland.c - Texas about 25 years after the bombs, for Apocalypse
 * Trader Tycoon: six invented factions, the towns that are left, and where
 * the goods come from. The land itself is wasteland.c's. */
#include "law.h"
#include "wasteland.h"
#include "world.h"

#include <stddef.h>

#define B(t, p) { TAG_##t, p }
#define END_BIAS { -1, 0 }

enum { W_COOP, W_GULF, W_PINEY, W_WIND, W_RIO, W_PERMIAN,
       W_SOONER, W_DESERT, W_BAYOU, W_OZARK, W_COUNT };     /* the last four over the line */

/* look: a portrait style (looks.c, in Earth's realm order). Then the toll,
 * d per 40 miles (TRAVEL_TOLL_KM) of pavement. */
static const RealmDef FACTIONS[W_COUNT] = {
    [W_COOP] = { "Hill Country Co-op", { 163, 190, 120, 255 },
        { B(CAR_PART, 15), B(FUEL, 20), B(MEDICINE, 10) },
        { "Dale", "Marisol", "Wyatt", "June", "Travis", "Opal", "Hector", "Loretta", "Beau", "Ximena", "Clint", "Dolly" }, R_ENGLAND, 3, 0 },
    [W_GULF] = { "Gulf Crews", { 94, 178, 172, 255 },
        { B(FOOD, 20), B(DRINK, 20), B(CLOTH, 10) },
        { "Thibaut", "Linh", "Marcus", "Celeste", "Duc", "Renee", "Boone", "Odette", "Tran", "Gus", "Mabel", "Otis" }, R_FRANCE, 4, 0 },
    [W_PINEY] = { "Piney Woods Outfit", { 176, 142, 200, 255 },
        { B(ELECTRONICS, 20), B(MEDICINE, 15), B(LUXURY, 10) },
        { "Earl", "Nadine", "Cletus", "Ruby", "Jasper", "Hattie", "Leon", "Birdie", "Amos", "Pearl", "Royce", "Willa" }, R_HRE, 3, 0 },
    [W_WIND] = { "Panhandle Wind Company", { 129, 172, 214, 255 },
        { B(FOOD, 20), B(DRINK, 15), B(CAR_PART, 15) },
        { "Gale", "Buster", "Norma", "Dwight", "Wendy", "Floyd", "Rosa", "Harlan", "Skye", "Vernon", "Tammy", "Cruz" }, R_ENGLAND, 4, 0 },
    [W_RIO] = { "Rio Traders", { 235, 180, 100, 255 },
        { B(ELECTRONICS, 15), B(METAL, 20), B(FUEL, 15) },
        { "Joaquin", "Luz", "Chuy", "Esperanza", "Memo", "Paloma", "Rafael", "Graciela", "Beto", "Ines", "Tavo", "Carmen" }, R_ITALY, 3, 0 },
    [W_PERMIAN] = { "Permian Riders", { 214, 110, 90, 255 },
        { B(DRINK, 25), B(FOOD, 20), B(BOOK, 10) },
        { "Slim", "Dusty", "Roxanne", "Tex", "Juanita", "Hoss", "Billie", "Rusty", "Faye", "Cash", "Maybelle", "Diego" }, R_FRANCE, 5, 0 },
    [W_SOONER] = { "Sooner Salvage", { 222, 150, 90, 255 },
        { B(FOOD, 20), B(DRINK, 20), B(CLOTH, 15) },
        { "Woody", "Reba", "Garth", "Wilma", "Otto", "Vince", "Lottie", "Merle", "Patty", "Troy", "Oleta", "Dewey" }, R_ENGLAND, 4, 0 },
    [W_DESERT] = { "High Desert Union", { 104, 186, 196, 255 },
        { B(FUEL, 30), B(FOOD, 25), B(DRINK, 25) },
        { "Consuelo", "Walt", "Ansel", "Georgia", "Benito", "Jesse", "Pilar", "Ezra", "Saul", "Lupe", "Orlando", "Mesa" }, R_ITALY, 5, 0 },
    [W_BAYOU] = { "Bayou Parishes", { 128, 168, 104, 255 },
        { B(CAR_PART, 25), B(ELECTRONICS, 25), B(METAL, 15) },
        { "Beauregard", "Clothilde", "Remy", "Evangeline", "Antoine", "Zelda", "Hippolyte", "Fleur", "Alcide", "Mirelle", "Gaston", "Delphine" }, R_FRANCE, 4, 0 },
    [W_OZARK] = { "Ozark Hollers", { 198, 122, 146, 255 },
        { B(ELECTRONICS, 25), B(FUEL, 20), B(LUXURY, 20) },
        { "Jedediah", "Maude", "Silas", "Clementine", "Abner", "Tulip", "Virgil", "Hazel", "Homer", "Iva", "Orval", "Bess" }, R_HRE, 3, 0 },
};

/* No populations yet: the townspeople's classes are the Hanse's, not these. */
static const CityDef TOWNS[] = {
    { "Austin",         30.27f,  -97.74f, W_COOP, true },
    { "Wacko",          31.55f,  -97.15f, W_COOP },             /* Waco */
    { "Old College",    30.63f,  -96.33f, W_COOP },             /* College Station */
    { "Fritztown",      30.27f,  -98.87f, W_COOP },             /* Fredericksburg */
    { "Junk Junction",  30.49f,  -99.77f, W_COOP },             /* Junction */
    { "Corpse Christi", 27.78f,  -97.42f, W_GULF, true },
    { "Galvatown",      29.32f,  -94.90f, W_GULF },             /* Galveston Bay */
    { "Bogmont",        30.08f,  -94.13f, W_GULF },             /* Beaumont */
    { "Victory",        28.81f,  -97.00f, W_GULF },             /* Victoria */
    { "Tyler's Rest",   32.35f,  -95.30f, W_PINEY, true },
    { "Texarkanada",    33.43f,  -94.08f, W_PINEY },
    { "Nac",            31.60f,  -94.66f, W_PINEY },            /* Nacogdoches */
    { "Dustbock",       33.58f, -101.86f, W_WIND, true },       /* Lubbock */
    { "Dalheart",       36.06f, -102.52f, W_WIND },
    { "Childless",      34.43f, -100.20f, W_WIND },             /* Childress */
    { "Wichita Fell",   33.91f,  -98.49f, W_WIND },
    { "Last Laredo",    27.53f,  -99.47f, W_RIO, true },
    { "Dry Rio",        29.37f, -100.90f, W_RIO },              /* Del Rio */
    { "Brownsvale",     25.95f,  -97.49f, W_RIO },
    { "Oddessa",        31.85f, -102.37f, W_PERMIAN, true },
    { "Big Drip",       32.25f, -101.48f, W_PERMIAN },          /* Big Spring */
    { "Saint Angelo",   31.46f, -100.44f, W_PERMIAN },
    { "Fort Stocked",   30.89f, -102.88f, W_PERMIAN },          /* Fort Stockton */
    { "Marfa Lights",   30.31f, -104.02f, W_PERMIAN },
    /* Over the line. New towns go last: saves count on the order of the first 24. */
    { "Tulsa Crude",    36.15f,  -95.99f, W_SOONER, true },     /* Tulsa */
    { "Lawless",        34.60f,  -98.40f, W_SOONER },           /* Lawton */
    { "Ardless",        34.17f,  -97.13f, W_SOONER },           /* Ardmore */
    { "Enid Still",     36.40f,  -97.88f, W_SOONER },
    { "McAlarmed",      34.93f,  -95.77f, W_SOONER },           /* McAlester */
    { "Gumption",       36.68f, -101.48f, W_SOONER },           /* Guymon */
    { "Santa Fade",     35.69f, -105.94f, W_DESERT, true },     /* Santa Fe */
    { "Still Roswell",  33.39f, -104.52f, W_DESERT },
    { "Last Cruces",    32.31f, -106.78f, W_DESERT },           /* Las Cruces */
    { "Gallop",         35.53f, -108.74f, W_DESERT },           /* Gallup */
    { "Cloven",         34.40f, -103.20f, W_DESERT },           /* Clovis */
    { "Carlsbroke",     32.42f, -104.23f, W_DESERT },           /* Carlsbad */
    { "Baton Rust",     30.45f,  -91.15f, W_BAYOU, true },      /* Baton Rouge */
    { "Laughayette",    30.22f,  -92.02f, W_BAYOU },            /* Lafayette */
    { "Lake Char",      30.23f,  -93.20f, W_BAYOU },            /* Lake Charles */
    { "Moanroe",        32.51f,  -92.10f, W_BAYOU },            /* Monroe */
    { "Alexandrust",    31.30f,  -92.45f, W_BAYOU },            /* Alexandria */
    { "Fadeville",      36.06f,  -94.17f, W_OZARK, true },      /* Fayetteville */
    { "Fort Smithereens", 35.39f, -94.40f, W_OZARK },           /* Fort Smith */
    { "Too Hot Springs", 34.50f, -93.05f, W_OZARK },            /* Hot Springs */
    { "Jonesborrow",    35.84f,  -90.70f, W_OZARK },            /* Jonesboro */
    { "Pine Bluffing",  34.22f,  -92.00f, W_OZARK },            /* Pine Bluff */
};

/* The crews tax gas on the way out; the Wind Company keeps its panels. */
static const ExportDef EXPORTS[] = {
    { W_GULF, GOOD_GASOLINE, 20 },
    { W_WIND, GOOD_SOLAR,    LAW_EXPORT_BANNED },
};

/* Days per level-5 tile by dirt bike (a level 12 hex is 1/128 of that):
 * about 200 km a day on pavement. Hot zones are only entered on purpose
 * (TRAVEL_HOT, with iodine: ride.h); craters not at all. */
static const float TILE_DAYS[TERRAIN_COUNT] = {
    [TERRAIN_DEEP_SEA] = -1, [TERRAIN_SEA] = -1, [TERRAIN_SHALLOWS] = -1, [TERRAIN_SEA_ICE] = -1, [TERRAIN_LAKE] = -1,
    [TERRAIN_HIGHWAY] = 1.05f, [TERRAIN_DIRT_ROAD] = 1.35f, [TERRAIN_RUINS] = 1.6f,
    [TERRAIN_PLAINS] = 2.0f, [TERRAIN_STEPPE] = 2.0f, [TERRAIN_HEATH] = 2.4f, [TERRAIN_SCORCHED] = 2.4f,
    [TERRAIN_DESERT] = 2.6f, [TERRAIN_FOREST] = 3.0f, [TERRAIN_HILLS] = 3.2f, [TERRAIN_MARSH] = 4.5f, [TERRAIN_MOUNTAINS] = 5.0f,
    [TERRAIN_JUNGLE] = 3.0f, [TERRAIN_TUNDRA] = 3.0f, [TERRAIN_SNOW] = -1,
    [TERRAIN_HOT_ZONE] = 1.8f, [TERRAIN_CRATER] = -1,
};

const WorldDef WORLD_WASTELAND = {
    "Apocalypse Trader Tycoon",
    FACTIONS, W_COUNT,
    TOWNS, (int)(sizeof TOWNS / sizeof TOWNS[0]),
    NULL, 0,
    .realmReachDeg = 2.6f,
    .id = WORLD_ID_WASTELAND, .key = "wasteland", .start = "Austin",
    .startDay = 60, .startYear = 2071,      /* 1 March */
    .shipOnlySea = true,
    .exports = EXPORTS, .exportCount = (int)(sizeof EXPORTS / sizeof EXPORTS[0]),
    .level = 12,
    .box = { 25.0f, 37.7f, -109.8f, -88.0f },
    .keep = frontier_land, .seaRing = 20, .dress = wasteland_dress,
    .tileDays = TILE_DAYS,
    .tradeBook = TRADES_WASTELAND,
    .outfit = { { GOOD_SPARK_PLUGS, 3 }, { GOOD_CANNED_FOOD, 2 } },
    .origin = {
        [GOOD_PENNY] = NO_REALM,            /* loose rounds: everybody's small change */
        [GOOD_GROAT ... GOOD_FLEMISH_GROAT] = NOT_IN_WORLD,
        [GOOD_BATTERY] = NO_REALM, [GOOD_SILVER_DOLLAR] = NO_REALM,
        [GOOD_SCRAP] = W_PERMIAN,
        [GOOD_COPPER_WIRE] = W_WIND,
        [GOOD_CIRCUITS] = W_WIND,
        [GOOD_SOLAR] = W_WIND,
        [GOOD_ALTERNATOR] = W_PERMIAN,
        [GOOD_RADIATOR] = W_PERMIAN,
        [GOOD_SPARK_PLUGS] = W_PERMIAN,
        [GOOD_CARBURETOR] = W_PINEY,
        [GOOD_TIRES] = W_GULF,
        [GOOD_STEERING_WHEEL] = NO_REALM,
        [GOOD_HAND_TOOLS] = W_PINEY,
        [GOOD_DUCT_TAPE] = W_GULF,
        [GOOD_GASOLINE] = W_GULF,
        [GOOD_CANNED_FOOD] = NO_REALM,
        [GOOD_CORN] = W_COOP,
        [GOOD_WATER] = NO_REALM,
        [GOOD_WHISKEY] = W_COOP,
        [GOOD_COFFEE] = W_RIO,
        [GOOD_ANTIBIOTICS] = W_RIO,
        [GOOD_IODINE] = W_GULF,
        [GOOD_SEEDS] = W_COOP,
        [GOOD_JEANS] = W_RIO,
        [GOOD_LEATHER_JACKET] = W_PERMIAN,
        [GOOD_RIFLE] = W_PINEY,
        [GOOD_PAPERBACKS] = W_PINEY,
        [GOOD_MANUALS] = NO_REALM,
        [GOOD_GUITAR] = W_COOP,
        [GOOD_DIRT_BIKE] = NOT_IN_WORLD,    /* vehicles are bought from dealers (fleet.h) */
    },
};
