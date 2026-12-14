/* shipping.h - the towns trade with each other.
 *
 * Besides you, the League's own cogs and the carters on the roads carry
 * goods from where they're cheap to where they're dear. Every pair of towns
 * has a link: by cog if both are ports, else by cart overland (whichever
 * costs less), with its days on the way. Each day a little of each good
 * flows along a link when the price gap between its ends is wider than the
 * cost of carrying it (a base charge, the days, and any export duty); goods
 * a realm bans from export don't go. Flows narrow price gaps but never
 * close them: what's left is what a merchant can still earn, and the
 * nearer towns feel each other most.
 *
 * Sea links rest in winter: Hanse ships stayed in port from Martinmas
 * (11 November) to St Peter's Chair (22 February).
 *
 * Only worlds that ask for it (WorldDef.shipping: the Hanse) trade; Earth
 * doesn't. Links are rebuilt with the world, not saved; recent flows
 * (for news and the map) aren't saved either. */
#ifndef SHIPPING_H
#define SHIPPING_H

#include <stdbool.h>

struct World;

typedef struct TradeLink {
    int   a, b;           /* towns, a < b */
    bool  sea;            /* by cog; else by cart */
    float days;           /* on the way */
    float friction;       /* the gap in log price that carrying costs (shipping_friction) */
    int  *tiles; int count;   /* the way, from a to b (for the map) */
} TradeLink;

/* What carrying costs, as a share of a good's price: a base charge for
 * loading, handling and the risk, then so much a day. */
#define SHIPPING_BASE       0.12f
#define SHIPPING_SEA_DAY    0.012f
#define SHIPPING_LAND_DAY   0.04f
/* Links longer than this aren't worth anyone's while. */
#define SHIPPING_MAX_SEA_DAYS  30.0f
#define SHIPPING_MAX_LAND_DAYS 14.0f
/* How hard the carriers press a gap: each day a link closes this share of
 * the gap beyond its carrying cost, less the longer the way (half at
 * SHIPPING_REACH_DAYS). Small against the markets' own recovery
 * (supply.h), so towns keep their character. */
#ifndef SHIPPING_RATE
#define SHIPPING_RATE       0.02f
#endif
#define SHIPPING_REACH_DAYS 10.0f
/* Towns this close by road trade by cart, whatever the sea route says. */
#define SHIPPING_CART_DAYS  3.0f
/* Days for the remembered flows (news, map) to halve. */
#define SHIPPING_FLOW_HALF_LIFE 15.0f
/* Martinmas and St Peter's Chair, as days of the year. */
#define SHIPPING_ICE_FROM 315
#define SHIPPING_ICE_TO   53

/* The carrying cost of a link of so many days, as a gap in log price. */
float shipping_friction(bool sea, float days);
/* Build every town's links (World.links). Frees any built before. */
void  shipping_build(struct World *w);
void  shipping_free(struct World *w);
/* Are the sea lanes open on game day `day`? (Always, without a calendar.) */
bool  shipping_sea_open(const struct World *w, int day);
/* One day of the towns' trade (supply_settle calls it). */
void  shipping_day(struct World *w, int day);
/* Forget the remembered flows (with supply_reset). */
void  shipping_reset(struct World *w);
/* The link between two towns, or -1. */
int   shipping_link(const struct World *w, int a, int b);
/* d of a good carried lately from town `from` to town `to` (decayed;
 * 0 if none or the other way). */
float shipping_flow(const struct World *w, int from, int to, int good);
/* Where a town's good has lately come from most: the town, or -1 (and the
 * d through *d). */
int   shipping_main_source(const struct World *w, int city, int good, float *d);
/* The most remarkable shipment lately, as news ("News from Lübeck: cogs
 * from Danzig bring grain by the shipload."), if anything has moved more
 * than SHIPPING_NEWS_D lately and it isn't *last (its key, updated).
 * False if there's nothing to tell. */
#define SHIPPING_NEWS_D 60.0f
bool  shipping_news(const struct World *w, int *last, char *out, int len);
/* d carried along a link lately, all goods, both ways. */
float shipping_link_traffic(const struct World *w, int link);

#endif
