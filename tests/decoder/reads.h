// What the decoders' tests share: a read made until it is answered, on the web while the browser decodes, and a child
// that composes core alone and the decoders it registers itself, and must write nothing.

#pragma once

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

// A child's composition: core alone, which is all a read needs.
static inline void compose_core(void) {
    cog_core_builtin_register();
    test_get_apis();
}

// Runs the TEST_CHILD name, which fails the test by writing anything or by its exit code.
#define SPAWN_SILENT(name)                                                                                             \
    do {                                                                                                               \
        struct test_child child_;                                                                                      \
        SPAWN(name, &child_);                                                                                          \
        CHECK_EQ_STR("", child_.output);                                                                               \
        CHECK_EQ_INT(0, child_.exit_code);                                                                             \
    } while (0)
