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

#define SAVE_VERSION 2   /* 2: travelling traders */

/* Platform default, e.g. ~/.local/share/hexmarket/save.dat, or $HEXMARKET_SAVE
 * if set. Directories are created on first write. */
const char *save_default_path(void);

bool save_write(const char *path, const World *w, const Player *p);
/* Loads into w and p only if the whole file is valid. */
bool save_read(const char *path, World *w, Player *p);
/* Reads just the player, for the title screen summary. */
bool save_peek(const char *path, const World *w, Player *p);

#endif
