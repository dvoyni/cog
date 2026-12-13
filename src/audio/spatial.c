// Spatial voices' gain and pan, plain C on every platform, so a sound plays alike natively and on the web: inverse
// clamped falloff, and the pan from the voice's direction in the listener's frame (architecture.md, Audio; audio.h).

#include "audio/audio.h"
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
