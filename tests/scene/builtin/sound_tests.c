// Sound emitters and the listener (api.md, scene; architecture.md, Scene, Threads and sound, and Audio):
// scene_api->set_listener's stale scenes, dead entities, handle 0 and background jobs, in this process; then, each in a
// child stepping an offscreen cog_test_run without an audio device, a looping spatial voice on an emitter entity heard
// through the mix as each update moves it and the listener entity: on the right, lowered by the falloff as the entity
// or its parent moves away, on the left once the listener entity turns half round, held while the scene is not
// updated, followed while hidden, held once the emitter or the listener is removed or the listener taken by another
// entity or another scene's; an emitter whose voice has ended left on its entity without a word, its created voice
// moved while silent and heard from its entity's place when played again, playing on once its entity is destroyed; and
// scene reaching audio through the registry, so an audio wrapped after the builtins sees its emitters move their voices
// and its listener entity set the listener.

#include "scene/builtin/scene.h"
#include "audio_calls.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- scene_api->set_listener: stale scenes, dead entities, handle 0 and background jobs

TEST(cog_scene_set_listener_logs_a_stale_scene_and_an_entity_not_alive_in_its_world) {
    EXPECT_ERROR("scene_api->set_listener: scene 0x");
    EXPECT_ERROR("scene_api->set_listener: entity ");
    cog_world world = ecs_api->world_create(), other = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    // An entity of another world is not alive in this one.
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(other);
    cog_component transform = scene_api->transform_component();
    cog_entity foreign;
    ecs_api->command_buffer_create_entities(buffer, 1, &transform, (const void *[]){&(cog_transform){}}, 1, &foreign);
    ecs_api->world_submit(other, buffer);
    ecs_api->world_drain_buffers(other);
    char expected[128];
    snprintf(expected, sizeof expected,
             "scene_api->set_listener: entity %u is not alive in the world of scene 0x%016llx",
             foreign.index, (unsigned long long)scene.id);
    scene_api->set_listener(scene, foreign);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    // {0} gives up nothing it had, silently.
    scene_api->set_listener(scene, (cog_entity){});
    CHECK_EQ_STR(expected, core_api->get_last_error());
    scene_api->destroy(scene);
    scene_api->set_listener(scene, (cog_entity){});
    CHECK(strstr(core_api->get_last_error(), "is stale"));
    // Handle 0 logs nothing, which the harness would fail, and leaves the last error as it was.
    scene_api->set_listener((cog_scene){}, (cog_entity){1, 1});
    CHECK(strstr(core_api->get_last_error(), "is stale"));
    ecs_api->world_destroy(world);
    ecs_api->world_destroy(other);
}

// The scene an item sets its listener of from a background job, to the entity {1, 1}.
static bool set_listener(void *payload, uint32_t) {
    scene_api->set_listener(*(cog_scene *)payload, (cog_entity){1, 1});
    return true;
}

TEST(cog_scene_set_listener_from_a_background_job_does_nothing_and_logs_it) {
    EXPECT_ERROR("scene_api->set_listener: scene calls do nothing in a background job");
    // The item's error is its own thread's last error, and any thread may run it, so the log alone is checked.
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_job job = core_api->job_run(set_listener, &scene, 1, COG_JOB_BACKGROUND);
    core_api->job_wait(job);
    core_api->job_release(job);
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

#include "../../audio/builtin/mix.h"

constexpr float pi = 3.14159265358979323846f;

// The sound the voices play: a constant at level, mono, of sound_frames at the mix's rate.
constexpr uint32_t sound_frames = 1000;
constexpr float level = 0.5f;
static float samples[sound_frames];

static cog_sound constant(void) {
    for (uint32_t i = 0; i < sound_frames; i++) samples[i] = level;
    return decoded_from(wav_of(samples, sound_frames, 1));
}

// The scene the render callback updates, unless it is left out.
static cog_scene scene;
static bool left_out;

static void update_scene(void *, cog_gfx_texture) {
    if (!left_out) scene_api->update(scene);
}

// A cog_test_run body running checks, whose CHECKs return from it.
#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// Runs body offscreen without an audio device, each render updating the scene.
static void run_updating(cog_test_fn body) {
    platform_api->on_render(update_scene, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true, .size = {64, 64}}, body,
                                 nullptr));
}

// Steps once, so the render updates the scene, then renders 100 frames of the mix and checks them against left and
// right.
#define HEAR(left, right)                                                                                              \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        render(100);                                                                                                   \
        for (uint32_t i_ = 0; i_ < 100; i_++) {                                                                        \
            CHECK_EQ_FLOAT(left, rendered[i_ * 2], 1e-6);                                                              \
            CHECK_EQ_FLOAT(right, rendered[i_ * 2 + 1], 1e-6);                                                         \
        }                                                                                                              \
    } while (0)

// The scene's world, and an entity of it made at once.
static cog_world world;

static void drain(cog_world in, cog_command_buffer buffer) {
    ecs_api->world_submit(in, buffer);
    ecs_api->world_drain_buffers(in);
}

// A node under parent, {0} for a root, at x, y, z.
static cog_entity make_in(cog_world in, cog_entity parent, float x, float y, float z) {
    const cog_component components[] = {scene_api->node_component(), scene_api->transform_component()};
    cog_node links = {.parent = parent};
    cog_transform transform = {{x, y, z}, cog_quat_identity(), {1, 1, 1}};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(in);
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, (const void *[]){&links, &transform}, 2, &entity);
    drain(in, buffer);
    return entity;
}

static cog_entity make(cog_entity parent, float x, float y, float z) {
    return make_in(world, parent, x, y, z);
}

// Sets entity's component to value, or removes it for NULL, through a drain.
static void put(cog_entity entity, cog_component component, const void *value) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    if (value) ecs_api->command_buffer_set_or_add(buffer, &entity, 1, component, value);
    else ecs_api->command_buffer_remove(buffer, &entity, 1, component);
    drain(world, buffer);
}

static void place(cog_entity entity, float x, float y, float z) {
    ((cog_transform *)ecs_api->entity_write(world, entity, scene_api->transform_component()))->position = (cog_vec3){x, y, z};
}

static void turn_half_round(cog_entity entity) {
    ((cog_transform *)ecs_api->entity_write(world, entity, scene_api->transform_component()))->rotation =
        cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, pi);
}

static void hide(cog_entity entity) {
    put(entity, scene_api->visibility_component(), &(cog_visibility){.visible = false, .layers = 1});
}

// entity's emitter's voice, 0 for none.
static uint64_t voice_of(cog_entity entity) {
    const cog_sound_emitter *emitter = ecs_api->entity_read(world, entity, scene_api->sound_emitter_component());
    return emitter ? emitter->voice.id : 0;
}

// The listener entity at 5, 0, 5 and the emitter under a parent at 5, 0, 5, 2 to its right; a looping spatial voice on
// the emitter, played at the origin.
static cog_entity listener, parent, emitter;

static void make_scene(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    listener = make((cog_entity){}, 5, 0, 5);
    scene_api->set_listener(scene, listener);
    parent = make((cog_entity){}, 5, 0, 5);
    emitter = make(parent, 2, 0, 0);
    cog_voice voice = audio_api->sound_play(constant(), &(cog_voice_desc){.spatial = true, .loop = true});
    put(emitter, scene_api->sound_emitter_component(), &(cog_sound_emitter){voice});
}

// ---- following: the falloff and the side, a turned listener, a scene not updated, hidden entities

static void following(void) {
    make_scene();
    HEAR(0, level / 2);
    // Further away, by the entity or by its parent, the falloff lowers it: min / d.
    place(emitter, 4, 0, 0);
    HEAR(0, level / 4);
    place(parent, 11, 0, 5);
    HEAR(0, level / 10);
    // The listener entity turned half round, with no audio_api->set_listener, hears it on the left.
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
    cog_plugin_register_builtins();
    test_get_apis();
    run_updating(body_following);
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
    put(emitter, scene_api->sound_emitter_component(), nullptr);
    place(emitter, 4, 0, 0);
    HEAR(0, level / 2);
    // The listener given up, its entity turns without it.
    scene_api->set_listener(scene, (cog_entity){});
    turn_half_round(listener);
    HEAR(0, level / 2);
    // Back on the listener entity, which now faces the other way.
    scene_api->set_listener(scene, listener);
    HEAR(level / 2, 0);
    // Another entity takes the listener: the voice at 7, 0, 5 is 3 to the right of an entity at 4, 0, 5, and the
    // turned entity no longer counts.
    cog_entity other = make((cog_entity){}, 4, 0, 5);
    scene_api->set_listener(scene, other);
    HEAR(0, level / 3);
    // The listener entity destroyed, the listener stays where it was.
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &other, 1);
    drain(world, buffer);
    turn_half_round(listener);
    HEAR(0, level / 3);
}

BODY(removing)

TEST_CHILD(removes) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_updating(body_removing);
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
    cog_world elsewhere_world = ecs_api->world_create();
    cog_scene elsewhere = scene_api->create(elsewhere_world);
    cog_entity away = make_in(elsewhere_world, (cog_entity){}, 1, 0, 5);
    scene_api->set_listener(elsewhere, away);
    scene_api->update(elsewhere);
    turn_half_round(listener);
    HEAR(0, level / 6);
    // {0} on the first scene gives up nothing, since it no longer has it.
    scene_api->set_listener(scene, (cog_entity){});
    HEAR(0, level / 6);
    // The first scene takes it back.
    scene_api->set_listener(scene, listener);
    HEAR(level / 2, 0);
    // Destroyed while it has it, the second scene leaves the listener where it was.
    scene_api->set_listener(elsewhere, away);
    scene_api->update(elsewhere);
    HEAR(0, level / 6);
    scene_api->destroy(elsewhere);
    ecs_api->world_destroy(elsewhere_world);
    HEAR(0, level / 6);
}

BODY(taking)

TEST_CHILD(takes) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_updating(body_taking);
}

TEST(setting_the_listener_in_a_second_scene_takes_it_from_the_first) {
    struct test_child child;
    SPAWN(takes, &child);
    check_child(&child);
}

// ---- an emitter whose voice has ended stays, logging nothing; its created voice moves while silent, and plays on once
// its entity is destroyed

static void ending(void) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    // The listener stays at the origin, facing -Z: an entity at 2, 0, 0 is heard on the right at half its level.
    cog_entity entity = make((cog_entity){}, 2, 0, 0);
    cog_voice voice = audio_api->voice_create(constant(), &(cog_voice_desc){.spatial = true});
    put(entity, scene_api->sound_emitter_component(), &(cog_sound_emitter){voice});
    HEAR(0, 0);
    audio_api->voice_play(voice);
    HEAR(0, level / 2);
    render(sound_frames);
    CHECK(!audio_api->voice_is_playing(voice));
    // The harness fails any error logged.
    CHECK(platform_api->test_step());
    CHECK(ecs_api->entity_is_alive(world, entity));
    CHECK_EQ_UINT(voice.id, voice_of(entity));
    // Moved while it is silent, it is heard from its entity's new place when played again.
    place(entity, 4, 0, 0);
    CHECK(platform_api->test_step());
    audio_api->voice_play(voice);
    HEAR(0, level / 4);
    // Its entity destroyed, it plays on where it was, for the game to stop.
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &entity, 1);
    drain(world, buffer);
    HEAR(0, level / 4);
    CHECK(audio_api->voice_is_playing(voice));
    audio_api->voice_destroy(voice);
    HEAR(0, 0);
}

BODY(ending)

TEST_CHILD(ends) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_updating(body_ending);
}

TEST(an_emitter_whose_voice_has_ended_stays_on_its_entity_and_its_created_voice_played_again_is_heard_from_there) {
    struct test_child child;
    SPAWN(ends, &child);
    check_child(&child);
}

// ---- through the registry: an audio wrapped after the builtins sees the emitters move their voices

static void moving_through_a_counting_audio(void) {
    make_scene();
    // The first update moves the emitter's voice to its entity's world position, 7, 0, 5, and sets the listener.
    HEAR(0, level / 2);
    CHECK_EQ_INT(1, TEST_AUDIO_CALLS(voice_set_position));
    CHECK_EQ_UINT(voice_of(emitter), test_audio_calls.moved.id);
    CHECK_EQ_FLOAT(7, test_audio_calls.moved_to.x, 1e-6);
    CHECK_EQ_FLOAT(0, test_audio_calls.moved_to.y, 1e-6);
    CHECK_EQ_FLOAT(5, test_audio_calls.moved_to.z, 1e-6);
    int64_t listened = TEST_AUDIO_CALLS(set_listener);
    CHECK(listened >= 1);
    // Still, the emitter sends its voice nothing, while the listener entity sets the listener at each update.
    HEAR(0, level / 2);
    CHECK_EQ_INT(1, TEST_AUDIO_CALLS(voice_set_position));
    CHECK_EQ_INT(listened + 1, TEST_AUDIO_CALLS(set_listener));
    // Moved, its voice follows it, through the wrapper.
    place(emitter, 4, 0, 0);
    HEAR(0, level / 4);
    CHECK_EQ_INT(2, TEST_AUDIO_CALLS(voice_set_position));
    CHECK_EQ_FLOAT(9, test_audio_calls.moved_to.x, 1e-6);
}

BODY(moving_through_a_counting_audio)

TEST_CHILD(moves_through_a_counting_audio) {
    test_compose_counting_audio();
    run_updating(body_moving_through_a_counting_audio);
}

TEST(an_audio_wrapped_after_the_builtins_sees_the_scenes_emitters_move_their_voices_and_its_listener_entity_set_it) {
    struct test_child child;
    SPAWN(moves_through_a_counting_audio, &child);
    check_child(&child);
}
