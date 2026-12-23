// The hold: whether the paused loop holds the sound, and the fade at either end of it, for the mixes builtin renders
// itself, natively and offline on the web; the web's live one fades in cog.js (architecture.md, Audio; audio.h).

#include "audio/builtin/audio.h"
#include "cog.h"
#include "platform/api.h"

#include <string.h>

// The rendering thread's.
static struct {
    bool paused; // the loop, as last seen
    double time; // the loop's time then, while paused
    bool held;
    cog_audio_fade fade;
} hold = {.fade = {.volume = 1, .gain = 1}};

bool cog_audio_update_hold(void) {
    if (!platform_api->is_loop_paused()) return hold.paused = false;
    // Read before the time, which has moved by then for the last update of a step.
    bool is_stepping = platform_api->loop_get_steps_left() > 0;
    double time = platform_api->loop_time();
    bool has_stepped = hold.paused && time != hold.time;
    hold.paused = true;
    hold.time = time;
    return !is_stepping && !has_stepped;
}

uint32_t cog_audio_begin_hold_fade(bool held, uint32_t frames, uint32_t rate) {
    if (held != hold.held) cog_audio_fade_to(&hold.fade, held ? 0 : 1, cog_audio_hold_fade_seconds, rate);
    hold.held = held;
    if (!held) return frames;
    uint64_t left = hold.fade.frames - hold.fade.done;
    return left < frames ? (uint32_t)left : frames;
}

void cog_audio_apply_hold_fade(float *samples, uint32_t played, uint32_t frames) {
    for (uint32_t i = 0; i < played && !cog_audio_fade_over(&hold.fade); i++) {
        float gain = cog_audio_fade_next(&hold.fade);
        samples[i * 2] *= gain;
        samples[i * 2 + 1] *= gain;
    }
    memset(samples + (size_t)played * 2, 0, (size_t)(frames - played) * 2 * sizeof *samples);
}
