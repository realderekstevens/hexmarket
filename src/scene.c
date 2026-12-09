/* scene.c - parser and interpreter for cutscene scripts (see scene.h). */
#include "scene.h"

#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void scene_book_clear(SceneBook *b) { memset(b, 0, sizeof *b); }

static int pool_add(SceneBook *b, const char *s, int len)
{
    if (len < 0) len = (int)strlen(s);
    if (b->poolUsed + len + 1 > SCENE_POOL) return -1;
    int off = b->poolUsed;
    memcpy(b->pool + off, s, (size_t)len);
    b->pool[off + len] = 0;
    b->poolUsed += len + 1;
    return off;
}

int scene_find(const SceneBook *b, const char *name)
{
    for (int i = 0; i < b->sceneCount; i++)
        if (strcmp(scene_str(b, b->scenes[i].name), name) == 0) return i;
    return -1;
}

int scene_flag(const SceneBook *b, const char *name)
{
    for (int i = 0; i < b->flagCount; i++)
        if (strcmp(scene_str(b, b->flags[i]), name) == 0) return i;
    return -1;
}

static int find_char(const SceneBook *b, const char *id)
{
    for (int i = 0; i < b->charCount; i++)
        if (strcmp(scene_str(b, b->chars[i].id), id) == 0) return i;
    return -1;
}

const char *scene_speaker(const SceneBook *b, int who)
{
    if (who < 0 || who >= b->charCount) return "";
    return scene_str(b, b->chars[who].name);
}

/* ---- Parser ---- */

#define MAX_TOKENS 12
#define TOKEN_LEN  512

typedef struct Token { char text[TOKEN_LEN]; bool quoted; } Token;

typedef struct Fixup { int cmd; int option; char label[64]; int line; } Fixup; /* cmd or option >= 0 */
typedef struct Label { char name[64]; int cmd; int line; } Label;

typedef struct Parser {
    SceneBook *b;
    const char *source;
    int line;
    char *err;
    int errLen;
    int scene;          /* index into b->scenes, -1 before the first @scene */
    int choice;         /* open SC_CHOICE command, -1 when none */
    Label labels[SCENE_MAX_LABELS];
    int labelCount;
    Fixup fixups[SCENE_MAX_LABELS];
    int fixupCount;
} Parser;

static bool fail(Parser *p, const char *fmt, ...)
{
    int n = snprintf(p->err, (size_t)p->errLen, "%s:%d: ", p->source, p->line);
    if (n < 0 || n >= p->errLen) return false;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->err + n, (size_t)(p->errLen - n), fmt, ap);
    va_end(ap);
    return false;
}

/* Splits one line into tokens; '#' outside quotes ends the line. Returns
 * the token count, or -1 (with err set) on a bad line. */
static int tokenize(Parser *p, const char *s, const char *end, Token *t)
{
    int n = 0;
    while (s < end) {
        while (s < end && (*s == ' ' || *s == '\t' || *s == '\r')) s++;
        if (s >= end || *s == '#') break;
        if (n == MAX_TOKENS) { fail(p, "too many words on one line"); return -1; }
        Token *tk = &t[n++];
        int len = 0;
        tk->quoted = (*s == '"');
        if (tk->quoted) {
            s++;
            for (;;) {
                if (s >= end) { fail(p, "unclosed quote"); return -1; }
                char c = *s++;
                if (c == '"') break;
                if (c == '\\' && s < end) {
                    char e = *s++;
                    c = e == 'n' ? '\n' : e;
                }
                if (len < TOKEN_LEN - 1) tk->text[len++] = c;
            }
        } else {
            while (s < end && *s != ' ' && *s != '\t' && *s != '\r' && *s != '#')
                if (len < TOKEN_LEN - 1) tk->text[len++] = *s++; else s++;
        }
        tk->text[len] = 0;
    }
    return n;
}

static SceneCmd *add_cmd(Parser *p, SceneOp op)
{
    SceneBook *b = p->b;
    if (b->cmdCount >= SCENE_MAX_CMDS) { fail(p, "too many commands (max %d)", SCENE_MAX_CMDS); return NULL; }
    SceneCmd *c = &b->cmds[b->cmdCount++];
    memset(c, 0, sizeof *c);
    c->op = op;
    c->line = p->line;
    c->str = -1;
    c->who = -1;
    c->target = -1;
    return c;
}

static bool add_fixup(Parser *p, int cmd, int option, const char *label)
{
    if (p->fixupCount >= SCENE_MAX_LABELS) return fail(p, "too many jumps in one scene");
    if (strlen(label) >= sizeof p->fixups[0].label) return fail(p, "label name too long");
    Fixup *f = &p->fixups[p->fixupCount++];
    f->cmd = cmd;
    f->option = option;
    snprintf(f->label, sizeof f->label, "%.63s", label);
    f->line = p->line;
    return true;
}

static int intern_flag(Parser *p, const char *name)
{
    SceneBook *b = p->b;
    int f = scene_flag(b, name);
    if (f >= 0) return f;
    if (b->flagCount >= SCENE_MAX_FLAGS) { fail(p, "too many flags (max %d)", SCENE_MAX_FLAGS); return -1; }
    int off = pool_add(b, name, -1);
    if (off < 0) { fail(p, "scene text too long"); return -1; }
    b->flags[b->flagCount] = off;
    return b->flagCount++;
}

static int speaker(Parser *p, const char *id)
{
    if (strcmp(id, "-") == 0) return -1;
    int c = find_char(p->b, id);
    if (c < 0 && strcmp(id, "you") == 0 && p->b->charCount < SCENE_MAX_CHARS) {
        /* The player needs no char line. */
        SceneChar *ch = &p->b->chars[c = p->b->charCount++];
        ch->id = pool_add(p->b, "you", -1);
        ch->name = pool_add(p->b, "You", -1);
        ch->look = pool_add(p->b, "", -1);
    }
    if (c < 0) { fail(p, "unknown speaker '%s' (declare it with char)", id); return -2; }
    return c;
}

/* Closes the open scene: implicit end, then label jumps resolved. */
static bool close_scene(Parser *p)
{
    if (p->scene < 0) return true;
    SceneBook *b = p->b;
    if (!add_cmd(p, SC_END)) return false;
    b->scenes[p->scene].count = b->cmdCount - b->scenes[p->scene].first;
    for (int i = 0; i < p->fixupCount; i++) {
        Fixup *f = &p->fixups[i];
        int target = -1;
        for (int l = 0; l < p->labelCount; l++)
            if (strcmp(p->labels[l].name, f->label) == 0) target = p->labels[l].cmd;
        if (target < 0) { p->line = f->line; return fail(p, "no label '%s' in this scene", f->label); }
        if (f->cmd >= 0) b->cmds[f->cmd].target = target;
        else b->options[f->option].target = target;
    }
    p->labelCount = p->fixupCount = 0;
    p->scene = -1;
    p->choice = -1;
    return true;
}

static int parse_slot(const char *s)
{
    if (strcmp(s, "left") == 0) return SLOT_LEFT;
    if (strcmp(s, "center") == 0 || strcmp(s, "centre") == 0) return SLOT_CENTER;
    if (strcmp(s, "right") == 0) return SLOT_RIGHT;
    return -1;
}

static int parse_move(const char *s)
{
    if (strcmp(s, "fade") == 0) return MOVE_FADE;
    if (strcmp(s, "slide") == 0) return MOVE_SLIDE;
    if (strcmp(s, "cut") == 0) return MOVE_CUT;
    return -1;
}

static bool want(Parser *p, int n, int lo, int hi, const char *usage)
{
    if (n < lo || n > hi) return fail(p, "usage: %s", usage);
    return true;
}

static bool parse_line(Parser *p, Token *t, int n)
{
    SceneBook *b = p->b;
    const char *w = t[0].text;

    /* An option line belongs to the choice above it. */
    if (t[0].quoted) {
        if (p->choice < 0) return fail(p, "a quoted line must be a choice option (\"text\" -> label)");
        if (n != 3 || strcmp(t[1].text, "->") != 0) return fail(p, "usage: \"text\" -> label");
        SceneCmd *c = &b->cmds[p->choice];
        if (c->count >= SCENE_MAX_CHOICES) return fail(p, "too many options (max %d)", SCENE_MAX_CHOICES);
        if (b->optionCount >= SCENE_MAX_OPTIONS) return fail(p, "too many options in all (max %d)", SCENE_MAX_OPTIONS);
        int o = b->optionCount++;
        b->options[o].text = pool_add(b, t[0].text, -1);
        b->options[o].target = -1;
        if (b->options[o].text < 0) return fail(p, "scene text too long");
        c->count++;
        return add_fixup(p, -1, o, t[2].text);
    }
    if (p->choice >= 0 && b->cmds[p->choice].count == 0) return fail(p, "choice has no options");
    p->choice = -1;

    if (strcmp(w, "@scene") == 0) {
        if (!want(p, n, 2, 2, "@scene name")) return false;
        if (!close_scene(p)) return false;
        if (scene_find(b, t[1].text) >= 0) return fail(p, "scene '%s' already exists", t[1].text);
        if (b->sceneCount >= SCENE_MAX_SCENES) return fail(p, "too many scenes (max %d)", SCENE_MAX_SCENES);
        p->scene = b->sceneCount++;
        b->scenes[p->scene].name = pool_add(b, t[1].text, -1);
        b->scenes[p->scene].first = b->cmdCount;
        return true;
    }
    if (strcmp(w, "char") == 0) {
        if (!want(p, n, 3, 4, "char id \"Name\" [look]")) return false;
        int c = find_char(b, t[1].text);
        if (c < 0) {
            if (b->charCount >= SCENE_MAX_CHARS) return fail(p, "too many characters (max %d)", SCENE_MAX_CHARS);
            c = b->charCount++;
            b->chars[c].id = pool_add(b, t[1].text, -1);
        }
        b->chars[c].name = pool_add(b, t[2].text, -1);
        b->chars[c].look = pool_add(b, n > 3 ? t[3].text : "", -1);
        return true;
    }
    if (p->scene < 0) return fail(p, "'%s' before any @scene", w);

    if (strcmp(w, "label") == 0) {
        if (!want(p, n, 2, 2, "label name")) return false;
        if (strlen(t[1].text) >= sizeof p->labels[0].name) return fail(p, "label name too long");
        for (int l = 0; l < p->labelCount; l++)
            if (strcmp(p->labels[l].name, t[1].text) == 0) return fail(p, "label '%s' already used in this scene", t[1].text);
        if (p->labelCount >= SCENE_MAX_LABELS) return fail(p, "too many labels in one scene");
        Label *l = &p->labels[p->labelCount++];
        snprintf(l->name, sizeof l->name, "%.63s", t[1].text);
        l->cmd = b->cmdCount;
        l->line = p->line;
        return true;
    }
    if (strcmp(w, "bg") == 0 || strcmp(w, "music") == 0) {
        if (!want(p, n, 2, 2, w[0] == 'b' ? "bg name" : "music name|none")) return false;
        SceneCmd *c = add_cmd(p, w[0] == 'b' ? SC_BG : SC_MUSIC);
        if (!c) return false;
        if (strcmp(t[1].text, "none") != 0) c->str = pool_add(b, t[1].text, -1);
        return true;
    }
    if (strcmp(w, "show") == 0) {
        if (!want(p, n, 3, 4, "show who left|center|right [fade|slide|cut]")) return false;
        int who = speaker(p, t[1].text);
        if (who == -2) return false;
        if (who < 0) return fail(p, "the narrator can't be shown");
        int slot = parse_slot(t[2].text);
        if (slot < 0) return fail(p, "slot must be left, center or right");
        int move = n > 3 ? parse_move(t[3].text) : MOVE_FADE;
        if (move < 0) return fail(p, "move must be fade, slide or cut");
        SceneCmd *c = add_cmd(p, SC_SHOW);
        if (!c) return false;
        c->who = who; c->slot = slot; c->move = move;
        return true;
    }
    if (strcmp(w, "hide") == 0) {
        if (!want(p, n, 2, 3, "hide who [fade|slide|cut]")) return false;
        int who = speaker(p, t[1].text);
        if (who == -2) return false;
        if (who < 0) return fail(p, "the narrator can't be hidden");
        int move = n > 2 ? parse_move(t[2].text) : MOVE_FADE;
        if (move < 0) return fail(p, "move must be fade, slide or cut");
        SceneCmd *c = add_cmd(p, SC_HIDE);
        if (!c) return false;
        c->who = who; c->move = move;
        return true;
    }
    if (strcmp(w, "say") == 0) {
        if (n != 3 || !t[2].quoted) return fail(p, "usage: say who|- \"text\"");
        int who = speaker(p, t[1].text);
        if (who == -2) return false;
        SceneCmd *c = add_cmd(p, SC_SAY);
        if (!c) return false;
        c->who = who;
        c->str = pool_add(b, t[2].text, -1);
        if (c->str < 0) return fail(p, "scene text too long");
        return true;
    }
    if (strcmp(w, "choice") == 0) {
        if (!want(p, n, 1, 1, "choice (options on the lines below)")) return false;
        SceneCmd *c = add_cmd(p, SC_CHOICE);
        if (!c) return false;
        c->first = b->optionCount;
        p->choice = b->cmdCount - 1;
        return true;
    }
    if (strcmp(w, "goto") == 0) {
        if (!want(p, n, 2, 2, "goto label")) return false;
        if (!add_cmd(p, SC_GOTO)) return false;
        return add_fixup(p, b->cmdCount - 1, -1, t[1].text);
    }
    if (strcmp(w, "set") == 0 || strcmp(w, "clear") == 0) {
        if (!want(p, n, 2, 2, w[0] == 's' ? "set flag" : "clear flag")) return false;
        int f = intern_flag(p, t[1].text);
        if (f < 0) return false;
        SceneCmd *c = add_cmd(p, w[0] == 's' ? SC_SET : SC_CLEAR);
        if (!c) return false;
        c->flag = f;
        return true;
    }
    if (strcmp(w, "if") == 0) {
        if (n != 4 || strcmp(t[2].text, "->") != 0) return fail(p, "usage: if [!]flag -> label");
        bool negate = t[1].text[0] == '!';
        int f = intern_flag(p, t[1].text + (negate ? 1 : 0));
        if (f < 0) return false;
        SceneCmd *c = add_cmd(p, SC_IF);
        if (!c) return false;
        c->flag = f;
        c->negate = negate;
        return add_fixup(p, b->cmdCount - 1, -1, t[3].text);
    }
    if (strcmp(w, "wait") == 0) {
        if (!want(p, n, 2, 2, "wait seconds")) return false;
        char *e;
        float s = strtof(t[1].text, &e);
        if (*e || s < 0 || s > 60) return fail(p, "wait needs seconds between 0 and 60");
        SceneCmd *c = add_cmd(p, SC_WAIT);
        if (!c) return false;
        c->seconds = s;
        return true;
    }
    if (strcmp(w, "end") == 0) {
        if (!want(p, n, 1, 1, "end")) return false;
        return add_cmd(p, SC_END) != NULL;
    }
    return fail(p, "unknown command '%s'", w);
}

bool scene_parse(SceneBook *b, const char *source, const char *text, char *err, int errLen)
{
    static Parser p; /* labels and fixups are large: keep them off the stack */
    memset(&p, 0, sizeof p);
    p.b = b;
    p.source = source;
    p.err = err;
    p.errLen = errLen;
    p.scene = -1;
    p.choice = -1;
    if (errLen > 0) err[0] = 0;

    /* Roll back to here on error so a half-read scene never plays. */
    int cmd0 = b->cmdCount, opt0 = b->optionCount, scene0 = b->sceneCount;
    int char0 = b->charCount, flag0 = b->flagCount, pool0 = b->poolUsed;

    Token t[MAX_TOKENS];
    const char *s = text;
    bool ok = true;
    while (ok && *s) {
        p.line++;
        const char *end = strchr(s, '\n');
        if (!end) end = s + strlen(s);
        int n = tokenize(&p, s, end, t);
        if (n < 0) ok = false;
        else if (n > 0) ok = parse_line(&p, t, n);
        s = *end ? end + 1 : end;
    }
    if (ok && p.choice >= 0 && b->cmds[p.choice].count == 0) ok = fail(&p, "choice has no options");
    if (ok) ok = close_scene(&p);
    if (ok && b->poolUsed >= SCENE_POOL - 1) ok = fail(&p, "scene text too long");
    if (!ok) {
        b->cmdCount = cmd0; b->optionCount = opt0; b->sceneCount = scene0;
        b->charCount = char0; b->flagCount = flag0; b->poolUsed = pool0;
    }
    return ok;
}

bool scene_load_file(SceneBook *b, const char *path, char *err, int errLen)
{
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, (size_t)errLen, "%s: can't open", path); return false; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0 || size > 1 << 20) { fclose(f); snprintf(err, (size_t)errLen, "%s: too big", path); return false; }
    char *text = malloc((size_t)size + 1);
    size_t got = fread(text, 1, (size_t)size, f);
    fclose(f);
    text[got] = 0;
    const char *name = strrchr(path, '/');
    bool ok = scene_parse(b, name ? name + 1 : path, text, err, errLen);
    free(text);
    return ok;
}

static int cmp_str(const void *a, const void *c) { return strcmp(*(char *const *)a, *(char *const *)c); }

int scene_load_dir(SceneBook *b, const char *dir, char *err, int errLen)
{
    DIR *d = opendir(dir);
    if (!d) { snprintf(err, (size_t)errLen, "%s: can't open folder", dir); return -1; }
    char *names[256];
    int count = 0;
    struct dirent *e;
    while ((e = readdir(d)) && count < 256) {
        size_t len = strlen(e->d_name);
        if (len > 6 && strcmp(e->d_name + len - 6, ".scene") == 0) names[count++] = strdup(e->d_name);
    }
    closedir(d);
    qsort(names, (size_t)count, sizeof names[0], cmp_str);
    int loaded = 0;
    for (int i = 0; i < count; i++) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        if (loaded >= 0 && scene_load_file(b, path, err, errLen)) loaded++;
        else loaded = -1;
        free(names[i]);
    }
    return loaded;
}

/* ---- Interpreter ---- */

void scene_run_start(SceneRun *r, const SceneBook *b, int scene, unsigned char *flags)
{
    memset(r, 0, sizeof *r);
    r->book = b;
    r->scene = scene;
    r->pc = scene >= 0 && scene < b->sceneCount ? b->scenes[scene].first : 0;
    r->cmd = -1;
    r->bg = r->music = -1;
    for (int i = 0; i < SCENE_SLOTS; i++) r->slots[i].who = -1;
    r->flags = flags;
}

static int slot_of(const SceneRun *r, int who)
{
    for (int i = 0; i < SCENE_SLOTS; i++)
        if (r->slots[i].who == who) return i;
    return -1;
}

SceneEvent scene_run_next(SceneRun *r)
{
    const SceneBook *b = r->book;
    if (r->scene < 0 || r->scene >= b->sceneCount) return SE_END;
    int end = b->scenes[r->scene].first + b->scenes[r->scene].count;
    while (r->pc >= 0 && r->pc < end) {
        if (++r->steps > 100000) break; /* a goto loop with nothing to show */
        const SceneCmd *c = &b->cmds[r->pc];
        int here = r->pc++;
        switch (c->op) {
        case SC_BG:    r->bg = c->str; break;
        case SC_MUSIC: r->music = c->str; break;
        case SC_SHOW: {
            int old = slot_of(r, c->who);
            if (old >= 0) r->slots[old].who = -1;
            r->slots[c->slot] = (SceneActor){ c->who, c->move, true };
            break;
        }
        case SC_HIDE: {
            int s = slot_of(r, c->who);
            if (s >= 0) r->slots[s] = (SceneActor){ -1, c->move, false };
            break;
        }
        case SC_GOTO:  r->pc = c->target; break;
        case SC_SET:   if (r->flags) r->flags[c->flag] = 1; break;
        case SC_CLEAR: if (r->flags) r->flags[c->flag] = 0; break;
        case SC_IF: {
            bool on = r->flags && r->flags[c->flag];
            if (on != c->negate) r->pc = c->target;
            break;
        }
        case SC_SAY:    r->cmd = here; return SE_SAY;
        case SC_CHOICE: r->cmd = here; return SE_CHOICE;
        case SC_WAIT:   r->cmd = here; return SE_WAIT;
        case SC_END:    r->pc = end; r->cmd = -1; return SE_END;
        }
    }
    r->pc = end;
    r->cmd = -1;
    return SE_END;
}

void scene_run_choose(SceneRun *r, int i)
{
    const SceneBook *b = r->book;
    if (r->cmd < 0 || b->cmds[r->cmd].op != SC_CHOICE) return;
    const SceneCmd *c = &b->cmds[r->cmd];
    if (i < 0 || i >= c->count) return;
    r->pc = b->options[c->first + i].target;
}
