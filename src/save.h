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

#define SAVE_VERSION 18  /* 2: travelling traders; 3: trader mood; 4: which world; 5: ships; 6: town supply; 7: minted coin; 8: shut mines; 9: road repair; 10: road mending; 11: item tiers; 12: collection; 13: gas in the tank; 14: scavenging sites; 15: the pack; 16: the lockup; 17: vehicles; 18: the states around Texas */

/* Platform default, e.g. ~/.local/share/hexmarket/save.dat, or $HEXMARKET_SAVE
 * if set. Directories are created on first write. */
const char *save_default_path(void);
/* Each world level keeps its own save: level 5 uses the default path, others
 * add "-L<level>" (save-L7.dat). */
const char *save_path_for_level(int level);
/* Regional worlds keep one save each, named by WorldDef.key (save-hanse.dat). */
const char *save_path_for_world(const char *key);
/* Where the optional full-resolution terrain tiles live (tools/bake_earth tier2). */
const char *earth_hd_dir(void);
/* Create the directories leading up to path. */
void save_make_dirs(const char *path);
/* Settings file next to the saves. */
const char *settings_path(void);

bool save_write(const char *path, const World *w, const Player *p);
/* Writes an older format (2 to SAVE_VERSION), so tests can check that old
 * saves still load. */
bool save_write_version(const char *path, const World *w, const Player *p, int version);
/* Loads into w and p only if the whole file is valid. */
bool save_read(const char *path, World *w, Player *p);
/* What the title screen shows about a save, read without its world.
 * place is "" for saves before version 4 (look it up in the world) and on
 * the road. */
typedef struct SaveInfo { int version, world, day, tile, purse; char place[32]; } SaveInfo;
bool save_info(const char *path, SaveInfo *out);
/* Reads just the player, checked against the world. */
bool save_peek(const char *path, const World *w, Player *p);

#endif
