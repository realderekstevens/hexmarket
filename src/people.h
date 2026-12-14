/* people.h - the townspeople: thousands of ordinary people in each town.
 *
 * The player never trades with them (that's the named traders in npc.h);
 * they live in the background, and by working and buying what they need
 * they make each town's supply and demand (supply.h, works.h).
 *
 * Each Person stands for PEOPLE_PER_AGENT real people (1: Lübeck has 22,000
 * of them). People are not saved: they are rebuilt from the world's seed,
 * so the same world always has the same people. Their classes follow
 * Europa Universalis V's pop types, so per-town figures taken from it can
 * be pasted into the world's PopDef table (world_hanse.c) unchanged.
 *
 * Only worlds with town populations (the Hanse) have people; Earth has none.
 * Idea from the Roman trader game's people table (job, employer, hunger,
 * satisfaction, politics x/y) and Victoria 2's tiers of needs. */
#ifndef PEOPLE_H
#define PEOPLE_H

#include <stdbool.h>
#include <stdint.h>

struct World;

/* Real people each Person stands for. Raise it if the population figures
 * grow so large that a day of shopping gets slow. */
#define PEOPLE_PER_AGENT 1

typedef enum PopClass {
    POP_NOBLES, POP_CLERGY, POP_BURGHERS, POP_PEASANTS, POP_LABORERS, POP_SOLDIERS,
    POP_CLASS_COUNT
} PopClass;

/* Tiers of needs, most pressing first (Victoria 2's life, everyday and
 * luxury needs). */
typedef enum NeedTier { NEED_BASIC, NEED_EVERYDAY, NEED_LUXURY, NEED_TIER_COUNT } NeedTier;

typedef struct Person {
    uint16_t city;
    uint8_t  cls;               /* PopClass */
    uint8_t  content;           /* 0..255: how well life is going: needs met, and pay to spare */
    int16_t  job;               /* index into the world's works, -1 = none */
    uint8_t  met[NEED_TIER_COUNT];  /* 0..255: how well each tier of needs was met lately */
    int8_t   politicsX, politicsY;  /* reserved: the socio-political grid (-100..100) */
    float    money;             /* d on hand */
    float    wage;              /* d a day from work (0 = none) */
    uint32_t seed;              /* name and quirks */
} Person;

/* What a day brings in, in d, for a class (a person gets 0.8..1.2 times
 * it): rents for nobles, tithes and fees for the clergy, trade and crafts
 * for burghers, the town's fields for peasants, day labor (carrying,
 * carting, building, service) for laborers, the watch's pay for soldiers.
 * People hired at a work earn PEOPLE_WORK_WAGE instead: steady work pays
 * a little better than day labor. */
#define PEOPLE_WORK_WAGE 6.0f
float people_class_income(int cls);
/* How many days of income people keep at most; past that, money goes on
 * rent, taxes, alms and the like (it leaves the town's goods markets). */
#define PEOPLE_SAVINGS_DAYS 30.0f
/* Each day one in PEOPLE_SHOP_DAYS people gets paid and shops for that
 * many days, so a day's work for the whole town stays small. */
#define PEOPLE_SHOP_DAYS 7

/* A good people need, in d of it (at its base worth) per person a day. */
typedef struct NeedDef { int good; float d; } NeedDef;
/* The goods of a tier and how many (goods the world doesn't trade are
 * skipped when shopping). */
const NeedDef *people_needs(int tier, int *count);
/* How much of each tier a class wants, times the tier's amounts: nobles
 * eat better and live in luxury, laborers rarely see a fur. */
float people_need_k(int cls, int tier);
/* A person's purchases move their town's market by this many units for
 * each unit they buy: the markets in supply.h are counted per 1,000
 * people (works.h's TOWN_NEED basket per 1,000 people a day). */
#define PEOPLE_MARKET_SCALE 0.001f

/* Short lower-case name of a class: "burghers". */
const char *pop_class_name(int cls);
/* The share of each class in a town's people, in percent, when the world
 * gives no figures for it (sums to 100). */
void  people_default_mix(bool capital, int pct[POP_CLASS_COUNT]);
/* How many people of each class a town has: the world's PopDef figures if
 * it has them, else its population split by people_default_mix. In real
 * people, not Persons. Returns the total. */
int   people_town_counts(const struct World *w, int city, int counts[POP_CLASS_COUNT]);
/* Build every town's people (World.people, City.firstPerson/personCount)
 * from the world's seed. Frees any built before. */
void  people_build(struct World *w);
void  people_free(struct World *w);
/* Hire each town's works from its laborers (World.workStaff). Rural works
 * draw on the countryside, which has no Persons: they keep their headcount.
 * Called by people_build. */
void  people_assign_jobs(struct World *w);
/* Real people working at work i: its staff when the world has people,
 * else (and for rural works) WorkDef.workers. */
int   work_staff(const struct World *w, int work);
/* One day of the townspeople's lives: a share of them is paid and shops,
 * most pressing needs first, as far as their money goes at the town's
 * prices. What they buy leaves the town's market (supply_add). */
void  people_day(struct World *w, int day);
/* Rebuild the people and give them four weeks of shopping at today's
 * prices without touching the markets, so a new or loaded game opens with
 * their moods settled (people aren't saved). */
void  people_warm(struct World *w, int day);
/* People of a class in a town (real people; cls < 0: everyone). */
int   people_count(const struct World *w, int city, int cls);
/* How a town's people are doing, for the panel and the traders' talk. */
#define PEOPLE_HUNGRY_MET 192   /* basic needs met below this lately = going hungry */
typedef struct PeopleSummary {
    int   total;                        /* real people */
    int   count[POP_CLASS_COUNT];
    int   hungry[POP_CLASS_COUNT];      /* going without enough to eat */
    int   hungryTotal;
    int   atWorks;                      /* hired at the town's works */
    float content[POP_CLASS_COUNT];     /* mean contentment 0..255 */
    float contentAll;
    float met[POP_CLASS_COUNT][NEED_TIER_COUNT];   /* mean 0..255 */
    int   dearNeed;                     /* the basic need dearest here today, -1 = none dear */
} PeopleSummary;
/* Fills s for a town; false (and s zeroed) when it has no people. */
bool  people_summary(const struct World *w, int city, PeopleSummary *s);
/* A word for a contentment level: "prosperous" .. "restless". */
const char *people_mood_name(float content);
/* The class worst off (lowest basic needs met; ties go to the larger),
 * or -1 when everyone eats. */
int   people_worst_class(const PeopleSummary *s);
/* What a town's people would buy of a good a day, in units, if they could
 * afford all their needs (0 for a town without people). */
float people_use(const struct World *w, int city, int good);

/* The class that buys the most of a good in a town (by its needs), or -1. */
int   people_main_buyer(const struct World *w, int city, int good);

/* A person's given name (from their realm's names). */
const char *person_name(const struct World *w, const Person *p);

#endif
