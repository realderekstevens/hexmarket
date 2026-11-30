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
typedef struct SavedNpc { int32_t reputation, stockDay; int32_t count[GOOD_COUNT]; } SavedNpc;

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

static SaveHeader header_for(const World *w)
{
    SaveHeader h = { { 'H', 'X', 'M', 'S' }, SAVE_VERSION, w->seed, w->tileCount, w->npcCount, GOOD_COUNT };
    return h;
}

bool save_write(const char *path, const World *w, const Player *p)
{
    save_make_dirs(path);
    /* Write to a temp file and rename, so a crash never leaves half a save. */
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;

    SaveHeader h = header_for(w);
    SavedPlayer sp = { p->day, p->tile, { 0 } };
    for (int g = 0; g < GOOD_COUNT; g++) sp.count[g] = p->inv.count[g];
    bool ok = fwrite(&h, sizeof h, 1, f) == 1 && fwrite(&sp, sizeof sp, 1, f) == 1;
    for (int i = 0; ok && i < w->npcCount; i++) {
        const Npc *n = &w->npcs[i];
        SavedNpc sn = { n->reputation, n->stockDay, { 0 } };
        for (int g = 0; g < GOOD_COUNT; g++) sn.count[g] = n->stock.count[g];
        ok = fwrite(&sn, sizeof sn, 1, f) == 1;
    }
    ok = (fclose(f) == 0) && ok;
    if (!ok) { remove(tmp); return false; }
#ifdef _WIN32
    remove(path);
#endif
    return rename(tmp, path) == 0;
}

static FILE *open_checked(const char *path, const World *w)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    SaveHeader h, want = header_for(w);
    if (fread(&h, sizeof h, 1, f) != 1 || memcmp(&h, &want, sizeof h) != 0) { fclose(f); return NULL; }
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
    FILE *f = open_checked(path, w);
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
    FILE *f = open_checked(path, w);
    if (!f) return false;
    SavedPlayer sp;
    SavedNpc *sn = malloc(sizeof(SavedNpc) * (w->npcCount ? w->npcCount : 1));
    bool ok = fread(&sp, sizeof sp, 1, f) == 1 && valid_player(w, &sp)
           && fread(sn, sizeof(SavedNpc), w->npcCount, f) == (size_t)w->npcCount;
    fclose(f);
    if (ok) {
        p->day = sp.day;
        p->tile = sp.tile;
        for (int g = 0; g < GOOD_COUNT; g++) p->inv.count[g] = sp.count[g];
        for (int i = 0; i < w->npcCount; i++) {
            w->npcs[i].reputation = sn[i].reputation;
            w->npcs[i].stockDay = sn[i].stockDay;
            for (int g = 0; g < GOOD_COUNT; g++) w->npcs[i].stock.count[g] = sn[i].count[g];
        }
    }
    free(sn);
    return ok;
}
