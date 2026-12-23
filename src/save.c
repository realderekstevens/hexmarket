/* save.c - versioned binary save files. */
#include "save.h"
#include "base.h"
#include "fleet.h"
#include "ride.h"
#include "vessel.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

typedef struct SaveHeader {
    char magic[4];          /* "HXMS" */
    uint32_t version;
    uint32_t seed;
    int32_t tileCount, npcCount, goodCount;
} SaveHeader;

/* Version 4 adds, right after the header, which world the save belongs to
 * and where the caravan is, so the title screen can describe a save without
 * building its world. Older saves are all Earth. */
typedef struct SaveHeaderV4 {
    int32_t world;          /* WorldDef.id */
    char place[32];         /* town the caravan is in, "" on the road */
} SaveHeaderV4;

typedef struct SavedPlayer { int32_t day, tile; int32_t count[GOOD_COUNT]; } SavedPlayer;
typedef struct SavedNpcV2 { int32_t reputation, stockDay; int32_t count[GOOD_COUNT]; } SavedNpcV2;
typedef struct SavedNpc { int32_t reputation, stockDay, mood, moodDay; int32_t count[GOOD_COUNT]; } SavedNpc;   /* v3 */

const char *save_default_path(void)
{
    static char path[1024];
    const char *over = getenv("HEXMARKET_SAVE");
    if (over && over[0]) return over;
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    const char *appdata = getenv("APPDATA");
    if (xdg && xdg[0]) snprintf(path, sizeof path, "%s/hexmarket/save.dat", xdg);
    else if (home && home[0]) snprintf(path, sizeof path, "%s/.local/share/hexmarket/save.dat", home);
    else if (appdata && appdata[0]) snprintf(path, sizeof path, "%s/hexmarket/save.dat", appdata);
    else snprintf(path, sizeof path, "hexmarket-save.dat");
    return path;
}

const char *save_path_for_level(int level)
{
    static char path[1100];
    const char *base = save_default_path();
    if (level == 5) return base;
    const char *dot = strrchr(base, '.');
    int stem = dot ? (int)(dot - base) : (int)strlen(base);
    snprintf(path, sizeof path, "%.*s-L%d%s", stem, base, level, dot ? dot : "");
    return path;
}

const char *save_path_for_world(const char *key)
{
    static char path[1100];
    const char *base = save_default_path();
    const char *dot = strrchr(base, '.');
    int stem = dot ? (int)(dot - base) : (int)strlen(base);
    snprintf(path, sizeof path, "%.*s-%s%s", stem, base, key, dot ? dot : "");
    return path;
}

const char *earth_hd_dir(void)
{
    static char path[1100];
    const char *over = getenv("HEXMARKET_EARTH_HD");
    if (over && over[0]) return over;
    const char *base = save_default_path();
    const char *slash = strrchr(base, '/');
    int dir = slash ? (int)(slash - base) + 1 : 0;
    snprintf(path, sizeof path, "%.*searth-hd", dir, base);
    return path;
}

const char *settings_path(void)
{
    static char path[1100];
    const char *base = save_default_path();
    const char *slash = strrchr(base, '/');
    int dir = slash ? (int)(slash - base) + 1 : 0;
    snprintf(path, sizeof path, "%.*ssettings.ini", dir, base);
    return path;
}

/* mkdir -p for the directory part of path. */
void save_make_dirs(const char *path)
{
    char buf[1024];
    snprintf(buf, sizeof buf, "%s", path);
    for (char *p = buf + 1; *p; p++) {
        if (*p == '/' || *p == '\\') {
            char c = *p;
            *p = 0;
            MKDIR(buf);
            *p = c;
        }
    }
}

static int world_id(const World *w)
{
    return w->def ? w->def->id : WORLD_ID_EARTH;
}

static SaveHeader header_for(const World *w, int version)
{
    SaveHeader h = { { 'H', 'X', 'M', 'S' }, (uint32_t)version, w->seed, w->tileCount, w->npcCount, GOOD_COUNT };
    return h;
}

bool save_write(const char *path, const World *w, const Player *p)
{
    return save_write_version(path, w, p, SAVE_VERSION);
}

bool save_write_version(const char *path, const World *w, const Player *p, int version)
{
    save_make_dirs(path);
    /* Write to a temp file and rename, so a crash never leaves half a save. */
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;

    SaveHeader h = header_for(w, version);
    SavedPlayer sp = { p->day, p->tile, { 0 } };
    for (int g = 0; g < GOOD_COUNT; g++) sp.count[g] = p->inv.count[g];
    bool ok = fwrite(&h, sizeof h, 1, f) == 1;
    if (ok && version >= 4) {
        SaveHeaderV4 x = { world_id(w), { 0 } };
        int c = p->tile >= 0 && p->tile < w->tileCount ? w->city[p->tile] : -1;
        if (c >= 0) snprintf(x.place, sizeof x.place, "%s", w->cities[c].name);
        ok = fwrite(&x, sizeof x, 1, f) == 1;
    }
    ok = ok && fwrite(&sp, sizeof sp, 1, f) == 1;
    if (ok && version >= 5) {   /* ships: count, then type, name, port, wages paid to, and the hold */
        int32_t count = p->shipCount;
        ok = fwrite(&count, sizeof count, 1, f) == 1;
        for (int i = 0; ok && i < p->shipCount; i++) {
            const Ship *s = &p->ships[i];
            int32_t rec[4 + GOOD_COUNT] = { s->type, s->name, s->tile, s->paidDay };
            for (int g = 0; g < GOOD_COUNT; g++) rec[4 + g] = s->hold.count[g];
            ok = fwrite(rec, sizeof rec, 1, f) == 1;
        }
    }
    for (int i = 0; ok && i < w->npcCount; i++) {
        const Npc *n = &w->npcs[i];
        if (version == 2) {
            SavedNpcV2 sn = { n->reputation, n->stockDay, { 0 } };
            for (int g = 0; g < GOOD_COUNT; g++) sn.count[g] = n->stock.count[g];
            ok = fwrite(&sn, sizeof sn, 1, f) == 1;
        } else {
            SavedNpc sn = { n->reputation, n->stockDay, n->mood, n->moodDay, { 0 } };
            for (int g = 0; g < GOOD_COUNT; g++) sn.count[g] = n->stock.count[g];
            ok = fwrite(&sn, sizeof sn, 1, f) == 1;
        }
    }
    if (ok && version >= 6) {   /* town supply: the day it's settled to, then cityCount x GOOD_COUNT surpluses */
        int32_t hdr[2] = { w->supplyDay, w->cityCount };
        ok = fwrite(hdr, sizeof hdr, 1, f) == 1;
        for (int c = 0; ok && c < w->cityCount; c++) ok = fwrite(w->cities[c].surplus, sizeof(float), GOOD_COUNT, f) == GOOD_COUNT;
    }
    if (ok && version >= 7) {   /* coin minted per realm */
        int32_t n = w->realmCount;
        ok = fwrite(&n, sizeof n, 1, f) == 1;
        for (int r = 0; ok && r < w->realmCount; r++) ok = fwrite(&w->realms[r].minted, sizeof(float), 1, f) == 1;
    }
    if (ok && version >= 8) {   /* mines shut by their realm */
        uint8_t shut[WORLD_MAX_MINES];
        for (int i = 0; i < WORLD_MAX_MINES; i++) shut[i] = w->mineShut[i];
        ok = fwrite(shut, sizeof shut, 1, f) == 1;
    }
    if (ok && version >= 9) {   /* road repair: the count of road tiles, then theirs in tile order */
        int32_t n = 0;
        for (int t = 0; w->road && t < w->tileCount; t++) n += w->road[t] != 0;
        ok = fwrite(&n, sizeof n, 1, f) == 1;
        for (int t = 0; ok && w->road && t < w->tileCount; t++)
            if (w->road[t]) ok = fwrite(&w->roadCond[t], sizeof(float), 1, f) == 1;
    }
    if (ok && version >= 10) {  /* road mending: realm count, then each realm's days left */
        int32_t n = w->realmCount;
        ok = fwrite(&n, sizeof n, 1, f) == 1;
        for (int r = 0; ok && r < n; r++) { int32_t d = w->realms[r].mendDays; ok = fwrite(&d, sizeof d, 1, f) == 1; }
    }
    if (ok && version >= 11) {  /* item tiers: count, then (owner, good, tier, units); owner 0 you, 1+ship, 100+trader */
        int32_t n = 0;
        for (int pass = 0; pass < 2 && ok; pass++) {
            if (pass == 1) ok = fwrite(&n, sizeof n, 1, f) == 1;
            for (int o = 0; ok && o < 100 + w->npcCount; o++) {
                const Inventory *inv = o == 0 ? &p->inv : o <= p->shipCount ? &p->ships[o - 1].hold : o >= 100 ? &w->npcs[o - 100].stock : NULL;
                if (!inv) continue;
                for (int g = 0; ok && g < GOOD_COUNT; g++)
                    for (int t = 1; ok && t < TIER_COUNT; t++) {
                        int k = inv_tier(inv, g, t);
                        if (k <= 0) continue;
                        if (pass == 0) { n++; continue; }
                        int32_t rec[4] = { o, g, t, k };
                        ok = fwrite(rec, sizeof rec, 1, f) == 1;
                    }
            }
        }
    }
    if (ok && version >= 12) {  /* collection: count, then (good, tier, day, city) */
        int32_t n = 0;
        for (int g = 0; g < GOOD_COUNT; g++) for (int t = 0; t < TIER_COUNT; t++) n += p->found[g][t].day > 0;
        ok = fwrite(&n, sizeof n, 1, f) == 1;
        for (int g = 0; ok && g < GOOD_COUNT; g++)
            for (int t = 0; ok && t < TIER_COUNT; t++) {
                if (p->found[g][t].day <= 0) continue;
                int32_t rec[4] = { g, t, p->found[g][t].day, p->found[g][t].city };
                ok = fwrite(rec, sizeof rec, 1, f) == 1;
            }
    }
    if (ok && version >= 13) ok = fwrite(&p->fuel, sizeof p->fuel, 1, f) == 1;
    if (ok && version >= 15) {  /* the pack: count, then (good, n, tier, bin, x, y, turned) */
        int32_t n = p->pack.count;
        ok = fwrite(&n, sizeof n, 1, f) == 1;
        for (int i = 0; ok && i < n; i++) {
            const PackItem *it = &p->pack.items[i];
            int32_t rec[7] = { it->good, it->n, it->tier, it->bin, it->x, it->y, it->turned };
            ok = fwrite(rec, sizeof rec, 1, f) == 1;
        }
    }
    if (ok && version >= 17) {  /* vehicles: count, then (model, parked, driver, fuel, makers, conditions) */
        int32_t n = p->vehicleCount;
        ok = fwrite(&n, sizeof n, 1, f) == 1;
        for (int i = 0; ok && i < n; i++) {
            const Vehicle *v = &p->vehicles[i];
            uint8_t head[3 + VEHICLE_PARTS] = { v->model, v->parked, v->driver };
            memcpy(head + 3, v->maker, VEHICLE_PARTS);
            ok = fwrite(head, sizeof head, 1, f) == 1 && fwrite(&v->fuel, sizeof v->fuel, 1, f) == 1 && fwrite(v->cond, sizeof v->cond, 1, f) == 1;
        }
    }
    if (ok && version >= 16) {  /* your place: level, count, then (good, tier, units) */
        int32_t rec[3] = { p->base.level, 0, 0 };
        for (int g = 0; g < GOOD_COUNT; g++) for (int t = 0; t < TIER_COUNT; t++) rec[1] += inv_tier(&p->base.store, g, t) > 0;
        ok = fwrite(rec, sizeof(int32_t), 2, f) == 2;
        for (int g = 0; g < GOOD_COUNT; g++)
            for (int t = 0; ok && t < TIER_COUNT; t++) {
                int32_t it[3] = { g, t, inv_tier(&p->base.store, g, t) };
                if (it[2] > 0) ok = fwrite(it, sizeof it, 1, f) == 1;
            }
    }
    if (ok && version >= 14) {  /* sites: count, then (seen, used, day) */
        int32_t n = w->siteCount;
        ok = fwrite(&n, sizeof n, 1, f) == 1;
        for (int i = 0; ok && i < n; i++) {
            int32_t rec[3] = { p->sites[i].seen, p->sites[i].used, p->sites[i].day };
            ok = fwrite(rec, sizeof rec, 1, f) == 1;
        }
    }
    ok = (fclose(f) == 0) && ok;
    if (!ok) { remove(tmp); return false; }
#ifdef _WIN32
    remove(path);
#endif
    return rename(tmp, path) == 0;
}

/* Reads the header of any version we understand (2 to 4). Versions before 4
 * have no world record and are Earth saves. */
static FILE *open_header(const char *path, SaveHeader *h, SaveHeaderV4 *x)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    memset(x, 0, sizeof *x);
    x->world = WORLD_ID_EARTH;
    if (fread(h, sizeof *h, 1, f) != 1 || memcmp(h->magic, "HXMS", 4) != 0 || h->version < 2 || h->version > SAVE_VERSION ||
        h->goodCount < 1 || h->goodCount > GOOD_COUNT || (h->version >= 4 && fread(x, sizeof *x, 1, f) != 1)) {
        fclose(f);
        return NULL;
    }
    x->place[sizeof x->place - 1] = 0;
    return f;
}

/* Opens a save for this world. Saves made before goods were added hold fewer
 * goods (the header says how many); goods are only ever added at the end, so
 * the missing ones are simply zero. */
/* Wasteland saves from its coarser hexes (level 10) still load: *town is then
 * the city they were made in (or the first, if on the road), else -1. */
/* What a save from before the states around Texas holds: residents of the first
 * towns, then a traveller for each of the first factions. */
static int texas_residents(const World *w) { return w->cityCount > WASTE_TEXAS_TOWNS ? w->cities[WASTE_TEXAS_TOWNS].firstNpc : w->npcCount; }
static int first_traveller(const World *w)
{
    for (int i = 0; i < w->npcCount; i++) if (w->npcs[i].traveller) return i;
    return w->npcCount;
}
static FILE *open_checked(const char *path, const World *w, int *version, int *goods, int *town, bool *texas)
{
    SaveHeader h, want = header_for(w, SAVE_VERSION);
    SaveHeaderV4 x;
    FILE *f = open_header(path, &h, &x);
    if (!f) return NULL;
    want.version = h.version;
    want.goodCount = h.goodCount;
    *town = -1;
    if (h.tileCount != want.tileCount && x.world == WORLD_ID_WASTELAND && world_id(w) == WORLD_ID_WASTELAND) {
        want.tileCount = h.tileCount;
        *town = 0;
        for (int c = 0; c < w->cityCount; c++) if (!strcmp(w->cities[c].name, x.place)) *town = c;
    }
    *texas = x.world == WORLD_ID_WASTELAND && world_id(w) == WORLD_ID_WASTELAND && h.version < 18 &&
             h.npcCount == texas_residents(w) + WASTE_TEXAS_FACTIONS && h.npcCount < w->npcCount;
    if (*texas) want.npcCount = h.npcCount;
    if (memcmp(&h, &want, sizeof h) != 0 || x.world != world_id(w)) { fclose(f); return NULL; }
    if (version) *version = (int)h.version;
    *goods = h.goodCount;
    return f;
}

/* Reads `fields` int32 fields, then `goods` counts (the rest zeroed). */
static bool read_record(FILE *f, int32_t *fields, int nfields, int32_t *count, int goods)
{
    memset(count, 0, sizeof(int32_t) * GOOD_COUNT);
    return fread(fields, sizeof(int32_t), (size_t)nfields, f) == (size_t)nfields &&
           fread(count, sizeof(int32_t), (size_t)goods, f) == (size_t)goods;
}

static bool read_player(FILE *f, int goods, SavedPlayer *sp)
{
    int32_t fields[2];
    if (!read_record(f, fields, 2, sp->count, goods)) return false;
    sp->day = fields[0];
    sp->tile = fields[1];
    return true;
}

static bool valid_player(const World *w, const SavedPlayer *sp)
{
    if (sp->day < 1 || sp->tile < 0 || sp->tile >= w->tileCount) return false;
    for (int g = 0; g < GOOD_COUNT; g++) if (sp->count[g] < 0) return false;
    return true;
}

bool save_info(const char *path, SaveInfo *out)
{
    SaveHeader h;
    SaveHeaderV4 x;
    FILE *f = open_header(path, &h, &x);
    if (!f) return false;
    SavedPlayer sp;
    bool ok = read_player(f, h.goodCount, &sp) && sp.day >= 1;
    fclose(f);
    if (!ok) return false;
    Inventory inv = { 0 };
    for (int g = 0; g < GOOD_COUNT; g++) inv.count[g] = sp.count[g];
    *out = (SaveInfo){ (int)h.version, x.world, sp.day, sp.tile, inv_purse(&inv), { 0 } };
    snprintf(out->place, sizeof out->place, "%s", x.place);
    return true;
}

bool save_peek(const char *path, const World *w, Player *p)
{
    int goods = 0, town = -1;
    FILE *f = open_checked(path, w, NULL, &goods, &town, &(bool){ false });
    if (!f) return false;
    SavedPlayer sp;
    bool ok = read_player(f, goods, &sp);
    if (ok && town >= 0) sp.tile = w->cities[town].tile;
    ok = ok && valid_player(w, &sp);
    fclose(f);
    if (!ok) return false;
    p->day = sp.day;
    p->tile = sp.tile;
    for (int g = 0; g < GOOD_COUNT; g++) p->inv.count[g] = sp.count[g];
    return true;
}

bool save_read(const char *path, World *w, Player *p)
{
    int version = 0, goods = 0, town = -1;
    bool texas = false;
    FILE *f = open_checked(path, w, &version, &goods, &town, &texas);
    if (!f) return false;
    const int npcs = texas ? texas_residents(w) + WASTE_TEXAS_FACTIONS : w->npcCount;       /* what the file holds */
    const int cities = texas ? WASTE_TEXAS_TOWNS : w->cityCount, realms = texas ? WASTE_TEXAS_FACTIONS : w->realmCount;
    const int shift = texas ? first_traveller(w) - texas_residents(w) : 0;      /* travellers come after all the residents */
#define NPC_NOW(i) ((i) + (texas && (i) >= npcs - WASTE_TEXAS_FACTIONS ? shift : 0))
    SavedPlayer sp;
    SavedNpc *sn = calloc(w->npcCount ? w->npcCount : 1, sizeof(SavedNpc));
    bool ok = read_player(f, goods, &sp);
    if (ok && town >= 0) sp.tile = w->cities[town].tile;
    ok = ok && valid_player(w, &sp);
    Ship ships[MAX_SHIPS];
    memset(ships, 0, sizeof ships);
    int32_t shipCount = 0;
    if (ok && version >= 5) {
        ok = fread(&shipCount, sizeof shipCount, 1, f) == 1 && shipCount >= 0 && shipCount <= MAX_SHIPS;
        for (int i = 0; ok && i < shipCount; i++) {
            int32_t fields[4];
            ok = read_record(f, fields, 4, ships[i].hold.count, goods) && fields[0] >= 0 && fields[0] < VESSEL_COUNT &&
                 fields[2] >= 0 && fields[2] < w->tileCount;
            ships[i].type = fields[0];
            ships[i].name = fields[1];
            ships[i].tile = fields[2];
            ships[i].paidDay = fields[3];
            for (int g = 0; ok && g < GOOD_COUNT; g++) ok = ships[i].hold.count[g] >= 0;
        }
    }
    for (int i = 0; i < w->npcCount; i++) sn[i].stockDay = -1;      /* anyone the file doesn't know is new */
    for (int k = 0; ok && k < npcs; k++) {
        int i = NPC_NOW(k);
        int32_t fields[4] = { 0, 0, 0, -1 };   /* v2 has no mood yet: everyone starts neutral */
        ok = read_record(f, fields, version == 2 ? 2 : 4, sn[i].count, goods);
        sn[i].reputation = fields[0];
        sn[i].stockDay = fields[1];
        sn[i].mood = fields[2];
        sn[i].moodDay = fields[3];
    }
    /* Town supply (v6): saved with the save's good count. Older saves: level markets. */
    float (*surplus)[GOOD_COUNT] = calloc(w->cityCount ? w->cityCount : 1, sizeof *surplus);
    int32_t supplyHdr[2] = { sp.day, w->cityCount };
    if (ok && version >= 6) {
        ok = fread(supplyHdr, sizeof supplyHdr, 1, f) == 1 && supplyHdr[1] == cities;
        for (int c = 0; ok && c < cities; c++) {
            ok = fread(surplus[c], sizeof(float), (size_t)goods, f) == (size_t)goods;
            for (int g = 0; ok && g < goods; g++) ok = isfinite(surplus[c][g]);
        }
    }
    float minted[WORLD_MAX_REALMS] = { 0 };
    if (ok && version >= 7) {
        int32_t n = 0;
        ok = fread(&n, sizeof n, 1, f) == 1 && n == realms;
        for (int r = 0; ok && r < n; r++) ok = fread(&minted[r], sizeof(float), 1, f) == 1 && isfinite(minted[r]) && minted[r] >= 0;
    }
    uint8_t shut[WORLD_MAX_MINES] = { 0 };
    if (ok && version >= 8) ok = fread(shut, sizeof shut, 1, f) == 1;
    int32_t roadTiles = 0;
    for (int t = 0; w->road && t < w->tileCount; t++) roadTiles += w->road[t] != 0;
    float *cond = calloc((size_t)(roadTiles ? roadTiles : 1), sizeof(float));
    for (int i = 0; i < roadTiles; i++) cond[i] = 1.0f;
    if (ok && version >= 9) {
        int32_t n = 0;
        ok = fread(&n, sizeof n, 1, f) == 1 && n == roadTiles;
        for (int i = 0; ok && i < n; i++) ok = fread(&cond[i], sizeof(float), 1, f) == 1 && isfinite(cond[i]) && cond[i] >= 0 && cond[i] <= 1;
    }
    int32_t mend[WORLD_MAX_REALMS] = { 0 };
    if (ok && version >= 10) {
        int32_t n = 0;
        ok = fread(&n, sizeof n, 1, f) == 1 && n == realms && n <= WORLD_MAX_REALMS;
        for (int r = 0; ok && r < n; r++) ok = fread(&mend[r], sizeof mend[r], 1, f) == 1 && mend[r] >= 0 && mend[r] <= 10000;
    }
    int32_t tierN = 0, (*tiers)[4] = NULL;
    if (ok && version >= 11) {
        ok = fread(&tierN, sizeof tierN, 1, f) == 1 && tierN >= 0 && tierN < 1000000;
        tiers = calloc((size_t)(tierN ? tierN : 1), sizeof *tiers);
        for (int i = 0; ok && i < tierN; i++)
            ok = fread(tiers[i], sizeof tiers[i], 1, f) == 1 && tiers[i][1] >= 0 && tiers[i][1] < GOOD_COUNT &&
                 tiers[i][2] >= 1 && tiers[i][2] < TIER_COUNT && tiers[i][3] > 0;
    }
    static Found found[GOOD_COUNT][TIER_COUNT];
    memset(found, 0, sizeof found);
    if (ok && version >= 12) {
        int32_t n = 0;
        ok = fread(&n, sizeof n, 1, f) == 1 && n >= 0 && n <= GOOD_COUNT * TIER_COUNT;
        for (int i = 0; ok && i < n; i++) {
            int32_t rec[4];
            ok = fread(rec, sizeof rec, 1, f) == 1 && rec[0] >= 0 && rec[0] < GOOD_COUNT && rec[1] >= 0 && rec[1] < TIER_COUNT && rec[2] > 0;
            if (ok) found[rec[0]][rec[1]] = (Found){ rec[2], (int16_t)rec[3] };
        }
    }
    float fuel = RIDE_TANK;     /* older saves: a full tank */
    if (ok && version >= 13) ok = fread(&fuel, sizeof fuel, 1, f) == 1 && isfinite(fuel) && fuel >= 0 && fuel < 10000;
    static Pack pack;       /* checked and refilled by pack_sync when play begins */
    memset(&pack, 0, sizeof pack);
    if (ok && version >= 15) {
        int32_t n = 0;
        ok = fread(&n, sizeof n, 1, f) == 1 && n >= 0 && n <= PACK_MAX_ITEMS;
        for (int i = 0; ok && i < n; i++) {
            int32_t r[7];
            ok = fread(r, sizeof r, 1, f) == 1 && r[0] >= 0 && r[0] < GOOD_COUNT && r[1] > 0 && r[1] < 1000 && r[2] >= 0 && r[2] < TIER_COUNT &&
                 r[3] >= 0 && r[3] < PACK_MAX_BINS && r[4] >= 0 && r[4] < PACK_MAX_W && r[5] >= 0 && r[5] < PACK_MAX_H;
            if (ok) pack.items[pack.count++] = (PackItem){ (int16_t)r[0], (int16_t)r[1], (int8_t)r[2], (int8_t)r[3], (int8_t)r[4], (int8_t)r[5], r[6] != 0 };
        }
    }
    Vehicle vehicles[MAX_VEHICLES] = { 0 };
    int32_t vehicleCount = 0;
    if (ok && version >= 17) {
        ok = fread(&vehicleCount, sizeof vehicleCount, 1, f) == 1 && vehicleCount >= 0 && vehicleCount <= MAX_VEHICLES;
        for (int i = 0; ok && i < vehicleCount; i++) {
            Vehicle *v = &vehicles[i];
            uint8_t head[3 + VEHICLE_PARTS];
            ok = fread(head, sizeof head, 1, f) == 1 && fread(&v->fuel, sizeof v->fuel, 1, f) == 1 && fread(v->cond, sizeof v->cond, 1, f) == 1 &&
                 head[0] < VEH_MODELS && isfinite(v->fuel) && v->fuel >= 0;
            v->model = head[0];
            v->parked = head[1] != 0;
            v->driver = head[2] != 0;
            for (int s = 0; ok && s < VEHICLE_PARTS; s++) {
                v->maker[s] = head[3 + s];
                ok = v->maker[s] < MAKER_COUNT && isfinite(v->cond[s]) && v->cond[s] >= 0 && v->cond[s] <= 100;
            }
        }
    }
    static Base base;
    memset(&base, 0, sizeof base);
    if (ok && version >= 16) {
        int32_t rec[2];
        ok = fread(rec, sizeof rec, 1, f) == 1 && rec[0] >= 0 && rec[0] < BASE_LEVELS && rec[1] >= 0 && rec[1] <= GOOD_COUNT * TIER_COUNT;
        base.level = ok ? rec[0] : 0;
        for (int i = 0; ok && i < rec[1]; i++) {
            int32_t it[3];
            ok = fread(it, sizeof it, 1, f) == 1 && it[0] >= 0 && it[0] < GOOD_COUNT && it[1] >= 0 && it[1] < TIER_COUNT && it[2] > 0;
            if (ok) inv_add_tier(&base.store, it[0], it[1], it[2]);
        }
    }
    static SiteState sites[MAX_SITES];
    memset(sites, 0, sizeof sites);
    if (ok && version >= 14) {
        int32_t n = 0;
        ok = fread(&n, sizeof n, 1, f) == 1 && n >= 0 && n <= MAX_SITES;
        for (int i = 0; ok && i < n; i++) {
            int32_t rec[3];
            ok = fread(rec, sizeof rec, 1, f) == 1 && rec[1] >= 0 && rec[1] < 256;
            if (ok && n == w->siteCount) sites[i] = (SiteState){ rec[0] != 0, (uint8_t)rec[1], rec[2] };   /* another layout: start afresh */
        }
    }
    fclose(f);
    if (ok) {
        p->fuel = fuel;
        memcpy(p->sites, sites, sizeof sites);
        p->base = base;
        memcpy(p->vehicles, vehicles, sizeof vehicles);
        p->vehicleCount = vehicleCount;
        p->pack.count = pack.count;
        memcpy(p->pack.items, pack.items, sizeof pack.items);
        memcpy(p->found, found, sizeof found);
        for (int r = 0; r < w->realmCount; r++) w->realms[r].minted = minted[r];
        for (int r = 0; r < w->realmCount; r++) w->realms[r].mendDays = mend[r];
        for (int i = 0; i < WORLD_MAX_MINES; i++) w->mineShut[i] = shut[i] != 0;
        for (int t = 0, i = 0; w->road && t < w->tileCount; t++) if (w->road[t]) w->roadCond[t] = cond[i++];
        p->day = sp.day;
        p->tile = sp.tile;
        for (int g = 0; g < GOOD_COUNT; g++) p->inv.count[g] = sp.count[g];
        p->shipCount = shipCount;
        for (int i = 0; i < shipCount; i++) p->ships[i] = ships[i];
        for (int i = 0; i < w->npcCount; i++) {
            w->npcs[i].reputation = sn[i].reputation;
            w->npcs[i].stockDay = sn[i].stockDay;
            w->npcs[i].mood = (int8_t)(sn[i].mood > 100 ? 100 : (sn[i].mood < -100 ? -100 : sn[i].mood));
            w->npcs[i].moodDay = sn[i].moodDay;
            for (int g = 0; g < GOOD_COUNT; g++) w->npcs[i].stock.count[g] = sn[i].count[g];
        }
        for (int c = 0; c < w->cityCount; c++) memcpy(w->cities[c].surplus, surplus[c], sizeof w->cities[c].surplus);
        w->supplyDay = supplyHdr[0];
        /* Tiers: totals are loaded, so only the fine counts are set. */
        memset(p->inv.fine, 0, sizeof p->inv.fine);
        for (int i = 0; i < p->shipCount; i++) memset(p->ships[i].hold.fine, 0, sizeof p->ships[i].hold.fine);
        for (int i = 0; i < w->npcCount; i++) memset(w->npcs[i].stock.fine, 0, sizeof w->npcs[i].stock.fine);
        for (int i = 0; i < tierN; i++) {
            int o = tiers[i][0];
            Inventory *inv = o == 0 ? &p->inv : (o >= 1 && o <= p->shipCount) ? &p->ships[o - 1].hold
                           : (o >= 100 && o - 100 < npcs) ? &w->npcs[NPC_NOW(o - 100)].stock : NULL;
            if (inv) inv->fine[tiers[i][1]][tiers[i][2]] = tiers[i][3];
        }
    }
    free(tiers);
    free(surplus);
    free(cond);
    free(sn);
    return ok;
}
