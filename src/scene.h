/* scene.h - cutscene scripts: a small line-based language read from
 * assets/scenes/<file>.scene, and a headless interpreter that steps through it.
 * Drawing lives in the game (ui_scene.c); nothing here needs a window.
 *
 * Script format, one command per line ('#' starts a comment):
 *
 *   @scene hanse_intro              starts a scene (a file may hold several)
 *   char  elder "Elder Hinrik" old  declares a speaker: id, name, look word
 *   bg    luebeck_harbour           background image (assets/scenes/bg/<name>.png)
 *   music harbour                   music track, or "music none"
 *   show  elder left fade           put a character in a slot: left|center|right,
 *                                   enter with fade|slide|cut (default fade)
 *   hide  elder fade                take a character away
 *   say   elder "Welcome, factor."  a line of dialogue; "say - ..." is narration
 *   choice                          the indented lines after it are options:
 *     "Herring." -> herring           "text" -> label
 *   label herring                   a place to jump to
 *   goto  end
 *   set   herring_hint              flags live in the World and are saved
 *   clear herring_hint
 *   if    herring_hint -> label     jump when the flag is set ("!flag" when not)
 *   wait  1.5                       pause in seconds
 *   end                             the scene is over (also implied at the end)
 *
 * The speaker id "you" is the player and needs no char line. */
#ifndef SCENE_H
#define SCENE_H

#include <stdbool.h>

#define SCENE_MAX_CMDS    2048
#define SCENE_MAX_OPTIONS 256
#define SCENE_MAX_SCENES  64
#define SCENE_MAX_CHARS   64
#define SCENE_MAX_FLAGS   128
#define SCENE_MAX_LABELS  512
#define SCENE_POOL        65536
#define SCENE_SLOTS       3
#define SCENE_MAX_CHOICES 6

typedef enum SceneOp {
    SC_BG, SC_MUSIC, SC_SHOW, SC_HIDE, SC_SAY, SC_CHOICE,
    SC_GOTO, SC_SET, SC_CLEAR, SC_IF, SC_WAIT, SC_END
} SceneOp;

typedef enum SceneSlot { SLOT_LEFT, SLOT_CENTER, SLOT_RIGHT } SceneSlot;
typedef enum SceneMove { MOVE_FADE, MOVE_SLIDE, MOVE_CUT } SceneMove;

typedef struct SceneCmd {
    SceneOp op;
    int line;      /* source line, for errors */
    int str;       /* SC_BG/SC_MUSIC name, SC_SAY text: pool offset (-1 = none) */
    int who;       /* SC_SHOW/HIDE/SAY: char index, -1 = narrator */
    int slot;      /* SC_SHOW: SceneSlot */
    int move;      /* SC_SHOW/HIDE: SceneMove */
    int flag;      /* SC_SET/CLEAR/IF: flag index */
    bool negate;   /* SC_IF: jump when the flag is clear */
    int target;    /* SC_GOTO/IF: command index */
    int first, count; /* SC_CHOICE: options[first .. first+count) */
    float seconds; /* SC_WAIT */
} SceneCmd;

typedef struct SceneOption { int text; int target; } SceneOption;
typedef struct SceneChar { int id, name, look; } SceneChar; /* pool offsets */
typedef struct SceneDef { int name; int first, count; } SceneDef;

/* Everything loaded from the scene files. Strings live in pool. */
typedef struct SceneBook {
    SceneCmd cmds[SCENE_MAX_CMDS];
    int cmdCount;
    SceneOption options[SCENE_MAX_OPTIONS];
    int optionCount;
    SceneDef scenes[SCENE_MAX_SCENES];
    int sceneCount;
    SceneChar chars[SCENE_MAX_CHARS];
    int charCount;
    int flags[SCENE_MAX_FLAGS]; /* pool offsets of flag names */
    int flagCount;
    char pool[SCENE_POOL];
    int poolUsed;
} SceneBook;

void scene_book_clear(SceneBook *b);
/* Parses script text into the book. On error returns false and writes
 * "<source>:<line>: <message>" into err; the book keeps earlier scenes. */
bool scene_parse(SceneBook *b, const char *source, const char *text, char *err, int errLen);
bool scene_load_file(SceneBook *b, const char *path, char *err, int errLen);
/* Loads every *.scene in a directory (sorted by name). Returns the number
 * of files loaded, or -1 on the first error. */
int scene_load_dir(SceneBook *b, const char *dir, char *err, int errLen);

static inline const char *scene_str(const SceneBook *b, int off) { return off >= 0 ? b->pool + off : ""; }
int scene_find(const SceneBook *b, const char *name);
int scene_flag(const SceneBook *b, const char *name);
/* Display name for a speaker index (-1 = narrator gives ""). */
const char *scene_speaker(const SceneBook *b, int who);

/* ---- Interpreter ---- */

typedef enum SceneEvent { SE_SAY, SE_CHOICE, SE_WAIT, SE_END } SceneEvent;

typedef struct SceneActor { int who; int move; bool shown; } SceneActor; /* who -1 = empty */

typedef struct SceneRun {
    const SceneBook *book;
    int scene;
    int pc;               /* next command to run */
    int cmd;              /* command that stopped the run (say/choice/wait) */
    int bg, music;        /* pool offsets, -1 = none */
    SceneActor slots[SCENE_SLOTS];
    unsigned char *flags; /* one byte per book flag, owned by the caller */
    int steps;            /* guard against goto loops with no stop */
} SceneRun;

void scene_run_start(SceneRun *r, const SceneBook *b, int scene, unsigned char *flags);
/* Runs commands until one needs the player (a line, a choice, a pause) or
 * the scene ends, and says which. Visual state (bg, slots) is updated on
 * the way. */
SceneEvent scene_run_next(SceneRun *r);
/* After SE_CHOICE: take option i (0-based), then call scene_run_next. */
void scene_run_choose(SceneRun *r, int i);

#endif
