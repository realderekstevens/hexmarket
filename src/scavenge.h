/* scavenge.h - picking over what the old world left: sites on the map, what
 * can be found in them, and when they fill up again.
 *
 * Sites are part of the world (built from its seed); what you've seen of them
 * and searched is the player's, and saved. */
#ifndef SCAVENGE_H
#define SCAVENGE_H

#include <stdbool.h>
#include "goods.h"
#include "player.h"
#include "world.h"

#define SCAV_SIGHT_KM 35.0f     /* how far off you can make out a site */
#define SCAV_RESTOCK_MIN 30     /* days until a stripped site is worth another look */
#define SCAV_RESTOCK_SPAN 31
#define SCAV_DUMP_RESTOCK 7     /* a town dump: people keep throwing things out */

typedef enum SiteKind {
    SITE_DUMP, SITE_GAS_STATION, SITE_DINER, SITE_MOTEL, SITE_GARAGE, SITE_JUNKYARD, SITE_FARMHOUSE, SITE_STORE,
    SITE_SCHOOL, SITE_CLINIC, SITE_OIL_CAMP, SITE_SUBSTATION, SITE_WAREHOUSE, SITE_HOSPITAL, SITE_ARMORY,
    SITE_KIND_COUNT
} SiteKind;

typedef struct Site {
    int tile;
    SiteKind kind;
    int town;               /* a dump's town, else -1 */
    int loads;              /* searches it is good for */
    bool hot;               /* stands in a hot zone: better finds, and iodine to reach */
    uint32_t seed;
    char name[40];
} Site;

const char *site_kind_name(SiteKind k);
/* "Mostly car parts and metal." */
void site_hint(const Site *s, char *out, int len);

/* Lays out the world's sites (the wasteland only). */
void scavenge_build(World *w);
int  scavenge_site_at(const World *w, int tile);    /* site index or -1 */

/* Marks every site in sight of the tile as seen. Returns how many are new,
 * and the last of them in *which. */
int  scavenge_look(const World *w, Player *p, int tile, int *which);

/* Searches left today, and if none, the day it's worth coming back. */
int  scavenge_left(const World *w, const Player *p, int site, int day);
int  scavenge_ready_day(const World *w, const Player *p, int site);
/* One search: takes a day (the caller moves the clock on), uses up one of the
 * site's searches and puts the finds in *haul. False if there's nothing left. */
bool scavenge_search(const World *w, Player *p, int site, Inventory *haul);
/* The same day spent digging by hand: *haul is what a search turns up and as
 * much again, for dig_start to bury. */
bool scavenge_bury(const World *w, Player *p, int site, Inventory *haul);

/* As much of the haul as the pack will take, dearest for its weight first.
 * What doesn't fit stays in the haul. Returns units taken. */
int  scavenge_take_all(Inventory *pack, Inventory *haul);
/* n units of one good at one tier, as far as they fit. */
int  scavenge_take(Inventory *pack, Inventory *haul, int good, int tier, int n);

#endif
