/* haggle.c - offer and counter-offer. */
#include "haggle.h"

#include <math.h>
#include <string.h>

bool haggle_willing(const Npc *n) { return n->haggle >= 15; }

void haggle_begin(Haggle *h, const Npc *n, int quote, int value)
{
    memset(h, 0, sizeof(*h));
    h->active = true;
    h->quote = h->counter = quote;
    h->value = value > 0 ? value : 1;
    /* A frugal trader concedes at most 5%; an easy-going one up to 25%. */
    float maxConcession = 0.05f + 0.20f * (100 - n->frugal) / 100.0f;
    h->floor = quote - (int)floorf(h->value * maxConcession);
    h->patience = haggle_willing(n) ? 1 + n->haggle / 25 + npc_regard(n) / 2 : 0;   /* more for old friends */
    h->last = haggle_willing(n) ? HAGGLE_OPEN : HAGGLE_REFUSED;
}

HaggleOutcome haggle_offer(Haggle *h, const Npc *n, int offer)
{
    if (!h->active || h->last == HAGGLE_REFUSED || h->last == HAGGLE_WALK_AWAY) return h->last;

    if (offer >= h->counter) {                     /* matching their price */
        h->agreed = h->counter;
        h->active = false;
        return h->last = HAGGLE_ACCEPT;
    }
    int tolerance = (int)ceilf(h->value * n->closeToDeal / 100.0f);
    if (offer >= h->floor && offer >= h->counter - tolerance) {
        h->agreed = offer;
        h->active = false;
        return h->last = HAGGLE_ACCEPT;
    }

    bool lowball = offer < h->floor - h->value / 10;
    h->patience -= lowball ? 2 : 1;
    if (h->patience <= 0) {
        h->active = false;
        return h->last = HAGGLE_WALK_AWAY;
    }
    int step = (int)ceilf((h->counter - offer) * n->reachingDeal / 100.0f);
    h->counter -= step;
    if (h->counter < h->floor) h->counter = h->floor;
    return h->last = lowball ? HAGGLE_INSULTED : HAGGLE_COUNTER;
}
