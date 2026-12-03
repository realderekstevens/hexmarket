/* save.c - versioned binary save files. */
#include "save.h"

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
    bool ok = fwrite(&h, sizeof h, 1, f) == 1 && fwrite(&sp, sizeof sp, 1, f) == 1;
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
    ok = (fclose(f) == 0) && ok;
    if (!ok) { remove(tmp); return false; }
#ifdef _WIN32
    remove(path);
#endif
    return rename(tmp, path) == 0;
}

/* Opens a save for this world in a version we can read (2 or 3). Saves made
 * before goods were added hold fewer goods (the header says how many); goods
 * are only ever added at the end, so the missing ones are simply zero. */
static FILE *open_checked(const char *path, const World *w, int *version, int *goods)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    SaveHeader h, want = header_for(w, SAVE_VERSION);
    if (fread(&h, sizeof h, 1, f) != 1 || (h.version != 2 && h.version != SAVE_VERSION) ||
        h.goodCount < 1 || h.goodCount > GOOD_COUNT) { fclose(f); return NULL; }
    want.version = h.version;
    want.goodCount = h.goodCount;
    if (memcmp(&h, &want, sizeof h) != 0) { fclose(f); return NULL; }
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

bool save_peek(const char *path, const World *w, Player *p)
{
    int goods = 0;
    FILE *f = open_checked(path, w, NULL, &goods);
    if (!f) return false;
    SavedPlayer sp;
    bool ok = read_player(f, goods, &sp) && valid_player(w, &sp);
    fclose(f);
    if (!ok) return false;
    p->day = sp.day;
    p->tile = sp.tile;
    for (int g = 0; g < GOOD_COUNT; g++) p->inv.count[g] = sp.count[g];
    return true;
}

bool save_read(const char *path, World *w, Player *p)
{
    int version = 0, goods = 0;
    FILE *f = open_checked(path, w, &version, &goods);
    if (!f) return false;
    SavedPlayer sp;
    SavedNpc *sn = calloc(w->npcCount ? w->npcCount : 1, sizeof(SavedNpc));
    bool ok = read_player(f, goods, &sp) && valid_player(w, &sp);
    for (int i = 0; ok && i < w->npcCount; i++) {
        int32_t fields[4] = { 0, 0, 0, -1 };   /* v2 has no mood yet: everyone starts neutral */
        ok = read_record(f, fields, version == 2 ? 2 : 4, sn[i].count, goods);
        sn[i].reputation = fields[0];
        sn[i].stockDay = fields[1];
        sn[i].mood = fields[2];
        sn[i].moodDay = fields[3];
    }
    fclose(f);
    if (ok) {
        p->day = sp.day;
        p->tile = sp.tile;
        for (int g = 0; g < GOOD_COUNT; g++) p->inv.count[g] = sp.count[g];
        for (int i = 0; i < w->npcCount; i++) {
            w->npcs[i].reputation = sn[i].reputation;
            w->npcs[i].stockDay = sn[i].stockDay;
            w->npcs[i].mood = (int8_t)(sn[i].mood > 100 ? 100 : (sn[i].mood < -100 ? -100 : sn[i].mood));
            w->npcs[i].moodDay = sn[i].moodDay;
            for (int g = 0; g < GOOD_COUNT; g++) w->npcs[i].stock.count[g] = sn[i].count[g];
        }
    }
    free(sn);
    return ok;
}
