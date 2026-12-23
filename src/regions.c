/* regions.c - regional maps: focus boxes and the places shown on them. */
#include "app.h"

#include <stddef.h>
#include "us_states.h"

/* The Holy Roman Empire and its neighbours, c. 1300. Major places are the
 * great imperial, Hanseatic and episcopal cities; the rest appear as you zoom.
 * A few just outside the Empire (Bruges, Ghent, Danzig) give context. */
static const Place HRE_PLACES[] = {
    /* North: the Hanse */
    { "Lübeck",      53.87f, 10.69f, PLACE_MAJOR },
    { "Hamburg",     53.55f,  9.99f, PLACE_MAJOR },
    { "Bremen",      53.08f,  8.80f, PLACE_TOWN },
    { "Lüneburg",    53.25f, 10.41f, PLACE_TOWN },
    { "Wismar",      53.89f, 11.47f, PLACE_TOWN },
    { "Rostock",     54.09f, 12.10f, PLACE_TOWN },
    { "Stralsund",   54.31f, 13.09f, PLACE_TOWN },
    { "Stettin",     53.43f, 14.55f, PLACE_TOWN },
    { "Danzig",      54.35f, 18.65f, PLACE_TOWN },
    /* Saxony, Westphalia, the Lower Rhine and the Low Countries */
    { "Magdeburg",   52.13f, 11.63f, PLACE_MAJOR },
    { "Brunswick",   52.27f, 10.52f, PLACE_TOWN },
    { "Goslar",      51.91f, 10.43f, PLACE_TOWN },
    { "Hildesheim",  52.15f,  9.95f, PLACE_TOWN },
    { "Münster",     51.96f,  7.63f, PLACE_TOWN },
    { "Dortmund",    51.51f,  7.47f, PLACE_TOWN },
    { "Soest",       51.57f,  8.11f, PLACE_TOWN },
    { "Cologne",     50.94f,  6.96f, PLACE_MAJOR },
    { "Aachen",      50.78f,  6.08f, PLACE_TOWN },
    { "Utrecht",     52.09f,  5.12f, PLACE_TOWN },
    { "Liège",       50.63f,  5.57f, PLACE_TOWN },
    { "Brussels",    50.85f,  4.35f, PLACE_TOWN },
    { "Antwerp",     51.22f,  4.40f, PLACE_TOWN },
    { "Bruges",      51.21f,  3.22f, PLACE_TOWN },
    { "Ghent",       51.05f,  3.72f, PLACE_TOWN },
    /* Middle Rhine, Lorraine, Alsace, Swabia */
    { "Trier",       49.75f,  6.64f, PLACE_TOWN },
    { "Metz",        49.12f,  6.18f, PLACE_TOWN },
    { "Mainz",       50.00f,  8.27f, PLACE_MAJOR },
    { "Frankfurt",   50.11f,  8.68f, PLACE_MAJOR },
    { "Worms",       49.63f,  8.36f, PLACE_TOWN },
    { "Speyer",      49.32f,  8.43f, PLACE_TOWN },
    { "Strasbourg",  48.58f,  7.75f, PLACE_MAJOR },
    { "Basel",       47.56f,  7.59f, PLACE_TOWN },
    { "Zürich",      47.37f,  8.54f, PLACE_TOWN },
    { "Constance",   47.66f,  9.18f, PLACE_TOWN },
    { "Ulm",         48.40f,  9.99f, PLACE_TOWN },
    { "Augsburg",    48.37f, 10.90f, PLACE_MAJOR },
    /* Franconia, Bavaria, Thuringia, Meissen */
    { "Nuremberg",   49.45f, 11.08f, PLACE_MAJOR },
    { "Würzburg",    49.79f,  9.95f, PLACE_TOWN },
    { "Bamberg",     49.89f, 10.89f, PLACE_TOWN },
    { "Regensburg",  49.01f, 12.10f, PLACE_MAJOR },
    { "Munich",      48.14f, 11.58f, PLACE_TOWN },
    { "Erfurt",      50.98f, 11.03f, PLACE_MAJOR },
    { "Leipzig",     51.34f, 12.37f, PLACE_TOWN },
    { "Meissen",     51.16f, 13.47f, PLACE_TOWN },
    { "Berlin",      52.52f, 13.40f, PLACE_TOWN },
    /* Bohemia, Silesia, Austria and the Alps */
    { "Prague",      50.08f, 14.44f, PLACE_MAJOR },
    { "Brno",        49.20f, 16.61f, PLACE_TOWN },
    { "Breslau",     51.11f, 17.03f, PLACE_TOWN },
    { "Vienna",      48.21f, 16.37f, PLACE_MAJOR },
    { "Salzburg",    47.81f, 13.04f, PLACE_TOWN },
    { "Innsbruck",   47.27f, 11.39f, PLACE_TOWN },
    /* Imperial Italy and Burgundy */
    { "Milan",       45.46f,  9.19f, PLACE_MAJOR },
    { "Verona",      45.44f, 10.99f, PLACE_TOWN },
    { "Venice",      45.44f, 12.33f, PLACE_TOWN },
    { "Lyon",        45.76f,  4.84f, PLACE_TOWN },
    { "Geneva",      46.20f,  6.15f, PLACE_TOWN },
};

const MapRegion REGION_HRE = {
    "Holy Roman Empire",
    "Central Europe c. 1300: the imperial, Hanseatic and episcopal cities of the Empire and its neighbours.",
    "Great imperial and episcopal cities", NULL,
    44.0f, 56.0f, 2.0f, 20.0f,      /* Flanders to Silesia, the Po to the Baltic */
    50.5f, 10.5f,
    HRE_PLACES, (int)(sizeof(HRE_PLACES) / sizeof(HRE_PLACES[0])),
};

/* The Hanseatic League at its height, c. 1400: the member towns of the
 * Baltic and North Sea, and the four Kontore (foreign trading posts) at
 * London, Bruges, Bergen and Novgorod. A few non-members (Copenhagen,
 * Stockholm's Swedish crown, Pskov) mark the rivals and partners. */
static const Place HANSE_PLACES[] = {
    /* Kontore */
    { "London",      51.51f, -0.13f, PLACE_KONTOR },
    { "Bruges",      51.21f,  3.22f, PLACE_KONTOR },
    { "Bergen",      60.39f,  5.32f, PLACE_KONTOR },
    { "Novgorod",    58.52f, 31.27f, PLACE_KONTOR },
    /* The great towns */
    { "Lübeck",      53.87f, 10.69f, PLACE_MAJOR },
    { "Hamburg",     53.55f,  9.99f, PLACE_MAJOR },
    { "Bremen",      53.08f,  8.80f, PLACE_MAJOR },
    { "Cologne",     50.94f,  6.96f, PLACE_MAJOR },
    { "Rostock",     54.09f, 12.10f, PLACE_MAJOR },
    { "Stralsund",   54.31f, 13.09f, PLACE_MAJOR },
    { "Danzig",      54.35f, 18.65f, PLACE_MAJOR },
    { "Visby",       57.64f, 18.30f, PLACE_MAJOR },
    { "Riga",        56.95f, 24.11f, PLACE_MAJOR },
    { "Reval",       59.44f, 24.75f, PLACE_MAJOR },
    { "Stockholm",   59.33f, 18.07f, PLACE_MAJOR },
    /* Wendish and Pomeranian towns */
    { "Wismar",      53.89f, 11.47f, PLACE_TOWN },
    { "Lüneburg",    53.25f, 10.41f, PLACE_TOWN },
    { "Stettin",     53.43f, 14.55f, PLACE_TOWN },
    { "Kolberg",     54.18f, 15.58f, PLACE_TOWN },
    { "Stolp",       54.46f, 17.03f, PLACE_TOWN },
    /* Prussia and Livonia */
    { "Elbing",      54.16f, 19.40f, PLACE_TOWN },
    { "Königsberg",  54.71f, 20.51f, PLACE_TOWN },
    { "Thorn",       53.01f, 18.60f, PLACE_TOWN },
    { "Kaunas",      54.90f, 23.90f, PLACE_TOWN },
    { "Pernau",      58.39f, 24.50f, PLACE_TOWN },
    { "Dorpat",      58.38f, 26.72f, PLACE_TOWN },
    { "Pskov",       57.82f, 28.33f, PLACE_TOWN },
    /* Scandinavia */
    { "Åbo",         60.45f, 22.27f, PLACE_TOWN },
    { "Kalmar",      56.66f, 16.36f, PLACE_TOWN },
    { "Skanör",      55.42f, 12.85f, PLACE_TOWN },
    { "Malmö",       55.60f, 13.00f, PLACE_TOWN },
    { "Copenhagen",  55.68f, 12.57f, PLACE_TOWN },
    { "Oslo",        59.91f, 10.75f, PLACE_TOWN },
    { "Ribe",        55.33f,  8.76f, PLACE_TOWN },
    /* Saxon, Westphalian and Zuiderzee towns */
    { "Brunswick",   52.27f, 10.52f, PLACE_TOWN },
    { "Magdeburg",   52.13f, 11.63f, PLACE_TOWN },
    { "Goslar",      51.91f, 10.43f, PLACE_TOWN },
    { "Berlin",      52.52f, 13.40f, PLACE_TOWN },
    { "Münster",     51.96f,  7.63f, PLACE_TOWN },
    { "Dortmund",    51.51f,  7.47f, PLACE_TOWN },
    { "Soest",       51.57f,  8.11f, PLACE_TOWN },
    { "Groningen",   53.22f,  6.57f, PLACE_TOWN },
    { "Kampen",      52.56f,  5.91f, PLACE_TOWN },
    { "Deventer",    52.25f,  6.16f, PLACE_TOWN },
    /* England and Flanders */
    { "Boston",      52.98f, -0.03f, PLACE_TOWN },
    { "King's Lynn", 52.75f,  0.40f, PLACE_TOWN },
    { "Antwerp",     51.22f,  4.40f, PLACE_TOWN },
};

const MapRegion REGION_HANSE = {
    "Hanseatic League",
    "The Baltic and North Sea c. 1400. Herring from Scania, furs and wax from Novgorod, cloth from Flanders and England, salt from Lüneburg, stockfish from Bergen.",
    "Leading Hanseatic towns", "Kontore: the League's foreign trading posts",
    50.5f, 61.5f, -2.0f, 34.0f,     /* London to Novgorod and Ladoga, Cologne to Bergen */
    56.0f, 14.0f,
    HANSE_PLACES, (int)(sizeof(HANSE_PLACES) / sizeof(HANSE_PLACES[0])),
};

/* Japan: the home islands and Ezo, on their own (Ryukyu's islands lie too
 * far out to join the map's sea). Old towns and
 * ports known across the centuries; capitals moved (Nara, Kyoto, Kamakura,
 * Edo), so several are marked major. */
static const Place JAPAN_PLACES[] = {
    { "Kyoto",       35.01f, 135.77f, PLACE_MAJOR },
    { "Nara",        34.69f, 135.80f, PLACE_MAJOR },
    { "Sakai",       34.57f, 135.48f, PLACE_MAJOR },
    { "Kamakura",    35.32f, 139.55f, PLACE_MAJOR },
    { "Edo",         35.69f, 139.75f, PLACE_MAJOR },
    { "Hakata",      33.59f, 130.40f, PLACE_MAJOR },
    { "Hyogo",       34.68f, 135.18f, PLACE_TOWN },
    { "Tsuruga",     35.65f, 136.06f, PLACE_TOWN },
    { "Obama",       35.50f, 135.75f, PLACE_TOWN },
    { "Kanazawa",    36.56f, 136.66f, PLACE_TOWN },
    { "Niigata",     37.92f, 139.04f, PLACE_TOWN },
    { "Sakata",      38.91f, 139.84f, PLACE_TOWN },
    { "Hiraizumi",   38.99f, 141.11f, PLACE_TOWN },
    { "Sendai",      38.27f, 140.87f, PLACE_TOWN },
    { "Tosaminato",  41.03f, 140.35f, PLACE_TOWN },
    { "Hakodate",    41.77f, 140.73f, PLACE_TOWN },
    { "Odawara",     35.25f, 139.15f, PLACE_TOWN },
    { "Sunpu",       34.97f, 138.38f, PLACE_TOWN },
    { "Nagoya",      35.18f, 136.91f, PLACE_TOWN },
    { "Kuwana",      35.07f, 136.68f, PLACE_TOWN },
    { "Ise",         34.49f, 136.71f, PLACE_TOWN },
    { "Matsue",      35.47f, 133.05f, PLACE_TOWN },
    { "Onomichi",    34.41f, 133.20f, PLACE_TOWN },
    { "Hiroshima",   34.39f, 132.46f, PLACE_TOWN },
    { "Shimonoseki", 33.96f, 130.94f, PLACE_TOWN },
    { "Matsuyama",   33.84f, 132.77f, PLACE_TOWN },
    { "Kochi",       33.56f, 133.53f, PLACE_TOWN },
    { "Tokushima",   34.07f, 134.55f, PLACE_TOWN },
    { "Nagasaki",    32.75f, 129.88f, PLACE_TOWN },
    { "Hirado",      33.37f, 129.55f, PLACE_TOWN },
    { "Kagoshima",   31.60f, 130.56f, PLACE_TOWN },
    { "Funai",       33.24f, 131.61f, PLACE_TOWN },
};

/* Japanese land, as opposed to the neighbours' coasts that a box around
 * Japan also catches: Korea and Jeju, China's islands, Taiwan, the Russian
 * Far East and Sakhalin. */
static bool japan_land(float lat, float lon)
{
    if (lat < 24.0f || lat > 45.6f || lon < 122.6f || lon > 145.9f) return false;
    if (lat > 34.75f && lon < 130.5f) return false;     /* Korea */
    if (lat > 32.8f && lon < 128.3f) return false;      /* Jeju and the Korean islands */
    if (lat > 26.0f && lon < 126.0f) return false;      /* China's coast and islands */
    if (lat > 41.5f && lon < 139.3f) return false;      /* the Russian coast */
    return true;
}

const MapRegion REGION_JAPAN = {
    "Japan",
    "The islands of Japan alone, from Kyushu to Ezo, floating in the dark. The Inland Sea, Lake Biwa and the old ports from Hakata to Tosaminato.",
    "Capitals and great ports", NULL,
    30.0f, 45.6f, 128.5f, 146.0f,
    35.0f, 136.0f,
    JAPAN_PLACES, (int)(sizeof(JAPAN_PLACES) / sizeof(JAPAN_PLACES[0])),
    japan_land, 5, 2.0f,
};

/* Texas on its own, cut out at its border (Natural Earth outline in
 * us_states.h), with its 100 largest cities (US Census, texas_cities.h). */
#include "texas_cities.h"
#include "wasteland.h"

const MapRegion REGION_TEXAS = {
    "Texas",
    "Texas on its own, cut at its border and floating in the dark: the Gulf coast, the Piney Woods, the Hill Country, the Llano Estacado and the Big Bend. Its 100 largest cities (2023 Census estimates).",
    "The ten largest cities", NULL,
    25.8f, 36.5f, -106.7f, -93.5f,
    31.2f, -99.3f,
    TEXAS_PLACES, (int)(sizeof(TEXAS_PLACES) / sizeof(TEXAS_PLACES[0])),
    texas_land, 5, 2.0f, .cutLand = true,
};

/* The same outline after the bombs. Its towns come from the world
 * (world_wasteland.c); the region only names the craters. */
static const Place CRATERS[] = {
    { "Houston Crater",     29.74f,  -95.25f, PLACE_CRATER },
    { "Dallas Crater",      32.80f,  -96.80f, PLACE_CRATER },
    { "Fort Worthless",     32.76f,  -97.40f, PLACE_CRATER },
    { "San Antonio Crater", 29.43f,  -98.52f, PLACE_CRATER },
    { "Killeen Field",      31.14f,  -97.78f, PLACE_CRATER },
    { "Amarillo Glass",     35.32f, -101.56f, PLACE_CRATER },
    { "El Paso Crater",     31.82f, -106.40f, PLACE_CRATER },
    { "Abilene Hole",       32.42f,  -99.84f, PLACE_CRATER },
    { "Oklahoma Pity",      35.44f,  -97.42f, PLACE_CRATER },
    { "Albuglassy",         35.06f, -106.58f, PLACE_CRATER },
    { "New Orleans Hole",   29.96f,  -90.10f, PLACE_CRATER },
    { "Shreveport Crater",  32.50f,  -93.68f, PLACE_CRATER },
    { "Less Rock",          34.84f,  -92.22f, PLACE_CRATER },
};

const MapRegion REGION_WASTELAND = {
    "Texas, After",
    "About 25 years after the bombs, and the states next door, for those with a truck. Grey hexes are pavement and pale ones dirt road. Green is hot: go around it.",
    "Big trading towns", NULL,
    25.8f, 37.0f, -109.1f, -89.0f,
    31.4f, -99.2f,
    CRATERS, (int)(sizeof(CRATERS) / sizeof(CRATERS[0])),
    frontier_land, 20, 2.0f, .startDistK = 1.37f, .cutLand = true, .placesInPlay = true,
};
