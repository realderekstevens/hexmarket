/* people.c - the townspeople (see people.h). */
#include "people.h"
#include "world.h"
#include "supply.h"
#include "goods.h"

#include <stdlib.h>
#include <string.h>

static const char *const CLASS_NAMES[POP_CLASS_COUNT] = {
    "nobles", "clergy", "burghers", "peasants", "laborers", "soldiers"
};

const char *pop_class_name(int cls)
{
    return cls >= 0 && cls < POP_CLASS_COUNT ? CLASS_NAMES[cls] : "people";
}

/* A Hanse town c. 1400, roughly: a few noble households, the clergy of its
 * churches and friaries, a third burghers (merchants, master craftsmen and
 * their families), half laborers (journeymen, porters, carters, servants,
 * the poor), townsfolk who farm the town's own fields, and the watch.
 * Capitals hold a court and a garrison. */
void people_default_mix(bool capital, int pct[POP_CLASS_COUNT])
{
    static const int TOWN[POP_CLASS_COUNT]    = { 1, 3, 30, 12, 52, 2 };
    static const int CAPITAL[POP_CLASS_COUNT] = { 2, 3, 30, 12, 50, 3 };
    memcpy(pct, capital ? CAPITAL : TOWN, sizeof(int) * POP_CLASS_COUNT);
}

int people_town_counts(const World *w, int city, int counts[POP_CLASS_COUNT])
{
    memset(counts, 0, sizeof(int) * POP_CLASS_COUNT);
    if (city < 0 || city >= w->cityCount) return 0;
    const City *c = &w->cities[city];
    for (int i = 0; w->def && i < w->def->popCount; i++) {
        const PopDef *pd = &w->def->pops[i];
        if (!pd->town || strcmp(pd->town, c->name)) continue;
        int total = 0;
        for (int k = 0; k < POP_CLASS_COUNT; k++) total += counts[k] = pd->count[k];
        return total;
    }
    if (c->population <= 0) return 0;
    int pct[POP_CLASS_COUNT];
    people_default_mix(c->capital, pct);
    /* Largest remainder, so the classes add up to the population exactly. */
    int total = 0;
    for (int k = 0; k < POP_CLASS_COUNT; k++) total += counts[k] = c->population * pct[k] / 100;
    for (int k = 0; total < c->population; k = (k + 1) % POP_CLASS_COUNT)
        if (c->population * pct[k] % 100) { counts[k]++; total++; }
    return total;
}

static uint32_t mix32(uint32_t h)
{
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
    return h;
}

/* Money on hand to start with, in d: a few weeks of a laborer's bread, a
 * noble's purse of silver. Each person gets 0.5..1.5 times their class's. */
static const float START_MONEY[POP_CLASS_COUNT] = { 240.0f, 60.0f, 40.0f, 8.0f, 5.0f, 10.0f };

void people_build(World *w)
{
    people_free(w);
    int total = 0, counts[POP_CLASS_COUNT];
    for (int c = 0; c < w->cityCount; c++) {
        int n = 0;
        people_town_counts(w, c, counts);
        for (int k = 0; k < POP_CLASS_COUNT; k++) n += (counts[k] + PEOPLE_PER_AGENT - 1) / PEOPLE_PER_AGENT;
        total += n;
    }
    if (!total) return;
    w->people = calloc((size_t)total, sizeof(Person));
    if (!w->people) return;
    for (int c = 0; c < w->cityCount; c++) {
        City *city = &w->cities[c];
        city->firstPerson = w->peopleCount;
        people_town_counts(w, c, counts);
        for (int k = 0; k < POP_CLASS_COUNT; k++) {
            int agents = (counts[k] + PEOPLE_PER_AGENT - 1) / PEOPLE_PER_AGENT;
            for (int i = 0; i < agents; i++) {
                Person *p = &w->people[w->peopleCount];
                uint32_t h = mix32(w->seed * 0x9e3779b9u ^ (uint32_t)w->peopleCount * 0x85ebca6bu ^ 0x50e09e1eu);
                p->city = (uint16_t)c;
                p->cls = (uint8_t)k;
                p->job = -1;
                p->content = 128;
                for (int t = 0; t < NEED_TIER_COUNT; t++) p->met[t] = t == NEED_BASIC ? 255 : 128;
                p->seed = h;
                p->money = START_MONEY[k] * (0.5f + (float)(mix32(h) % 1001) / 1000.0f);
                p->politicsX = (int8_t)((int)(mix32(h ^ 0x1234u) % 41) - 20);   /* most people near the middle */
                p->politicsY = (int8_t)((int)(mix32(h ^ 0x5678u) % 41) - 20);
                w->peopleCount++;
            }
        }
        city->personCount = w->peopleCount - city->firstPerson;
    }
    people_assign_jobs(w);
}

float people_class_income(int cls)
{
    static const float INCOME[POP_CLASS_COUNT] = { 24.0f, 8.0f, 10.0f, 4.5f, 5.0f, 5.0f };
    return cls >= 0 && cls < POP_CLASS_COUNT ? INCOME[cls] : 0.0f;
}

void people_assign_jobs(World *w)
{
    memset(w->workStaff, 0, sizeof w->workStaff);
    for (int i = 0; i < w->peopleCount; i++) {
        Person *p = &w->people[i];
        p->job = -1;
        p->wage = people_class_income(p->cls) * (0.8f + 0.4f * (float)(mix32(p->seed ^ 0x77u) % 1001) / 1000.0f);
    }
    if (!w->peopleCount || !w->def) return;
    for (int k = 0; k < w->def->workCount && k < WORLD_MAX_WORKS; k++) {
        const WorkDef *wk = &w->def->works[k];
        if (wk->rural) continue;
        int c = -1;
        for (int j = 0; j < w->cityCount; j++) if (!strcmp(w->cities[j].name, wk->town)) c = j;
        if (c < 0) continue;
        const City *city = &w->cities[c];
        int want = (wk->workers + PEOPLE_PER_AGENT - 1) / PEOPLE_PER_AGENT, got = 0;
        for (int i = 0; i < city->personCount && got < want; i++) {
            Person *p = &w->people[city->firstPerson + i];
            if (p->cls != POP_LABORERS || p->job >= 0) continue;
            p->job = (int16_t)k;
            p->wage = PEOPLE_WORK_WAGE;
            got++;
        }
        w->workStaff[k] = got * PEOPLE_PER_AGENT;
    }
}

int work_staff(const World *w, int work)
{
    if (!w->def || work < 0 || work >= w->def->workCount) return 0;
    const WorkDef *wk = &w->def->works[work];
    if (wk->rural || !w->peopleCount || work >= WORLD_MAX_WORKS) return wk->workers;
    return w->workStaff[work] < wk->workers ? w->workStaff[work] : wk->workers;
}

/* The basic tier is what a town of 1,000 used to eat and drink a day
 * (works.h); everyday goods keep a house and its people dressed; luxuries
 * are for those who can pay. */
static const NeedDef BASIC[] = {
    { GOOD_GRAIN, 1.25f }, { GOOD_BEER, 0.8f }, { GOOD_SALT_FISH, 0.4f }, { GOOD_SALT, 0.3f }, { GOOD_STOCKFISH, 0.3f },
};
static const NeedDef EVERYDAY[] = {
    { GOOD_WOOL_CLOTH, 0.3f }, { GOOD_TIMBER, 0.3f }, { GOOD_WINE, 0.2f }, { GOOD_LINEN, 0.15f }, { GOOD_CANDLES, 0.1f },
};
static const NeedDef LUXURY[] = {
    { GOOD_FURS, 0.3f }, { GOOD_WAX, 0.1f }, { GOOD_PEPPER, 0.1f }, { GOOD_SILK, 0.1f }, { GOOD_GLASS, 0.05f }, { GOOD_BOOKS, 0.05f },
};

const NeedDef *people_needs(int tier, int *count)
{
    switch (tier) {
    case NEED_BASIC:    *count = (int)(sizeof BASIC / sizeof BASIC[0]); return BASIC;
    case NEED_EVERYDAY: *count = (int)(sizeof EVERYDAY / sizeof EVERYDAY[0]); return EVERYDAY;
    case NEED_LUXURY:   *count = (int)(sizeof LUXURY / sizeof LUXURY[0]); return LUXURY;
    default:            *count = 0; return NULL;
    }
}

float people_need_k(int cls, int tier)
{
    static const float K[POP_CLASS_COUNT][NEED_TIER_COUNT] = {
        { 1.5f, 4.0f, 10.0f },   /* nobles */
        { 1.0f, 2.0f, 2.0f },    /* clergy: candles, wax and books for the churches */
        { 1.1f, 1.5f, 1.0f },    /* burghers */
        { 0.9f, 0.5f, 0.0f },    /* peasants: much of their food is their own */
        { 1.0f, 0.6f, 0.0f },    /* laborers */
        { 1.1f, 0.8f, 0.0f },    /* soldiers */
    };
    return cls >= 0 && cls < POP_CLASS_COUNT && tier >= 0 && tier < NEED_TIER_COUNT ? K[cls][tier] : 0.0f;
}

void people_day(World *w, int day)
{
    if (!w->peopleCount) return;
    /* A day of each tier at each town's prices today, for one person at
     * k = 1; and how much of each tier each class bought (sum of shares). */
    static float cost[WORLD_MAX_CITIES][NEED_TIER_COUNT];
    static float filled[WORLD_MAX_CITIES][POP_CLASS_COUNT][NEED_TIER_COUNT];
    float k[POP_CLASS_COUNT][NEED_TIER_COUNT];
    for (int cls = 0; cls < POP_CLASS_COUNT; cls++)
        for (int t = 0; t < NEED_TIER_COUNT; t++) k[cls][t] = people_need_k(cls, t);
    memset(filled, 0, sizeof filled);
    for (int c = 0; c < w->cityCount; c++)
        for (int t = 0; t < NEED_TIER_COUNT; t++) {
            int n; const NeedDef *nd = people_needs(t, &n);
            cost[c][t] = 0;
            for (int i = 0; i < n; i++) if (world_has_good(w, nd[i].good)) cost[c][t] += nd[i].d * supply_level(w, c, nd[i].good);
            cost[c][t] *= PEOPLE_SHOP_DAYS;
        }
    int cohort = ((day % PEOPLE_SHOP_DAYS) + PEOPLE_SHOP_DAYS) % PEOPLE_SHOP_DAYS;
    for (int i = cohort; i < w->peopleCount; i += PEOPLE_SHOP_DAYS) {
        Person *p = &w->people[i];
        p->money += p->wage * PEOPLE_SHOP_DAYS;
        for (int t = 0; t < NEED_TIER_COUNT; t++) {
            float want = cost[p->city][t] * k[p->cls][t];
            float f;
            if (want <= 0.0f) f = 1.0f;                       /* wants none of it: content */
            else {
                f = p->money >= want ? 1.0f : (p->money > 0 ? p->money / want : 0.0f);
                p->money -= want * f;
                filled[p->city][p->cls][t] += f;
            }
            p->met[t] = (uint8_t)(p->met[t] / 2 + (int)(f * 127.5f));
        }
        int c = (6 * p->met[NEED_BASIC] + 3 * p->met[NEED_EVERYDAY] + p->met[NEED_LUXURY]) / 10;
        p->content = (uint8_t)(p->content / 2 + c / 2);
        float keep = p->wage * PEOPLE_SAVINGS_DAYS;
        if (p->money > keep) p->money = keep;
    }
    /* What was bought leaves each town's market. */
    for (int c = 0; c < w->cityCount; c++)
        for (int t = 0; t < NEED_TIER_COUNT; t++) {
            float share = 0;   /* person-days of the tier bought */
            for (int cls = 0; cls < POP_CLASS_COUNT; cls++) share += filled[c][cls][t] * k[cls][t];
            if (share <= 0) continue;
            share *= PEOPLE_SHOP_DAYS * PEOPLE_PER_AGENT * PEOPLE_MARKET_SCALE;
            int n; const NeedDef *nd = people_needs(t, &n);
            for (int g = 0; g < n; g++)
                if (world_has_good(w, nd[g].good)) supply_add(w, c, nd[g].good, -nd[g].d * share / (float)GOODS[nd[g].good].value);
        }
}

void people_free(World *w)
{
    free(w->people);
    w->people = NULL;
    w->peopleCount = 0;
    for (int c = 0; c < w->cityCount; c++) w->cities[c].firstPerson = w->cities[c].personCount = 0;
}

int people_count(const World *w, int city, int cls)
{
    if (city < 0 || city >= w->cityCount) return 0;
    const City *c = &w->cities[city];
    int n = 0;
    for (int i = 0; i < c->personCount; i++)
        if (cls < 0 || w->people[c->firstPerson + i].cls == cls) n++;
    return n * PEOPLE_PER_AGENT;
}

const char *person_name(const World *w, const Person *p)
{
    if (!w->def || p->city >= w->cityCount) return "someone";
    const char *nm = w->def->realms[w->cities[p->city].realm].names[mix32(p->seed ^ 0xabcdu) % 12];
    return nm ? nm : "someone";
}
