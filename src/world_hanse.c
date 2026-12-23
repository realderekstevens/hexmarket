/* world_hanse.c - the Hanse world, c. 1400: the Baltic and North Sea on the
 * level 9 regional map, its realms, trading towns and where goods come from.
 *
 * Simplifications: the Wendish towns were all within the Empire, but they
 * acted together as the League's core, so here they are their own realm;
 * Riga and Reval belonged to the Order's Livonian branch; Pskov had broken
 * away from Novgorod by 1348 but trades under it here. */
#include "law.h"
#include "world.h"

#include <stddef.h>

#define B(t, p) { TAG_##t, p }
#define END_BIAS { -1, 0 }

enum { H_WENDISH, H_EMPIRE, H_ORDER, H_KALMAR, H_NOVGOROD, H_ENGLAND, H_FLANDERS, H_COUNT };

/* look: the portrait style (looks.c's tables, in Earth's realm order). */
/* After each realm's portrait style: its road toll (d per 10 road tiles)
 * and road care (the repair its roads drift to). The Wendish towns and the
 * Order kept their roads; the Empire's Hellweg had a toll at every turn;
 * Novgorod's road to Pskov was a track through forest and bog. */
static const RealmDef REALMS[H_COUNT] = {
    [H_WENDISH] = { "Lübeck and the Wendish towns", { 214, 120, 104, 255 },
        { B(SPICE, 20), B(CLOTH, 15), B(FUR, 10) },
        { "Hinrik", "Gesche", "Johann", "Taleke", "Hermen", "Wobbeke", "Bertolt", "Grete", "Godeke", "Abelke", "Tidemann", "Mette" },
        R_HRE, 2, 1.0f },
    [H_EMPIRE] = { "Holy Roman Empire", { 235, 203, 139, 255 },
        { B(FOOD, 15), B(FUR, 20), END_BIAS },
        { "Gerhard", "Fygen", "Heinrich", "Bela", "Werner", "Druitgin", "Arnold", "Grietgin", "Konrad", "Lysbeth", "Everhard", "Katharina" },
        R_HRE, 4, 0.7f },
    [H_ORDER] = { "Teutonic Order", { 196, 200, 210, 255 },
        { B(CLOTH, 20), B(SPICE, 15), B(DRINK, 10) },
        { "Niclos", "Dorothea", "Hannus", "Barbara", "Mattis", "Gertrud", "Peter", "Margaretha", "Jorge", "Ursula", "Kunz", "Anna" },
        R_HRE, 2, 0.95f },
    [H_KALMAR] = { "Kalmar Union", { 110, 150, 196, 255 },
        { B(FOOD, 20), B(DRINK, 20), B(CLOTH, 15) },
        { "Erik", "Kristin", "Olav", "Ingeborg", "Niels", "Margrete", "Sven", "Cecilie", "Magnus", "Birgitta", "Peder", "Karin" },
        R_ENGLAND, 2, 0.6f },
    [H_NOVGOROD] = { "Novgorod", { 163, 190, 140, 255 },
        { B(CLOTH, 25), B(METAL, 20), B(DRINK, 10) },
        { "Ivan", "Marfa", "Fyodor", "Anastasia", "Grigory", "Evfimia", "Onisifor", "Ulyana", "Yakov", "Fevronia", "Dmitry", "Agafya" },
        R_HORDE, 3, 0.3f },
    [H_ENGLAND] = { "Kingdom of England", { 191, 97, 106, 255 },
        { B(FUR, 20), B(TIMBER, 15), B(SPICE, 15) },
        { "John", "Alice", "William", "Joan", "Thomas", "Agnes", "Richard", "Margery", "Robert", "Isabel", "Henry", "Matilda" },
        R_ENGLAND, 2, 0.8f },
    [H_FLANDERS] = { "County of Flanders", { 180, 142, 173, 255 },
        { B(FOOD, 20), B(FUR, 15), B(TIMBER, 10) },
        { "Jan", "Margriete", "Pieter", "Kateline", "Gillis", "Lysbette", "Boudin", "Beatrijs", "Willem", "Aechte", "Jacob", "Marie" },
        R_FRANCE, 3, 0.9f },
};

/* The last fields: which vessels the town's shipyard builds (cogs at the
 * Baltic and North Sea ports, barges on the rivers), and the four Kontore,
 * the League's privileged trading posts abroad. */
/* Populations c. 1400, rounded: middle figures from the usual estimates
 * (Bairoch, Batou and Chèvre's European city populations; Chandler; Philippe
 * Dollinger's The German Hansa), with the range in each comment. Medieval
 * figures are uncertain by a quarter either way; the order matters more
 * than the numbers. */
static const CityDef CITIES[] = {
    { "Lübeck",      53.87f, 10.69f, H_WENDISH, true, YARD_COG | YARD_BARGE, false, 22000 },   /* 20-25k */
    { "Hamburg",     53.55f, 9.99f, H_WENDISH, false, YARD_COG | YARD_BARGE, false, 16000 },   /* 14-18k */
    { "Wismar",      53.89f, 11.47f, H_WENDISH, false, YARD_COG, false, 8000 },   /* 6-9k */
    { "Rostock",     54.09f, 12.13f, H_WENDISH, false, YARD_COG, false, 11000 },   /* 10-12k */
    { "Stralsund",   54.31f, 13.09f, H_WENDISH, false, YARD_COG, false, 12000 },   /* 10-13k */
    { "Lüneburg",    53.25f, 10.41f, H_WENDISH, false, YARD_BARGE, false, 14000 },   /* 12-15k */
    { "Cologne",     50.94f, 6.96f, H_EMPIRE, true, YARD_BARGE, false, 40000 },   /* 35-45k; the largest German city */
    { "Bremen",      53.08f, 8.80f, H_EMPIRE, false, YARD_COG, false, 13000 },   /* 12-17k */
    { "Dortmund",    51.51f, 7.47f, H_EMPIRE, false, 0, false, 10000 },   /* 8-10k */
    { "Magdeburg",   52.13f, 11.63f, H_EMPIRE, false, YARD_BARGE, false, 20000 },   /* 15-25k, uncertain */
    { "Stettin",     53.43f, 14.55f, H_EMPIRE, false, YARD_COG | YARD_BARGE, false, 9000 },   /* 7-10k */
    { "Danzig",      54.35f, 18.65f, H_ORDER, true, YARD_COG | YARD_BARGE, false, 12000 },   /* 10-15k, growing fast */
    { "Elbing",      54.16f, 19.40f, H_ORDER, false, YARD_COG, false, 8000 },   /* 6-9k */
    { "Königsberg",  54.71f, 20.51f, H_ORDER, false, YARD_COG, false, 9000 },   /* the three towns, 8-10k */
    { "Thorn",       53.01f, 18.60f, H_ORDER, false, YARD_BARGE, false, 9000 },   /* 8-10k */
    { "Riga",        56.95f, 24.11f, H_ORDER, false, YARD_COG | YARD_BARGE, false, 8000 },   /* 7-9k */
    { "Reval",       59.44f, 24.75f, H_ORDER, false, YARD_COG, false, 6000 },   /* 5-7k */
    { "Visby",       57.64f, 18.30f, H_ORDER, false, 0, false, 5000 },   /* after its sack in 1361 */
    { "Copenhagen",  55.68f, 12.57f, H_KALMAR, true, YARD_COG, false, 5000 },   /* 4-6k */
    { "Skanör",      55.42f, 12.85f, H_KALMAR, false, 0, false, 800 },   /* a village; tens of thousands at the autumn fair */
    { "Bergen",      60.39f, 5.32f, H_KALMAR, false, 0, true, 7000 },   /* 6-8k with the Kontor */
    { "Stockholm",   59.33f, 18.07f, H_KALMAR, false, YARD_COG, false, 6000 },   /* 5-7k */
    { "Novgorod",    58.52f, 31.27f, H_NOVGOROD, true, YARD_BARGE, true, 25000 },   /* 20-30k */
    { "Pskov",       57.82f, 28.33f, H_NOVGOROD, false, YARD_BARGE, false, 12000 },   /* 10-15k, uncertain */
    { "London",      51.51f, -0.13f, H_ENGLAND, true, YARD_COG, true, 45000 },   /* 40-50k */
    { "Boston",      52.98f, -0.03f, H_ENGLAND, false, 0, false, 5000 },   /* poll tax of 1377 */
    { "Bruges",      51.21f, 3.22f, H_FLANDERS, true, 0, true, 40000 },   /* 35-46k; 46k at its peak in 1340 */
};

/* The year's trade. Days of the year: 1 Jan = 1, 1 May = 121, 15 Aug = 227. */
static const SeasonDef SEASONS[] = {
    /* The Scania market: the herring shoals off Skanör and Falsterbo from
     * mid-August, salted on the beach and shipped all over the Baltic. */
    { "Skanör",   GOOD_SALT_FISH, 227, 288, -45, 35, "the Scania herring market", "herring" },
    /* Stockfish dried over the winter in the north reaches Bergen with the
     * Nordfahrer in summer. */
    { "Bergen",   GOOD_STOCKFISH, 152, 258, -35, 15, "the stockfish fleets from the north", "stockfish" },
    /* Winter's furs come in to the Peterhof after the hunting season; the
     * winter voyagers buy wax. */
    { "Novgorod", GOOD_FURS,        1, 120, -30, 10, "the winter furs", "furs" },
    { "Novgorod", GOOD_WAX,       274, 365, -25, 10, "the winter voyage's wax", "wax" },
    /* The clip: wool after the shearing. */
    { "London",   GOOD_RAW_WOOL,  166, 243, -30, 10, "the wool clip", "wool" },
    /* Flemish looms work through the winter; the spring fairs sell the cloth. */
    { "Bruges",   GOOD_WOOL_CLOTH, 60, 151, -20,  5, "the spring cloth fairs", "Flemish cloth" },
};

/* Mines. Rammelsberg by Goslar was the Empire's great silver mine; Mansfeld
 * copper went down the Saale and Elbe through Magdeburg; Falun (Stora
 * Kopparberg) copper and Bergslagen iron were shipped out of Stockholm.
 * (Kutná Hora's silver lies south of this map.) */
static const MineDef MINES[] = {
    { "Rammelsberg",      GOOD_RHENISH_GULDEN, 0.3f, "Magdeburg" },   /* ~33 d of silver a day to the mint */
};

/* Works c. 1400, and the people at them (rounded guesses at the scale; what
 * matters is which towns make what, and roughly how much). Lüneburg's
 * saltworks fed the herring trade; Hamburg was "the brewhouse of the
 * Hanse" with hundreds of brewers, Wismar not far behind; Danzig shipped
 * Prussian timber and Vistula grain; Bruges wove fine Flemish cloth;
 * Bergen's stockfish was dried on the racks of Lofoten; the Scania fair
 * salted herring by the barrel; the Rhine's vineyards sent their wine down
 * to Cologne; Lincolnshire's wool clip went out through Boston; Livonian
 * flax through Riga; trappers brought Novgorod its furs; Mansfeld copper
 * came down to Magdeburg, Falun copper and Bergslagen iron to Stockholm. */
/* Townspeople by class, for figures from Europa Universalis V: one line
 * per town, in real people, in the order nobles, clergy, burghers,
 * peasants, laborers, soldiers. A town listed here uses these numbers
 * instead of splitting its population above (people.h). Empty for now:
 * every town uses the default mix.
 *   { "Lübeck", { 220, 660, 6600, 2640, 11440, 440 } },            */
static const PopDef POPS[] = {
    { NULL, { 0 } },   /* placeholder; lines with no town are skipped */
};

static const WorkDef WORKS[] = {
    { "Lüneburg saltworks",   "Lüneburg",  GOOD_SALT,       800, false, false, "the salt pans" },
    { "Hamburg breweries",    "Hamburg",   GOOD_BEER,      1500, false, false, "the breweries" },
    { "Wismar breweries",     "Wismar",    GOOD_BEER,       600, false, false, "the breweries" },
    { "Danzig timber yards",  "Danzig",    GOOD_TIMBER,     700, false, false, "the timber yards" },
    { "Vistula grain",        "Danzig",    GOOD_GRAIN,     2500, true,  false, "the Vistula grain barges" },
    { "Bruges looms",         "Bruges",    GOOD_WOOL_CLOTH, 2500, false, false, "the looms" },
    { "Lofoten stockfish",    "Bergen",    GOOD_STOCKFISH, 2000, true,  false, "the stockfish racks" },
    { "Scania salteries",     "Skanör",    GOOD_SALT_FISH, 1500, true,  false, "the herring salteries" },
    { "Rhine vineyards",      "Cologne",   GOOD_WINE,      2000, true,  false, "the Rhine vineyards" },
    { "Lincolnshire wool",    "Boston",    GOOD_RAW_WOOL,  2000, true,  false, "the wool clip" },
    { "Livonian flax",        "Riga",      GOOD_FLAX,      1500, true,  false, "the flax fields" },
    { "Novgorod trappers",    "Novgorod",  GOOD_FURS,      1500, true,  false, "the trappers" },
    { "Mansfeld copper",      "Magdeburg", GOOD_COPPER,     700, true,  true,  "the Mansfeld copper mines" },
    { "Falun copper",         "Stockholm", GOOD_COPPER,    1200, true,  true,  "the Falun copper mine" },
    { "Bergslagen iron",      "Stockholm", GOOD_IRON,      2000, true,  true,  "the Bergslagen iron mines" },
};

/* What may leave a realm. England's "great custom" took about a third of
 * wool's worth at the staple, and no English coin or bullion was to leave
 * the kingdom; the Teutonic Order kept the amber trade to itself. */
static const ExportDef EXPORTS[] = {
    { H_ENGLAND, GOOD_RAW_WOOL,       33 },
    { H_ENGLAND, GOOD_ENGLISH_GROAT,  LAW_EXPORT_BANNED },
    { H_ORDER,   GOOD_AMBER,          LAW_EXPORT_BANNED },
};

/* Roads of c. 1400. The Old Salt Road carried Lüneburg salt to Lübeck for
 * the herring; Lübeck and Hamburg were joined by the League's busiest
 * land route; the Hellweg ran from the Rhine through Dortmund toward the
 * Elbe; the Order kept roads along the Vistula and the Prussian coast; the
 * coast road linked the Wendish towns; Livonian merchants went overland
 * by Pskov to Novgorod. */
static const RoadDef ROADS[] = {
    { "Old Salt Road",        { "Lüneburg", "Lübeck", NULL } },
    { "Lübeck–Hamburg road",  { "Lübeck", "Hamburg", NULL } },
    { "Bremen road",          { "Hamburg", "Bremen", NULL } },
    { "Hellweg",              { "Cologne", "Dortmund", "Magdeburg", NULL } },
    { "Elbe road",            { "Magdeburg", "Lüneburg", NULL } },
    { "Wendish coast road",   { "Lübeck", "Wismar", "Rostock", "Stralsund", "Stettin", NULL } },
    { "Vistula road",         { "Danzig", "Thorn", NULL } },
    { "Prussian coast road",  { "Danzig", "Elbing", "Königsberg", NULL } },
    { "Novgorod road",        { "Riga", "Pskov", "Novgorod", NULL } },
};

const WorldDef WORLD_HANSE_1400 = {
    "The Hanse, Anno 1400",
    REALMS, H_COUNT,
    CITIES, (int)(sizeof CITIES / sizeof CITIES[0]),
    NULL, 0,                     /* no banned goods yet (an open question) */
    .realmReachDeg = 2.5f,
    .id = WORLD_ID_HANSE, .key = "hanse", .start = "Lübeck",
    .startDay = 121, .startYear = 1400,   /* 1 May 1400 */
    .seasons = SEASONS, .seasonCount = (int)(sizeof SEASONS / sizeof SEASONS[0]),
    .shipOnlySea = true,                  /* no hired coastal boats: Visby, London, Bergen by ship */
    .kontorPct = 10,                      /* you trade as a League merchant */
    .mines = MINES, .mineCount = (int)(sizeof MINES / sizeof MINES[0]),
    .exports = EXPORTS, .exportCount = (int)(sizeof EXPORTS / sizeof EXPORTS[0]),
    .roads = ROADS, .roadCount = (int)(sizeof ROADS / sizeof ROADS[0]),
    .works = WORKS, .workCount = (int)(sizeof WORKS / sizeof WORKS[0]),
    .pops = POPS, .popCount = (int)(sizeof POPS / sizeof POPS[0]),
    .shipping = true,                     /* the towns trade with each other (shipping.h) */
    .moneyStock = 200000.0f,              /* each realm's coin in circulation in 1400, in d */
    .level = 9,
    .box = { 50.5f, 61.5f, -2.0f, 34.0f },
    .origin = {
        /* Copper pennies are everyone's small change; each realm mints its own silver. */
        [GOOD_PENNY] = NO_REALM, [GOOD_GROAT] = NOT_IN_WORLD, [GOOD_DUCAT] = NOT_IN_WORLD,
        [GOOD_LUBECK_SCHILLING] = H_WENDISH, [GOOD_RHENISH_GULDEN] = H_EMPIRE,
        [GOOD_PRUSSIAN_SCHILLING] = H_ORDER, [GOOD_ORTUG] = H_KALMAR,
        [GOOD_NOVGOROD_SILVER] = H_NOVGOROD, [GOOD_ENGLISH_GROAT] = H_ENGLAND,
        [GOOD_FLEMISH_GROAT] = H_FLANDERS,
        [GOOD_GRAIN] = H_ORDER,         /* Prussian grain through Danzig */
        [GOOD_BREAD] = NO_REALM,
        [GOOD_SALT] = H_WENDISH,        /* Lüneburg */
        [GOOD_SALT_FISH] = H_KALMAR,    /* the Scania herring market */
        [GOOD_OLIVE_OIL] = H_FLANDERS,  /* southern goods bought at Bruges */
        [GOOD_SUGAR] = H_FLANDERS,
        [GOOD_WINE] = H_EMPIRE,         /* Rhine wine from Cologne */
        [GOOD_ALE] = NOT_IN_WORLD,      /* beer has taken over */
        [GOOD_TEA] = NOT_IN_WORLD,
        [GOOD_PEPPER] = H_FLANDERS,
        [GOOD_CINNAMON] = H_FLANDERS,
        [GOOD_SAFFRON] = H_FLANDERS,
        [GOOD_INCENSE] = H_FLANDERS,
        [GOOD_RAW_WOOL] = H_ENGLAND,
        [GOOD_WOOL_CLOTH] = H_FLANDERS,
        [GOOD_LINEN] = H_EMPIRE,        /* Westphalian linen */
        [GOOD_COTTON] = NOT_IN_WORLD,
        [GOOD_SILK] = H_FLANDERS,
        [GOOD_INDIGO] = NOT_IN_WORLD,   /* woad dyed the north's cloth */
        [GOOD_ALUM] = H_FLANDERS,
        [GOOD_FURS] = H_NOVGOROD,
        [GOOD_AMBER] = H_ORDER,         /* the Order's amber monopoly */
        [GOOD_PEARLS] = NOT_IN_WORLD,
        [GOOD_IRON] = H_EMPIRE,         /* Westphalian iron */
        [GOOD_COPPER] = H_KALMAR,       /* Swedish copper */
        [GOOD_TOOLS] = H_EMPIRE,
        [GOOD_SWORDS] = H_EMPIRE,       /* Cologne blades */
        [GOOD_MAIL] = H_EMPIRE,
        [GOOD_TIMBER] = H_ORDER,
        [GOOD_GLASS] = H_EMPIRE,
        [GOOD_PORCELAIN] = NOT_IN_WORLD,
        [GOOD_PAPER] = NO_REALM,
        [GOOD_BOOKS] = NO_REALM,
        [GOOD_CANDLES] = NO_REALM,
        [GOOD_HERBS] = NO_REALM,
        [GOOD_PACKHORSE] = NO_REALM,
        [GOOD_CAMEL] = NOT_IN_WORLD,
        [GOOD_STOCKFISH] = H_KALMAR,    /* Bergen */
        [GOOD_WAX] = H_NOVGOROD,
        [GOOD_PITCH] = H_ORDER,
        [GOOD_BEER] = H_WENDISH,        /* Hamburg and Wismar */
        [GOOD_FLAX] = H_NOVGOROD,       /* Pskov */
        [GOOD_TIN] = H_ENGLAND,
        [GOOD_WASTE_FIRST ... GOOD_WASTE_LAST] = NOT_IN_WORLD,
    },
};
