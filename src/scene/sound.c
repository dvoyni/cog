// Sound: emitters, an attachment kind whose component is the voice following its node, and the listener, which follows
// the one node last made it, in any scene, since audio has one listener. Each update moves them to their nodes in its
// scene, visible or not, so a scene that is not updated leaves its sounds where they were (api.md, scene;
// architecture.md, Scene, Threads and sound).

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"

// The node the listener follows, 0 for none: the main thread's, as node calls are.
static cog_legacy_node listener;

void cog_legacy_node_set_sound_emitter(cog_legacy_node node, cog_voice voice) {
    if (!voice.id) {
        cog_scene_detach(node, COG_SCENE_EMITTER, __func__);
        return;
    }
    if (!cog_scene_attach(node, COG_SCENE_EMITTER, __func__)) return;
    *(cog_scene_emitter *)cog_scene_get_record(node, COG_SCENE_EMITTER, __func__) = (cog_scene_emitter){};
    cog_scene_node_write(node, COG_SOUND_EMITTER, &(cog_sound_emitter){voice}, __func__);
}

void cog_legacy_node_set_sound_listener(cog_legacy_node node, bool is_listener) {
    if (!cog_scene_node_usable(node, __func__)) return;
    if (is_listener)
        listener = node;
    else if (listener.id == node.id)
        listener = (cog_legacy_node){};
}

// node's world rotation: its own turned by each of its ancestors'.
static cog_quat world_rotation(cog_legacy_node node) {
    cog_quat rotation = cog_quat_identity();
    for (; node.id; node = cog_legacy_node_get_parent(node)) rotation = cog_quat_mul(cog_legacy_node_get_rotation(node), rotation);
    return rotation;
}

static cog_vec3 world_position(cog_legacy_node node) {
    cog_mat4 world = cog_legacy_node_get_world_transform(node);
    return (cog_vec3){world.m[12], world.m[13], world.m[14]};
}

void cog_scene_sounds_follow(cog_scene scene, const char *call) {
    const cog_scene_table *emitters = cog_scene_get_table(scene, COG_SCENE_EMITTER, call);
    if (!emitters) return;
    // From the last, since dropping one moves the last into its place.
    for (uint32_t i = emitters->count; i-- > 0;) {
        cog_legacy_node node = emitters->nodes[i];
        cog_scene_emitter *e = (cog_scene_emitter *)emitters->records + i;
        const cog_sound_emitter *emitter = cog_scene_node_read(node, COG_SOUND_EMITTER);
        cog_voice voice = emitter ? emitter->voice : (cog_voice){};
        if (!cog_voice_is_playing(voice)) {
            cog_scene_detach(node, COG_SCENE_EMITTER, call);
            continue;
        }
        cog_vec3 position = world_position(node);
        if (e->placed && position.x == e->sent.x && position.y == e->sent.y && position.z == e->sent.z) continue;
        cog_voice_set_position(voice, position);
        e->placed = true;
        e->sent = position;
    }
    // A listener node destroyed leaves the listener where it was.
    if (cog_legacy_node_is_valid(listener) && cog_legacy_node_get_scene(listener).id == scene.id)
        cog_set_listener(world_position(listener), world_rotation(listener));
}
