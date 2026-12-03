/* save.h - one saved game: the player and every trader's state.
 *
 * The world itself (terrain, cities, NPC names and tastes) is rebuilt from
 * the seed, so a save only stores what play changes. The file carries a
 * version and the world's sizes and refuses to load if they don't match. */
#ifndef SAVE_H
#define SAVE_H

#include <stdbool.h>
#include "world.h"
#include "player.h"

#define SAVE_VERSION 3   /* 2: travelling traders; 3: trader mood */

/* Platform default, e.g. ~/.local/share/hexmarket/save.dat, or $HEXMARKET_SAVE
 * if set. Directories are created on first write. */
const char *save_default_path(void);
/* Each world level keeps its own save: level 5 uses the default path, others
 * add "-L<level>" (save-L7.dat). */
const char *save_path_for_level(int level);
/* Where the optional full-resolution terrain tiles live (tools/bake_earth tier2). */
const char *earth_hd_dir(void);
/* Create the directories leading up to path. */
void save_make_dirs(const char *path);
/* Settings file next to the saves. */
const char *settings_path(void);

bool save_write(const char *path, const World *w, const Player *p);
/* Writes an older format (2 or SAVE_VERSION), so tests can check that old
 * saves still load. */
bool save_write_version(const char *path, const World *w, const Player *p, int version);
/* Loads into w and p only if the whole file is valid. */
bool save_read(const char *path, World *w, Player *p);
/* Reads just the player, for the title screen summary. */
bool save_peek(const char *path, const World *w, Player *p);

#endif
