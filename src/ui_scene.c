/* ui_scene.c - plays cutscenes (scene.h) over the game: a stage with the
 * half-timbered wall (or assets/scenes/bg/<name>.png), the speakers as 3D
 * traders in three slots, and a text box with the line, typed out, or the
 * choices. Click, Space or Enter goes on; Esc skips the scene.
 *
 * Characters are built from their look word: a profession name ("priest",
 * "soldier", ...) dresses them for it, "old" and "young" pick a merchant
 * and a scribe; their faces come from the id, so the same name always
 * looks the same. "you" is your own trader, as on the map. */
#include "ui_internal.h"
#include "scene.h"
#include "figure3d.h"
#include "npc.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CPS 42.0f   /* letters a second, typed out */

static SceneBook g_book;
static bool g_bookLoaded;
static SceneRun g_run;
static SceneEvent g_event;
static unsigned char g_flags[SCENE_MAX_FLAGS];   /* this session; saved flags are the next step */
static float g_lineTime, g_waitLeft;
static bool g_skipTyping;

typedef struct Actor {
    int who;          /* -1 = nobody; SCENE_MAX_CHARS = you */
    Figure3D fig;
    float x, alpha;   /* eased toward the slot */
    bool leaving;
} Actor;
static Actor g_actors[SCENE_SLOTS];
static Mesh g_wall;
static bool g_wallBuilt;
static Texture2D g_bg;
static int g_bgName = -2;
static const float SLOT_X[SCENE_SLOTS] = { -1.15f, 0.0f, 1.15f };

static bool book_load(void)
{
    if (g_bookLoaded) return g_book.sceneCount > 0;
    g_bookLoaded = true;
    scene_book_clear(&g_book);
    char dir[1024], err[256];
    snprintf(dir, sizeof dir, "%sassets/scenes", GetApplicationDirectory());
    if (!DirectoryExists(dir)) snprintf(dir, sizeof dir, "%s/scenes", ASSETS_DIR);
    if (scene_load_dir(&g_book, dir, err, sizeof err) < 0) TraceLog(LOG_WARNING, "SCENE: %s", err);
    return g_book.sceneCount > 0;
}

static uint32_t hash_str(const char *s)
{
    uint32_t h = 2166136261u;
    while (*s) h = (h ^ (unsigned char)*s++) * 16777619u;
    return h;
}

static Figure3D build_char(const App *app, int who)
{
    const World *w = &app->world;
    int look = w->npcCount > 0 ? w->npcs[0].look : 0;
    Npc n = { .profession = PROF_MERCHANT, .look = (uint8_t)look, .moodDay = -1,
              .book = w->npcCount > 0 ? w->npcs[0].book : 0 };
    if (who == SCENE_MAX_CHARS) {   /* you, as on the map */
        n.seed = w->seed ^ 0x5EEDCAFEu;
        n.city = -1;
        return figure3d_build_npc(&n);
    }
    const SceneChar *c = &g_book.chars[who];
    const char *word = scene_str(&g_book, c->look);
    n.seed = hash_str(scene_str(&g_book, c->id)) ^ w->seed;
    if (TextIsEqual(word, "young")) n.profession = PROF_SCRIBE;
    for (int p = 0; p < PROF_COUNT; p++)
        if (TextLength(word) > 3 && TextFindIndex(TextToLower(profession_name(p)), word) == 0)
            n.profession = p;
    return figure3d_build_npc(&n);
}

/* Bring the actors in line with the run's slots. */
static void sync_actors(App *app)
{
    for (int s = 0; s < SCENE_SLOTS; s++) {
        const SceneActor *sa = &g_run.slots[s];
        Actor *a = &g_actors[s];
        int want = sa->shown && sa->who != -1 ? sa->who : -1;
        if (want >= 0 && want < SCENE_MAX_CHARS && TextIsEqual(scene_str(&g_book, g_book.chars[want].id), "you")) want = SCENE_MAX_CHARS;
        if (want == a->who && !a->leaving) continue;
        if (want < 0) {   /* hide */
            if (a->who >= 0 && !a->leaving) {
                a->leaving = true;
                if (sa->move == MOVE_CUT) a->alpha = 0;
            }
            continue;
        }
        if (a->who >= 0) figure3d_free(&a->fig);
        a->who = want;
        a->fig = build_char(app, want);
        a->leaving = false;
        a->x = SLOT_X[s];
        a->alpha = 1;
        if (sa->move == MOVE_FADE) a->alpha = 0;
        else if (sa->move == MOVE_SLIDE) a->x = SLOT_X[s] + (s == SLOT_LEFT ? -3.0f : 3.0f);
    }
}

static void advance(App *app)
{
    g_event = scene_run_next(&g_run);
    g_lineTime = 0;
    g_skipTyping = false;
    if (g_event == SE_WAIT) g_waitLeft = g_book.cmds[g_run.cmd].seconds;
    sync_actors(app);
    if (g_event == SE_END) app->sceneOpen = false;
}

bool cutscene_play(App *app, const char *name)
{
    if (!book_load()) return false;
    int sc = scene_find(&g_book, name);
    if (sc < 0) { TraceLog(LOG_WARNING, "SCENE: no scene named %s", name); return false; }
    for (int s = 0; s < SCENE_SLOTS; s++) {
        if (g_actors[s].who >= 0 && g_actors[s].fig.triangles) figure3d_free(&g_actors[s].fig);
        g_actors[s] = (Actor){ .who = -1 };
    }
    scene_run_start(&g_run, &g_book, sc, g_flags);
    app->sceneOpen = true;
    advance(app);
    return app->sceneOpen;
}

/* The speaker's index in the slots, or -1. */
static int speaking_slot(void)
{
    if (g_event != SE_SAY) return -1;
    int who = g_book.cmds[g_run.cmd].who;
    if (who < 0) return -1;
    for (int s = 0; s < SCENE_SLOTS; s++)
        if (g_run.slots[s].shown && g_run.slots[s].who == who) return s;
    return -1;
}

static void draw_stage(App *app, float dt)
{
    const World *w = &app->world;
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    /* Background: a painting when there is one, else the wall in the realm's colour. */
    if (g_bgName != g_run.bg) {
        if (g_bg.id) UnloadTexture(g_bg);
        g_bg = g_run.bg >= 0 ? ui_load_texture(TextFormat("scenes/bg/%s.png", scene_str(&g_book, g_run.bg))) : (Texture2D){ 0 };
        g_bgName = g_run.bg;
    }
    if (!g_wallBuilt) {
        int city = app_player_city(app);
        Color realm = city >= 0 ? w->realms[w->cities[city].realm].color : (Color){ 150, 52, 48, 255 };
        g_wall = figure3d_backdrop(realm, (Color){ 222, 210, 180, 255 });
        g_wallBuilt = true;
    }
    /* The globe was drawn this frame; its depth would hide the stage. */
    rlDrawRenderBatchActive();
    rlClearColor(46, 52, 64, 255);
    rlClearScreenBuffers();
    if (g_bg.id) {
        float k = fmaxf(sw / (float)g_bg.width, sh / (float)g_bg.height);
        DrawTexturePro(g_bg, (Rectangle){ 0, 0, g_bg.width, g_bg.height },
                       (Rectangle){ (sw - g_bg.width * k) * 0.5f, (sh - g_bg.height * k) * 0.5f, g_bg.width * k, g_bg.height * k }, (Vector2){ 0 }, 0, WHITE);
    }

    /* From just above the heads down to the top of the text box: waist-up
     * in a wide window, the whole figure in a tall one, and always room for
     * the three slots across. */
    float aspect = sw / (float)sh;
    float boxFrac = Clamp(190.0f * app->uiScale / sh, 0.1f, 0.4f);   /* the text box's share of the height */
    float top = 2.08f, cut = 0.85f;                                    /* metres: frame top, height at the box */
    float span = fmaxf((top - cut) / (1.0f - boxFrac), 3.2f / aspect);
    Camera3D cam = { .up = { 0, 1, 0 }, .fovy = 30, .projection = CAMERA_PERSPECTIVE };
    float dist = span * 0.5f / tanf(cam.fovy * 0.5f * DEG2RAD);
    cam.target = (Vector3){ 0, top - span * 0.5f, 0 };
    cam.position = (Vector3){ 0, cam.target.y + 0.1f, dist };
    double nearWas = rlGetCullDistanceNear(), farWas = rlGetCullDistanceFar();
    rlSetClipPlanes(0.05, 60.0);
    BeginMode3D(cam);
    figure3d_set_sun((Vector3){ 0.35f, 0.65f, 0.9f });
    if (!g_bg.id) {
        figure3d_draw_mesh(g_wall, MatrixIdentity());
        DrawPlane((Vector3){ 0, -0.001f, 0 }, (Vector2){ 24, 24 }, (Color){ 96, 88, 80, 255 });   /* cobbles */
    }
    int speaker = speaking_slot();
    float k = 1.0f - expf(-8.0f * dt);
    for (int s = 0; s < SCENE_SLOTS; s++) {
        Actor *a = &g_actors[s];
        if (a->who < 0) continue;
        bool slide = g_run.slots[s].move == MOVE_SLIDE;
        float wantX = a->leaving && slide ? SLOT_X[s] + (s == SLOT_LEFT ? -3.0f : 3.0f) : SLOT_X[s];
        float wantA = a->leaving && !slide ? 0.0f : 1.0f;
        a->x = Lerp(a->x, wantX, k);
        a->alpha = Clamp(a->alpha + (wantA > a->alpha ? 1 : -1) * dt / 0.35f, 0, 1);
        if (a->leaving && (a->alpha <= 0 || (slide && fabsf(a->x - wantX) < 0.02f))) {
            figure3d_free(&a->fig);
            a->who = -1;
            a->leaving = false;
            continue;
        }
        /* Each turns toward the middle of the stage; the speaker talks. */
        float yaw = s == SLOT_LEFT ? 0.45f : s == SLOT_RIGHT ? -0.45f : 0.0f;
        FigurePose pose = { .time = (float)GetTime() + s * 1.7f, .face = figure3d_face(s == speaker ? EXPR_PLEASED : EXPR_NEUTRAL) };
        if (s == speaker) {
            bool typing = g_lineTime * CPS < TextLength(scene_str(&g_book, g_book.cmds[g_run.cmd].str)) && !g_skipTyping;
            if (typing && fmodf(g_lineTime, 0.22f) < 0.11f) pose.face.mouth = MOUTH_OPEN;
            pose.nod = sinf(g_lineTime * 2.0f) * 0.03f;
        }
        figure3d_set_alpha(a->alpha);
        figure3d_draw(&a->fig, MatrixMultiply(MatrixRotateY(yaw), MatrixTranslate(a->x, 0, 0)), pose);
    }
    figure3d_set_alpha(1);
    figure3d_set_sun((Vector3){ 0.45f, 0.8f, 0.55f });
    EndMode3D();
    rlSetClipPlanes(nearWas, farWas);
}

void cutscene_layout(App *app)
{
    float dt = fminf(GetFrameTime(), 0.1f);
    g_lineTime += dt;
    draw_stage(app, dt);

    if (app->sceneSkip > 0 && g_event != SE_END) {   /* screenshots: one line a frame */
        app->sceneSkip--;
        if (g_event == SE_CHOICE) scene_run_choose(&g_run, 0);
        advance(app);
        return;
    }
    if (getenv("HEXMARKET_SCREENSHOT")) g_skipTyping = true;
    bool go = IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER) || IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    if (IsKeyPressed(KEY_ESCAPE)) {   /* skip: take first options until the end */
        for (int guard = 0; app->sceneOpen && guard < 512; guard++) {
            if (g_event == SE_CHOICE) scene_run_choose(&g_run, 0);
            advance(app);
        }
        return;
    }
    if (g_event == SE_WAIT) {
        g_waitLeft -= dt;
        if (g_waitLeft <= 0 || go) advance(app);
        return;
    }

    const SceneCmd *c = &g_book.cmds[g_run.cmd];
    int chosen = -1;
    Clay_BeginLayout();
    CLAY({ .id = CLAY_ID("SceneRoot"),
           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = CLAY_PADDING_ALL(24),
                       .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_BOTTOM } } }) {
        CLAY({ .id = CLAY_ID("SceneBox"),
               .layout = { .sizing = { CLAY_SIZING_GROW(0, 1100), CLAY_SIZING_FIT(150) }, .padding = { 28, 28, 20, 22 }, .childGap = 10,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM },
               .backgroundColor = cca(NORD0, 238), .cornerRadius = CLAY_CORNER_RADIUS(12),
               .border = { .color = cca(NORD3, 255), .width = CLAY_BORDER_OUTSIDE(1) } }) {
            if (g_event == SE_SAY) {
                const char *name = scene_speaker(&g_book, c->who);
                if (c->who >= 0 && TextIsEqual(scene_str(&g_book, g_book.chars[c->who].id), "you")) name = "You";
                const char *text = scene_str(&g_book, c->str);
                int len = TextLength(text), shown = g_skipTyping ? len : (int)fminf(len, g_lineTime * CPS);
                while (shown < len && (text[shown] & 0xC0) == 0x80) shown++;   /* never cut a UTF-8 letter */
                if (name[0]) CLAY_TEXT(ui_str(name), ui_text(FONT_BOLD, 20, NORD13));
                CLAY_TEXT(ui_fmt("%.*s", shown, text), ui_text_wrap(name[0] ? FONT_REGULAR : FONT_MEDIUM, 22, name[0] ? NORD6 : NORD4));
                CLAY({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) }, .childAlignment = { .x = CLAY_ALIGN_X_RIGHT } } }) {
                    CLAY_TEXT(ui_str(shown < len ? " " : "Click to continue  ·  Esc skips"), ui_text(FONT_REGULAR, 14, dim(NORD4, 150)));
                }
                if (go) {
                    if (shown < len) g_skipTyping = true;
                    else go = true, chosen = -2;
                }
            } else if (g_event == SE_CHOICE) {
                for (int i = 0; i < c->count; i++) {
                    Clay_ElementId id = Clay_GetElementIdWithIndex(CLAY_STRING("SceneChoice"), (uint32_t)i);
                    bool hover = ui_hovered(id);
                    CLAY({ .id = id,
                           .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(44) }, .padding = { 18, 18, 10, 10 },
                                       .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
                           .backgroundColor = cc(hover ? NORD2 : NORD1), .cornerRadius = CLAY_CORNER_RADIUS(8),
                           .border = { .color = cca(NORD8, hover ? 255 : 0), .width = CLAY_BORDER_OUTSIDE(hover ? 1 : 0) } }) {
                        CLAY_TEXT(ui_fmt("%d.  %s", i + 1, scene_str(&g_book, g_book.options[c->first + i].text)),
                                  ui_text_wrap(FONT_MEDIUM, 20, hover ? NORD6 : NORD4));
                    }
                    if (ui_clicked(id) || IsKeyPressed(KEY_ONE + i)) chosen = i;
                }
            }
        }
    }
    Clay_RenderCommandArray cmds = Clay_EndLayout();
    ui_render_commands(cmds, app->uiScale);

    if (g_event == SE_SAY && chosen == -2) advance(app);
    else if (g_event == SE_CHOICE && chosen >= 0) { scene_run_choose(&g_run, chosen); advance(app); }
}
