// Decoders of a game's own (api.md, decoder; architecture.md, Decoders): the order they are asked in, before cog's, each
// answer and what follows it, and what a decoder keeps from its first call to its release. The formats are the tests'
// own, told by a letter, so that nothing decodes, and each test runs in a child that registers its decoders itself.

#include "decoder/reads.h"
#include "gfx/images.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// ---- Refused

static cog_decoder_answer take_nothing(void *, cog_bytes, cog_decoded_image *) {
    return COG_DECODER_NOT_MINE;
}

TEST(a_decoder_with_no_name_or_no_read_is_refused_at_the_call) {
    EXPECT_ERROR("cog_decoder_register_image: decoder is NULL");
    EXPECT_ERROR("cog_decoder_register_image: decoder->name is NULL");
    EXPECT_ERROR("cog_decoder_register_image: decoder->read is NULL");
    cog_decoder_register_image(nullptr);
    CHECK_EQ_STR("cog_decoder_register_image: decoder is NULL", core_api->get_last_error());
    cog_decoder_register_image(&(cog_image_decoder){.read = take_nothing});
    cog_decoder_register_image(&(cog_image_decoder){.name = "A"});
}

// ---- A decoder of the tests' own

// Takes a file starting with letter, answering working times times, then as it ends; counts what it is called for.
typedef struct letter_decoder {
    char letter;
    int working;
    cog_decoder_answer end;
    const char *why;
    uint8_t grey; // its one pixel's
    int reads, releases, states;
} letter_decoder;

static cog_decoder_answer read_letter(void *payload, cog_bytes file, cog_decoded_image *image) {
    letter_decoder *decoder = payload;
    decoder->reads++;
    if (*(const char *)file.ptr != decoder->letter) return COG_DECODER_NOT_MINE;
    if (!image->state) {
        decoder->states++;
        image->state = core_api->alloc(sizeof(int));
        *(int *)image->state = decoder->working;
    }
    int *left = image->state;
    if (*left > 0) {
        --*left;
        return COG_DECODER_WORKING;
    }
    image->size = (cog_size){1, 1};
    image->format = COG_GFX_FORMAT_RGBA8;
    image->mip_count = 1;
    image->data_size = 4;
    image->data = core_api->alloc(4);
    memcpy(image->data, (uint8_t[]){decoder->grey, decoder->grey, decoder->grey, 255}, 4);
    if (decoder->why) snprintf(image->why, sizeof image->why, "%s", decoder->why);
    return decoder->end;
}

static void release_letter(void *payload, cog_decoded_image *image) {
    letter_decoder *decoder = payload;
    decoder->releases++;
    if (image->state) decoder->states--;
    core_api->free(image->state);
}

static void register_letter(letter_decoder *decoder) {
    // Copied, so its own may go.
    cog_image_decoder given = {.name = "LETTER", .payload = decoder, .read = read_letter, .release = release_letter};
    cog_decoder_register_image(&given);
    memset(&given, 0, sizeof given);
}

// ---- The order

TEST_CHILD(asks_own_first) {
    compose_core();
    static letter_decoder other = {.letter = 'B', .end = COG_DECODER_DONE};
    static letter_decoder first = {.letter = 'A', .end = COG_DECODER_DONE, .grey = 1};
    static letter_decoder second = {.letter = 'A', .end = COG_DECODER_DONE, .grey = 2};
    // The first byte of a PNG, whose decoder of cog's is registered before it.
    static letter_decoder png = {.letter = (char)0x89, .end = COG_DECODER_DONE, .grey = 3};
    cog_decoder_register_builtins();
    register_letter(&other);
    register_letter(&first);
    register_letter(&second);
    register_letter(&png);

    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_image((cog_bytes){"A", 1}, &image));
    CHECK_EQ_INT(1, image.data[0]);
    CHECK_EQ_INT(1, other.reads);
    CHECK_EQ_INT(0, second.reads);
    cog_decoder_release_image(&image);

    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_image(COG_BYTES(dot_png), &image));
    CHECK_EQ_INT(3, image.data[0]);
    CHECK_EQ_INT(0, image.browser_image);
    cog_decoder_release_image(&image);

    // None of them takes a JPEG, so cog's does.
    CHECK_EQ_INT(COG_DECODER_DONE, read_until_answered(COG_BYTES(dot_jpg), &image));
    cog_decoder_release_image(&image);
    CHECK_EQ_INT(0, first.states + png.states);
}

TEST(the_games_own_decoders_are_asked_before_cogs_in_the_order_registered) {
    SPAWN_SILENT(asks_own_first);
}

// ---- Still working

TEST_CHILD(waits_for_a_decoder) {
    compose_core();
    static letter_decoder other = {.letter = 'B', .end = COG_DECODER_DONE};
    static letter_decoder slow = {.letter = 'A', .working = 3, .end = COG_DECODER_DONE, .grey = 7};
    register_letter(&other);
    register_letter(&slow);
    cog_decoded_image image = {}, beside = {};
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_image((cog_bytes){"A", 1}, &image));
        CHECK(!cog_decoder_take_pixels(&image));
        // Another read of the same decoder keeps its own state.
        CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_image((cog_bytes){"A", 1}, &beside));
    }
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_image((cog_bytes){"A", 1}, &image));
    CHECK_EQ_INT(7, image.data[0]);
    CHECK(cog_decoder_take_pixels(&image));
    // Asked again, the read went straight to the decoder working: the one before it was asked once for each image.
    CHECK_EQ_INT(2, other.reads);
    CHECK_EQ_INT(0, slow.releases);
    cog_decoder_release_image(&image);
    CHECK_EQ_INT(1, slow.releases);

    // Given up while it works.
    cog_decoder_release_image(&beside);
    CHECK_EQ_INT(2, slow.releases);
    CHECK_EQ_INT(0, slow.states);
    // Released already, and all zero: nothing more is.
    cog_decoder_release_image(&image);
    CHECK_EQ_INT(2, slow.releases);
}

TEST(a_decoder_still_working_is_asked_again_alone_with_its_state_until_done_or_given_up) {
    SPAWN_SILENT(waits_for_a_decoder);
}

// ---- Broken

TEST_CHILD(ends_on_a_broken_file) {
    compose_core();
    static letter_decoder broken = {.letter = 'A', .working = 1, .end = COG_DECODER_BROKEN, .why = "its tiles overlap"};
    static letter_decoder next = {.letter = 'A', .end = COG_DECODER_DONE};
    static letter_decoder silent = {.letter = 'C', .end = COG_DECODER_BROKEN};
    register_letter(&broken);
    register_letter(&next);
    register_letter(&silent);
    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_image((cog_bytes){"A", 1}, &image));
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_image((cog_bytes){"A", 1}, &image));
    CHECK_EQ_STR("its tiles overlap", image.why);
    CHECK_EQ_INT(0, next.reads);
    CHECK_EQ_INT(1, broken.releases);
    CHECK_EQ_INT(0, broken.states);
    CHECK(!image.data && !image.state && !image.decoder && !image.size.w && !image.data_size);
    cog_decoder_release_image(&image);
    CHECK_EQ_INT(1, broken.releases);
    CHECK_EQ_STR("", image.why);

    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_image((cog_bytes){"C", 1}, &image));
    CHECK_EQ_STR("the LETTER does not decode", image.why);
    cog_decoder_release_image(&image);

    // Its reason is its own, never one an earlier call left.
    silent.working = 1;
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_image((cog_bytes){"C", 1}, &image));
    CHECK(!cog_decoder_take_pixels(&image));
    CHECK_EQ_STR("there is no image to take pixels from", image.why);
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_image((cog_bytes){"C", 1}, &image));
    CHECK_EQ_STR("the LETTER does not decode", image.why);
    // No call failed: the answer and its reason are the caller's.
    CHECK_EQ_STR("", core_api->get_last_error());
}

TEST(a_broken_file_ends_the_search_with_the_decoders_reason_its_state_let_go) {
    SPAWN_SILENT(ends_on_a_broken_file);
}

TEST_CHILD(disowns_a_file_late) {
    compose_core();
    static letter_decoder fickle = {.letter = 'A', .working = 1, .end = COG_DECODER_NOT_MINE};
    static letter_decoder next = {.letter = 'A', .end = COG_DECODER_DONE};
    register_letter(&fickle);
    register_letter(&next);
    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_WORKING, cog_decoder_read_image((cog_bytes){"A", 1}, &image));
    CHECK_EQ_INT(COG_DECODER_BROKEN, cog_decoder_read_image((cog_bytes){"A", 1}, &image));
    CHECK_EQ_STR("the LETTER does not decode", image.why);
    CHECK_EQ_INT(0, next.reads);
    CHECK_EQ_INT(1, fickle.releases);
    CHECK_EQ_INT(0, fickle.states);
}

TEST(a_file_a_decoder_disowns_once_it_has_worked_on_it_is_broken_its_state_let_go) {
    SPAWN_SILENT(disowns_a_file_late);
}

// ---- A decoder that keeps nothing

static cog_decoder_answer read_one_pixel(void *, cog_bytes, cog_decoded_image *image) {
    image->size = (cog_size){1, 1};
    image->format = COG_GFX_FORMAT_RGBA8;
    image->mip_count = 1;
    image->data_size = 4;
    image->data = core_api->alloc(4);
    return COG_DECODER_DONE;
}

TEST_CHILD(reads_without_a_release) {
    // Before core, as a game may.
    cog_decoder_register_image(&(cog_image_decoder){.name = "PIXEL", .read = read_one_pixel});
    compose_core();
    cog_decoded_image image = {};
    CHECK_EQ_INT(COG_DECODER_DONE, cog_decoder_read_image((cog_bytes){"A", 1}, &image));
    CHECK(cog_decoder_take_pixels(&image));
    cog_decoder_release_image(&image);
    CHECK(!image.data && !image.decoder);
}

TEST(a_decoder_registered_before_core_with_no_release_reads_and_is_released) {
    SPAWN_SILENT(reads_without_a_release);
}
