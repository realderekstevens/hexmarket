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

/* Opens a save for this world in a version we can read (2 or 3). */
static FILE *open_checked(const char *path, const World *w, int *version)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    SaveHeader h, want = header_for(w, SAVE_VERSION);
    if (fread(&h, sizeof h, 1, f) != 1 || (h.version != 2 && h.version != SAVE_VERSION)) { fclose(f); return NULL; }
    want.version = h.version;
    if (memcmp(&h, &want, sizeof h) != 0) { fclose(f); return NULL; }
    if (version) *version = (int)h.version;
    return f;
}

static bool valid_player(const World *w, const SavedPlayer *sp)
{
    if (sp->day < 1 || sp->tile < 0 || sp->tile >= w->tileCount) return false;
    for (int g = 0; g < GOOD_COUNT; g++) if (sp->count[g] < 0) return false;
    return true;
}

bool save_peek(const char *path, const World *w, Player *p)
{
    FILE *f = open_checked(path, w, NULL);
    if (!f) return false;
    SavedPlayer sp;
    bool ok = fread(&sp, sizeof sp, 1, f) == 1 && valid_player(w, &sp);
    fclose(f);
    if (!ok) return false;
    p->day = sp.day;
    p->tile = sp.tile;
    for (int g = 0; g < GOOD_COUNT; g++) p->inv.count[g] = sp.count[g];
    return true;
}

bool save_read(const char *path, World *w, Player *p)
{
    int version = 0;
    FILE *f = open_checked(path, w, &version);
    if (!f) return false;
    SavedPlayer sp;
    SavedNpc *sn = calloc(w->npcCount ? w->npcCount : 1, sizeof(SavedNpc));
    bool ok = fread(&sp, sizeof sp, 1, f) == 1 && valid_player(w, &sp);
    for (int i = 0; ok && i < w->npcCount; i++) {
        if (version == 2) {   /* no mood yet: everyone starts neutral */
            SavedNpcV2 old;
            ok = fread(&old, sizeof old, 1, f) == 1;
            sn[i] = (SavedNpc){ old.reputation, old.stockDay, 0, -1, { 0 } };
            memcpy(sn[i].count, old.count, sizeof old.count);
        } else {
            ok = fread(&sn[i], sizeof sn[i], 1, f) == 1;
        }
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
