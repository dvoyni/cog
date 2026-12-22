// Spatial voices' gain and pan, and each side's gain at a pan, plain C on every platform, so a sound plays alike
// natively and on the web: inverse clamped falloff, the pan from the voice's direction in the listener's frame, and
// equal power or balance (architecture.md, Audio; base.h).

#include "audio/builtin/base/base.h"
#include "cog.h"

#include <math.h>

float cog_audio_falloff(float distance, float min_distance, float max_distance) {
    return min_distance / fminf(fmaxf(distance, min_distance), max_distance);
}

void cog_audio_spatialize(const cog_audio_listener *listener, cog_vec3 position, float min_distance,
                          float max_distance, float *gain, float *pan) {
    // The voice in the listener's frame: its offset turned back by the listener's orientation, whose length need not
    // be 1, since only the direction counts. Doubles, so a far voice's squared distance does not overflow.
    cog_quat q = listener->orientation;
    cog_vec3 local = cog_quat_rotate((cog_quat){-q.x, -q.y, -q.z, q.w}, cog_vec3_sub(position, listener->position));
    double x = local.x, y = local.y, z = local.z, distance = sqrt(x * x + y * y + z * z);
    *gain = cog_audio_falloff((float)distance, min_distance, max_distance);
    // Centred at the listener, and for a voice so far that turning it overflowed.
    *pan = distance > 0 && isfinite(distance) ? (float)(x / distance) : 0;
}

void cog_audio_pan_gains(uint32_t channels, float pan, float gains[2]) {
    constexpr float quarter_pi = 3.14159265358979323846f / 4;
    if (channels == 1) {
        gains[0] = sinf((1 - pan) * quarter_pi);
        gains[1] = sinf((1 + pan) * quarter_pi);
    } else {
        gains[0] = pan > 0 ? 1 - pan : 1;
        gains[1] = pan < 0 ? 1 + pan : 1;
    }
}
