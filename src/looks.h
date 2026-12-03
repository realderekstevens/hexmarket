/* looks.h - what a trader looks like and how they feel.
 *
 * A portrait is built from layered parts picked from the trader's seed, so a
 * trader looks the same on every visit: head shape and skin tone (weighted
 * by realm), hair, headwear (by realm, or by profession for priests and
 * soldiers), clothing and a prop (by profession) over a backdrop for the
 * realm. The expression layer comes from their mood and the last thing that
 * happened. Drawing lives in portrait.c; this file only decides. */
#ifndef LOOKS_H
#define LOOKS_H

#include <stdint.h>
#include "npc.h"

struct World;

#define LOOK_HEADS 6
#define LOOK_SKINS 6
#define LOOK_HAIRS 10
#define LOOK_BEARDS 6     /* 0 = none */

typedef enum Headwear { HW_NONE, HW_COIF, HW_HOOD, HW_CAP, HW_TURBAN, HW_FUR_HAT, HW_HELM, HW_COUNT } Headwear;

typedef struct PortraitParts {
    uint8_t head, skin, hair, hairColor, beard, headwear;
    uint8_t clothing;       /* profession */
    uint8_t backdrop;       /* realm */
} PortraitParts;

PortraitParts portrait_parts(const Npc *n);

typedef enum Expression {
    EXPR_NEUTRAL, EXPR_PLEASED, EXPR_DOUBTFUL, EXPR_STERN, EXPR_THINKING, EXPR_ANGRY, EXPR_SMILING, EXPR_TURNED_AWAY,
    EXPR_COUNT
} Expression;

/* How events move a trader's mood (-100..100). It halves with each day
 * that passes, so a quarrel is forgotten within a week. */
#define MOOD_LIKED_GOOD    3
#define MOOD_DISLIKED_GOOD (-2)
#define MOOD_REFUSED       (-4)
#define MOOD_INSULTED      (-15)
#define MOOD_DEAL          10
#define MOOD_WALK_AWAY     (-30)

void npc_mood_add(Npc *n, int delta);
void npc_mood_settle(Npc *n, int day);    /* apply the daily fade up to `day` */
/* Their resting face when nothing just happened. */
Expression expression_for_mood(int mood);

#endif
