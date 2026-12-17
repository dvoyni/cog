// Sound (api.md, scene; architecture.md, Scene, Threads and sound): each update moves the voice of every entity of its
// world carrying cog_sound_emitter to the entity's world position, removing through scene's buffer the emitters whose
// voice has ended, and the listener to its entity's world position and rotation where that entity is the scene's.
// Audio has one listener, so at most one entity, in any scene, is it. Visibility is drawing's, so a hidden entity's
// sounds follow it too; a scene not updated leaves its sounds where they were.
//
// Ended voices are looked for in every emitter at each update, since voices end by themselves; positions are sent only
// to the emitters in chunks whose cog_sound_emitter or cog_world_transform changed since the last update, so a still
// emitter is sent none. An emitter without cog_transform has no world transform and stays where its voice is.

#include "core/core.h"
#include "ecs/ecs.h"
#include "scene/scene.h"
#include "cog.h"

#include <inttypes.h>

// The entity the listener follows and its scene, {0} for none: the main thread's, as scene calls are.
typedef struct listening {
    cog_scene scene;
    cog_entity entity;
} listening;

static listening listener;

struct cog_scene_sounds {
    cog_world world;
    cog_query emitters; // every emitter
    cog_query moved;    // the emitters with a world transform in chunks where either changed
    cog_entity *ended;  // an update's emitters whose voice has ended
    uint32_t ended_capacity;
};

static const cog_term every_emitter[] = {{COG_SOUND_EMITTER, COG_TERM_READONLY}};
static const cog_term moved_emitters[] = {{COG_SOUND_EMITTER, COG_TERM_READONLY | COG_TERM_CHANGED},
                                          {COG_WORLD_TRANSFORM, COG_TERM_READONLY | COG_TERM_CHANGED}};

cog_scene_sounds *cog_scene_sounds_make(cog_world world) {
    cog_scene_sounds *sounds = cog_alloc_zero(sizeof *sounds);
    sounds->world = world;
    sounds->emitters = cog_query_create(world, every_emitter, 1);
    sounds->moved = cog_query_create(world, moved_emitters, 2);
    return sounds;
}

void cog_scene_sounds_free(cog_scene_sounds *sounds) {
    cog_query_destroy(sounds->emitters);
    cog_query_destroy(sounds->moved);
    cog_free(sounds->ended);
    cog_free(sounds);
}

// Removes, through buffer, applied at once, the emitters whose voice has ended.
static void drop_ended(cog_scene_sounds *sounds, cog_command_buffer buffer) {
    uint32_t chunk_count, count = 0;
    const cog_chunk *chunks = cog_query_chunks(sounds->emitters, &chunk_count);
    for (const cog_chunk *chunk = chunks; chunk < chunks + chunk_count; chunk++) {
        const cog_entity *ids = ecs_chunk_ids(chunk->base);
        const cog_sound_emitter *emitters = cog_chunk_column(chunk, 0);
        for (uint32_t row = 0; row < chunk->count; row++) {
            if (cog_voice_is_playing(emitters[row].voice)) continue;
            if (count == sounds->ended_capacity) {
                sounds->ended_capacity = sounds->ended_capacity ? sounds->ended_capacity * 2 : 16;
                sounds->ended = cog_realloc(sounds->ended, sounds->ended_capacity * sizeof *sounds->ended);
            }
            sounds->ended[count++] = ids[row];
        }
    }
    if (!count) return;
    cog_command_buffer_remove(buffer, sounds->ended, count, COG_SOUND_EMITTER);
    ecs_command_buffer_apply(buffer, "cog_scene_update");
}

static void move_emitters(cog_scene_sounds *sounds) {
    uint32_t chunk_count;
    const cog_chunk *chunks = cog_query_chunks(sounds->moved, &chunk_count);
    for (const cog_chunk *chunk = chunks; chunk < chunks + chunk_count; chunk++) {
        const cog_sound_emitter *emitters = cog_chunk_column(chunk, 0);
        const cog_world_transform *worlds = cog_chunk_column(chunk, 1);
        for (uint32_t row = 0; row < chunk->count; row++) {
            const float *matrix = worlds[row].matrix.m;
            cog_voice_set_position(emitters[row].voice, (cog_vec3){matrix[12], matrix[13], matrix[14]});
        }
    }
}

// entity's world rotation: its own turned by each of its ancestors', one lacking cog_transform counting as none.
static cog_quat world_rotation(cog_world world, cog_entity entity) {
    cog_quat rotation = cog_quat_identity();
    while (entity.index) {
        const cog_transform *transform = cog_entity_read(world, entity, COG_TRANSFORM);
        if (transform) rotation = cog_quat_mul(transform->rotation, rotation);
        const cog_node *links = cog_entity_read(world, entity, COG_NODE);
        entity = links ? links->parent : (cog_entity){};
    }
    return rotation;
}

void cog_scene_sounds_update(cog_scene_sounds *sounds, cog_scene scene, cog_command_buffer buffer) {
    drop_ended(sounds, buffer);
    move_emitters(sounds);
    // A listener entity destroyed leaves the listener where it was.
    if (listener.scene.id != scene.id || !cog_entity_is_alive(sounds->world, listener.entity)) return;
    cog_mat4 world = cog_entity_world_transform(sounds->world, listener.entity);
    cog_set_listener((cog_vec3){world.m[12], world.m[13], world.m[14]}, world_rotation(sounds->world, listener.entity));
}

void cog_scene_set_listener(cog_scene scene, cog_entity entity) {
    cog_world world = cog_scene_world(scene, __func__);
    if (!world.id) return;
    if (!entity.index) {
        if (listener.scene.id == scene.id) listener = (listening){};
        return;
    }
    if (!cog_entity_is_alive(world, entity)) {
        cog_fail_at_call(__func__, "entity %u is not alive in the world of scene 0x%016" PRIx64, entity.index,
                         scene.id);
        return;
    }
    listener = (listening){scene, entity};
}

// The legacy node calls, over the components and the listener above.

void cog_legacy_node_set_sound_emitter(cog_legacy_node node, cog_voice voice) {
    cog_scene_node_write(node, COG_SOUND_EMITTER, voice.id ? &(cog_sound_emitter){voice} : nullptr, __func__);
}

void cog_legacy_node_set_sound_listener(cog_legacy_node node, bool is_listener) {
    if (!cog_scene_node_usable(node, __func__)) return;
    cog_scene scene = cog_legacy_node_get_scene(node);
    cog_entity entity = cog_scene_node_entity(node);
    if (is_listener)
        listener = (listening){scene, entity};
    else if (listener.scene.id == scene.id && listener.entity.index == entity.index &&
             listener.entity.generation == entity.generation)
        listener = (listening){};
}
