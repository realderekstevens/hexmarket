/* haggle.h - haggling over a deal's balance.
 *
 * Amounts are what the player pays (negative = the player receives), so a
 * lower number is always better for the player. The trader opens at their
 * quoted price and will never go below a floor set by how frugal they are.
 * Each offer costs patience; a lowball costs double. Offers within
 * closeToDeal% of the deal's value are accepted outright; otherwise they
 * counter, moving reachingDeal% of the way towards you. Out of patience,
 * they walk away for the day. */
#ifndef HAGGLE_H
#define HAGGLE_H

#include <stdbool.h>
#include "npc.h"

typedef enum HaggleOutcome {
    HAGGLE_OPEN,            /* nothing offered yet */
    HAGGLE_COUNTER,         /* they countered */
    HAGGLE_INSULTED,        /* they countered, offended by a lowball */
    HAGGLE_ACCEPT,          /* deal at h->agreed */
    HAGGLE_WALK_AWAY,       /* they've had enough for today */
    HAGGLE_REFUSED          /* this trader never haggles */
} HaggleOutcome;

typedef struct Haggle {
    bool active;
    int quote;              /* their opening price */
    int value;              /* size of the deal (bought + sold), for percentages */
    int counter;            /* their current price */
    int floor;              /* the best they'll ever do */
    int patience;
    int agreed;             /* valid when last == HAGGLE_ACCEPT */
    HaggleOutcome last;
} Haggle;

bool haggle_willing(const Npc *n);
void haggle_begin(Haggle *h, const Npc *n, int quote, int value);
HaggleOutcome haggle_offer(Haggle *h, const Npc *n, int offer);

#endif
