// Headless audio's private header: its mix, which moves base's voices on by the loop's time and renders nothing
// (architecture.md, Headless audio; ../builtin/base/base.h).

#ifndef COG_AUDIO_HEADLESS_H
#define COG_AUDIO_HEADLESS_H

#include "audio/builtin/base/base.h"

// Starts the mix, from the loop's start: from then on, once a frame, the queued calls are applied and every voice moves
// on by the loop's time that passed, unless less than a mix frame has. With a device or, as a test with no_audio asks,
// without one, it opens none. The main thread's, as is the stop.
void cog_audio_headless_start(bool device);

// Stops the mix as the loop stops, ending its voices.
void cog_audio_headless_stop(void);

// The mix's hooks, which api.c puts in base's (base.h, Hooks).
void cog_audio_headless_add_voice(cog_audio_voice *voice);
void cog_audio_headless_make_bus(cog_audio_bus *bus);
void cog_audio_headless_unmake_bus(cog_audio_bus *bus);
void cog_audio_headless_end_voices_on(const cog_audio_bus *bus);

#endif // COG_AUDIO_HEADLESS_H
