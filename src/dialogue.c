/* dialogue.c - trader lines for Who are you?, What do you need?, Any advice?
 * and Goodbye. */
#include "dialogue.h"
#include "world.h"
#include "law.h"
#include "haggle.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* A good's name inside a sentence: "salt", but "Flemish cloth". */
static const char *good_in_text(int g, char *buf, int len)
{
    snprintf(buf, len, "%s", GOODS[g].name);
    bool proper = g == GOOD_WOOL_CLOTH || g == GOOD_GLASS || g == GOOD_AMBER || g == GOOD_PEARLS;
    if (!proper) buf[0] = (char)tolower((unsigned char)buf[0]);
    return buf;
}

/* "spices, luxury, religious" -> "spices, luxuries and religious goods":
 * category names as nouns, with an "and" before the last. */
void dialogue_list(const char *in, char *out, int len)
{
    static const struct { const char *tag, *noun; } NOUNS[] = {
        { "luxury", "luxuries" }, { "religious", "religious goods" }, { "household", "household goods" },
        { "medicine", "medicines" }, { "timber", "timber" },
    };
    char items[8][32];
    int count = 0;
    const char *p = in;
    while (*p && count < 8) {
        const char *e = strstr(p, ", ");
        int n = e ? (int)(e - p) : (int)strlen(p);
        if (n > 31) n = 31;
        memcpy(items[count], p, n);
        items[count][n] = 0;
        for (size_t k = 0; k < sizeof NOUNS / sizeof NOUNS[0]; k++)
            if (!strcmp(items[count], NOUNS[k].tag)) snprintf(items[count], sizeof items[count], "%s", NOUNS[k].noun);
        count++;
        p = e ? e + 2 : p + n;
    }
    out[0] = 0;
    for (int i = 0; i < count; i++) {
        size_t used = strlen(out);
        snprintf(out + used, len - used, "%s%s", i == 0 ? "" : (i == count - 1 ? " and " : ", "), items[i]);
    }
}

static float city_distance(const struct World *w, int a, int b)
{
    const float D = 3.14159265f / 180.0f;
    float la1 = w->cities[a].lat * D, la2 = w->cities[b].lat * D, dlo = (w->cities[a].lon - w->cities[b].lon) * D;
    float c = sinf(la1) * sinf(la2) + cosf(la1) * cosf(la2) * cosf(dlo);
    return acosf(fmaxf(-1.0f, fminf(1.0f, c)));
}

/* The best price any resident trader in `city` pays for a good; 0 if none buys. */
static int best_buy_price(const struct World *w, int city, int g)
{
    const City *c = &w->cities[city];
    int best = 0;
    for (int i = 0; i < c->npcCount; i++) {
        const Npc *t = &w->npcs[c->firstNpc + i];
        if (!npc_will_buy(w, t, g)) continue;
        int p = npc_buy_price(w, t, g);
        if (p > best) best = p;
    }
    return best;
}

static void who(const struct World *w, const Npc *n, int day, char *out, int len)
{
    const char *prof = profession_name(n->profession);
    char lower[32];
    snprintf(lower, sizeof lower, "%s", prof);
    lower[0] = (char)tolower((unsigned char)lower[0]);
    const char *temper = !haggle_willing(n) ? " My prices are fixed." : (n->frugal > 70 ? " I drive a hard bargain." : "");
    if (n->traveller) {
        int left, next;
        int here = npc_city_on(w, n, day, &left, &next);
        const char *home = w->cities[n->city].name;
        if (here >= 0)
            snprintf(out, len, "\"%s, a travelling %s from %s. I'm here %d more day%s, then on to %s.%s\"", n->name, lower, home, left,
                     left == 1 ? "" : "s", w->cities[next].name, temper);
        else
            snprintf(out, len, "\"%s, a travelling %s from %s, on the road to %s.%s\"", n->name, lower, home, w->cities[next].name, temper);
        return;
    }
    snprintf(out, len, "\"I'm %s, %s %s here in %s, in the %s.%s\"", n->name, strchr("AEIOU", prof[0]) ? "an" : "a", lower,
             w->cities[n->city].name, w->realms[w->cities[n->city].realm].name, temper);
}

static void needs(const struct World *w, const Npc *n, char *out, int len)
{
    char likes[96], dislikes[96];
    npc_likes_text(w, n, likes, sizeof likes, dislikes, sizeof dislikes);
    /* Short of today: goods they'd pay extra for and have none of. */
    int shortOf[2] = { -1, -1 };
    for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g)) {
        if (n->stock.count[g] || !npc_will_buy(w, n, g) || npc_bias(w, n, g) < 15 || good_has_tag(g, TAG_ANIMAL)) continue;
        if (shortOf[0] < 0 || npc_bias(w, n, g) > npc_bias(w, n, shortOf[0])) { shortOf[1] = shortOf[0]; shortOf[0] = g; }
        else if (shortOf[1] < 0 || npc_bias(w, n, g) > npc_bias(w, n, shortOf[1])) shortOf[1] = g;
    }
    char a[40], b[40], part[3][160] = { "", "", "" }, list[128];
    dialogue_list(likes, list, sizeof list);
    if (likes[0]) snprintf(part[0], sizeof part[0], "I'm always after %s.", list);
    else snprintf(part[0], sizeof part[0], "A bit of everything, really.");
    if (shortOf[1] >= 0) snprintf(part[1], sizeof part[1], " Today I'm short of %s and %s.", good_in_text(shortOf[0], a, sizeof a), good_in_text(shortOf[1], b, sizeof b));
    else if (shortOf[0] >= 0) snprintf(part[1], sizeof part[1], " Today I'm short of %s.", good_in_text(shortOf[0], a, sizeof a));
    dialogue_list(dislikes, list, sizeof list);
    if (dislikes[0]) snprintf(part[2], sizeof part[2], " Spare me %s.", list);
    snprintf(out, len, "\"%s%s%s\"", part[0], part[1], part[2]);
}

/* Where something sells high nearby: for goods you carry, the nearby town
 * paying most above what this trader pays; otherwise for their own goods. */
static bool price_tip(const struct World *w, const Npc *n, const Inventory *player, int city, int rep, char *out, int len)
{
    int near[4], nn = 0;
    for (int k = 0; k < 4; k++) {
        int best = -1;
        for (int c = 0; c < w->cityCount; c++) {
            if (c == city) continue;
            bool used = false;
            for (int j = 0; j < nn; j++) if (near[j] == c) used = true;
            if (!used && (best < 0 || city_distance(w, city, c) < city_distance(w, city, best))) best = c;
        }
        if (best >= 0) near[nn++] = best;
    }
    bool carrying = false;
    for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g)) if (player->count[g] && !good_has_tag(g, TAG_ANIMAL)) carrying = true;
    const Inventory *goods = carrying ? player : &n->stock;

    int bestG = -1, bestC = -1, bestP = 0;
    float bestRatio = 1.15f;   /* only worth mentioning if it pays clearly more */
    for (int g = 0; g < GOOD_COUNT; g++) if (!good_is_coin(g)) {
        if (!goods->count[g] || good_has_tag(g, TAG_ANIMAL)) continue;
        int here = carrying ? npc_buy_price(w, n, g) : npc_sell_price(w, n, g);
        if (here <= 0) here = GOODS[g].value;
        for (int k = 0; k < nn; k++) {
            int p = best_buy_price(w, near[k], g);
            float ratio = (float)p / (float)here;
            if (ratio > bestRatio) { bestRatio = ratio; bestG = g; bestC = near[k]; bestP = p; }
        }
    }
    if (bestG < 0) return false;
    char name[40];
    good_in_text(bestG, name, sizeof name);
    const char *verb = carrying ? "Take your" : "Buy";
    const char *town = w->cities[bestC].name;
    if (rep >= ADVICE_REP_PRICE) {
        snprintf(out, len, "\"%s %s to %s. Traders there pay up to %d d.\"", verb, name, town, bestP);
    } else if (rep >= ADVICE_REP_TOWN) {
        if (carrying) snprintf(out, len, "\"They pay well for %s in %s, I hear.\"", name, town);
        else snprintf(out, len, "\"%c%s fetches more in %s than here, I hear.\"", toupper((unsigned char)name[0]), name + 1, town);
    } else {
        snprintf(out, len, "\"%c%s sells better in one of the towns nearby. Ask around.\"", toupper((unsigned char)name[0]), name + 1);
    }
    return true;
}

static bool market_tip(const struct World *w, int city, int day, char *out, int len)
{
    int d = city_days_to_market(w, city, day);
    const char *wd = weekday_name(w->cities[city].marketDay);
    if (d == 0) snprintf(out, len, "\"It's market day! Everyone's out, so stock is fresh and buyers are plenty.\"");
    else snprintf(out, len, "\"Market day here is %s, in %d day%s. Every trader in town sets up then.\"", wd, d, d == 1 ? "" : "s");
    return true;
}

static bool law_tip(const struct World *w, int city, char *out, int len)
{
    int realm = w->cities[city].realm;
    char banned[128];
    law_banned_text(w, realm, banned, sizeof banned);
    if (!banned[0]) return false;
    snprintf(out, len, "\"Careful who you sell to. %c%s %s banned in the %s, and some here would report you.\"", toupper((unsigned char)banned[0]), banned + 1,
             strchr(banned, ',') || strstr(banned, " and ") ? "are" : "is", w->realms[realm].name);
    return true;
}

static bool advice(const struct World *w, Npc *n, const Inventory *player, int city, int day, char *out, int len)
{
    if (n->adviceDay == day) {
        snprintf(out, len, "\"I've told you what I know. Ask me again tomorrow.\"");
        return false;
    }
    n->adviceDay = day;
    int rep = n->reputation;
    if (rep >= ADVICE_REP_TOWN && price_tip(w, n, player, city, rep, out, len)) return true;
    /* Newcomers (or nothing worth a trip): one of the general tips, varied by day. */
    uint32_t roll = (n->seed ^ (uint32_t)day * 2654435761u) % 3;
    for (uint32_t k = 0; k < 3; k++) {
        switch ((roll + k) % 3) {
        case 0: if (law_tip(w, city, out, len)) return true; break;
        case 1: if (price_tip(w, n, player, city, 0, out, len)) return true; break;
        default: return market_tip(w, city, day, out, len);
        }
    }
    return market_tip(w, city, day, out, len);
}

static void goodbye(const Npc *n, int day, char *out, int len)
{
    if (n->haggleLockDay == day) snprintf(out, len, "\"Off with you, then.\"");
    else if (n->reputation >= ADVICE_REP_PRICE) snprintf(out, len, "\"Safe roads, friend. Come back soon.\"");
    else if (n->reputation > 0) snprintf(out, len, "\"Good trading. Mind the road.\"");
    else snprintf(out, len, "\"Good day to you.\"");
}

bool dialogue_say(const struct World *w, Npc *n, const Inventory *player, int city, int day, TalkTopic topic, char *out, int len)
{
    switch (topic) {
    case TALK_WHO:     who(w, n, day, out, len); return true;
    case TALK_NEEDS:   needs(w, n, out, len); return true;
    case TALK_ADVICE:  return advice(w, n, player, city, day, out, len);
    case TALK_GOODBYE: goodbye(n, day, out, len); return true;
    }
    return false;
}
