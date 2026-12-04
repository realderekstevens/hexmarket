/* dialogue.h - what traders say when you talk to them, built from their own
 * data: who they are, what they want, and a tip for the road. */
#ifndef DIALOGUE_H
#define DIALOGUE_H

#include <stdbool.h>
#include "goods.h"
#include "npc.h"

struct World;

typedef enum TalkTopic { TALK_WHO, TALK_NEEDS, TALK_ADVICE, TALK_GOODBYE, TALK_TRADE, TALK_COUNT } TalkTopic;

/* Reputation at which advice names a town, and at which it adds the price. */
#define ADVICE_REP_TOWN  1
#define ADVICE_REP_PRICE 3

/* "spices, luxury, religious" -> "spices, luxuries and religious goods". */
void dialogue_list(const char *in, char *out, int len);

/* Writes the trader's answer, in quotes, into out. `city` is the market you
 * are in. Advice is given once per trader per day (n->adviceDay): asking
 * again gets a brush-off and returns false. */
/* What "How's trade?" talks about in a town: its cheapest good worth a
 * word, one of its three dearest goods (pick 0 = the dearest; the trader
 * and the day choose), and the nearest town that has that one clearly
 * cheaper (-1s when there's nothing to say). */
void dialogue_town_picks(const struct World *w, int city, int pick, int *cheap, int *dear, int *from);

bool dialogue_say(const struct World *w, Npc *n, const Inventory *player, int city, int day, TalkTopic topic, char *out, int len);

#endif
