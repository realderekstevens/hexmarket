/* sfx.c - small procedural sounds: decaying partials for coins, metal and
 * glass, filtered noise for cloth, sacks and paper, low knocks for wood. */
#include "sfx.h"
#include "goods.h"
#include "raylib.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define RATE 44100
#define VOICES 4                /* aliases per sound, so quick drops overlap */

static Sound g_snd[SFX_COUNT][VOICES];
static int g_next[SFX_COUNT];
static bool g_ready, g_enabled = true;
static unsigned g_seed = 12345;

static float frand(void)       /* -1..1 */
{
    g_seed = g_seed * 1664525u + 1013904223u;
    return (float)((g_seed >> 8) & 0xFFFF) / 32768.0f - 1.0f;
}

/* A few decaying sine partials starting at t0 (s). */
static void partials(float *buf, int n, float t0, const float *freq, const float *amp, const float *tau, int count)
{
    for (int i = (int)(t0 * RATE); i < n; i++) {
        float t = i / (float)RATE - t0, v = 0;
        for (int k = 0; k < count; k++) v += amp[k] * expf(-t / tau[k]) * sinf(2 * PI * freq[k] * t);
        buf[i] += v * fminf(1.0f, t * 2000.0f);   /* 0.5 ms attack: no click */
    }
}

/* Noise through a one-pole low-pass (a small = darker), with an attack/decay envelope. */
static void noise(float *buf, int n, float t0, float amp, float lp, float attack, float tau)
{
    float y = 0;
    for (int i = (int)(t0 * RATE); i < n; i++) {
        float t = i / (float)RATE - t0;
        y += lp * (frand() - y);
        float env = (t < attack ? t / attack : expf(-(t - attack) / tau));
        buf[i] += amp * env * y;
    }
}

/* A falling thump, for weight landing. */
static void thump(float *buf, int n, float t0, float f0, float f1, float amp, float tau)
{
    float ph = 0;
    for (int i = (int)(t0 * RATE); i < n; i++) {
        float t = i / (float)RATE - t0;
        float f = f1 + (f0 - f1) * expf(-t / 0.03f);
        ph += 2 * PI * f / RATE;
        buf[i] += amp * expf(-t / tau) * sinf(ph) * fminf(1.0f, t * 1500.0f);
    }
}

static Sound make(SfxKind k)
{
    float len = 0.6f;
    int n = (int)(len * RATE);
    float *buf = calloc((size_t)n, sizeof(float));
    switch (k) {
    case SFX_COIN: {   /* two clinks, the second a touch lower */
        const float f[] = { 2380, 3410, 4870, 6230 }, a[] = { 0.5f, 0.35f, 0.25f, 0.15f }, tau[] = { 0.16f, 0.11f, 0.07f, 0.05f };
        const float f2[] = { 2190, 3180, 4520 }, a2[] = { 0.3f, 0.22f, 0.15f }, tau2[] = { 0.13f, 0.09f, 0.06f };
        partials(buf, n, 0, f, a, tau, 4);
        partials(buf, n, 0.055f, f2, a2, tau2, 3);
        noise(buf, n, 0, 0.12f, 0.9f, 0.001f, 0.01f);
    } break;
    case SFX_METAL: {
        const float f[] = { 520, 1210, 1980, 2870 }, a[] = { 0.45f, 0.3f, 0.2f, 0.1f }, tau[] = { 0.35f, 0.22f, 0.14f, 0.08f };
        partials(buf, n, 0, f, a, tau, 4);
        thump(buf, n, 0, 160, 90, 0.4f, 0.08f);
        noise(buf, n, 0, 0.2f, 0.7f, 0.001f, 0.015f);
    } break;
    case SFX_GLASS: {
        const float f[] = { 1760, 2630, 3950, 5300 }, a[] = { 0.35f, 0.3f, 0.2f, 0.1f }, tau[] = { 0.3f, 0.22f, 0.15f, 0.1f };
        partials(buf, n, 0, f, a, tau, 4);
        noise(buf, n, 0, 0.1f, 0.95f, 0.001f, 0.006f);
    } break;
    case SFX_WOOD:
        thump(buf, n, 0, 260, 170, 0.7f, 0.07f);
        thump(buf, n, 0, 520, 380, 0.2f, 0.04f);
        noise(buf, n, 0, 0.35f, 0.4f, 0.001f, 0.02f);
        break;
    case SFX_CLOTH:    /* a soft whump */
        noise(buf, n, 0, 1.4f, 0.04f, 0.012f, 0.09f);
        thump(buf, n, 0, 120, 70, 0.25f, 0.06f);
        break;
    case SFX_FUR:
        noise(buf, n, 0, 1.1f, 0.06f, 0.02f, 0.12f);
        noise(buf, n, 0.01f, 0.12f, 0.5f, 0.02f, 0.06f);
        break;
    case SFX_SACK:     /* a thud with grains settling after it */
        thump(buf, n, 0, 140, 75, 0.7f, 0.09f);
        noise(buf, n, 0, 0.8f, 0.08f, 0.004f, 0.05f);
        for (int g = 0; g < 14; g++) noise(buf, n, 0.03f + 0.012f * g + 0.006f * frand(), 0.05f, 0.6f, 0.001f, 0.004f);
        break;
    case SFX_LIQUID: { /* a cask: knock, then a slosh that bubbles down */
        thump(buf, n, 0, 200, 120, 0.5f, 0.08f);
        float ph = 0;
        for (int i = (int)(0.02f * RATE); i < n; i++) {
            float t = i / (float)RATE - 0.02f;
            float f = 420 - 220 * (1 - expf(-t / 0.06f)) + 40 * sinf(2 * PI * 18 * t);
            ph += 2 * PI * f / RATE;
            buf[i] += 0.3f * expf(-t / 0.09f) * sinf(ph);
        }
        noise(buf, n, 0.02f, 0.5f, 0.12f, 0.02f, 0.12f);
    } break;
    case SFX_FISH:     /* a wet slap */
        noise(buf, n, 0, 1.0f, 0.35f, 0.002f, 0.03f);
        thump(buf, n, 0, 110, 70, 0.5f, 0.06f);
        break;
    case SFX_PAPER:    /* a flutter of leaves */
        for (int g = 0; g < 4; g++) noise(buf, n, 0.018f * g, 0.35f, 0.55f, 0.004f, 0.015f);
        thump(buf, n, 0.06f, 180, 120, 0.25f, 0.04f);
        break;
    case SFX_HOOVES:   /* two clops */
        thump(buf, n, 0, 420, 260, 0.6f, 0.04f);
        noise(buf, n, 0, 0.3f, 0.5f, 0.001f, 0.01f);
        thump(buf, n, 0.13f, 380, 240, 0.5f, 0.04f);
        noise(buf, n, 0.13f, 0.25f, 0.5f, 0.001f, 0.01f);
        break;
    case SFX_SMALL: {  /* a light tick and rattle: spices, amber, pearls */
        const float f[] = { 3100, 4700 }, a[] = { 0.3f, 0.15f }, tau[] = { 0.04f, 0.025f };
        partials(buf, n, 0, f, a, tau, 2);
        for (int g = 0; g < 6; g++) noise(buf, n, 0.02f + 0.015f * g, 0.08f, 0.8f, 0.001f, 0.004f);
    } break;
    case SFX_CHIME: {  /* a rising three-note bell */
        const float base[] = { 1046.5f, 1318.5f, 1568.0f };
        for (int k = 0; k < 3; k++) {
            const float f[] = { base[k], base[k] * 2.01f, base[k] * 3.03f }, a[] = { 0.4f, 0.15f, 0.06f }, tau[] = { 0.35f, 0.2f, 0.1f };
            partials(buf, n, 0.07f * k, f, a, tau, 3);
        }
    } break;
    case SFX_REFUSE:
        thump(buf, n, 0, 150, 85, 0.6f, 0.07f);
        thump(buf, n, 0.09f, 120, 70, 0.45f, 0.07f);
        break;
    default: break;
    }
    /* Normalise to a common peak, so families sit at the same loudness. */
    float peak = 1e-6f;
    for (int i = 0; i < n; i++) peak = fmaxf(peak, fabsf(buf[i]));
    short *pcm = malloc((size_t)n * sizeof(short));
    for (int i = 0; i < n; i++) {
        float fade = i > n - 2000 ? (n - i) / 2000.0f : 1.0f;
        pcm[i] = (short)(buf[i] / peak * 0.8f * fade * 32767);
    }
    free(buf);
    Wave w = { .frameCount = (unsigned)n, .sampleRate = RATE, .sampleSize = 16, .channels = 1, .data = pcm };
    Sound s = LoadSoundFromWave(w);
    free(pcm);
    return s;
}

void sfx_init(void)
{
    InitAudioDevice();
    if (!IsAudioDeviceReady()) return;
    for (int k = 0; k < SFX_COUNT; k++) {
        g_snd[k][0] = make((SfxKind)k);
        for (int v = 1; v < VOICES; v++) g_snd[k][v] = LoadSoundAlias(g_snd[k][0]);
    }
    g_ready = true;
}

void sfx_close(void)
{
    if (!g_ready) return;
    for (int k = 0; k < SFX_COUNT; k++) {
        for (int v = 1; v < VOICES; v++) UnloadSoundAlias(g_snd[k][v]);
        UnloadSound(g_snd[k][0]);
    }
    CloseAudioDevice();
    g_ready = false;
}

void sfx_set_enabled(bool on) { g_enabled = on; }

SfxKind sfx_good_kind(int g)
{
    if (g < 0 || g >= GOOD_COUNT) return SFX_SMALL;
    switch (g) {
    case GOOD_GRAIN: case GOOD_SALT: case GOOD_SUGAR: case GOOD_TEA: case GOOD_ALUM: case GOOD_RAW_WOOL: case GOOD_FLAX:
        return SFX_SACK;
    case GOOD_WINE: case GOOD_ALE: case GOOD_BEER: case GOOD_OLIVE_OIL: case GOOD_PITCH:
        return SFX_LIQUID;
    case GOOD_SALT_FISH: case GOOD_STOCKFISH:
        return SFX_FISH;
    case GOOD_PACKHORSE: case GOOD_CAMEL:
        return SFX_HOOVES;
    case GOOD_GLASS: case GOOD_PORCELAIN: case GOOD_PEARLS:
        return SFX_GLASS;
    case GOOD_PAPER: case GOOD_BOOKS:
        return SFX_PAPER;
    case GOOD_FURS:
        return SFX_FUR;
    case GOOD_TIMBER: case GOOD_CANDLES: case GOOD_WAX: case GOOD_BREAD:
        return SFX_WOOD;
    default: break;
    }
    if (good_is_coin(g)) return SFX_COIN;
    if (good_has_tag(g, TAG_FUEL)) return SFX_LIQUID;
    if (good_has_tag(g, TAG_CAR_PART) || good_has_tag(g, TAG_VEHICLE)) return SFX_METAL;
    if (g == GOOD_PAPERBACKS || g == GOOD_MANUALS) return SFX_PAPER;
    if (good_has_tag(g, TAG_CLOTH)) return SFX_CLOTH;
    if (good_has_tag(g, TAG_METAL) || good_has_tag(g, TAG_TOOL) || good_has_tag(g, TAG_WEAPON) || good_has_tag(g, TAG_ARMOR)) return SFX_METAL;
    if (good_has_tag(g, TAG_GEM) || good_has_tag(g, TAG_CERAMIC)) return SFX_GLASS;
    if (good_has_tag(g, TAG_DRINK)) return SFX_LIQUID;
    if (good_has_tag(g, TAG_TIMBER)) return SFX_WOOD;
    return SFX_SMALL;
}

void sfx_play(SfxKind k, float volume, float pitch)
{
    if (!g_ready || !g_enabled || k < 0 || k >= SFX_COUNT) return;
    Sound s = g_snd[k][g_next[k]];
    g_next[k] = (g_next[k] + 1) % VOICES;
    SetSoundVolume(s, volume);
    SetSoundPitch(s, pitch * (1.0f + 0.05f * frand()));
    PlaySound(s);
}

void sfx_play_good(int good, float volume, float pitch) { sfx_play(sfx_good_kind(good), volume, pitch); }
