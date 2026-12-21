// Sound (api.md, scene; architecture.md, Scene, Threads and sound): each update moves the voice of every entity of its
// world carrying cog_sound_emitter to the entity's world position, playing or not, and the listener to its entity's
// world position and rotation where that entity is the scene's. Audio has one listener, so at most one entity, in any
// scene, is it. Visibility is drawing's, so a hidden entity's sounds follow it too; a scene not updated leaves its
// sounds where they were. No emitter is removed: one whose voice has ended stays, its voice the game's to play again.
//
// Positions are sent only to the emitters in chunks whose cog_sound_emitter or cog_world_transform changed since the
// last update, so a still emitter is sent none. An emitter without cog_transform has no world transform and stays where
// its voice is.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "audio/api.h"
#include "core/api.h"

#include <inttypes.h>

// The entity the listener follows and its scene, {0} for none: the main thread's, as scene calls are.
typedef struct listening {
    cog_scene scene;
    cog_entity entity;
} listening;

static listening listener;

struct scene_sounds {
    cog_world world;
    cog_query moved; // the emitters with a world transform in chunks where either changed
};

scene_sounds *scene_sounds_make(cog_world world) {
    const cog_term moved_emitters[] = {{scene_components.sound_emitter, COG_TERM_READONLY | COG_TERM_CHANGED},
                                       {scene_components.world_transform, COG_TERM_READONLY | COG_TERM_CHANGED}};
    scene_sounds *sounds = core_api->alloc_zero(sizeof *sounds);
    sounds->world = world;
    sounds->moved = ecs_api->query_create(world, moved_emitters, 2);
    return sounds;
}

void scene_sounds_free(scene_sounds *sounds) {
    scene_query_destroy(sounds->world, sounds->moved);
    core_api->free(sounds);
}

static void move_emitters(scene_sounds *sounds) {
    uint32_t chunk_count;
    const cog_chunk *chunks = ecs_api->query_chunks(sounds->moved, &chunk_count);
    const cog_audio_api *audio = chunk_count ? audio_api : nullptr; // got once, not per emitter
    for (const cog_chunk *chunk = chunks; chunk < chunks + chunk_count; chunk++) {
        const cog_sound_emitter *emitters = cog_chunk_column(chunk, 0);
        const cog_world_transform *worlds = cog_chunk_column(chunk, 1);
        for (uint32_t row = 0; row < chunk->count; row++) {
            const float *matrix = worlds[row].matrix.m;
            audio->voice_set_position(emitters[row].voice, (cog_vec3){matrix[12], matrix[13], matrix[14]});
        }
    }
}

// entity's world rotation: its own turned by each of its ancestors', one lacking cog_transform counting as none.
static cog_quat world_rotation(cog_world world, cog_entity entity) {
    cog_quat rotation = cog_quat_identity();
    while (entity.index) {
        const cog_transform *transform = ecs_api->entity_read(world, entity, scene_components.transform);
        if (transform) rotation = cog_quat_mul(transform->rotation, rotation);
        const cog_node *links = ecs_api->entity_read(world, entity, scene_components.node);
        entity = links ? links->parent : (cog_entity){};
    }
    return rotation;
}

void scene_sounds_update(scene_sounds *sounds, cog_scene scene) {
    move_emitters(sounds);
    // A listener entity destroyed leaves the listener where it was.
    if (listener.scene.id != scene.id || !ecs_api->entity_is_alive(sounds->world, listener.entity)) return;
    cog_mat4 world = scene_entity_world_transform(sounds->world, listener.entity);
    audio_api->set_listener((cog_vec3){world.m[12], world.m[13], world.m[14]},
                            world_rotation(sounds->world, listener.entity));
}

void scene_set_listener(cog_scene scene, cog_entity entity) {
    cog_world world = scene_get_world(scene, "scene_api->set_listener");
    if (!world.id) return;
    if (!entity.index) {
        if (listener.scene.id == scene.id) listener = (listening){};
        return;
    }
    if (!ecs_api->entity_is_alive(world, entity)) {
        core_api->fail_at_call("scene_api->set_listener", "entity %u is not alive in the world of scene 0x%016" PRIx64, entity.index,
                         scene.id);
        return;
    }
    listener = (listening){scene, entity};
}
