/* dialogue.c - trader lines for Who are you?, What do you need?, Any advice?
 * and Goodbye. */
#include "dialogue.h"
#include "workshop.h"
#include "world.h"
#include "law.h"
#include "haggle.h"
#include "supply.h"
#include "works.h"
#include "people.h"
#include "shipping.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>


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
    /* Their workshop comes first: inputs running low. */
    for (int g = 0; g < GOOD_COUNT; g++)
        if (workshop_uses(w, n->profession, g) && world_has_good(w, g) && n->stock.count[g] < 3 && npc_will_buy(w, n, g) && g != shortOf[0]) {
            shortOf[1] = shortOf[0];
            shortOf[0] = g;
        }
    char a[40], b[40], part[3][160] = { "", "", "" }, list[128];
    dialogue_list(likes, list, sizeof list);
    const char *trade = workshop_line(w, n->profession);
    if (trade[0] && likes[0]) snprintf(part[0], sizeof part[0], "%s I'm always after %s.", trade, list);
    else if (trade[0]) snprintf(part[0], sizeof part[0], "%s", trade);
    else if (likes[0]) snprintf(part[0], sizeof part[0], "I'm always after %s.", list);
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
    char why[160];
    town_price_reason(w, bestC, bestG, why, sizeof why);
    if (why[0] && !strstr(why, "lately")) why[0] = (char)tolower((unsigned char)why[0]); else why[0] = 0;
    if (rep >= ADVICE_REP_PRICE && why[0]) {
        snprintf(out, len, "\"%s %s to %s: %s. Traders there pay up to %d d.\"", verb, name, town, why, bestP);
    } else if (rep >= ADVICE_REP_PRICE) {
        snprintf(out, len, "\"%s %s to %s. Traders there pay up to %d d.\"", verb, name, town, bestP);
    } else if (rep >= ADVICE_REP_TOWN && why[0]) {
        snprintf(out, len, "\"They pay well for %s in %s, I hear: %s.\"", name, town, why);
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

/* "Iron bars" take "are"; "salt" takes "is" (not "glass"). */
static bool good_plural(int g)
{
    size_t n = strlen(GOODS[g].name);
    return n > 2 && GOODS[g].name[n - 1] == 's' && GOODS[g].name[n - 2] != 's';
}

void dialogue_town_picks(const struct World *w, int city, int pick, int *cheap, int *dear, int *from)
{
    *cheap = *dear = *from = -1;
    float lo = 0.95f;
    int top[3] = { -1, -1, -1 };
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (good_is_coin(g) || !world_has_good(w, g) || good_has_tag(g, TAG_ANIMAL)) continue;
        float l = supply_level(w, city, g);
        if (l < lo) { lo = l; *cheap = g; }
        if (l <= 1.05f) continue;
        for (int k = 0; k < 3; k++)    /* keep the three dearest, dearest first */
            if (top[k] < 0 || l > supply_level(w, city, top[k])) {
                for (int j = 2; j > k; j--) top[j] = top[j - 1];
                top[k] = g;
                break;
            }
    }
    int count = 0;
    while (count < 3 && top[count] >= 0) count++;
    if (!count) return;
    *dear = top[(pick < 0 ? 0 : pick) % count];
    float here = supply_level(w, city, *dear), bestD = 1e9f;
    for (int c = 0; c < w->cityCount; c++) {
        if (c == city) continue;
        float l = supply_level(w, c, *dear);
        float d = city_distance(w, city, c);
        if (l < 0.95f && l < here * 0.9f && d < bestD) { bestD = d; *from = c; }
    }
}

/* How's trade? One of the town's shortages and where to fetch it, and
 * what its works make cheap. Wording varies with the trader and the day. */
static void trade_talk(const struct World *w, const Npc *n, int city, int day, char *out, int len)
{
    uint32_t roll = n->seed ^ ((uint32_t)day * 2654435761u);
    int cheap, dear, from;
    dialogue_town_picks(w, city, (int)(roll % 3), &cheap, &dear, &from);
    char said[320] = "", name[40];
    size_t u = 0;
    if (dear >= 0) {
        good_in_text(dear, name, sizeof name);
        bool pl = good_plural(dear);
        const char *is = pl ? "they're" : "it's";
        if (town_use(w, city, dear) <= 0) {
            u += snprintf(said + u, sizeof said - u, "%c%s %s been bought up lately, so %s dear here.", toupper((unsigned char)name[0]), name + 1, pl ? "have" : "has", is);
        } else {
            const char *verb = work_made_d(w, city, dear) > 0 ? "go through more" :
                               good_has_tag(dear, TAG_FOOD) ? "eat more" : good_has_tag(dear, TAG_DRINK) ? "drink more" : "go through more";
            bool fish = dear == GOOD_SALT_FISH || dear == GOOD_STOCKFISH, crop = dear == GOOD_GRAIN || dear == GOOD_FLAX;
            const char *than = work_made_d(w, city, dear) > 0 ? "make" : fish ? "catch" : crop ? "grow" :
                               good_has_tag(dear, TAG_DRINK) ? "brew" : "make";
            switch ((roll >> 4) % 3) {
            case 0: u += snprintf(said + u, sizeof said - u, "We %s %s than we %s, so %s dear here.", verb, name, than, is); break;
            case 1: u += snprintf(said + u, sizeof said - u, "Folk here can't get enough %s, and %s dear for it.", name, is); break;
            default: u += snprintf(said + u, sizeof said - u, "%c%s is what %s is short of.", toupper((unsigned char)name[0]), name + 1, w->cities[city].name); break;
            }
        }
        float came = 0;
        int src = shipping_main_source(w, city, dear, &came);
        if (src >= 0 && src != from && came >= 50.0f)
            u += snprintf(said + u, sizeof said - u, " What we get comes in from %s, and it isn't enough.", w->cities[src].name);
        if (from >= 0) {
            const char *f = w->cities[from].name;
            switch ((roll >> 8) % 3) {
            case 0: u += snprintf(said + u, sizeof said - u, " Bring some from %s and you'll do well.", f); break;
            case 1: u += snprintf(said + u, sizeof said - u, " %s has plenty, if you're going that way.", f); break;
            default: u += snprintf(said + u, sizeof said - u, " They have %s cheap in %s.", pl ? "them" : "it", f); break;
            }
        }
    }
    if (cheap >= 0 && u < sizeof said) {
        good_in_text(cheap, name, sizeof name);
        const WorkDef *wk = town_work(w, city, cheap);
        const char *verb = good_plural(cheap) ? "are" : "is";
        const char *sp = u ? " " : "";
        float yr = wk ? work_year(w, (int)(wk - w->def->works)) : 1.0f;
        const char *fine = yr >= 1.1f ? " It's been a fine year for it." : "";
        if (wk && (roll >> 12) % 2)
            u += snprintf(said + u, sizeof said - u, "%s%c%s %s cheap here, with %s on our doorstep.%s", sp, toupper((unsigned char)name[0]), name + 1, verb, wk->about, fine);
        else if (wk) u += snprintf(said + u, sizeof said - u, "%sThanks to %s, %s %s cheap here.%s", sp, wk->about, name, verb, fine);
        else u += snprintf(said + u, sizeof said - u, "%sSomeone's sold us plenty of %s lately, so %s %s cheap.", sp, name, good_plural(cheap) ? "they" : "it", verb);
    }
    for (int i = 0; w->def && i < w->def->workCount && u < sizeof said; i++) {   /* a poor year at home */
        const WorkDef *pw = &w->def->works[i];
        if (work_city(w, pw) != city || work_year(w, i) > 0.9f || pw->good == cheap) continue;
        good_in_text(pw->good, name, sizeof name);
        u += snprintf(said + u, sizeof said - u, "%sIt's a poor year at %s, mind; less %s about than usual.", u ? " " : "", pw->about, name);
        break;
    }
    /* The townsfolk: who's struggling, or who has money to spend. Kept short,
     * and only while the line has room. */
    PeopleSummary ps;
    if (u < 200 && people_summary(w, city, &ps)) {
        int worst = people_worst_class(&ps), poor = -1;
        float low = 255;
        for (int k = POP_PEASANTS; k < POP_CLASS_COUNT; k++) if (ps.count[k] && ps.content[k] < low) { low = ps.content[k]; poor = k; }
        const char *sp = u ? " " : "";
        char need[40] = "";
        if (ps.dearNeed >= 0) good_in_text(ps.dearNeed, need, sizeof need);
        if (worst >= 0 && ps.hungryTotal * 100 >= ps.total) {
            if (need[0]) u += snprintf(said + u, sizeof said - u, "%sTimes are hard for the %s; they can't pay for %s.", sp, pop_class_name(worst), need);
            else u += snprintf(said + u, sizeof said - u, "%sTimes are hard for the %s; many go hungry.", sp, pop_class_name(worst));
        } else if (poor >= 0 && low < 195 && need[0])
            u += snprintf(said + u, sizeof said - u, "%sThe %s grumble at the price of %s.", sp, pop_class_name(poor), need);
        else if (ps.contentAll >= 238 && (roll >> 16) % 2)
            u += snprintf(said + u, sizeof said - u, "%sFolk are doing well here; the %s have coin to spend.", sp,
                          pop_class_name(ps.content[POP_BURGHERS] >= ps.content[POP_NOBLES] ? POP_BURGHERS : POP_NOBLES));
    }
    if (!said[0]) snprintf(said, sizeof said, "Quiet. Prices are much as they always are in %s.", w->cities[city].name);
    snprintf(out, len, "\"%s\"", said);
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
    case TALK_TRADE:   trade_talk(w, n, city, day, out, len); return true;
    case TALK_COUNT:   break;
    }
    return false;
}
