// Sound emitters and the listener (api.md, scene; architecture.md, Scene, Threads and sound, and Audio): the emitter
// record set and removed, stale nodes, handle 0 and node calls from a background job, in this process; then, each in a
// child stepping an offscreen cog_test_run without an audio device, a looping spatial voice on an emitter node heard
// through the mix as each prepare moves it and the listener to their nodes: on the right, lowered by the falloff as the
// node or its parent moves away, on the left once the listener node turns half round, held while the scene is not
// rendered, held once the emitter or the listener is removed or the listener taken by another node, and an emitter
// whose voice has ended dropped without a word.

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>

// ---- the record, stale nodes, handle 0 and background jobs

// node's emitter's voice, 0 for none.
static uint64_t emitter_of(cog_legacy_node node) {
    const cog_sound_emitter *emitter = cog_scene_node_read(node, COG_SOUND_EMITTER);
    return emitter ? emitter->voice.id : 0;
}

TEST(an_emitter_holds_the_voice_set_and_voice_0_removes_it) {
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    CHECK_EQ_UINT(0, emitter_of(node));
    cog_legacy_node_set_sound_emitter(node, (cog_voice){7});
    CHECK_EQ_UINT(7, emitter_of(node));
    cog_legacy_node_set_sound_emitter(node, (cog_voice){9});
    CHECK_EQ_UINT(9, emitter_of(node));
    CHECK_EQ_UINT(1, cog_scene_get_table(scene, COG_SCENE_EMITTER, "test")->count);
    cog_legacy_node_set_sound_emitter(node, (cog_voice){});
    CHECK_EQ_UINT(0, emitter_of(node));
    CHECK_EQ_UINT(0, cog_scene_get_table(scene, COG_SCENE_EMITTER, "test")->count);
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
    CHECK_EQ_STR(expected, cog_get_last_error());
    cog_scene_destroy(scene);
}

// The node calls an item makes from a background job.
static bool set_sounds(void *payload, uint32_t) {
    cog_legacy_node node = *(cog_legacy_node *)payload;
    cog_legacy_node_set_sound_emitter(node, (cog_voice){7});
    cog_legacy_node_set_sound_listener(node, true);
    return true;
}

TEST(sound_node_calls_from_a_background_job_do_nothing_and_log_it) {
    EXPECT_ERROR("cog_legacy_node_set_sound_emitter: scene and node calls do nothing in a background job");
    EXPECT_ERROR("cog_legacy_node_set_sound_listener: scene and node calls do nothing in a background job");
    cog_scene scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_job job = cog_job_run(set_sounds, &node, 1, COG_JOB_BACKGROUND);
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

static void place(cog_legacy_node node, float x, float y, float z) {
    cog_legacy_node_set_transform(node, (cog_vec3){x, y, z}, cog_quat_identity(), (cog_vec3){1, 1, 1});
}

static void turn_half_round(cog_legacy_node node) {
    cog_legacy_node_set_transform(node, cog_legacy_node_get_position(node), cog_quat_from_axis_angle((cog_vec3){0, 1, 0}, pi),
                           (cog_vec3){1, 1, 1});
}

// The listener node at 5, 0, 5 and the emitter under a parent at 5, 0, 5, 2 to its right; a looping spatial voice on
// the emitter, played at the origin.
static cog_legacy_node listener, parent, emitter;

static void make_scene(void) {
    scene = cog_scene_create(cog_world_create());
    listener = cog_legacy_node_create(scene, (cog_legacy_node){});
    place(listener, 5, 0, 5);
    cog_legacy_node_set_sound_listener(listener, true);
    parent = cog_legacy_node_create(scene, (cog_legacy_node){});
    place(parent, 5, 0, 5);
    emitter = cog_legacy_node_create(scene, parent);
    place(emitter, 2, 0, 0);
    cog_voice voice = cog_sound_play(constant(), &(cog_voice_desc){.spatial = true, .loop = true});
    cog_legacy_node_set_sound_emitter(emitter, voice);
}

// ---- following: the falloff and the side, a turned listener, a scene not rendered, hidden nodes

static void following(void) {
    make_scene();
    HEAR(0, level / 2);
    // Further away, by the node or by its parent, the falloff lowers it: min / d.
    place(emitter, 4, 0, 0);
    HEAR(0, level / 4);
    place(parent, 11, 0, 5);
    HEAR(0, level / 10);
    // The listener node turned half round, with no cog_set_listener, hears it on the left.
    turn_half_round(listener);
    HEAR(level / 10, 0);
    // Not rendered, the scene leaves the sound where it was, until it renders again.
    left_out = true;
    place(parent, 5, 0, 5);
    HEAR(level / 10, 0);
    HEAR(level / 10, 0);
    left_out = false;
    HEAR(level / 4, 0);
    // A hidden node's sounds follow it all the same: visibility is drawing's.
    cog_legacy_node_set_visible(parent, false);
    cog_legacy_node_set_visible(listener, false);
    place(emitter, 2, 0, 0);
    HEAR(level / 2, 0);
}

BODY(following)

TEST_CHILD(follows) {
    run_preparing(body_following);
}

TEST(an_emitter_node_and_the_listener_node_move_the_sound_heard_each_time_their_scene_renders) {
    struct test_child child;
    SPAWN(follows, &child);
    check_child(&child);
}

// ---- removed: the voice and the listener keep their last places; another node, or another scene's, taking the
// listener

static void removing(void) {
    make_scene();
    HEAR(0, level / 2);
    // The emitter removed, its node moves without the voice.
    cog_legacy_node_set_sound_emitter(emitter, (cog_voice){});
    place(emitter, 4, 0, 0);
    HEAR(0, level / 2);
    // The listener removed, its node turns without it; false on a node that is not the listener changes nothing.
    cog_legacy_node_set_sound_listener(listener, false);
    cog_legacy_node_set_sound_listener(parent, false);
    turn_half_round(listener);
    HEAR(0, level / 2);
    // Back on the listener, which now faces the other way.
    cog_legacy_node_set_sound_listener(listener, true);
    HEAR(level / 2, 0);
    // Another node takes the listener, from wherever it was: the voice at 7, 0, 5 is 3 to the right of a node at
    // 4, 0, 5, and the turned node no longer counts.
    cog_legacy_node other = cog_legacy_node_create(scene, (cog_legacy_node){});
    place(other, 4, 0, 5);
    cog_legacy_node_set_sound_listener(other, true);
    HEAR(0, level / 3);
    cog_legacy_node_set_sound_listener(listener, false);
    HEAR(0, level / 3);
    // A node of a scene not rendered takes it and holds it where it was; destroyed, it lets it go, where it was.
    cog_scene elsewhere = cog_scene_create(cog_world_create());
    cog_legacy_node away = cog_legacy_node_create(elsewhere, (cog_legacy_node){});
    place(away, 100, 0, 5);
    cog_legacy_node_set_sound_listener(away, true);
    HEAR(0, level / 3);
    cog_scene_destroy(elsewhere);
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

// ---- an emitter whose voice has ended is dropped, logging nothing

static void ending(void) {
    scene = cog_scene_create(cog_world_create());
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    place(node, 1, 0, 0);
    cog_voice voice = cog_sound_play(constant(), &(cog_voice_desc){.spatial = true});
    cog_legacy_node_set_sound_emitter(node, voice);
    CHECK(cog_test_step());
    render(sound_frames + 100);
    CHECK(!cog_voice_is_playing(voice));
    CHECK_EQ_UINT(voice.id, emitter_of(node));
    // The harness fails any error logged.
    CHECK(cog_test_step());
    CHECK_EQ_UINT(0, emitter_of(node));
    CHECK_EQ_UINT(0, cog_scene_get_table(scene, COG_SCENE_EMITTER, "test")->count);
}

BODY(ending)

TEST_CHILD(ends) {
    run_preparing(body_ending);
}

TEST(an_emitter_whose_voice_has_ended_is_dropped_and_logs_nothing) {
    struct test_child child;
    SPAWN(ends, &child);
    check_child(&child);
}
