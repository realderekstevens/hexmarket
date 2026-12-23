/* base.h - your place in Austin: first a lockup, then a garage, and that's
 * as big as it gets. Goods left there are safe, and can be sold from there
 * when you trade in the Austin market. */
#ifndef BASE_H
#define BASE_H

#include <stdbool.h>
#include "player.h"
#include "world.h"

typedef enum BaseLevel { BASE_NONE, BASE_LOCKUP, BASE_GARAGE, BASE_LEVELS } BaseLevel;
typedef struct BaseDef {
    const char *name, *about;
    int price;
    int store;              /* pounds of goods */
    int spaces;             /* vehicles under its roof */
} BaseDef;
extern const BaseDef BASES[BASE_LEVELS];

int  base_city(const World *w);                         /* Austin, or -1 in other worlds */
bool base_here(const World *w, const Player *p);        /* you're in its town */
/* Buys the lockup, or the garage once you have that. */
bool base_buy(const World *w, Player *p);
/* How many of a good would move in (or out), and moving them. Money stays on you. */
int  base_movable(const Player *p, int good, bool in);
int  base_move(Player *p, int good, int n, bool in);
/* The store as a trading inventory with your purse, and writing it back. */
Inventory base_trade_store(const Player *p);
void base_trade_commit(Player *p, Inventory *store);

#endif
