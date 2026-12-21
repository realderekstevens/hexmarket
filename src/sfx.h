/* sfx.h - sound effects synthesised in code at start-up (no audio files).
 * Each good has a sound family, so a coin clinks, cloth thumps softly and a
 * cask sloshes when it lands in an offer. */
#ifndef SFX_H
#define SFX_H

#include <stdbool.h>

typedef enum SfxKind {
    SFX_COIN, SFX_CLOTH, SFX_SACK, SFX_WOOD, SFX_METAL, SFX_GLASS, SFX_LIQUID,
    SFX_FISH, SFX_PAPER, SFX_HOOVES, SFX_SMALL, SFX_FUR,
    SFX_REFUSE,                 /* a dull knock: that won't go there */
    SFX_CHIME,                  /* a bright bell over Epic and finer goods */
    SFX_COUNT
} SfxKind;

void sfx_init(void);            /* after InitWindow; silent if there's no audio device */
void sfx_close(void);
void sfx_set_enabled(bool on);
SfxKind sfx_good_kind(int good);
/* volume 0..1; pitch 1 = as made (a little random wobble is added). */
void sfx_play(SfxKind kind, float volume, float pitch);
void sfx_play_good(int good, float volume, float pitch);

#endif
