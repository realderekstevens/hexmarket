/* works.c - production (see works.h). */
#include "works.h"
#include "world.h"
#include "supply.h"
#include "people.h"
#include "shipping.h"

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int work_city(const World *w, const WorkDef *wk)
{
    for (int c = 0; c < w->cityCount; c++) if (!strcmp(w->cities[c].name, wk->town)) return c;
    return -1;
}

float work_output(const WorkDef *wk)
{
    int value = GOODS[wk->good].value > 0 ? GOODS[wk->good].value : 1;
    return (float)wk->workers * WORK_D_PER_WORKER / (float)value;
}

int works_employed(const World *w, int city)
{
    int n = 0;
    for (int i = 0; w->def && i < w->def->workCount; i++) {
        const WorkDef *wk = &w->def->works[i];
        if (!wk->rural && work_city(w, wk) == city) n += work_staff(w, i);
    }
    return n;
}

float town_need_d(int good)
{
    switch (good) {
    case GOOD_GRAIN:      return TOWN_GRAIN_D;
    case GOOD_BEER:       return 0.8f;
    case GOOD_SALT_FISH:  return 0.4f;
    case GOOD_SALT:       return 0.3f;
    case GOOD_STOCKFISH:  return 0.3f;
    case GOOD_WOOL_CLOTH: return 0.3f;
    case GOOD_TIMBER:     return 0.3f;
    case GOOD_WINE:       return 0.2f;
    case GOOD_LINEN:      return 0.15f;
    default:              return 0.0f;
    }
}

float town_use(const World *w, int city, int good)
{
    if (city < 0 || city >= w->cityCount || w->cities[city].population <= 0 || !world_has_good(w, good)) return 0.0f;
    if (w->cities[city].personCount) return people_use(w, city, good);   /* the townspeople's needs */
    int value = GOODS[good].value > 0 ? GOODS[good].value : 1;
    return w->cities[city].population / 1000.0f * town_need_d(good) / (float)value;
}

float work_season_k(const World *w, const WorkDef *wk, int day)
{
    int c = work_city(w, wk);
    const SeasonDef *s = c >= 0 ? world_season(w, c, wk->good) : NULL;
    int doy = world_day_of_year(w, day);
    if (!s || !doy) return 1.0f;
    if (world_in_season(s, doy)) return 1.0f + 3.0f * (float)(-s->inPct) / 100.0f;
    float k = 1.0f - 2.5f * (float)s->outPct / 100.0f;
    return k < 0.1f ? 0.1f : k;
}

void works_roll_year(World *w, int year)
{
    for (int i = 0; w->def && i < w->def->workCount && i < WORLD_MAX_WORKS; i++) {
        uint32_t h = w->seed * 2654435761u ^ (uint32_t)year * 40503u ^ (uint32_t)(i + 1) * 2246822519u;
        h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
        float u = (float)(h % 10001) / 10000.0f * 2.0f - 1.0f;      /* -1..1 */
        u = u * fabsf(u);                                           /* ordinary years are commoner */
        w->workYear[i] = 1.0f + u * (w->def->works[i].mine ? 0.05f : 0.2f);
    }
    w->workYearOf = year;
}

float work_year(const World *w, int i)
{
    return w->workYearOf && i >= 0 && i < WORLD_MAX_WORKS ? w->workYear[i] : 1.0f;
}

void works_year_news(const World *w, int i, char *out, int len)
{
    out[0] = 0;
    if (!w->def || i < 0 || i >= w->def->workCount) return;
    const WorkDef *wk = &w->def->works[i];
    float y = work_year(w, i);
    char good[40];
    snprintf(good, sizeof good, "%s", GOODS[wk->good].name);
    if (wk->good != GOOD_WOOL_CLOTH) good[0] = (char)tolower((unsigned char)good[0]);
    if (y >= 1.1f) snprintf(out, len, "News from %s: a fine year for the %s; expect a surplus of %s there.", wk->town, wk->name, good);
    else if (y <= 0.9f) snprintf(out, len, "News from %s: a poor year for the %s; %s will be in demand.", wk->town, wk->name, good);
}

void works_day(World *w, int day)
{
    int year = world_year(w, day);
    if (year && w->workYearOf != year) works_roll_year(w, year);
    for (int c = 0; c < w->cityCount && !w->peopleCount; c++) {   /* with townspeople, they buy instead (people_day) */
        if (w->cities[c].population <= 0) continue;
        for (int g = 0; g < GOOD_COUNT; g++) {
            float u = town_use(w, c, g);
            if (u > 0) supply_add(w, c, g, -u);
        }
    }
    for (int i = 0; w->def && i < w->def->workCount; i++) {
        const WorkDef *wk = &w->def->works[i];
        int c = work_city(w, wk);
        float staffed = wk->workers > 0 ? (float)work_staff(w, i) / (float)wk->workers : 1.0f;
        if (c >= 0) supply_add(w, c, wk->good, work_output(wk) * staffed * work_season_k(w, wk, day) * work_year(w, i));
    }
    people_day(w, day);
}

float work_made_d(const World *w, int city, int good)
{
    float d = 0;
    for (int i = 0; w->def && i < w->def->workCount; i++) {
        const WorkDef *wk = &w->def->works[i];
        if ((good < 0 || wk->good == good) && work_city(w, wk) == city) d += work_staff(w, i) * WORK_D_PER_WORKER;
    }
    return d;
}

void town_price_reason(const World *w, int city, int good, char *out, int len)
{
    out[0] = 0;
    if (city < 0 || city >= w->cityCount || good_is_coin(good)) return;
    float level = supply_level(w, city, good);
    float made = work_made_d(w, city, good);
    float used = town_use(w, city, good) * (float)(GOODS[good].value > 0 ? GOODS[good].value : 1);
    const char *town = w->cities[city].name;
    const WorkDef *wk = NULL;
    for (int i = 0; w->def && i < w->def->workCount && !wk; i++)
        if (w->def->works[i].good == good && work_city(w, &w->def->works[i]) == city) wk = &w->def->works[i];
    if (level < 0.97f) {
        if (wk && made > used) snprintf(out, len, "%s turn out more than %s can use", wk->about, town);
        else snprintf(out, len, "plenty sold in %s lately", town);
    } else if (level > 1.03f) {
        const char *wants = made > 0 ? "uses more than it makes"
                          : (GOODS[good].tags & TAGBIT(TAG_FOOD)) ? "eats more than it grows"
                          : (GOODS[good].tags & TAGBIT(TAG_DRINK)) ? "drinks more than it brews"
                          : "has to buy in all it uses";
        int buyer = people_main_buyer(w, city, good);
        bool basic = good == GOOD_GRAIN || good == GOOD_BEER || good == GOOD_SALT_FISH || good == GOOD_SALT || good == GOOD_STOCKFISH;
        if (used > made && buyer >= 0 && !basic) snprintf(out, len, "%s's %s buy more than %s %s", town, pop_class_name(buyer), town, made > 0 ? "makes" : "gets in");
        else if (used > made) snprintf(out, len, "%s %s", town, wants);
        else snprintf(out, len, "bought up in %s lately", town);
        float came = 0;
        int src = shipping_main_source(w, city, good, &came);
        size_t n = strlen(out);
        if (src >= 0 && came >= 50.0f && n < (size_t)len) snprintf(out + n, len - n, "; most comes in from %s", w->cities[src].name);
    }
    if (out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 'a' + 'A');
}

const WorkDef *town_work(const World *w, int city, int good)
{
    for (int i = 0; w->def && i < w->def->workCount; i++)
        if (w->def->works[i].good == good && work_city(w, &w->def->works[i]) == city) return &w->def->works[i];
    return NULL;
}

int town_extremes(const World *w, int city, int *dear, int *cheap, int n, int *cheapCount)
{
    int nd = 0, nc = 0;
    for (int g = 0; g < GOOD_COUNT; g++) {
        if (good_is_coin(g) || !world_has_good(w, g) || good_has_tag(g, TAG_ANIMAL)) continue;
        float l = supply_level(w, city, g);
        if (l > 1.05f) {   /* insert, dearest first */
            int k = nd < n ? nd++ : n;
            while (k > 0 && supply_level(w, city, dear[k - 1]) < l) { if (k < n) dear[k] = dear[k - 1]; k--; }
            if (k < n) dear[k] = g;
        } else if (l < 0.95f) {
            int k = nc < n ? nc++ : n;
            while (k > 0 && supply_level(w, city, cheap[k - 1]) > l) { if (k < n) cheap[k] = cheap[k - 1]; k--; }
            if (k < n) cheap[k] = g;
        }
    }
    if (cheapCount) *cheapCount = nc;
    return nd;
}
