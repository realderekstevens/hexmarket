/* Merchant Dude Tycoon: the goods a Florentine spicer-mercer sells, c.1400.
 * The numbers come from src/home3d/CATALOGUE.md (sources are listed there).
 * Names are English first, with the Florentine word beside it. */
#pragma once
#include "raylib.h"

typedef enum GoodsCategory {
    CAT_SPICE, CAT_DYE, CAT_COLOUR, CAT_WAX, CAT_MEDICINE, CAT_MERCERY, CAT_COUNT
} GoodsCategory;

typedef enum GoodsUnit {
    UNIT_LIBBRA, UNIT_ONCIA, UNIT_REAM, UNIT_BOOK, UNIT_BRACCIO, UNIT_DOZEN, UNIT_HUNDRED, UNIT_PAIR, UNIT_COUNT
} GoodsUnit;

/* How a lot of the good looks on the shelf. */
typedef enum Container {
    CT_SACK,      /* open burlap sack showing what is inside */
    CT_JAR,       /* majolica albarello */
    CT_CASKET,    /* small wooden box, lid open */
    CT_LOAF,      /* sugar loaf in blue paper */
    CT_BILLETS,   /* a bundle of dyewood */
    CT_CAKES,     /* a stack of wax cakes */
    CT_CANDLES,   /* a tied bundle of candles */
    CT_REAM,      /* a ream of paper, tied */
    CT_SPOOLS,    /* spools of thread on a tray */
    CT_ROLLS,     /* rolls of ribbon */
    CT_GLOVES,    /* pairs of gloves, stacked */
    CT_BOOKS,     /* little books of gold leaf */
    CT_COUNT
} Container;

/* The three quality classes, best first. */
enum { CLASS_FINE, CLASS_GOOD, CLASS_COMMON, CLASS_COUNT };

typedef struct Ware {
    const char *en, *it;        /* "Black pepper", "pepe" */
    GoodsCategory cat;
    GoodsUnit unit;
    int price[CLASS_COUNT];     /* retail, in denari per unit (12 d. = 1 soldo) */
    const char *grade[CLASS_COUNT];   /* the period name of each class, or NULL */
    const char *from;
    Container container;
    Color content;              /* the colour of the stuff itself */
    int lotQty;                 /* how many units one lot holds */
} Ware;

extern const Ware WARES[];
extern const int WARES_COUNT;

const char *ware_class_en(int cls);    /* "Fine" */
const char *ware_class_it(int cls);    /* "fino" */
const char *ware_category_en(GoodsCategory c);
const char *ware_category_it(GoodsCategory c);
/* "libbra" / "libbre", and a note for modern readers ("about 340 g"). */
const char *ware_unit_name(GoodsUnit u, int qty);
const char *ware_unit_note(GoodsUnit u);

/* Money. The florin is gold and floats against the silver lira of account. */
#define SOLDI_PER_FLORIN_1400 77
/* "3 lire 4 soldi 6 denari", "18 soldi", "8 denari" */
void money_lsd(char *buf, int size, long denari);
/* "18 s.", "1 l. 4 s.", "6 d." */
void money_short(char *buf, int size, long denari);
