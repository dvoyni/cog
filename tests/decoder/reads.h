// What the decoders' tests share: a read made until it is answered, on the web while the browser decodes, and a child
// that composes core alone and the decoders it registers itself, and must write nothing.

#pragma once

#include "allocations.h"
#include "cog.h"
#include "test.h"

#if defined(__wasm__)
// cog.js's: suspends the program through JSPI until the browser's next animation frame.
[[clang::import_module("cog"), clang::import_name("wait_for_frame")]] void test_wait_for_browser(void);
#else
static inline void test_wait_for_browser(void) {}
#endif

// Reads file into image, asking again while the browser decodes it.
static inline cog_decoder_answer read_until_answered(cog_bytes file, cog_decoded_image *image) {
    cog_decoder_answer answer;
    while ((answer = cog_decoder_read_image(file, image)) == COG_DECODER_WORKING) test_wait_for_browser();
    return answer;
}

// Reads file whole into sound, asking again while a decoder works.
static inline cog_decoder_answer read_sound_until_answered(cog_bytes file, cog_decoded_sound *sound) {
    cog_decoder_answer answer;
    while ((answer = cog_decoder_read_sound(file, sound)) == COG_DECODER_WORKING) test_wait_for_browser();
    return answer;
}

// Reads the next frames of stream, up to frames of them, asking again while its decoder works.
static inline cog_decoder_answer read_stream_until_answered(cog_sound_stream *stream, float *out, uint32_t frames,
                                                            uint32_t *out_frames) {
    cog_decoder_answer answer;
    while ((answer = cog_decoder_read_stream(stream, out, frames, out_frames)) == COG_DECODER_WORKING)
        test_wait_for_browser();
    return answer;
}

// A child's composition: core alone, which is all a read needs.
static inline void compose_core(void) {
    cog_core_builtin_register();
    test_get_apis();
}

// The same, counting what core allocates.
static inline void compose_counting_core(void) {
    cog_core_builtin_register();
    cog_api_register(COG_CORE_API, test_allocations_core, nullptr);
    test_get_apis();
}

// One whose jobs and test run do: the headless builtins.
static inline void compose_headless(void) {
    test_register_headless();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
}

// Runs the TEST_CHILD name, which fails the test by writing anything or by its exit code.
#define SPAWN_SILENT(name)                                                                                             \
    do {                                                                                                               \
        struct test_child child_;                                                                                      \
        SPAWN(name, &child_);                                                                                          \
        CHECK_EQ_STR("", child_.output);                                                                               \
        CHECK_EQ_INT(0, child_.exit_code);                                                                             \
    } while (0)
