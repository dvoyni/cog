// What a character plays (architecture.md, Skeletal animation, What plays): its cog_motion_state, written by the calls
// here, and what it comes to at a moment of the scene's clock. Nothing is added up from frame to frame. What each
// motion weighs, and how it leaves, is fade.c's, how those of a mix keep step mix.c's, and what a body part is
// body_part.c's.

#include "ecs/api.h"
#include "scene/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

#include <float.h>
#include <math.h>

const cog_motion_state skeletal_anim_default_motion_state = {
    .motions = {{.weight = 1, .speed = 1}, {.weight = 1, .speed = 1}, {.weight = 1, .speed = 1},
                {.weight = 1, .speed = 1}, {.weight = 1, .speed = 1}, {.weight = 1, .speed = 1},
                {.weight = 1, .speed = 1}, {.weight = 1, .speed = 1}},
};
static_assert(COG_MOTION_MAX_PLAYING == 8); // a weight and a speed for each, above

double skeletal_anim_get_time_into(const cog_motion_state *state, const cog_motion_playing *playing, double length,
                                   double time) {
    const double into = (time - state->spawned) * playing->speed - playing->start;
    if (length < 0) return into;
    // What spawned and start lost as floats may put a loop that just began before its start, which is no end of it.
    const double lost = (fabs((double)state->spawned * playing->speed) + fabs((double)playing->start)) * FLT_EPSILON;
    if (!(into > 0) && into >= -lost) return 0;
    if (skeletal_anim_get_end(playing) == COG_MOTION_LOOP) return length > 0 ? into - length * floor(into / length) : 0;
    return into > length ? length : into > 0 ? into : 0;
}

// The seconds into the motion of playing, one of state's and of mix where that is one, looped or held at its ends.
static double get_time_into_motion(const cog_motion_state *state, const cog_motion_playing *playing,
                                   const skeletal_anim_mix *mix, const skeletal_anim_motion *motion, double time) {
    if (playing->mix) return skeletal_anim_get_time_in_step(state, playing, mix, motion, time);
    return skeletal_anim_get_time_into(state, playing, skeletal_anim_get_motion_length(motion), time);
}

uint32_t skeletal_anim_list_showing(const skeletal_anim_character *character,
                                    skeletal_anim_showing showing[COG_MOTION_MAX_PLAYING]) {
    const cog_motion_state *state =
        ecs_api->entity_read(character->world, character->entity, skeletal_anim_components.motion_state);
    uint32_t count = 0;
    skeletal_anim_mix mix = {}; // of the motion before, a mix's being beside one another as a rule
    for (uint32_t i = 0; state && i < COG_MOTION_MAX_PLAYING; i++) {
        const cog_motion_playing *playing = &state->motions[i];
        if (!playing->motion.id) continue;
        const skeletal_anim_motion *motion = skeletal_anim_read_motion(playing->motion);
        float weight = skeletal_anim_get_weight(state, playing, motion, character->time);
        if (playing->mix) {
            if (mix.number != playing->mix) mix = skeletal_anim_get_mix(state, playing->mix);
            weight *= (float)(playing->weight / mix.weight);
        }
        if (!(weight > 0)) continue;
        uint32_t body_part = skeletal_anim_no_joint;
        if (playing->body_part) {
            body_part = skeletal_anim_find_joint(character->skeleton, playing->body_part);
            if (body_part == skeletal_anim_no_joint) continue;
        }
        const skeletal_anim_match *match = nullptr;
        if (motion && skeletal_anim_get_motion_skeleton(motion).id != character->skeleton_id.id) {
            match = skeletal_anim_match_motion(character->skeleton, character->skeleton_id,
                                               skeletal_anim_get_motion_skeleton(motion));
            if (!match) motion = nullptr;
        }
        const double into = motion ? get_time_into_motion(state, playing, &mix, motion, character->time) : 0;
        showing[count++] =
            (skeletal_anim_showing){playing->motion.id, motion, match, (float)into, weight, body_part};
    }
    return skeletal_anim_share_weights(showing, count);
}

double skeletal_anim_get_steady_until(const skeletal_anim_character *character) {
    const cog_motion_state *state =
        ecs_api->entity_read(character->world, character->entity, skeletal_anim_components.motion_state);
    double until = INFINITY;
    for (uint32_t i = 0; state && i < COG_MOTION_MAX_PLAYING; i++) {
        const cog_motion_playing *playing = &state->motions[i];
        if (!playing->motion.id) continue;
        until = fmin(until, skeletal_anim_get_next_fade(state, playing, skeletal_anim_read_motion(playing->motion),
                                                        character->time));
    }
    return until;
}

// ---- the calls

// What a call that plays works with: a copy of what the entity's cog_motion_state holds, for the call to change.
typedef struct player {
    cog_world world;
    cog_entity entity;
    const char *body_part; // as given
    double time; // the scene's
    cog_motion_state state; // where it has none, what the entity is given
} player;

static bool find_player(cog_scene scene, cog_entity entity, const char *body_part, const char *call, player *found) {
    *found = (player){.entity = entity, .body_part = body_part};
    const cog_skeleton held = skeletal_anim_find_skeleton(scene, entity, call, &found->world);
    if (!held.id) return false;
    if (body_part) {
        cog_resource_state skeleton_state;
        const skeletal_anim_skeleton *skeleton =
            skeletal_anim_read_skeleton_state(held, nullptr, &skeleton_state, nullptr);
        if (skeleton && skeletal_anim_find_joint(skeleton, body_part) == skeletal_anim_no_joint) {
            core_api->fail_at_call(call, "the skeleton of entity %u has no joint \"%s\"", entity.index, body_part);
            return false;
        }
    }
    const cog_motion_state *state = ecs_api->entity_read(found->world, entity, skeletal_anim_components.motion_state);
    found->state = state ? *state : skeletal_anim_default_motion_state;
    if (!state) found->state.spawned = (float)ecs_api->world_get_time(found->world); // as ecs fills it once added
    found->time = scene_api->get_time(scene);
    return true;
}

static void write_state(const player *found, const char *call) {
    skeletal_anim_write_component(found->world, found->entity, skeletal_anim_components.motion_state, &found->state,
                                  sizeof found->state, call);
}

// What plays now on found's body part, neither on its way out nor over. NULL for none.
static cog_motion_playing *find_playing(player *found) {
    for (uint32_t i = 0; i < COG_MOTION_MAX_PLAYING; i++) {
        cog_motion_playing *playing = &found->state.motions[i];
        if (playing->motion.id && playing->leaving == 0 &&
            skeletal_anim_is_same_body_part(playing->body_part, found->body_part) &&
            !skeletal_anim_is_over(&found->state, playing, skeletal_anim_read_motion(playing->motion), found->time))
            return playing;
    }
    return nullptr;
}

// Places for count motions more among found's, as skeletal_anim_find_places, warning in call's name where there is no
// room.
static bool make_places(player *found, uint32_t count, const char *call, cog_motion_playing *places[]) {
    if (skeletal_anim_find_places(&found->state, found->time, count, places)) return true;
    core_api->log(COG_LOG_WARN, "%s: all %d motions of entity %u are playing to stay, so no other plays", call,
                  COG_MOTION_MAX_PLAYING, found->entity.index);
    return false;
}

static bool check_fade(float fade_seconds, const char *call) {
    if (fade_seconds >= 0 && isfinite(fade_seconds)) return true;
    core_api->fail_at_call(call, "fade_seconds is %g, not a finite number of 0 or more", (double)fade_seconds);
    return false;
}

// Has count motions play on found's body part, what played there leaving meanwhile, and gives their places in their
// order. False, warning in call's name, where there is no room.
static bool start_motions(player *found, const cog_motion *motions, uint32_t count, cog_motion_end end,
                          float fade_seconds, const char *call, cog_motion_playing *places[]) {
    const bool is_any_left =
        skeletal_anim_leave_motions(&found->state, found->body_part, found->time, fade_seconds, true);
    if (!make_places(found, count, call, places)) return false;
    const float now = (float)(found->time - found->state.spawned);
    // The whole body's from nothing is a cut: its fade is behind it, and its length is there for its end.
    const bool is_cut = !found->body_part && !is_any_left;
    const char *body_part = found->body_part ? core_api->string_keep(found->body_part) : nullptr;
    const float fade_start =
        is_cut ? skeletal_anim_get_fade_start(&found->state, found->time, fade_seconds) : now;
    for (uint32_t i = 0; i < count; i++)
        *places[i] = (cog_motion_playing){
            .motion = motions[i],
            .body_part = body_part,
            .end = end,
            .weight = 1,
            .speed = 1,
            .start = now,
            .fade_start = fade_start,
            .fade_length = fade_seconds,
        };
    return true;
}

bool skeletal_anim_motion_play(cog_scene scene, cog_entity character, const char *body_part, cog_motion motion,
                               cog_motion_end end, float fade_seconds) {
    static const char call[] = "skeletal_anim_api->motion_play";
    player found;
    if (!motion.id || !find_player(scene, character, body_part, call, &found) || !check_fade(fade_seconds, call) ||
        !skeletal_anim_check_motion(motion, call))
        return false;
    if (end > COG_MOTION_GIVE_BACK) {
        core_api->fail_at_call(call, "end is %u, no cog_motion_end", (unsigned)end);
        return false;
    }
    cog_motion_playing *place;
    if (!start_motions(&found, &motion, 1, end, fade_seconds, call, &place)) return false;
    write_state(&found, call);
    return true;
}

// Whether a mix of that number plays, on its way out or not.
static bool has_mix(const cog_motion_state *state, uint32_t number) {
    for (uint32_t i = 0; i < COG_MOTION_MAX_PLAYING; i++)
        if (state->motions[i].mix == number) return true;
    return false;
}

// Whether weights has one for each of a mix's count motions, that make shares.
static bool check_weights(const float *weights, uint32_t count, const char *call) {
    if (!count || count > COG_MOTION_MAX_MIXED) {
        core_api->fail_at_call(call, "count is %u, and a mix has 1 to %d motions", count, COG_MOTION_MAX_MIXED);
        return false;
    }
    if (!weights) {
        core_api->fail_at_call(call, "weights is NULL");
        return false;
    }
    bool is_any_above = false;
    for (uint32_t i = 0; i < count; i++) {
        if (!(weights[i] >= 0) || !isfinite(weights[i])) {
            core_api->fail_at_call(call, "weights[%u] is %g, not a finite number of 0 or more", i, (double)weights[i]);
            return false;
        }
        is_any_above |= weights[i] > 0;
    }
    if (!is_any_above) core_api->fail_at_call(call, "every weight is 0");
    return is_any_above;
}

bool skeletal_anim_motion_play_mix(cog_scene scene, cog_entity character, const char *body_part,
                                   const cog_motion *motions, const float *weights, uint32_t count,
                                   float fade_seconds) {
    static const char call[] = "skeletal_anim_api->motion_play_mix";
    player found;
    if (!find_player(scene, character, body_part, call, &found) || !check_fade(fade_seconds, call) ||
        !check_weights(weights, count, call))
        return false;
    if (!motions) {
        core_api->fail_at_call(call, "motions is NULL");
        return false;
    }
    for (uint32_t i = 0; i < count; i++)
        if (!motions[i].id || !skeletal_anim_check_motion(motions[i], call)) return false;
    cog_motion_playing *places[COG_MOTION_MAX_MIXED];
    if (!start_motions(&found, motions, count, COG_MOTION_LOOP, fade_seconds, call, places)) return false;
    uint32_t number = 1;
    while (has_mix(&found.state, number)) number++;
    for (uint32_t i = 0; i < count; i++) {
        places[i]->mix = number;
        places[i]->weight = weights[i];
    }
    write_state(&found, call);
    return true;
}

bool skeletal_anim_motion_set_weights(cog_scene scene, cog_entity character, const char *body_part,
                                      const float *weights, uint32_t count) {
    static const char call[] = "skeletal_anim_api->motion_set_weights";
    player found;
    if (!find_player(scene, character, body_part, call, &found) || !check_weights(weights, count, call)) return false;
    const cog_motion_playing *playing = find_playing(&found);
    const skeletal_anim_mix before = skeletal_anim_get_mix(&found.state, playing ? playing->mix : 0);
    uint32_t mixed_count = 0;
    for (uint32_t i = 0; before.number && i < COG_MOTION_MAX_PLAYING; i++) {
        cog_motion_playing *mixed = &found.state.motions[i];
        if (!mixed->motion.id || mixed->mix != before.number) continue;
        if (mixed_count < count) mixed->weight = weights[mixed_count];
        mixed_count++;
    }
    if (mixed_count != count) {
        if (body_part)
            core_api->fail_at_call(call, "no mix of %u motions plays on \"%s\" of entity %u", count, body_part,
                                   character.index);
        else core_api->fail_at_call(call, "no mix of %u motions plays on entity %u", count, character.index);
        return false;
    }
    skeletal_anim_keep_step(&found.state, &before, found.time);
    write_state(&found, call);
    return true;
}

bool skeletal_anim_motion_set_speed(cog_scene scene, cog_entity character, const char *body_part, float speed) {
    static const char call[] = "skeletal_anim_api->motion_set_speed";
    player found;
    if (!find_player(scene, character, body_part, call, &found)) return false;
    if (!isfinite(speed)) {
        core_api->fail_at_call(call, "speed is %g, not a finite number", (double)speed);
        return false;
    }
    cog_motion_playing *playing = find_playing(&found);
    if (!playing) {
        if (body_part) core_api->fail_at_call(call, "nothing plays on \"%s\" of entity %u", body_part, character.index);
        else core_api->fail_at_call(call, "nothing plays on entity %u", character.index);
        return false;
    }
    const uint32_t mix = playing->mix;
    for (uint32_t i = 0; i < COG_MOTION_MAX_PLAYING; i++) {
        cog_motion_playing *changed = &found.state.motions[i];
        if (changed == playing || (mix && changed->mix == mix))
            skeletal_anim_change_speed(&found.state, changed, found.time, speed);
    }
    write_state(&found, call);
    return true;
}

bool skeletal_anim_motion_stop(cog_scene scene, cog_entity character, const char *body_part, float fade_seconds) {
    static const char call[] = "skeletal_anim_api->motion_stop";
    player found;
    if (!find_player(scene, character, body_part, call, &found) || !check_fade(fade_seconds, call)) return false;
    if (!ecs_api->entity_read(found.world, character, skeletal_anim_components.motion_state)) return true;
    skeletal_anim_leave_motions(&found.state, body_part, found.time, fade_seconds, false);
    write_state(&found, call);
    return true;
}

float skeletal_anim_motion_get_time(cog_scene scene, cog_entity character, const char *body_part) {
    player found;
    if (!find_player(scene, character, body_part, "skeletal_anim_api->motion_get_time", &found)) return 0;
    const cog_motion_playing *playing = find_playing(&found);
    const skeletal_anim_motion *motion = playing ? skeletal_anim_read_motion(playing->motion) : nullptr;
    if (!motion) return 0;
    const skeletal_anim_mix mix = skeletal_anim_get_mix(&found.state, playing->mix);
    return (float)get_time_into_motion(&found.state, playing, &mix, motion, found.time);
}
