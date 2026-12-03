/* looks.c - portrait part choices and trader mood. */
#include "looks.h"
#include "world.h"

/* splitmix-style hash of the seed and a salt, so each part is independent. */
static uint32_t roll(uint32_t seed, uint32_t salt)
{
    uint32_t x = seed ^ (salt * 0x9E3779B9u);
    x ^= x >> 16; x *= 0x7FEB352Du;
    x ^= x >> 15; x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

/* Skin tones 0 (lightest) .. 5 (darkest): weights per realm. */
static const uint8_t SKIN_WEIGHTS[R_COUNT][LOOK_SKINS] = {
    [R_ENGLAND]   = { 6, 4, 1, 0, 0, 0 },
    [R_FRANCE]    = { 5, 5, 1, 0, 0, 0 },
    [R_HRE]       = { 6, 4, 1, 0, 0, 0 },
    [R_ITALY]     = { 2, 5, 3, 1, 0, 0 },
    [R_BYZANTIUM] = { 1, 4, 4, 1, 0, 0 },
    [R_MAMLUK]    = { 0, 1, 3, 4, 2, 1 },
    [R_ILKHANATE] = { 0, 2, 4, 3, 1, 0 },
    [R_HORDE]     = { 1, 3, 4, 2, 0, 0 },
    [R_CHAGATAI]  = { 0, 2, 4, 3, 1, 0 },
    [R_YUAN]      = { 0, 3, 5, 2, 0, 0 },
};

/* Two common kinds of headwear per realm (the seed picks one). */
static const uint8_t REALM_HEADWEAR[R_COUNT][2] = {
    [R_ENGLAND]   = { HW_COIF, HW_HOOD },
    [R_FRANCE]    = { HW_HOOD, HW_COIF },
    [R_HRE]       = { HW_CAP, HW_HOOD },
    [R_ITALY]     = { HW_CAP, HW_NONE },
    [R_BYZANTIUM] = { HW_CAP, HW_NONE },
    [R_MAMLUK]    = { HW_TURBAN, HW_TURBAN },
    [R_ILKHANATE] = { HW_TURBAN, HW_FUR_HAT },
    [R_HORDE]     = { HW_FUR_HAT, HW_FUR_HAT },
    [R_CHAGATAI]  = { HW_FUR_HAT, HW_TURBAN },
    [R_YUAN]      = { HW_CAP, HW_NONE },
};

PortraitParts portrait_parts(const Npc *n)
{
    uint32_t s = n->seed;
    PortraitParts p = { 0 };
    int realm = n->look < R_COUNT ? n->look : 0;   /* the portrait style */
    p.head = (uint8_t)(roll(s, 1) % LOOK_HEADS);
    int total = 0;
    for (int i = 0; i < LOOK_SKINS; i++) total += SKIN_WEIGHTS[realm][i];
    int pick = (int)(roll(s, 2) % (uint32_t)total);
    for (int i = 0; i < LOOK_SKINS; i++) { if (pick < SKIN_WEIGHTS[realm][i]) { p.skin = (uint8_t)i; break; } pick -= SKIN_WEIGHTS[realm][i]; }
    p.hair = (uint8_t)(roll(s, 3) % LOOK_HAIRS);
    p.hairColor = (uint8_t)(roll(s, 4) % 6);
    /* Beards wait for the decision on whether traders have a visible gender
     * (portraits will make players read one in); until then, none. */
    p.beard = 0;
    p.headwear = REALM_HEADWEAR[realm][roll(s, 5) % 2];
    if (n->profession == PROF_PRIEST) p.headwear = HW_HOOD;
    if (n->profession == PROF_SOLDIER) p.headwear = HW_HELM;
    p.clothing = (uint8_t)n->profession;
    p.backdrop = (uint8_t)realm;
    return p;
}

void npc_mood_add(Npc *n, int delta)
{
    int m = n->mood + delta;
    n->mood = (int8_t)(m > 100 ? 100 : (m < -100 ? -100 : m));
}

void npc_mood_settle(Npc *n, int day)
{
    if (n->moodDay < 0 || day <= n->moodDay) { if (n->moodDay < 0) n->moodDay = day; return; }
    int days = day - n->moodDay;
    int m = n->mood;
    for (int i = 0; i < days && m != 0; i++) m /= 2;
    n->mood = (int8_t)m;
    n->moodDay = day;
}

Expression expression_for_mood(int mood)
{
    if (mood >= 60) return EXPR_SMILING;
    if (mood >= 25) return EXPR_PLEASED;
    if (mood <= -60) return EXPR_ANGRY;
    if (mood <= -25) return EXPR_STERN;
    return EXPR_NEUTRAL;
}
