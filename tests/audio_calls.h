// An audio wrapper counting some of the calls made of audio, for a test that composes it after the builtins in a child,
// as a game's plugin wraps an api (architecture.md, Plugins): it wraps the registered audio and passes every call on, so
// it sees audio's loaders, scene and cog_test_run's loop reach audio through the registry.

#pragma once

#include "test.h"

#include "cog.h"

// The calls the wrapper saw since the child composed it, counted atomically, since loaders run on workers; and the
// voice and position of the last voice_set_position, the main thread's, as scene's updates are, and whether the last
// start asked for a device, the main thread's, as the loop's start is.
static struct test_audio_calls {
    int64_t sound_create, voice_set_position, set_listener, start, stop, suspend, resume;
    cog_voice moved;
    cog_vec3 moved_to;
    bool started_with_device;
} test_audio_calls;

static const cog_audio_api *test_audio_calls_wrapped;
static cog_audio_api test_audio_calls_api;

#define TEST_AUDIO_CALLS_COUNT(field) __atomic_add_fetch(&test_audio_calls.field, 1, __ATOMIC_RELAXED)

static cog_sound test_audio_calls_sound_create(cog_resource res, cog_bytes data, bool stream) {
    TEST_AUDIO_CALLS_COUNT(sound_create);
    return test_audio_calls_wrapped->sound_create(res, data, stream);
}

static void test_audio_calls_voice_set_position(cog_voice voice, cog_vec3 position) {
    TEST_AUDIO_CALLS_COUNT(voice_set_position);
    test_audio_calls.moved = voice;
    test_audio_calls.moved_to = position;
    test_audio_calls_wrapped->voice_set_position(voice, position);
}

static void test_audio_calls_set_listener(cog_vec3 position, cog_quat orientation) {
    TEST_AUDIO_CALLS_COUNT(set_listener);
    test_audio_calls_wrapped->set_listener(position, orientation);
}

static void test_audio_calls_start(bool device) {
    TEST_AUDIO_CALLS_COUNT(start);
    test_audio_calls.started_with_device = device;
    test_audio_calls_wrapped->start(device);
}

static void test_audio_calls_stop(void) {
    TEST_AUDIO_CALLS_COUNT(stop);
    test_audio_calls_wrapped->stop();
}

static void test_audio_calls_suspend(void) {
    TEST_AUDIO_CALLS_COUNT(suspend);
    test_audio_calls_wrapped->suspend();
}

static void test_audio_calls_resume(void) {
    TEST_AUDIO_CALLS_COUNT(resume);
    test_audio_calls_wrapped->resume();
}

// The API constructor: current with those calls counted, at current's version.
static void *test_audio_calls_audio(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    test_audio_calls_wrapped = (const cog_audio_api *)current;
    test_audio_calls_api = *test_audio_calls_wrapped;
    test_audio_calls_api.sound_create = test_audio_calls_sound_create;
    test_audio_calls_api.voice_set_position = test_audio_calls_voice_set_position;
    test_audio_calls_api.set_listener = test_audio_calls_set_listener;
    test_audio_calls_api.start = test_audio_calls_start;
    test_audio_calls_api.stop = test_audio_calls_stop;
    test_audio_calls_api.suspend = test_audio_calls_suspend;
    test_audio_calls_api.resume = test_audio_calls_resume;
    return &test_audio_calls_api;
}

// A child's composition: the builtins, then the counting audio, and the apis filled.
static inline void test_compose_counting_audio(void) {
    cog_plugin_register_builtins();
    cog_api_register(COG_AUDIO_API, test_audio_calls_audio, nullptr);
    test_get_apis();
}

// How many calls of field the wrapper has seen.
#define TEST_AUDIO_CALLS(field) __atomic_load_n(&test_audio_calls.field, __ATOMIC_RELAXED)
