/* test_scene.c - cutscene script parser and interpreter. */
#include "scene.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static SceneBook book;

static const char *GOOD =
    "char elder \"Elder Hinrik\" old  # a comment\n"
    "@scene test\n"
    "bg harbour\n"
    "music none\n"
    "show elder left\n"
    "say - \"Narration with \\\"quotes\\\".\"\n"
    "if seen -> second\n"
    "say elder \"First time.\"\n"
    "set seen\n"
    "choice\n"
    "  \"Stay\" -> stay\n"
    "  \"Go\"   -> go\n"
    "label stay\n"
    "show elder right cut\n"
    "wait 0.5\n"
    "goto done\n"
    "label second\n"
    "say elder \"Back again?\"\n"
    "label go\n"
    "hide elder\n"
    "label done\n"
    "@scene other\n"
    "say you \"Just me.\"\n";

static void expect_error(const char *text, const char *needle)
{
    char err[256];
    int before = book.sceneCount;
    bool ok = scene_parse(&book, "bad.scene", text, err, sizeof err);
    CHECK(!ok, "expected error '%s' for: %s", needle, text);
    CHECK(strstr(err, needle) != NULL, "error '%s' lacks '%s'", err, needle);
    CHECK(book.sceneCount == before, "failed parse left a scene behind");
}

int main(void)
{
    char err[256];
    scene_book_clear(&book);
    bool ok = scene_parse(&book, "good.scene", GOOD, err, sizeof err);
    CHECK(ok, "parse failed: %s", err);
    CHECK(book.sceneCount == 2, "scenes %d", book.sceneCount);
    CHECK(scene_find(&book, "test") == 0 && scene_find(&book, "other") == 1, "scene names");

    /* First run: flag clear, take "Stay". */
    unsigned char flags[SCENE_MAX_FLAGS] = { 0 };
    SceneRun r;
    scene_run_start(&r, &book, 0, flags);
    CHECK(scene_run_next(&r) == SE_SAY, "narration");
    CHECK(r.book->cmds[r.cmd].who == -1, "narrator");
    CHECK(strcmp(scene_str(&book, book.cmds[r.cmd].str), "Narration with \"quotes\".") == 0, "escapes: %s", scene_str(&book, book.cmds[r.cmd].str));
    CHECK(r.bg >= 0 && strcmp(scene_str(&book, r.bg), "harbour") == 0, "bg");
    CHECK(r.music == -1, "music none");
    CHECK(r.slots[SLOT_LEFT].who == 0, "elder left");
    CHECK(scene_run_next(&r) == SE_SAY && strcmp(scene_speaker(&book, book.cmds[r.cmd].who), "Elder Hinrik") == 0, "first time line");
    CHECK(scene_run_next(&r) == SE_CHOICE && book.cmds[r.cmd].count == 2, "choice");
    CHECK(flags[scene_flag(&book, "seen")] == 1, "flag set");
    scene_run_choose(&r, 0);
    CHECK(scene_run_next(&r) == SE_WAIT && book.cmds[r.cmd].seconds == 0.5f, "wait");
    CHECK(r.slots[SLOT_LEFT].who == -1 && r.slots[SLOT_RIGHT].who == 0, "elder moved right");
    CHECK(scene_run_next(&r) == SE_END, "end after goto");
    CHECK(r.slots[SLOT_RIGHT].who == 0, "goto skipped the hide");

    /* Second run: flag set, jumps to "Back again?", then hide. */
    scene_run_start(&r, &book, 0, flags);
    scene_run_next(&r);
    CHECK(scene_run_next(&r) == SE_SAY && strcmp(scene_str(&book, book.cmds[r.cmd].str), "Back again?") == 0, "if jumped");
    CHECK(scene_run_next(&r) == SE_END && r.slots[SLOT_LEFT].who == -1, "hidden at end");

    /* "you" is built in; the other scene ends by itself. */
    scene_run_start(&r, &book, 1, flags);
    CHECK(scene_run_next(&r) == SE_SAY && strcmp(scene_speaker(&book, book.cmds[r.cmd].who), "You") == 0, "you speaks");
    CHECK(scene_run_next(&r) == SE_END, "implicit end");

    expect_error("say - \"x\"\n", "before any @scene");
    expect_error("@scene a\nsay nobody \"x\"\n", "unknown speaker");
    expect_error("@scene b\ngoto nowhere\n", "no label 'nowhere'");
    expect_error("@scene c\nchoice\nsay - \"x\"\n", "choice has no options");
    expect_error("@scene d\nsay - \"open\n", "unclosed quote");
    expect_error("@scene e\nshow elder middle\n", "slot must be");
    expect_error("@scene f\nfrobnicate\n", "unknown command");
    expect_error("@scene test\n", "already exists");
    expect_error("@scene g\n\n\nwait forever\n", "bad.scene:4:");
    expect_error("@scene h\nlabel x\nlabel x\n", "already used");

    /* The shipped scenes load and every one runs to its end on each path. */
    scene_book_clear(&book);
    int files = scene_load_dir(&book, ASSETS_DIR "/scenes", err, sizeof err);
    CHECK(files > 0, "scene folder: %s", err);
    for (int s = 0; s < book.sceneCount; s++) {
        for (int pick = 0; pick < SCENE_MAX_CHOICES; pick++) {
            unsigned char f[SCENE_MAX_FLAGS] = { 0 };
            scene_run_start(&r, &book, s, f);
            int lines = 0;
            SceneEvent e;
            while ((e = scene_run_next(&r)) != SE_END && lines < 10000) {
                lines++;
                if (e == SE_CHOICE) scene_run_choose(&r, pick % book.cmds[r.cmd].count);
            }
            CHECK(e == SE_END && lines > 0, "scene %s pick %d: %d lines", scene_str(&book, book.scenes[s].name), pick, lines);
        }
    }
    printf("%d scene file(s), %d scene(s), %d commands, %d bytes of text\n", files, book.sceneCount, book.cmdCount, book.poolUsed);

    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("scene: all checks passed\n");
    return 0;
}
