/* The catalogue. Prices in denari: 12 to the soldo, so ½ s. = 6, ⅔ s. = 8. */
#include "wares.h"
#include <stdio.h>

#define S(x) ((int)((x) * 12 + 0.5))
#define P3(a, b, c) { S(a), S(b), S(c) }
#define G3(a, b, c) { a, b, c }
#define NOGRADE { 0, 0, 0 }

const Ware WARES[] = {
    /* spices and sugar */
    { "Black pepper", "pepe", CAT_SPICE, UNIT_LIBBRA, P3(24, 16, 11), G3("whole, picked", "whole", "ground"),
      "Malabar, by Alexandria and Venice", CT_SACK, { 38, 34, 32, 255 }, 30 },
    { "Long pepper", "pepe lungo", CAT_SPICE, UNIT_LIBBRA, P3(30, 20, 13), NOGRADE,
      "India, by Venice", CT_JAR, { 70, 50, 38, 255 }, 6 },
    { "Ginger", "zenzero", CAT_SPICE, UNIT_LIBBRA, P3(20, 14, 10), G3("colombino", "beledi", "mecchino"),
      "India, by Alexandria", CT_SACK, { 176, 140, 92, 255 }, 25 },
    { "Cinnamon", "cannella", CAT_SPICE, UNIT_LIBBRA, P3(33, 22, 14), G3("fine quills", "quills", "cassia"),
      "Ceylon, by Alexandria", CT_JAR, { 140, 78, 44, 255 }, 8 },
    { "Cloves", "garofani", CAT_SPICE, UNIT_LIBBRA, P3(60, 40, 26), G3("heads, picked", "heads", "with stems"),
      "the Moluccas, by Venice", CT_JAR, { 74, 44, 32, 255 }, 8 },
    { "Nutmeg", "noce moscata", CAT_SPICE, UNIT_LIBBRA, P3(52, 35, 23), G3("large", "middling", "small"),
      "Banda, by Venice", CT_JAR, { 128, 92, 60, 255 }, 8 },
    { "Mace", "mace", CAT_SPICE, UNIT_LIBBRA, P3(68, 45, 29), G3("blades", "broken", "dust"),
      "Banda, by Venice", CT_JAR, { 214, 112, 48, 255 }, 4 },
    { "Grains of paradise", "melegueta", CAT_SPICE, UNIT_LIBBRA, P3(27, 18, 12), NOGRADE,
      "West Africa, by Barbary", CT_JAR, { 120, 52, 40, 255 }, 6 },
    { "Galingale", "galanga", CAT_SPICE, UNIT_LIBBRA, P3(30, 20, 13), NOGRADE,
      "China, by Alexandria", CT_JAR, { 190, 150, 104, 255 }, 6 },
    { "Saffron", "zafferano", CAT_SPICE, UNIT_ONCIA, P3(27, 18, 12), G3("zima", "Aquilano", "Catalan"),
      "San Gimignano, Aquila, Catalonia", CT_CASKET, { 200, 48, 20, 255 }, 12 },
    { "Sugar", "zucchero", CAT_SPICE, UNIT_LIBBRA, P3(20, 16, 12), G3("thrice-cooked", "twice-cooked", "once-cooked"),
      "Cyprus, Sicily, Egypt", CT_LOAF, { 236, 232, 222, 255 }, 6 },
    { "Comfits", "confetti", CAT_SPICE, UNIT_LIBBRA, P3(36, 24, 16), NOGRADE,
      "made here in Florence", CT_JAR, { 236, 220, 214, 255 }, 4 },

    /* dyes and mordants */
    { "Alum", "allume", CAT_DYE, UNIT_LIBBRA, P3(4.5, 3, 2), G3("Phocaea rock", "Kastamonu", "Lipari"),
      "Phocaea, by Genoa", CT_SACK, { 222, 224, 220, 255 }, 40 },
    { "Kermes", "grana", CAT_DYE, UNIT_LIBBRA, P3(105, 70, 45), G3("Valencian", "Provençal", "Morean"),
      "Valencia, Provence, the Morea", CT_SACK, { 120, 18, 30, 255 }, 10 },
    { "Brazilwood", "verzino", CAT_DYE, UNIT_LIBBRA, P3(12, 8, 5), G3("colombino", "common", "ameri"),
      "Ceylon and Sumatra", CT_BILLETS, { 168, 62, 34, 255 }, 20 },
    { "Indigo", "indaco", CAT_DYE, UNIT_LIBBRA, P3(45, 30, 20), G3("Baghdad", "Cyprus", "Gulf"),
      "Baghdad, by Alexandria", CT_CASKET, { 30, 36, 92, 255 }, 6 },
    { "Woad", "guado", CAT_DYE, UNIT_LIBBRA, P3(1.5, 1, 2.0 / 3), NOGRADE,
      "Arezzo and Sansepolcro", CT_SACK, { 64, 78, 70, 255 }, 50 },
    { "Madder", "robbia", CAT_DYE, UNIT_LIBBRA, P3(2, 1.5, 1), NOGRADE,
      "Flanders and the Romagna", CT_SACK, { 140, 52, 40, 255 }, 40 },
    { "Oak galls", "galle", CAT_DYE, UNIT_LIBBRA, P3(6, 4, 2.5), G3("Aleppo", "Romania", "local"),
      "the Levant", CT_SACK, { 118, 102, 78, 255 }, 25 },

    /* painters' colours */
    { "Ultramarine", "azzurro oltramarino", CAT_COLOUR, UNIT_ONCIA, P3(600, 300, 80), G3("first extraction", "second", "ash"),
      "Badakhshan, by Venice", CT_CASKET, { 28, 52, 168, 255 }, 2 },
    { "Azurite", "azzurro della Magna", CAT_COLOUR, UNIT_ONCIA, P3(60, 40, 25), NOGRADE,
      "the German mines", CT_JAR, { 44, 92, 158, 255 }, 12 },
    { "Vermilion", "cinabro", CAT_COLOUR, UNIT_LIBBRA, P3(30, 20, 13), NOGRADE,
      "made in Venice", CT_JAR, { 200, 40, 26, 255 }, 4 },
    { "Lead white", "biacca", CAT_COLOUR, UNIT_LIBBRA, P3(4.5, 3, 2), NOGRADE,
      "made in Venice", CT_JAR, { 230, 228, 220, 255 }, 8 },
    { "Orpiment", "orpimento", CAT_COLOUR, UNIT_LIBBRA, P3(15, 10, 6.5), NOGRADE,
      "the Levant", CT_JAR, { 224, 180, 40, 255 }, 4 },
    { "Lac", "lacca", CAT_COLOUR, UNIT_LIBBRA, P3(45, 30, 20), NOGRADE,
      "India, by Alexandria", CT_JAR, { 150, 22, 48, 255 }, 4 },
    { "Gold leaf", "oro in foglia", CAT_COLOUR, UNIT_BOOK, P3(110, 75, 50), G3("thick fine gold", "fine gold", "part-silver"),
      "beaten here in Florence", CT_BOOKS, { 236, 190, 80, 255 }, 5 },

    /* wax, incense, paper, larder */
    { "Beeswax", "cera", CAT_WAX, UNIT_LIBBRA, P3(11, 8, 6), G3("white", "yellow", "local"),
      "the Romagna and the Levant", CT_CAKES, { 222, 176, 72, 255 }, 20 },
    { "Wax candles", "candele di cera", CAT_WAX, UNIT_LIBBRA, P3(15, 12, 8), G3("white", "yellow", "local"),
      "made here in Florence", CT_CANDLES, { 238, 226, 196, 255 }, 10 },
    { "Frankincense", "incenso", CAT_WAX, UNIT_LIBBRA, P3(15, 10, 6.5), G3("tears", "grains", "siftings"),
      "Arabia, by Alexandria", CT_JAR, { 220, 184, 120, 255 }, 6 },
    { "Myrrh", "mirra", CAT_WAX, UNIT_LIBBRA, P3(38, 25, 16), NOGRADE,
      "Arabia, by Alexandria", CT_JAR, { 140, 64, 32, 255 }, 4 },
    { "Fabriano paper", "carta di Fabriano", CAT_WAX, UNIT_REAM, P3(60, 30, 20), G3("royal", "mezzana", "common"),
      "Fabriano, in the Marche", CT_REAM, { 232, 224, 200, 255 }, 2 },
    { "Almonds", "mandorle", CAT_WAX, UNIT_LIBBRA, P3(4.5, 3, 2), G3("Apulian, shelled", "Provençal", "in the shell"),
      "Apulia and Provence", CT_SACK, { 190, 146, 100, 255 }, 30 },
    { "Rice", "riso", CAT_WAX, UNIT_LIBBRA, P3(3, 2, 1.5), NOGRADE,
      "Valencia", CT_SACK, { 236, 232, 220, 255 }, 30 },

    /* medicines */
    { "Theriac", "triaca", CAT_MEDICINE, UNIT_ONCIA, P3(15, 10, 6.5), G3("Venetian", "Florentine", "common"),
      "Venice", CT_JAR, { 60, 36, 24, 255 }, 24 },
    { "Rhubarb", "rabarbaro", CAT_MEDICINE, UNIT_LIBBRA, P3(90, 60, 40), NOGRADE,
      "China, by Persia", CT_CASKET, { 190, 140, 60, 255 }, 4 },
    { "Camphor", "canfora", CAT_MEDICINE, UNIT_LIBBRA, P3(60, 40, 26), G3("Borneo", "common", NULL),
      "Borneo, by Alexandria", CT_JAR, { 238, 238, 232, 255 }, 3 },

    /* mercery */
    { "Silk sewing thread", "seta da cucire", CAT_MERCERY, UNIT_ONCIA, P3(4.5, 3, 2), NOGRADE,
      "Lucca", CT_SPOOLS, { 150, 40, 60, 255 }, 12 },
    { "Gold thread", "oro filato", CAT_MERCERY, UNIT_ONCIA, P3(105, 70, 45), NOGRADE,
      "Lucca and Florence", CT_SPOOLS, { 226, 180, 70, 255 }, 4 },
    { "Silk ribbon", "nastro di seta", CAT_MERCERY, UNIT_BRACCIO, P3(1.5, 1, 2.0 / 3), NOGRADE,
      "Florence", CT_ROLLS, { 40, 90, 70, 255 }, 60 },
    { "Buttons", "bottoni", CAT_MERCERY, UNIT_DOZEN, P3(20, 6, 2), G3("silver-gilt", "bone", "brass"),
      "Florence and Venice", CT_CASKET, { 214, 196, 160, 255 }, 10 },
    { "Needles", "aghi", CAT_MERCERY, UNIT_HUNDRED, P3(6, 4, 2.5), NOGRADE,
      "Milan", CT_CASKET, { 180, 184, 186, 255 }, 10 },
    { "Kidskin gloves", "guanti di capretto", CAT_MERCERY, UNIT_PAIR, P3(15, 10, 6.5), NOGRADE,
      "Florence", CT_GLOVES, { 170, 122, 80, 255 }, 6 },
};
const int WARES_COUNT = sizeof WARES / sizeof WARES[0];

const char *ware_class_en(int cls) { static const char *n[] = { "Fine", "Good", "Common" }; return n[cls]; }
const char *ware_class_it(int cls) { static const char *n[] = { "fino", "buono", "comune" }; return n[cls]; }

const char *ware_category_en(GoodsCategory c)
{
    static const char *n[] = { "Spices and sugar", "Dyes", "Painters' colours", "Wax, incense and larder", "Medicines", "Mercery" };
    return n[c];
}

const char *ware_category_it(GoodsCategory c)
{
    static const char *n[] = { "spezie", "tinte", "colori", "cera e dispensa", "medicine", "merceria" };
    return n[c];
}

const char *ware_unit_name(GoodsUnit u, int qty)
{
    static const char *one[] = { "libbra", "oncia", "ream", "book", "braccio", "dozen", "hundred", "pair" };
    static const char *many[] = { "libbre", "once", "reams", "books", "braccia", "dozen", "hundred", "pairs" };
    return qty == 1 ? one[u] : many[u];
}

const char *ware_unit_note(GoodsUnit u)
{
    static const char *n[] = { "about 340 g", "about 28 g", "risma, 500 sheets", "libretto, 100 leaves", "about 58 cm",
                               "dozzina", "centinaio", "paio" };
    return n[u];
}

void money_lsd(char *buf, int size, long d)
{
    long l = d / 240, s = d / 12 % 20, dd = d % 12;
    int n = 0;
    buf[0] = 0;
    if (l) n += snprintf(buf + n, size - n, "%ld %s", l, l == 1 ? "lira" : "lire");
    if (s && n < size) n += snprintf(buf + n, size - n, "%s%ld %s", n ? " " : "", s, s == 1 ? "soldo" : "soldi");
    if ((dd || !d) && n < size) snprintf(buf + n, size - n, "%s%ld %s", n ? " " : "", dd, dd == 1 ? "denaro" : "denari");
}

void money_short(char *buf, int size, long d)
{
    long s = d / 12, dd = d % 12;
    if (s >= 20) {
        if (s % 20) snprintf(buf, size, "%ld l. %ld s.", s / 20, s % 20);
        else snprintf(buf, size, "%ld l.", s / 20);
    } else if (s && dd) snprintf(buf, size, "%ld s. %ld d.", s, dd);
    else if (s) snprintf(buf, size, "%ld s.", s);
    else snprintf(buf, size, "%ld d.", dd);
}
