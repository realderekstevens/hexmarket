/* collection.h - the collection book: every good this world trades, at
 * every tier it comes in, and when and where you first held it. */
#ifndef COLLECTION_H
#define COLLECTION_H

#include "player.h"

struct World;

/* Whether this entry belongs in the book: goods of this world, Common only
 * for coins and pack animals. */
bool collection_has(const struct World *w, int good, int tier);
/* Marks everything you now hold (caravan and holds) that wasn't found yet.
 * Returns how many were new; *best gets the finest new one as good + tier *
 * GOOD_COUNT (-1 if none). */
int  collection_note(const struct World *w, Player *p, int day, int city, int *best);
/* Entries found / in the book, overall (tier < 0) or for one tier. */
int  collection_found(const struct World *w, const Player *p, int tier, int *total);

#endif
