// What a character plays (architecture.md, Skeletal animation, What plays): its cog_motion_state, written by the calls
// here, and what it comes to at a moment of the scene's clock. Nothing is added up from frame to frame. What each
// motion weighs, and how it leaves, is fade.c's.

#include "ecs/api.h"
#include "scene/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

#include <float.h>
#include <math.h>

const cog_motion_state skeletal_anim_default_motion_state = {
    .motions = {{.speed = 1}, {.speed = 1}, {.speed = 1}, {.speed = 1},
                {.speed = 1}, {.speed = 1}, {.speed = 1}, {.speed = 1}},
};
static_assert(COG_MOTION_MAX_PLAYING == 8); // a speed for each, above

double skeletal_anim_get_time_into(const cog_motion_state *state, const cog_motion_playing *playing,
                                   const skeletal_anim_motion *motion, double time) {
    const double into = (time - state->spawned) * playing->speed - playing->start;
    if (!motion) return into;
    // What spawned and start lost as floats may put a loop that just began before its start, which is no end of it.
    const double lost = (fabs((double)state->spawned * playing->speed) + fabs((double)playing->start)) * FLT_EPSILON;
    const double length = skeletal_anim_get_motion_length(motion);
    if (!(into > 0) && into >= -lost) return 0;
    if (playing->end == COG_MOTION_LOOP) return length > 0 ? into - length * floor(into / length) : 0;
    return into > length ? length : into > 0 ? into : 0;
}

uint32_t skeletal_anim_list_showing(const skeletal_anim_character *character,
                                    skeletal_anim_showing showing[COG_MOTION_MAX_PLAYING]) {
    const cog_motion_state *state =
        ecs_api->entity_read(character->world, character->entity, skeletal_anim_components.motion_state);
    uint32_t count = 0;
    float total_weight = 0, shown_weight = 0;
    for (uint32_t i = 0; state && i < COG_MOTION_MAX_PLAYING; i++) {
        const cog_motion_playing *playing = &state->motions[i];
        if (!playing->motion.id) continue;
        const skeletal_anim_motion *motion = skeletal_anim_read_motion(playing->motion);
        const float weight = skeletal_anim_get_weight(state, playing, motion, character->time);
        if (!(weight > 0)) continue;
        total_weight += weight;
        if (!motion || !skeletal_anim_is_motion_for(motion, character->skeleton_id)) continue;
        shown_weight += weight;
        const double into = skeletal_anim_get_time_into(state, playing, motion, character->time);
        showing[count++] = (skeletal_anim_showing){playing->motion.id, motion, (float)into, weight};
    }
    // Those that show share what all of them weigh, so they fill in for one that is not there.
    for (uint32_t i = 0; i < count; i++) showing[i].weight *= fminf(total_weight, 1) / shown_weight;
    return count;
}

// ---- the calls

// What a call that plays works with: a copy of what the entity's cog_motion_state holds, for the call to change.
typedef struct player {
    cog_world world;
    cog_entity entity;
    double time; // the scene's
    bool has_state;
    cog_motion_state state; // where it has none, what the entity is given
} player;

static bool find_player(cog_scene scene, cog_entity entity, const char *body_part, const char *call, player *found) {
    *found = (player){.entity = entity};
    if (!skeletal_anim_find_skeleton(scene, entity, call, &found->world).id) return false;
    if (body_part) {
        core_api->fail_at_call(call, "body_part is \"%s\", and a motion plays on the whole body alone, NULL",
                               body_part);
        return false;
    }
    const cog_motion_state *state = ecs_api->entity_read(found->world, entity, skeletal_anim_components.motion_state);
    found->has_state = state;
    found->state = state ? *state : skeletal_anim_default_motion_state;
    if (!state) found->state.spawned = (float)ecs_api->world_get_time(found->world); // as ecs fills it once added
    found->time = scene_api->get_time(scene);
    return true;
}

static void write_state(const player *found, const char *call) {
    const cog_component component = skeletal_anim_components.motion_state;
    if (found->has_state) {
        *(cog_motion_state *)ecs_api->entity_write(found->world, found->entity, component) = found->state;
        return;
    }
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(found->world);
    ecs_api->command_buffer_add(buffer, &found->entity, 1, component, &found->state);
    ecs_api->command_buffer_apply(buffer, call);
    ecs_api->command_buffer_discard(buffer);
}

// What plays now, neither on its way out nor over. NULL for none.
static cog_motion_playing *find_playing(player *found) {
    for (uint32_t i = 0; i < COG_MOTION_MAX_PLAYING; i++) {
        cog_motion_playing *playing = &found->state.motions[i];
        if (playing->motion.id && playing->leaving == 0 &&
            !skeletal_anim_is_over(&found->state, playing, skeletal_anim_read_motion(playing->motion), found->time))
            return playing;
    }
    return nullptr;
}

// Places for count motions more among found's, as skeletal_anim_find_places, failing call where there is no room.
static bool make_places(player *found, uint32_t count, const char *call, cog_motion_playing *places[]) {
    if (skeletal_anim_find_places(&found->state, found->time, count, places)) return true;
    core_api->fail_at_call(call, "all %d motions of entity %u are playing to stay", COG_MOTION_MAX_PLAYING,
                           found->entity.index);
    return false;
}

static bool check_fade(float fade_seconds, const char *call) {
    if (fade_seconds >= 0 && isfinite(fade_seconds)) return true;
    core_api->fail_at_call(call, "fade_seconds is %g, not a finite number of 0 or more", (double)fade_seconds);
    return false;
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
    const bool is_from_nothing = !skeletal_anim_leave_motions(&found.state, found.time, fade_seconds, true);
    cog_motion_playing *place;
    if (!make_places(&found, 1, call, &place)) return false;
    const float now = (float)(found.time - found.state.spawned);
    *place = (cog_motion_playing){
        .motion = motion,
        .end = end,
        .speed = 1,
        .start = now,
        // From nothing it is a cut: its fade is behind it, and its length is there for its end.
        .fade_start = is_from_nothing ? skeletal_anim_get_fade_start(&found.state, found.time, fade_seconds) : now,
        .fade_length = fade_seconds,
    };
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
        core_api->fail_at_call(call, "nothing plays on entity %u", character.index);
        return false;
    }
    skeletal_anim_change_speed(&found.state, playing, found.time, speed);
    write_state(&found, call);
    return true;
}

bool skeletal_anim_motion_stop(cog_scene scene, cog_entity character, const char *body_part, float fade_seconds) {
    static const char call[] = "skeletal_anim_api->motion_stop";
    player found;
    if (!find_player(scene, character, body_part, call, &found) || !check_fade(fade_seconds, call)) return false;
    if (!found.has_state) return true;
    skeletal_anim_leave_motions(&found.state, found.time, fade_seconds, false);
    write_state(&found, call);
    return true;
}

float skeletal_anim_motion_get_time(cog_scene scene, cog_entity character, const char *body_part) {
    player found;
    if (!find_player(scene, character, body_part, "skeletal_anim_api->motion_get_time", &found)) return 0;
    const cog_motion_playing *playing = find_playing(&found);
    const skeletal_anim_motion *motion = playing ? skeletal_anim_read_motion(playing->motion) : nullptr;
    return motion ? (float)skeletal_anim_get_time_into(&found.state, playing, motion, found.time) : 0;
}
