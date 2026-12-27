// Headless audio's sounds: read for their lengths and then holding neither samples nor file, decoded or streamed; and
// the loaders its plugin registers, builtin's (architecture.md, Headless audio).

#include "audio/builtin/base/base.h"
#include "core/builtin/core.h"
#include "../sounds.h"
#include "cog.h"
#include "run.h"
#include "test.h"

static void check_letting_go(void) {
    float samples[1000] = {};
    for (uint32_t stream = 0; stream < 2; stream++) {
        cog_sound sound = created_from(wav_of(samples, 1000, 1), stream);
        CHECK_EQ_INT(COG_RESOURCE_READY, audio_api->sound_get_state(sound));
        CHECK_EQ_FLOAT(1000.0 / rate, audio_api->sound_get_duration(sound), 1e-6);
        // A step on, so the job that read it has ended.
        CHECK(platform_api->test_step());
        cog_resource_state state;
        cog_audio_sound *held = cog_audio_sound_take(sound.id, nullptr, &state);
        CHECK(held);
        CHECK(!held->frames);
        CHECK(!held->file);
        CHECK_EQ_UINT(0, held->buffer);
        cog_audio_sound_drop(held);
    }
}

TEST_CHILD(lets_go_of_headless_samples) {
    run_with_audio(cog_audio_headless_register, &(cog_test_desc){}, nullptr, check_letting_go);
}

TEST(a_headless_sound_ready_with_its_length_holds_neither_its_samples_nor_its_file) {
    struct test_child child;
    SPAWN(lets_go_of_headless_samples, &child);
    check_child(&child);
}

TEST_CHILD(registers_builtins_loaders) {
    static const char *const names[] = {"a.opus", "a.ogg", "a.mp3", "a.wav"};
    static const char *const patterns[] = {"*.opus", "*.ogg", "*.mp3", "*.wav"};
    cog_loader builtins[4], loader;
    char tie[256] = "";
    cog_core_builtin_register();
    cog_platform_builtin_register();
    test_get_apis();
    cog_audio_register_loaders(); // as builtin's register function does
    for (size_t i = 0; i < 4; i++) {
        CHECK(cog_match_loader(names[i], &builtins[i], tie, sizeof tie));
        core_api->loader_register(patterns[i], COG_LOADER_READ_FILE, nullptr, nullptr);
        CHECK(cog_match_loader(names[i], &loader, tie, sizeof tie));
        CHECK(loader.fn == cog_data_load);
    }
    cog_audio_headless_register();
    for (size_t i = 0; i < 4; i++) {
        CHECK(cog_match_loader(names[i], &loader, tie, sizeof tie));
        CHECK(loader.fn == builtins[i].fn);
        CHECK_EQ_UINT(COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, loader.flags);
    }
}

TEST(headless_audio_registers_the_loaders_builtin_audio_does) {
    struct test_child child;
    SPAWN(registers_builtins_loaders, &child);
    check_child(&child);
}
