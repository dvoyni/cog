// Fades (architecture.md, Skeletal animation, What plays): what each motion of a character's weighs at a moment, how it
// leaves, and how one more finds a place among the 8. All of it follows from the cog_motion_state and the time given,
// and only what is given is changed.

#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"

#include <float.h>
#include <math.h>

// The seconds of the scene's clock until playing, as it goes at time, comes to its motion's end, or to its start where
// it goes back. One that is held has as many as it would at a speed of 1.
static double get_remaining(const cog_motion_state *state, const cog_motion_playing *playing,
                            const skeletal_anim_motion *motion, double time) {
    const double length = skeletal_anim_get_motion_length(motion);
    const double into = skeletal_anim_get_time_into(state, playing, length, time);
    const double left = playing->speed < 0 ? into : length - into;
    return playing->speed == 0 ? left : left / fabs(playing->speed);
}

// How much of playing's fade is over at time, 0 to 1.
static float get_faded(const cog_motion_state *state, const cog_motion_playing *playing, double time) {
    if (!(playing->fade_length > 0)) return 1;
    return cog_clamp((float)((time - state->spawned - playing->fade_start) / playing->fade_length), 0, 1);
}

float skeletal_anim_get_weight(const cog_motion_state *state, const cog_motion_playing *playing,
                               const skeletal_anim_motion *motion, double time) {
    const float faded = get_faded(state, playing, time);
    if (playing->leaving != 0) return fmaxf(playing->leaving * (1 - faded), 0);
    if (skeletal_anim_get_end(playing) != COG_MOTION_GIVE_BACK || !motion) return faded;
    const double remaining = get_remaining(state, playing, motion, time);
    if (!(playing->fade_length > 0)) return remaining > 0 ? 1 : 0;
    return fminf(faded, (float)(remaining / playing->fade_length));
}

double skeletal_anim_get_next_fade(const cog_motion_state *state, const cog_motion_playing *playing,
                                   const skeletal_anim_motion *motion, double time) {
    if (get_faded(state, playing, time) < 1) return time;
    if (playing->leaving != 0 || skeletal_anim_get_end(playing) != COG_MOTION_GIVE_BACK || !motion ||
        playing->speed == 0)
        return INFINITY;
    const double remaining = get_remaining(state, playing, motion, time);
    if (!(remaining > 0)) return INFINITY;
    return time + fmax(remaining - fmax(playing->fade_length, 0), 0);
}

bool skeletal_anim_is_over(const cog_motion_state *state, const cog_motion_playing *playing,
                           const skeletal_anim_motion *motion, double time) {
    if (playing->leaving != 0) return !(skeletal_anim_get_weight(state, playing, motion, time) > 0);
    return skeletal_anim_get_end(playing) == COG_MOTION_GIVE_BACK && motion &&
           !(get_remaining(state, playing, motion, time) > 0);
}

float skeletal_anim_get_fade_start(const cog_motion_state *state, double time, double seconds) {
    // The float before, so that rounding leaves no fade a little short.
    return nextafterf((float)(time - state->spawned - seconds), -FLT_MAX);
}

static void clear_place(cog_motion_playing *place) {
    *place = skeletal_anim_default_motion_state.motions[0];
}

bool skeletal_anim_leave_motions(cog_motion_state *state, const char *body_part, double time, float fade_seconds,
                                 bool is_replaced) {
    const double now = time - state->spawned;
    bool is_any_left = false;
    for (uint32_t i = 0; i < COG_MOTION_MAX_PLAYING; i++) {
        cog_motion_playing *playing = &state->motions[i];
        if (!playing->motion.id || !skeletal_anim_is_same_body_part(playing->body_part, body_part)) continue;
        const float weight =
            skeletal_anim_get_weight(state, playing, skeletal_anim_read_motion(playing->motion), time);
        if (!(weight > 0) || fade_seconds == 0) {
            clear_place(playing);
            continue;
        }
        is_any_left = true;
        if (playing->leaving == 0) playing->fade_start = (float)now;
        else if (!is_replaced && (double)playing->fade_start + playing->fade_length <= now + fade_seconds) continue;
        // One on its way out already keeps its fade's start, which tells the oldest, and takes the line from there that
        // comes through its weight now and to 0 as the new fade ends.
        const double length = now + fade_seconds - playing->fade_start;
        playing->fade_length = (float)length;
        playing->leaving = (float)(weight * length / fade_seconds);
    }
    return is_any_left;
}

bool skeletal_anim_find_places(cog_motion_state *state, double time, uint32_t count, cog_motion_playing *places[]) {
    uint32_t free_count = 0;
    for (uint32_t i = 0; i < COG_MOTION_MAX_PLAYING; i++) {
        cog_motion_playing *playing = &state->motions[i];
        if (playing->motion.id &&
            !skeletal_anim_is_over(state, playing, skeletal_anim_read_motion(playing->motion), time))
            continue;
        clear_place(playing);
        free_count++;
    }
    for (; free_count < count; free_count++) {
        cog_motion_playing *oldest = nullptr;
        for (uint32_t i = 0; i < COG_MOTION_MAX_PLAYING; i++) {
            cog_motion_playing *playing = &state->motions[i];
            if (playing->leaving != 0 && (!oldest || playing->fade_start < oldest->fade_start)) oldest = playing;
        }
        if (!oldest) return false;
        const skeletal_anim_mix mix = skeletal_anim_get_mix(state, oldest->mix);
        clear_place(oldest);
        skeletal_anim_keep_step(state, &mix, time);
    }
    for (uint32_t i = 0, found = 0; found < count; i++)
        if (!state->motions[i].motion.id) places[found++] = &state->motions[i];
    return true;
}

void skeletal_anim_change_speed(const cog_motion_state *state, cog_motion_playing *playing, double time, float speed) {
    const skeletal_anim_motion *motion = skeletal_anim_read_motion(playing->motion);
    const bool has_fade_out =
        skeletal_anim_get_end(playing) == COG_MOTION_GIVE_BACK && motion && playing->fade_length > 0;
    const double remaining_before = has_fade_out ? get_remaining(state, playing, motion, time) : 0;
    // The start moves so that the time into the motion, or the mix's cycle, is the same at the new speed.
    const double played_length = playing->mix ? skeletal_anim_get_mix(state, playing->mix).length
                                 : motion     ? skeletal_anim_get_motion_length(motion)
                                              : -1;
    const double into = skeletal_anim_get_time_into(state, playing, played_length, time);
    playing->speed = speed;
    playing->start = (float)((time - state->spawned) * speed - into);
    if (!has_fade_out) return;
    // The end comes sooner or later than it did, and the fade towards it is fitted to that, from the weight now.
    const double remaining = get_remaining(state, playing, motion, time), length = playing->fade_length;
    const double fitted = remaining_before < length ? length * remaining / remaining_before : fmin(length, remaining);
    if (fitted == length) return;
    playing->fade_start = skeletal_anim_get_fade_start(state, time, get_faded(state, playing, time) * fitted);
    playing->fade_length = (float)fitted;
}
