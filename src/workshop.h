/* workshop.h - what each trader does with their stock between your visits.
 *
 * Every profession has a trade: a smith works iron into tools, a weaver
 * turns raw wool into cloth, a farmer grows grain, an innkeeper brews and
 * serves, a jeweller polishes stones finer. Day by day traders run their
 * workshop as far as their inputs allow, use up what their trade consumes,
 * sell to the townsfolk, buy what they run short of, and take a delivery of
 * their usual wares every few days. Their stock, and so their prices, change
 * while you're away.
 *
 * Traders buy and sell with the townsfolk off the town's books: the town's
 * own economy (works, people, supply) is the background they price from. */
#ifndef WORKSHOP_H
#define WORKSHOP_H

#include <stdbool.h>
#include "npc.h"

struct World;

/* One day at the stall. `deliver`: their usual wares are topped up today. */
void workshop_day(const struct World *w, Npc *n, int day, bool deliver, WorkLog *log);
/* Price factor from their own stock: inputs they're short of fetch more,
 * outputs piling up go cheaper. 1 = no effect. */
float workshop_price_k(const struct World *w, const Npc *n, int good, bool theySell);
bool  workshop_uses(const struct World *w, int profession, int good);
bool  workshop_makes(const struct World *w, int profession, int good);
/* "I work iron into tools and blades." (empty if the trade makes nothing) */
const char *workshop_line(const struct World *w, int profession);
/* "Since you were here I've made 6 tools and used 12 iron." in buf, or "". */
void workshop_news(const WorkLog *log, char *buf, int len);

#endif
