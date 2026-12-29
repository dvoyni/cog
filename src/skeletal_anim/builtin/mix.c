// Mixes (architecture.md, Skeletal animation, What plays): motions that go through their cycles together, in a length
// between theirs by their weights. All of it follows from the cog_motion_state and the time given, and only what is
// given is changed.

#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"

#include <math.h>

skeletal_anim_mix skeletal_anim_get_mix(const cog_motion_state *state, uint32_t number) {
    skeletal_anim_mix mix = {.number = number, .length = -1};
    if (!number) return mix;
    // Of the motions that are there and have a length.
    double weight = 0, weighed_length = 0, total_length = 0;
    uint32_t count = 0;
    for (uint32_t i = 0; i < COG_MOTION_MAX_PLAYING; i++) {
        const cog_motion_playing *playing = &state->motions[i];
        if (!playing->motion.id || playing->mix != number) continue;
        const double share = fmax(playing->weight, 0);
        mix.weight += share;
        const skeletal_anim_motion *motion = skeletal_anim_read_motion(playing->motion);
        const double length = motion ? skeletal_anim_get_motion_length(motion) : 0;
        if (!(length > 0)) continue;
        weight += share;
        weighed_length += share * length;
        total_length += length;
        count++;
    }
    if (count) mix.length = weight > 0 ? weighed_length / weight : total_length / count;
    return mix;
}

double skeletal_anim_get_time_in_step(const cog_motion_state *state, const cog_motion_playing *playing,
                                      const skeletal_anim_mix *mix, const skeletal_anim_motion *motion, double time) {
    if (!(mix->length > 0)) return 0;
    return skeletal_anim_get_time_into(state, playing, mix->length, time) / mix->length *
           skeletal_anim_get_motion_length(motion);
}

void skeletal_anim_keep_step(cog_motion_state *state, const skeletal_anim_mix *before, double time) {
    const double length = skeletal_anim_get_mix(state, before->number).length;
    // Left as it is where it can be, so that nothing is lost by rounding at each update.
    if (!(before->length > 0) || !(length > 0) || length == before->length) return;
    for (uint32_t i = 0; i < COG_MOTION_MAX_PLAYING; i++) {
        cog_motion_playing *playing = &state->motions[i];
        if (!playing->motion.id || playing->mix != before->number) continue;
        const double into = skeletal_anim_get_time_into(state, playing, before->length, time);
        playing->start = (float)((time - state->spawned) * playing->speed - into / before->length * length);
    }
}
