// Sound emitters and the listener (api.md, scene; architecture.md, Scene, Threads and sound, and Audio): the legacy
// node calls over the components, cog_scene_set_listener's stale scenes, dead entities, handle 0 and background jobs,
// in this process; then, each in a child stepping an offscreen cog_test_run without an audio device, a looping spatial
// voice on an emitter entity heard through the mix as each prepare moves it and the listener entity: on the right,
// lowered by the falloff as the entity or its parent moves away, on the left once the listener entity turns half round,
// held while the scene is not rendered, followed while hidden, held once the emitter or the listener is removed or the
// listener taken by another entity or another scene's, and an emitter whose voice has ended removed without a word.

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- the legacy node calls, stale handles, handle 0 and background jobs

// node's emitter's voice, 0 for none.
static uint64_t emitter_of(cog_legacy_node node) {
    const cog_sound_emitter *emitter = cog_scene_node_read(node, COG_SOUND_EMITTER);
    return emitter ? emitter->voice.id : 0;
}

TEST(a_legacy_emitter_holds_the_voice_set_in_cog_sound_emitter_and_voice_0_removes_it) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK_EQ_UINT(0, emitter_of(node));
    cog_legacy_node_set_sound_emitter(node, (cog_voice){7});
    CHECK_EQ_UINT(7, emitter_of(node));
    cog_legacy_node_set_sound_emitter(node, (cog_voice){9});
    CHECK_EQ_UINT(9, emitter_of(node));
    cog_legacy_node_set_sound_emitter(node, (cog_voice){});
    CHECK_EQ_UINT(0, emitter_of(node));
    cog_legacy_node_set_sound_emitter(node, (cog_voice){});
    CHECK_EQ_UINT(0, emitter_of(node));
    cog_scene_destroy(scene);
}

TEST(a_stale_node_is_logged_by_the_sound_calls_and_handle_0_is_ignored_silently) {
    EXPECT_ERROR("cog_legacy_node_set_sound_emitter: node 0x");
    EXPECT_ERROR("cog_legacy_node_set_sound_listener: node 0x");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_destroy(node);
    char expected[96];
    snprintf(expected, sizeof expected, "cog_legacy_node_set_sound_emitter: node 0x%016llx is stale",
             (unsigned long long)node.id);
    cog_legacy_node_set_sound_emitter(node, (cog_voice){7});
    CHECK_EQ_STR(expected, cog_get_last_error());
    snprintf(expected, sizeof expected, "cog_legacy_node_set_sound_listener: node 0x%016llx is stale",
             (unsigned long long)node.id);
    cog_legacy_node_set_sound_listener(node, true);
    CHECK_EQ_STR(expected, cog_get_last_error());
    // Handle 0 logs nothing, which the harness would fail, and leaves the last error as it was.
    cog_legacy_node_set_sound_emitter((cog_legacy_node){}, (cog_voice){7});
    cog_legacy_node_set_sound_listener((cog_legacy_node){}, true);
    cog_legacy_node_set_sound_listener((cog_legacy_node){}, false);
    cog_scene_set_listener((cog_scene){}, (cog_entity){1, 1});
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_scene_destroy(scene);
}

TEST(cog_scene_set_listener_logs_a_stale_scene_and_an_entity_not_alive_in_its_world) {
    EXPECT_ERROR("cog_scene_set_listener: scene 0x");
    EXPECT_ERROR("cog_scene_set_listener: entity ");
    cog_world world = cog_world_create(), other = cog_world_create();
    cog_scene scene = cog_scene_create(world);
    // An entity of another world is not alive in this one.
    cog_command_buffer buffer = cog_world_get_command_buffer(other);
    cog_component transform = COG_TRANSFORM;
    cog_entity foreign;
    cog_command_buffer_create_entities(buffer, 1, &transform, (const void *[]){&(cog_transform){}}, 1, &foreign);
    cog_world_submit(other, buffer);
    cog_world_drain_buffers(other);
    char expected[128];
    snprintf(expected, sizeof expected,
             "cog_scene_set_listener: entity %u is not alive in the world of scene 0x%016llx",
             foreign.index, (unsigned long long)scene.id);
    cog_scene_set_listener(scene, foreign);
    CHECK_EQ_STR(expected, cog_get_last_error());
    // {0} gives up nothing it had, silently.
    cog_scene_set_listener(scene, (cog_entity){});
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_scene_destroy(scene);
    cog_scene_set_listener(scene, (cog_entity){});
    CHECK(strstr(cog_get_last_error(), "is stale"));
    cog_world_destroy(world);
    cog_world_destroy(other);
}

typedef struct scene_node {
    cog_scene scene;
    cog_legacy_node node;
} scene_node;

// The sound calls an item makes from a background job.
static bool set_sounds(void *payload, uint32_t) {
    const scene_node *made = payload;
    cog_legacy_node_set_sound_emitter(made->node, (cog_voice){7});
    cog_legacy_node_set_sound_listener(made->node, true);
    cog_scene_set_listener(made->scene, cog_scene_node_entity(made->node));
    return true;
}

TEST(sound_calls_from_a_background_job_do_nothing_and_log_it) {
    EXPECT_ERROR("cog_legacy_node_set_sound_emitter: scene and node calls do nothing in a background job");
    EXPECT_ERROR("cog_legacy_node_set_sound_listener: scene and node calls do nothing in a background job");
    EXPECT_ERROR("cog_scene_set_listener: scene and node calls do nothing in a background job");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    scene_node made = {scene, node};
    cog_job job = cog_job_run(set_sounds, &made, 1, COG_JOB_BACKGROUND);
    cog_job_wait(job);
    cog_job_release(job);
    CHECK_EQ_UINT(0, emitter_of(node));
    cog_scene_destroy(scene);
}

#include "../audio/mix.h"

constexpr float pi = 3.14159265358979323846f;

// The sound the voices play: a constant at level, mono, of sound_frames at the mix's rate.
constexpr uint32_t sound_frames = 1000;
constexpr float level = 0.5f;
static float samples[sound_frames];

static cog_sound constant(void) {
    for (uint32_t i = 0; i < sound_frames; i++) samples[i] = level;
    return decoded_from(wav_of(samples, sound_frames, 1));
}

// The scene the render callback prepares, unless it is left out.
static cog_scene scene;
static bool left_out;

static void prepare_scene(void *, cog_gfx_texture) {
    if (!left_out) cog_scene_prepare(scene);
}

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Runs body offscreen without an audio device, each render preparing the scene.
static void run_preparing(cog_test_fn body) {
    cog_on_render(prepare_scene, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true, .size = {64, 64}}, body,
                                 nullptr));
}

// Steps once, so the render prepares the scene, then renders 100 frames of the mix and checks them against left and
// right.
#define HEAR(left, right)                                                                                              \
    do {                                                                                                               \
        CHECK(cog_test_step());                                                                                        \
        render(100);                                                                                                   \
        for (uint32_t i_ = 0; i_ < 100; i_++) {                                                                        \
            CHECK_EQ_FLOAT(left, rendered[i_ * 2], 1e-6);                                                              \
            CHECK_EQ_FLOAT(right, rendered[i_ * 2 + 1], 1e-6);                                                         \
        }                                                                                                              \
    } while (0)

// The scene's world, and an entity of it made at once.
static cog_world world;

static void drain(cog_world in, cog_command_buffer buffer) {
    cog_world_submit(in, buffer);
    cog_world_drain_buffers(in);
}

// A node under parent, {0} for a root, at x, y, z.
static cog_entity make_in(cog_world in, cog_entity parent, float x, float y, float z) {
    static const cog_component components[] = {COG_NODE, COG_TRANSFORM};
    cog_node links = {.parent = parent};
    cog_transform transform = {{x, y, z}, cog_quat_identity(), {1, 1, 1}};
    cog_command_buffer buffer = cog_world_get_command_buffer(in);
    cog_entity entity;
    cog_command_buffer_create_entities(buffer, 1, components, (const void *[]){&links, &transform}, 2, &entity);
    drain(in, buffer);
    return entity;
}

static cog_entity make(cog_entity parent, float x, float y, float z) {
    return make_in(world, parent, x, y, z);
}

// Sets entity's component to value, or removes it for NULL, through a drain.
static void put(cog_entity entity, cog_component component, const void *value) {
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    if (value) cog_command_buffer_set_or_add(buffer, &entity, 1, component, value);
    else cog_command_buffer_remove(buffer, &entity, 1, component);
    drain(world, buffer);
}

static void place(cog_entity entity, float x, float y, float z) {
    ((cog_transform *)cog_entity_write(world, entity, COG_TRANSFORM))->position = (cog_vec3){x, y, z};
}

static void turn_half_round(cog_entity entity) {
    ((cog_transform *)cog_entity_write(world, entity, COG_TRANSFORM))->rotation =
        cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, pi);
}

static void hide(cog_entity entity) {
    put(entity, COG_VISIBILITY, &(cog_visibility){.visible = false, .layers = 1});
}

// entity's emitter's voice, 0 for none.
static uint64_t voice_of(cog_entity entity) {
    const cog_sound_emitter *emitter = cog_entity_read(world, entity, COG_SOUND_EMITTER);
    return emitter ? emitter->voice.id : 0;
}

// The listener entity at 5, 0, 5 and the emitter under a parent at 5, 0, 5, 2 to its right; a looping spatial voice on
// the emitter, played at the origin.
static cog_entity listener, parent, emitter;

static void make_scene(void) {
    world = cog_world_create();
    scene = cog_scene_create(world);
    listener = make((cog_entity){}, 5, 0, 5);
    cog_scene_set_listener(scene, listener);
    parent = make((cog_entity){}, 5, 0, 5);
    emitter = make(parent, 2, 0, 0);
    cog_voice voice = cog_sound_play(constant(), &(cog_voice_desc){.spatial = true, .loop = true});
    put(emitter, COG_SOUND_EMITTER, &(cog_sound_emitter){voice});
}

// ---- following: the falloff and the side, a turned listener, a scene not rendered, hidden entities

static void following(void) {
    make_scene();
    HEAR(0, level / 2);
    // Further away, by the entity or by its parent, the falloff lowers it: min / d.
    place(emitter, 4, 0, 0);
    HEAR(0, level / 4);
    place(parent, 11, 0, 5);
    HEAR(0, level / 10);
    // The listener entity turned half round, with no cog_set_listener, hears it on the left.
    turn_half_round(listener);
    HEAR(level / 10, 0);
    // Not rendered, the scene leaves the sound where it was, until it renders again.
    left_out = true;
    place(parent, 5, 0, 5);
    HEAR(level / 10, 0);
    HEAR(level / 10, 0);
    left_out = false;
    HEAR(level / 4, 0);
    // A hidden entity's sounds follow it all the same: visibility is drawing's.
    hide(parent);
    hide(listener);
    place(emitter, 2, 0, 0);
    HEAR(level / 2, 0);
}

BODY(following)

TEST_CHILD(follows) {
    run_preparing(body_following);
}

TEST(an_emitter_entity_and_the_listener_entity_move_the_sound_heard_each_time_their_scene_updates) {
    struct test_child child;
    SPAWN(follows, &child);
    check_child(&child);
}

// ---- removed: the voice and the listener keep their last places; another entity taking the listener

static void removing(void) {
    make_scene();
    HEAR(0, level / 2);
    // The emitter removed, its entity moves without the voice.
    put(emitter, COG_SOUND_EMITTER, nullptr);
    place(emitter, 4, 0, 0);
    HEAR(0, level / 2);
    // The listener given up, its entity turns without it.
    cog_scene_set_listener(scene, (cog_entity){});
    turn_half_round(listener);
    HEAR(0, level / 2);
    // Back on the listener entity, which now faces the other way.
    cog_scene_set_listener(scene, listener);
    HEAR(level / 2, 0);
    // Another entity takes the listener: the voice at 7, 0, 5 is 3 to the right of an entity at 4, 0, 5, and the
    // turned entity no longer counts.
    cog_entity other = make((cog_entity){}, 4, 0, 5);
    cog_scene_set_listener(scene, other);
    HEAR(0, level / 3);
    // The listener entity destroyed, the listener stays where it was.
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_command_buffer_destroy_entities(buffer, &other, 1);
    drain(world, buffer);
    turn_half_round(listener);
    HEAR(0, level / 3);
}

BODY(removing)

TEST_CHILD(removes) {
    run_preparing(body_removing);
}

TEST(after_the_emitter_or_the_listener_is_removed_the_voice_or_the_listener_keeps_its_last_place) {
    struct test_child child;
    SPAWN(removes, &child);
    check_child(&child);
}

// ---- a second scene taking the listener from the first

static void taking(void) {
    make_scene();
    HEAR(0, level / 2);
    // A second scene's entity at 1, 0, 5 takes the listener: the voice at 7, 0, 5 is 6 to its right, whatever the first
    // scene's listener entity does at its updates.
    cog_world elsewhere_world = cog_world_create();
    cog_scene elsewhere = cog_scene_create(elsewhere_world);
    cog_entity away = make_in(elsewhere_world, (cog_entity){}, 1, 0, 5);
    cog_scene_set_listener(elsewhere, away);
    cog_scene_update(elsewhere);
    turn_half_round(listener);
    HEAR(0, level / 6);
    // {0} on the first scene gives up nothing, since it no longer has it.
    cog_scene_set_listener(scene, (cog_entity){});
    HEAR(0, level / 6);
    // The first scene takes it back.
    cog_scene_set_listener(scene, listener);
    HEAR(level / 2, 0);
    // Destroyed while it has it, the second scene leaves the listener where it was.
    cog_scene_set_listener(elsewhere, away);
    cog_scene_update(elsewhere);
    HEAR(0, level / 6);
    cog_world_destroy(elsewhere_world);
    HEAR(0, level / 6);
}

BODY(taking)

TEST_CHILD(takes) {
    run_preparing(body_taking);
}

TEST(setting_the_listener_in_a_second_scene_takes_it_from_the_first) {
    struct test_child child;
    SPAWN(takes, &child);
    check_child(&child);
}

// ---- an emitter whose voice has ended is removed by the next update, logging nothing

static void ending(void) {
    world = cog_world_create();
    scene = cog_scene_create(world);
    cog_entity entity = make((cog_entity){}, 1, 0, 0);
    cog_voice voice = cog_sound_play(constant(), &(cog_voice_desc){.spatial = true});
    put(entity, COG_SOUND_EMITTER, &(cog_sound_emitter){voice});
    CHECK(cog_test_step());
    render(sound_frames + 100);
    CHECK(!cog_voice_is_playing(voice));
    CHECK_EQ_UINT(voice.id, voice_of(entity));
    // The harness fails any error logged.
    CHECK(cog_test_step());
    CHECK(cog_entity_is_alive(world, entity));
    CHECK(!cog_entity_read(world, entity, COG_SOUND_EMITTER));
}

BODY(ending)

TEST_CHILD(ends) {
    run_preparing(body_ending);
}

TEST(an_emitter_whose_voice_has_ended_is_gone_after_the_next_update_and_logs_nothing) {
    struct test_child child;
    SPAWN(ends, &child);
    check_child(&child);
}
