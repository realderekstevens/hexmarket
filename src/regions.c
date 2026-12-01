/* regions.c - regional maps: focus boxes and the places shown on them. */
#include "app.h"

/* The Holy Roman Empire and its neighbours, c. 1300. Major places are the
 * great imperial, Hanseatic and episcopal cities; the rest appear as you zoom.
 * A few just outside the Empire (Bruges, Ghent, Danzig) give context. */
static const Place HRE_PLACES[] = {
    /* North: the Hanse */
    { "Lübeck",      53.87f, 10.69f, true  },
    { "Hamburg",     53.55f,  9.99f, true  },
    { "Bremen",      53.08f,  8.80f, false },
    { "Lüneburg",    53.25f, 10.41f, false },
    { "Wismar",      53.89f, 11.47f, false },
    { "Rostock",     54.09f, 12.10f, false },
    { "Stralsund",   54.31f, 13.09f, false },
    { "Stettin",     53.43f, 14.55f, false },
    { "Danzig",      54.35f, 18.65f, false },
    /* Saxony, Westphalia, the Lower Rhine and the Low Countries */
    { "Magdeburg",   52.13f, 11.63f, true  },
    { "Brunswick",   52.27f, 10.52f, false },
    { "Goslar",      51.91f, 10.43f, false },
    { "Hildesheim",  52.15f,  9.95f, false },
    { "Münster",     51.96f,  7.63f, false },
    { "Dortmund",    51.51f,  7.47f, false },
    { "Soest",       51.57f,  8.11f, false },
    { "Cologne",     50.94f,  6.96f, true  },
    { "Aachen",      50.78f,  6.08f, false },
    { "Utrecht",     52.09f,  5.12f, false },
    { "Liège",       50.63f,  5.57f, false },
    { "Brussels",    50.85f,  4.35f, false },
    { "Antwerp",     51.22f,  4.40f, false },
    { "Bruges",      51.21f,  3.22f, false },
    { "Ghent",       51.05f,  3.72f, false },
    /* Middle Rhine, Lorraine, Alsace, Swabia */
    { "Trier",       49.75f,  6.64f, false },
    { "Metz",        49.12f,  6.18f, false },
    { "Mainz",       50.00f,  8.27f, true  },
    { "Frankfurt",   50.11f,  8.68f, true  },
    { "Worms",       49.63f,  8.36f, false },
    { "Speyer",      49.32f,  8.43f, false },
    { "Strasbourg",  48.58f,  7.75f, true  },
    { "Basel",       47.56f,  7.59f, false },
    { "Zürich",      47.37f,  8.54f, false },
    { "Constance",   47.66f,  9.18f, false },
    { "Ulm",         48.40f,  9.99f, false },
    { "Augsburg",    48.37f, 10.90f, true  },
    /* Franconia, Bavaria, Thuringia, Meissen */
    { "Nuremberg",   49.45f, 11.08f, true  },
    { "Würzburg",    49.79f,  9.95f, false },
    { "Bamberg",     49.89f, 10.89f, false },
    { "Regensburg",  49.01f, 12.10f, true  },
    { "Munich",      48.14f, 11.58f, false },
    { "Erfurt",      50.98f, 11.03f, true  },
    { "Leipzig",     51.34f, 12.37f, false },
    { "Meissen",     51.16f, 13.47f, false },
    { "Berlin",      52.52f, 13.40f, false },
    /* Bohemia, Silesia, Austria and the Alps */
    { "Prague",      50.08f, 14.44f, true  },
    { "Brno",        49.20f, 16.61f, false },
    { "Breslau",     51.11f, 17.03f, false },
    { "Vienna",      48.21f, 16.37f, true  },
    { "Salzburg",    47.81f, 13.04f, false },
    { "Innsbruck",   47.27f, 11.39f, false },
    /* Imperial Italy and Burgundy */
    { "Milan",       45.46f,  9.19f, true  },
    { "Verona",      45.44f, 10.99f, false },
    { "Venice",      45.44f, 12.33f, false },
    { "Lyon",        45.76f,  4.84f, false },
    { "Geneva",      46.20f,  6.15f, false },
};

const MapRegion REGION_HRE = {
    "Holy Roman Empire",
    44.0f, 56.0f, 2.0f, 20.0f,      /* Flanders to Silesia, the Po to the Baltic */
    50.5f, 10.5f,
    HRE_PLACES, (int)(sizeof(HRE_PLACES) / sizeof(HRE_PLACES[0])),
};
