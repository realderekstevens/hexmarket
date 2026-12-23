/* scavenge.c - sites and what's in them (see scavenge.h). */
#include "scavenge.h"
#include "raymath.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum { ON_RUINS, BY_ROAD, IN_OPEN, IN_WEST, ON_SCORCHED, IN_HOT } Ground;
typedef struct Loot { int good, weight, lo, hi; } Loot;
typedef struct KindDef {
    const char *name;
    Ground ground;
    int count;              /* how many on the map */
    int loadsLo, loadsHi;
    int finds;              /* different things found per search */
    float finer;            /* chance a unit is Rare or better */
    const char *hint;
    const char *names[6];
    Loot loot[9];
} KindDef;

static const KindDef KINDS[SITE_KIND_COUNT] = {
    [SITE_DUMP] = { "Town dump", BY_ROAD, 0, 2, 2, 2, 0.02f, "Scrap, mostly. Now and then something that still works.", { 0 },
        { { GOOD_SCRAP, 40, 2, 4 }, { GOOD_COPPER_WIRE, 12, 1, 1 }, { GOOD_DUCT_TAPE, 12, 1, 2 }, { GOOD_PAPERBACKS, 14, 1, 3 }, { GOOD_JEANS, 10, 1, 1 },
          { GOOD_SPARK_PLUGS, 8, 1, 2 }, { GOOD_STEERING_WHEEL, 6, 1, 1 } } },
    [SITE_GAS_STATION] = { "Gas station", BY_ROAD, 34, 2, 3, 3, 0.05f, "Gas in the ground tanks, if you're lucky.",
        { "Last Chance Gas", "Gas-N-Go", "Big Earl's Fuel", "Lone Star Pump", "The Dry Pump", "Pump & Pray" },
        { { GOOD_GASOLINE, 34, 2, 4 }, { GOOD_CANNED_FOOD, 16, 1, 3 }, { GOOD_WATER, 12, 1, 3 }, { GOOD_SPARK_PLUGS, 14, 1, 3 }, { GOOD_DUCT_TAPE, 12, 1, 2 }, { GOOD_TIRES, 8, 1, 1 } } },
    [SITE_DINER] = { "Diner", BY_ROAD, 18, 1, 2, 3, 0.05f, "Cans, coffee and whatever the cook kept under the counter.",
        { "Dot's Diner", "The Greasy Spoon", "Pie Hole", "Waffle Shack", "Eat Here", "Mama's Kitchen" },
        { { GOOD_CANNED_FOOD, 34, 2, 4 }, { GOOD_COFFEE, 14, 1, 2 }, { GOOD_WATER, 16, 1, 3 }, { GOOD_WHISKEY, 10, 1, 1 }, { GOOD_SCRAP, 10, 1, 3 } } },
    [SITE_MOTEL] = { "Motel", BY_ROAD, 16, 2, 3, 3, 0.07f, "Left luggage: clothes, books, bottles.",
        { "Starlite Motel", "The No Vacancy", "Sleepy Armadillo", "Desert Rose Inn", "Motel 5", "Alamo Court" },
        { { GOOD_JEANS, 26, 1, 3 }, { GOOD_PAPERBACKS, 22, 1, 4 }, { GOOD_WHISKEY, 12, 1, 2 }, { GOOD_LEATHER_JACKET, 7, 1, 1 }, { GOOD_GUITAR, 3, 1, 1 }, { GOOD_WATER, 14, 1, 2 } } },
    [SITE_GARAGE] = { "Garage", BY_ROAD, 20, 2, 3, 3, 0.08f, "Car parts and the tools to pull them.",
        { "Hank's Auto", "Six Bay Repair", "Honest Al's", "The Grease Pit", "Dixie Transmission", "Lube & Go" },
        { { GOOD_SPARK_PLUGS, 20, 2, 5 }, { GOOD_CARBURETOR, 14, 1, 1 }, { GOOD_ALTERNATOR, 12, 1, 1 }, { GOOD_RADIATOR, 10, 1, 1 }, { GOOD_HAND_TOOLS, 18, 1, 2 }, { GOOD_TIRES, 12, 1, 2 }, { GOOD_MANUALS, 6, 1, 1 } } },
    [SITE_JUNKYARD] = { "Junkyard", IN_OPEN, 16, 3, 4, 3, 0.06f, "Rows of dead cars. Bring a strong back.",
        { "Pick-A-Part", "Rust Acres", "Bubba's Salvage", "The Car Graveyard", "Crusher Lot", "Hubcap Heaven" },
        { { GOOD_SCRAP, 28, 3, 6 }, { GOOD_ALTERNATOR, 12, 1, 2 }, { GOOD_RADIATOR, 12, 1, 1 }, { GOOD_STEERING_WHEEL, 14, 1, 2 }, { GOOD_TIRES, 14, 1, 2 }, { GOOD_COPPER_WIRE, 14, 1, 2 }, { GOOD_CARBURETOR, 8, 1, 1 } } },
    [SITE_FARMHOUSE] = { "Farmhouse", IN_OPEN, 24, 1, 2, 3, 0.05f, "A cellar, a barn, and nobody home.",
        { "The Miller Place", "Old Schulz Farm", "Widow Garza's", "The Empty Ranch", "Double Zero Ranch", "Crooked Barn" },
        { { GOOD_SEEDS, 20, 1, 2 }, { GOOD_CORN, 18, 2, 5 }, { GOOD_CANNED_FOOD, 16, 1, 3 }, { GOOD_HAND_TOOLS, 14, 1, 1 }, { GOOD_WHISKEY, 8, 1, 1 }, { GOOD_RIFLE, 4, 1, 1 }, { GOOD_WATER, 12, 1, 2 } } },
    [SITE_STORE] = { "Superstore", ON_RUINS, 18, 3, 4, 4, 0.06f, "Picked over a hundred times. It was a very big store.",
        { "Save-A-Heap", "Everything Barn", "Bargain Bunker", "The Big Box", "Mega Mart 40", "Aisle Nine" },
        { { GOOD_CANNED_FOOD, 18, 2, 4 }, { GOOD_DUCT_TAPE, 14, 1, 3 }, { GOOD_JEANS, 14, 1, 2 }, { GOOD_WATER, 12, 1, 3 }, { GOOD_HAND_TOOLS, 10, 1, 1 }, { GOOD_COFFEE, 7, 1, 1 }, { GOOD_CIRCUITS, 6, 1, 1 }, { GOOD_PAPERBACKS, 10, 1, 3 } } },
    [SITE_SCHOOL] = { "School", ON_RUINS, 12, 2, 3, 3, 0.07f, "Books, and a computer room nobody carried off.",
        { "Travis High", "PS 13", "Bowie Middle", "The Old Campus", "Crockett Elementary", "Home of the Gophers" },
        { { GOOD_PAPERBACKS, 30, 2, 5 }, { GOOD_CIRCUITS, 16, 1, 2 }, { GOOD_MANUALS, 12, 1, 1 }, { GOOD_COPPER_WIRE, 14, 1, 2 }, { GOOD_DUCT_TAPE, 12, 1, 2 } } },
    [SITE_CLINIC] = { "Clinic", ON_RUINS, 10, 1, 2, 2, 0.08f, "The cabinet is locked. The door it's in is not.",
        { "Mercy Clinic", "Walk-In Care", "Dr. Pruitt's", "Vet & Pet", "County Health", "The Needle Exchange" },
        { { GOOD_IODINE, 26, 1, 2 }, { GOOD_ANTIBIOTICS, 12, 1, 1 }, { GOOD_WATER, 14, 1, 2 }, { GOOD_PAPERBACKS, 10, 1, 2 }, { GOOD_DUCT_TAPE, 12, 1, 1 } } },
    [SITE_OIL_CAMP] = { "Oil camp", IN_WEST, 12, 2, 3, 3, 0.07f, "Gas, copper, and heavy iron.",
        { "Rig 9", "Dry Hole Camp", "Spindle Yard", "Pumpjack Row", "The Man Camp", "Derrick 40" },
        { { GOOD_GASOLINE, 26, 2, 5 }, { GOOD_COPPER_WIRE, 20, 1, 3 }, { GOOD_SCRAP, 20, 3, 5 }, { GOOD_HAND_TOOLS, 14, 1, 2 }, { GOOD_LEATHER_JACKET, 6, 1, 1 } } },
    [SITE_SUBSTATION] = { "Substation", IN_WEST, 12, 1, 2, 3, 0.08f, "The power's been off for 25 years. Probably.",
        { "Relay 12", "Hill Substation", "The Humming Yard", "Switchyard C", "Wind Farm 6", "Array 44" },
        { { GOOD_COPPER_WIRE, 34, 2, 4 }, { GOOD_CIRCUITS, 18, 1, 2 }, { GOOD_SOLAR, 7, 1, 1 }, { GOOD_ALTERNATOR, 10, 1, 1 }, { GOOD_SCRAP, 14, 2, 4 } } },
    [SITE_WAREHOUSE] = { "Warehouse", ON_SCORCHED, 16, 2, 4, 3, 0.12f, "Scorched outside. Inside, still on pallets.",
        { "Dock 7", "Freight Terminal", "Cold Storage", "Parcel Hub", "Unit 19", "The Distribution Center" },
        { { GOOD_CIRCUITS, 16, 1, 3 }, { GOOD_JEANS, 14, 2, 4 }, { GOOD_COFFEE, 12, 1, 2 }, { GOOD_HAND_TOOLS, 14, 1, 2 }, { GOOD_ALTERNATOR, 10, 1, 1 }, { GOOD_SOLAR, 6, 1, 1 }, { GOOD_TIRES, 10, 1, 2 }, { GOOD_GUITAR, 4, 1, 1 } } },
    [SITE_HOSPITAL] = { "Hospital", IN_HOT, 9, 3, 4, 2, 0.25f, "Hot, and so nobody has been in. The pharmacy is on the ground floor.",
        { "St. Jude's", "Baptist Memorial", "General Hospital", "The Children's Ward", "Mercy West", "Trauma One" },
        { { GOOD_ANTIBIOTICS, 28, 1, 3 }, { GOOD_IODINE, 24, 1, 3 }, { GOOD_CIRCUITS, 14, 1, 2 }, { GOOD_COFFEE, 8, 1, 1 }, { GOOD_SOLAR, 5, 1, 1 } } },
    [SITE_ARMORY] = { "Armory", IN_HOT, 9, 2, 3, 2, 0.28f, "What they were bombing. Some of it's still in the racks.",
        { "Guard Armory", "Depot 11", "Hangar 3", "Motor Pool", "The Quartermaster's", "Bunker B" },
        { { GOOD_RIFLE, 24, 1, 2 }, { GOOD_LEATHER_JACKET, 14, 1, 2 }, { GOOD_CIRCUITS, 16, 1, 3 }, { GOOD_GASOLINE, 12, 2, 4 }, { GOOD_HAND_TOOLS, 12, 1, 2 }, { GOOD_ALTERNATOR, 10, 1, 2 }, { GOOD_ANTIBIOTICS, 8, 1, 1 } } },
};

const char *site_kind_name(SiteKind k) { return k >= 0 && k < SITE_KIND_COUNT ? KINDS[k].name : "Site"; }

void site_hint(const Site *s, char *out, int len) { snprintf(out, (size_t)len, "%s", KINDS[s->kind].hint); }

static uint32_t mix32(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
static uint32_t next(uint32_t *s) { *s += 0x9E3779B9u; return mix32(*s); }
static int range(uint32_t *s, int lo, int hi) { return lo + (int)(next(s) % (uint32_t)(hi - lo + 1)); }
static float unit(uint32_t *s) { return (float)(next(s) & 0xFFFFFF) / 16777216.0f; }

/* ------------------------------------------------------------ where they are */

static float km_apart(const World *w, int a, int b)
{
    return Vector3Distance(w->tiles[a].center, w->tiles[b].center) / w->radius * 6371.0f;
}

static bool passable(const World *w, int t) { return w->def->tileDays[w->terrain[t]] > 0; }

/* Every hex you can ride to from the first town, through the green or not. */
static unsigned char *reach_from_towns(const World *w)
{
    unsigned char *seen = calloc((size_t)w->tileCount, 1);
    int *queue = malloc(sizeof(int) * (size_t)w->tileCount), n = 0;
    queue[n++] = w->cities[0].tile;
    seen[queue[0]] = 1;
    for (int i = 0; i < n; i++)
        for (int k = 0; k < w->tiles[queue[i]].cornerCount; k++) {
            int nb = w->tiles[queue[i]].neighbors[k];
            if (!seen[nb] && passable(w, nb)) { seen[nb] = 1; queue[n++] = nb; }
        }
    free(queue);
    return seen;
}

static bool suits(const World *w, int t, Ground g)
{
    Terrain tt = w->terrain[t];
    bool road = tt == TERRAIN_HIGHWAY || tt == TERRAIN_DIRT_ROAD, beside = false;
    for (int k = 0; k < w->tiles[t].cornerCount; k++) {
        Terrain nt = w->terrain[w->tiles[t].neighbors[k]];
        beside |= nt == TERRAIN_HIGHWAY || nt == TERRAIN_DIRT_ROAD;
    }
    switch (g) {
    case ON_RUINS:    return tt == TERRAIN_RUINS;
    case BY_ROAD:     return !road && beside && tt != TERRAIN_HOT_ZONE;
    case ON_SCORCHED: return tt == TERRAIN_SCORCHED;
    case IN_HOT:      return tt == TERRAIN_HOT_ZONE;
    case IN_WEST:     return !road && w->lon[t] < -100.0f && tt != TERRAIN_HOT_ZONE && tt != TERRAIN_SCORCHED && tt != TERRAIN_MOUNTAINS;
    default:          return !road && tt != TERRAIN_HOT_ZONE && tt != TERRAIN_SCORCHED && tt != TERRAIN_MOUNTAINS && tt != TERRAIN_MARSH;
    }
}

static bool crowded(const World *w, int t, float sites, float towns)
{
    for (int i = 0; i < w->siteCount; i++) if (km_apart(w, t, w->sites[i].tile) < sites) return true;
    for (int c = 0; c < w->cityCount; c++) if (km_apart(w, t, w->cities[c].tile) < towns) return true;
    return false;
}

static void add_site(World *w, int tile, SiteKind kind, int town, uint32_t seed)
{
    const KindDef *k = &KINDS[kind];
    uint32_t r = seed;
    Site *s = &w->sites[w->siteCount++];
    *s = (Site){ .tile = tile, .kind = kind, .town = town, .loads = range(&r, k->loadsLo, k->loadsHi), .hot = w->terrain[tile] == TERRAIN_HOT_ZONE, .seed = seed };
    if (town >= 0) snprintf(s->name, sizeof s->name, "%s dump", w->cities[town].name);
    else snprintf(s->name, sizeof s->name, "%s", k->names[range(&r, 0, 5)]);
}

void scavenge_build(World *w)
{
    if (!world_is_wasteland(w) || !w->cityCount || !w->def->tileDays) return;
    w->sites = calloc(MAX_SITES, sizeof(Site));
    unsigned char *reach = reach_from_towns(w);
    int *pick = malloc(sizeof(int) * (size_t)w->tileCount);
    uint32_t rng = w->seed ^ 0x5CAF00Du;

    /* Every town throws its rubbish somewhere 6 to 16 km off, so there is always
     * something to search within a tank, wherever you start. */
    for (int c = 0; c < w->cityCount; c++) {
        int n = 0;
        for (int t = 0; t < w->tileCount; t++) {
            if (!reach[t] || !suits(w, t, BY_ROAD)) continue;
            float d = km_apart(w, t, w->cities[c].tile);
            if (d > 6 && d < 16) pick[n++] = t;
        }
        if (n) add_site(w, pick[next(&rng) % (uint32_t)n], SITE_DUMP, c, next(&rng));
    }
    for (int k = SITE_DUMP + 1; k < SITE_KIND_COUNT; k++) {
        int n = 0, count = KINDS[k].count * 2;     /* the table's for Texas; next door has as many again */
        for (int t = 0; t < w->tileCount; t++) if (reach[t] && suits(w, t, KINDS[k].ground)) pick[n++] = t;
        for (int made = 0, tries = 0; n && made < count && tries < count * 60 && w->siteCount < MAX_SITES; tries++) {
            int t = pick[next(&rng) % (uint32_t)n];
            if (crowded(w, t, KINDS[k].ground == IN_OPEN ? 14 : 6, 5)) continue;
            add_site(w, t, (SiteKind)k, -1, next(&rng));
            made++;
        }
    }
    free(pick);
    free(reach);
}

int scavenge_site_at(const World *w, int tile)
{
    for (int i = 0; i < w->siteCount; i++) if (w->sites[i].tile == tile) return i;
    return -1;
}

int scavenge_look(const World *w, Player *p, int tile, int *which)
{
    int found = 0;
    for (int i = 0; tile >= 0 && i < w->siteCount; i++) {
        if (p->sites[i].seen || km_apart(w, tile, w->sites[i].tile) > SCAV_SIGHT_KM) continue;
        p->sites[i].seen = 1;
        found++;
        if (which) *which = i;
    }
    return found;
}

/* ------------------------------------------------------------ what's in them */

int scavenge_ready_day(const World *w, const Player *p, int i)
{
    const Site *s = &w->sites[i];
    const SiteState *st = &p->sites[i];
    if (st->used < s->loads) return 0;
    if (s->kind == SITE_DUMP) return st->day + SCAV_DUMP_RESTOCK;
    return st->day + SCAV_RESTOCK_MIN + (int)(mix32(s->seed ^ (uint32_t)st->day) % SCAV_RESTOCK_SPAN);
}

int scavenge_left(const World *w, const Player *p, int i, int day)
{
    int left = w->sites[i].loads - p->sites[i].used;
    if (left > 0) return left;
    return day >= scavenge_ready_day(w, p, i) ? w->sites[i].loads : 0;
}

static void roll_finds(const KindDef *k, uint32_t r, Inventory *haul)
{
    int total = 0;
    for (int l = 0; l < 9; l++) total += k->loot[l].weight;
    for (int f = 0; f < k->finds; f++) {
        int roll = (int)(next(&r) % (uint32_t)total), l = 0;
        while (roll >= k->loot[l].weight) roll -= k->loot[l++].weight;
        for (int n = range(&r, k->loot[l].lo, k->loot[l].hi); n > 0; n--) {
            int tier = TIER_COMMON;
            float x = unit(&r) / k->finer;      /* below 1: something finer */
            if (x < 1) tier = x < 0.02f ? TIER_MYTHIC : x < 0.08f ? TIER_LEGENDARY : x < 0.3f ? TIER_EPIC : TIER_RARE;
            inv_add_tier(haul, k->loot[l].good, tier, 1);
        }
    }
}

/* Uses up one of the site's searches; the day's seed goes in *r. */
static bool use_day(const World *w, Player *p, int i, uint32_t *r)
{
    if (scavenge_left(w, p, i, p->day) <= 0) return false;
    const Site *s = &w->sites[i];
    SiteState *st = &p->sites[i];
    if (st->used >= s->loads) st->used = 0;     /* it has filled up again */
    st->used++;
    st->day = p->day;
    *r = mix32(s->seed ^ (uint32_t)p->day * 2654435761u ^ (uint32_t)st->used * 40503u);
    return true;
}

bool scavenge_search(const World *w, Player *p, int i, Inventory *haul)
{
    uint32_t r;
    if (!use_day(w, p, i, &r)) return false;
    roll_finds(&KINDS[w->sites[i].kind], r, haul);
    return true;
}

bool scavenge_bury(const World *w, Player *p, int i, Inventory *haul)
{
    uint32_t r;
    if (!use_day(w, p, i, &r)) return false;
    roll_finds(&KINDS[w->sites[i].kind], r, haul);
    roll_finds(&KINDS[w->sites[i].kind], mix32(r ^ 0xD16D16u), haul);
    return true;
}

int scavenge_take(Inventory *pack, Inventory *haul, int good, int tier, int n)
{
    int took = 0;
    while (took < n && inv_tier(haul, good, tier) > 0) {
        inv_add_tier(pack, good, tier, 1);
        if (!inv_fits(pack)) { inv_take_tier(pack, good, tier, 1); break; }
        inv_take_tier(haul, good, tier, 1);
        took++;
    }
    return took;
}

int scavenge_take_all(Inventory *pack, Inventory *haul)
{
    bool tried[GOOD_COUNT][TIER_COUNT] = { 0 };
    int took = 0;
    for (;;) {
        int bg = -1, bt = 0;
        float best = -1;
        for (int g = 0; g < GOOD_COUNT; g++)
            for (int t = 0; t < TIER_COUNT; t++) {
                if (tried[g][t] || inv_tier(haul, g, t) <= 0) continue;
                float v = tier_price(GOODS[g].value, t) / fmaxf(GOODS[g].weight, 0.2f);
                if (v > best) { best = v; bg = g; bt = t; }
            }
        if (bg < 0) return took;
        tried[bg][bt] = true;
        took += scavenge_take(pack, haul, bg, bt, inv_tier(haul, bg, bt));
    }
}
