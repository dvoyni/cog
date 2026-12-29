// The limit of memory images decode within (api.md, Images; architecture.md, Graphics, Resources), each in a child
// stepping an offscreen cog_test_run, through a decoder of the test's own that is still working until the test lets it
// end: images begin in the order they were made, within the limit by their headers' sizes, each once the one before it
// is uploaded, in that same step; one too large alone, and with a limit of 0 one at a time; the limit changed; one no
// header tells of counted by what it took; an array's images one by one; and every way an image can go giving its room
// back, after a device loss too.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/images.h"
#include "gfx/builtin/image_loads.h"
#include "gfx/builtin/shown.h"
#include "run.h"
#include "test.h"

#include <string.h>

// ---- A decoder that ends when it is told to

enum { most_images = 16, file_size = 26 };

constexpr size_t mebibyte = 1 << 20;

// Which images have begun, a bit each, and which are to end, and how.
static int begun;
static bool is_ended[most_images], is_broken[most_images];

// A file of image number, of megabytes of pixels: a PNG's header, which tells them, or with no such header, which cog
// reads nothing of; then the megabytes and the number.
typedef struct image_file {
    uint8_t bytes[file_size];
} image_file;

static image_file make_file(int number, int megabytes, bool is_told) {
    image_file file = {};
    if (is_told) memcpy(file.bytes, rgba_png, 24);
    // 512 wide, and 512 tall for each megabyte.
    file.bytes[18] = 2, file.bytes[19] = 0;
    file.bytes[22] = (uint8_t)(megabytes * 2), file.bytes[23] = 0;
    file.bytes[24] = (uint8_t)megabytes;
    file.bytes[25] = (uint8_t)number;
    return file;
}

static cog_decoder_answer read_gated(void *, cog_bytes file, cog_decoded_image *image) {
    if (file.size != file_size) return COG_DECODER_NOT_MINE;
    const uint8_t *bytes = file.ptr;
    const int number = bytes[25];
    if (!image->state) {
        image->state = image;
        begun |= 1 << number;
    }
    if (is_broken[number]) return COG_DECODER_BROKEN;
    if (!is_ended[number]) return COG_DECODER_WORKING;
    image->size = (cog_size){512, bytes[24] * 512};
    image->format = COG_GFX_FORMAT_RGBA8;
    image->mip_count = 1;
    image->data_size = bytes[24] * mebibyte;
    image->data = core_api->alloc_zero(image->data_size);
    return COG_DECODER_DONE;
}

static cog_gfx_texture create(int number, int megabytes) {
    const image_file file = make_file(number, megabytes, true);
    return gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(file.bytes),
                                         &(cog_gfx_image_desc){.no_mips = true});
}

// An array of the two images from number on, of a megabyte each.
static cog_gfx_texture create_array(cog_resource res, int number) {
    const image_file first = make_file(number, 1, true), second = make_file(number + 1, 1, true);
    const cog_bytes files[] = {COG_BYTES(first.bytes), COG_BYTES(second.bytes)};
    return gfx_api->texture_create_image_array(res, files, 2, &(cog_gfx_image_desc){.no_mips = true});
}

static cog_gfx_atlas create_atlas(void) {
    return gfx_api->atlas_create(core_api->new_resource_id(),
                                 &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8, .page_size = 2048});
}

static cog_gfx_sprite insert(int number, int megabytes, cog_gfx_atlas atlas) {
    const image_file file = make_file(number, megabytes, true);
    return gfx_api->atlas_insert_image(core_api->new_resource_id(), atlas, COG_BYTES(file.bytes), nullptr);
}

static bool is_ready(cog_gfx_texture texture) {
    return gfx_api->texture_get_state(texture) == COG_RESOURCE_READY;
}

// Checks, a step later, that the images whose bits are in numbers have begun, and no others.
#define CHECK_BEGUN(numbers)                                                                                           \
    do {                                                                                                               \
        CHECK(platform_api->test_step());                                                                              \
        CHECK_EQ_INT((numbers), begun);                                                                                \
    } while (0)

// Steps until image number has begun.
#define STEP_UNTIL_BEGUN(number)                                                                                       \
    while (!(begun >> (number) & 1)) CHECK(platform_api->test_step())

#define BODY(checks)                                                                                                   \
    static int body_##checks(void *) {                                                                                 \
        checks();                                                                                                      \
        return 0;                                                                                                      \
    }

// The atlas the loader of a sprite inserts into.
static cog_gfx_atlas loaded_atlas;

static void load_sprite(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->atlas_insert_image(res, loaded_atlas, COG_BYTES(rgba_png), nullptr);
}

static void load_texture(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->texture_create_image(res, COG_BYTES(rgba_png), nullptr);
}

static void load_array(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    create_array(res, 0);
}

static void run_gated(void (*register_gfx)(void), cog_test_fn body) {
    cog_core_builtin_register();
    if (register_gfx == cog_gfx_headless_register) cog_platform_headless_register();
    else cog_platform_builtin_register();
    register_gfx();
    cog_decoder_register_builtins();
    cog_decoder_register_image(&(cog_image_decoder){.name = "gated", .read = read_gated});
    test_get_apis();
    core_api->loader_register("sprite", 0, load_sprite, nullptr);
    core_api->loader_register("texture", 0, load_texture, nullptr);
    core_api->loader_register("array", 0, load_array, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {8, 8}}, body, nullptr));
}

// ---- What begins, and when

static void beginning_in_order(void) {
    gfx_api->set_image_decode_memory(3 * mebibyte);
    const cog_gfx_texture first = create(0, 2), second = create(1, 2);
    // It would fit beside the first, and keeps its place behind the second.
    const cog_gfx_sprite third = insert(2, 1, create_atlas());
    CHECK_BEGUN(0b001);
    is_ended[0] = true;
    // Decoded, and still in memory until its upload, which the next step makes.
    CHECK_BEGUN(0b001);
    CHECK(!is_ready(first));
    CHECK_BEGUN(0b111);
    CHECK(is_ready(first));
    is_ended[1] = is_ended[2] = true;
    while (gfx_api->sprite_get_state(third) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->sprite_get_state(third));
    CHECK(is_ready(second));
}

BODY(beginning_in_order)

TEST_CHILD(begins_in_order) {
    run_gated(cog_gfx_headless_register, body_beginning_in_order);
}

static void changing_the_limit(void) {
    gfx_api->set_image_decode_memory(0);
    for (int i = 0; i < 4; i++) create(i, i < 3 ? 1 : 4);
    CHECK_BEGUN(0b0001);
    gfx_api->set_image_decode_memory(2 * mebibyte);
    CHECK_BEGUN(0b0011);
    // Those that have begun go on, and more than the limit now holds.
    gfx_api->set_image_decode_memory(mebibyte);
    is_ended[0] = true;
    CHECK(platform_api->test_step());
    CHECK_BEGUN(0b0011);
    is_ended[1] = true;
    CHECK(platform_api->test_step());
    CHECK_BEGUN(0b0111);
    is_ended[2] = true;
    CHECK(platform_api->test_step());
    // Larger than the limit, and alone.
    CHECK_BEGUN(0b1111);
}

BODY(changing_the_limit)

TEST_CHILD(changes_the_limit) {
    run_gated(cog_gfx_headless_register, body_changing_the_limit);
}

// Counted as 4 MB until it has decoded to 1.
static void counting_the_untold(void) {
    gfx_api->set_image_decode_memory(6 * mebibyte);
    const image_file file = make_file(0, 1, false);
    const cog_gfx_texture untold = gfx_api->texture_create_image(core_api->new_resource_id(), COG_BYTES(file.bytes),
                                                                 &(cog_gfx_image_desc){.no_mips = true});
    create(1, 2);
    create(2, 3);
    CHECK_BEGUN(0b011);
    is_ended[0] = true;
    CHECK_BEGUN(0b111);
    CHECK(!is_ready(untold));
}

BODY(counting_the_untold)

TEST_CHILD(counts_the_untold) {
    run_gated(cog_gfx_headless_register, body_counting_the_untold);
}

// An array's images are decoded and uploaded one by one, as any others, and it is READY with the last alone; one that
// fails leaves the rest undecoded.
static void decoding_an_array(void) {
    gfx_api->set_image_decode_memory(0);
    const cog_gfx_texture array = create_array(core_api->new_resource_id(), 0);
    const cog_gfx_texture broken = create_array(core_api->new_resource_id(), 2);
    create(4, 1);
    CHECK_BEGUN(0b00001);
    is_ended[0] = true;
    STEP_UNTIL_BEGUN(1);
    CHECK_EQ_INT(0b00011, begun);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(array));
    is_ended[1] = true;
    STEP_UNTIL_BEGUN(2);
    CHECK(is_ready(array));
    CHECK_EQ_UINT(2, gfx_api->texture_get_layers(array));
    is_broken[2] = true;
    STEP_UNTIL_BEGUN(4);
    CHECK_EQ_INT(0b10111, begun);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, gfx_api->texture_get_state(broken));
}

BODY(decoding_an_array)

TEST_CHILD(decodes_an_array) {
    run_gated(cog_gfx_headless_register, body_decoding_an_array);
}

TEST(an_arrays_images_decode_within_the_limit_one_by_one_and_once_one_fails_the_rest_do_not) {
    struct test_child child;
    SPAWN(decodes_an_array, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, ": its image 0: the gated does not decode"));
}

TEST(images_begin_in_order_within_the_limit_the_next_in_the_step_that_makes_room) {
    struct test_child child;
    SPAWN(begins_in_order, &child);
    check_child(&child);
}

TEST(a_limit_of_0_or_below_an_images_size_decodes_one_at_a_time_and_a_changed_one_holds_for_the_next) {
    struct test_child child;
    SPAWN(changes_the_limit, &child);
    check_child(&child);
}

TEST(an_image_whose_header_tells_nothing_counts_as_4_mb_until_decoded_then_as_what_it_took) {
    struct test_child child;
    SPAWN(counts_the_untold, &child);
    check_child(&child);
}

// ---- Room given back

// Checks that nothing holds any room: two images that fill the limit begin at once.
static void check_all_room(int number) {
    gfx_api->set_image_decode_memory(2 * mebibyte);
    create(number, 1);
    create(number + 1, 1);
    CHECK(platform_api->test_step());
    CHECK_EQ_INT(0b11, begun >> number);
}

static void going_every_way(void) {
    gfx_api->set_image_decode_memory(0);
    const cog_gfx_atlas atlas = create_atlas(), doomed = create_atlas();
    const cog_gfx_texture decoding = create(0, 1), waiting = create(1, 1);
    const cog_gfx_sprite waiting_sprite = insert(2, 1, atlas);
    const image_file sheet = make_file(3, 1, true);
    const cog_gfx_atlas prebaked = gfx_api->atlas_create_image(core_api->new_resource_id(), COG_BYTES(sheet.bytes), nullptr);
    insert(4, 1, doomed);
    create(5, 1);
    const cog_gfx_sprite decoding_sprite = insert(6, 1, atlas);
    const cog_gfx_texture decoded = create(7, 1);
    CHECK_BEGUN(1 << 0);
    gfx_api->texture_destroy(waiting);
    gfx_api->sprite_destroy(waiting_sprite);
    gfx_api->texture_destroy(decoding);
    STEP_UNTIL_BEGUN(3);
    // Neither of the two destroyed as they waited was decoded.
    CHECK_EQ_INT(1 << 0 | 1 << 3, begun);
    gfx_api->atlas_destroy(prebaked);
    STEP_UNTIL_BEGUN(4);
    is_broken[5] = true;
    gfx_api->atlas_destroy(doomed); // which fails its sprite
    STEP_UNTIL_BEGUN(6);
    gfx_api->sprite_destroy(decoding_sprite);
    is_ended[7] = true;
    STEP_UNTIL_BEGUN(7);
    // Decoded in that step, its upload still to come.
    gfx_api->texture_destroy(decoded);
    CHECK(platform_api->test_step());
    check_all_room(8);
}

BODY(going_every_way)

TEST_CHILD(goes_every_way) {
    run_gated(cog_gfx_headless_register, body_going_every_way);
}

TEST(an_image_that_fails_or_is_destroyed_while_it_waits_decodes_or_is_to_be_uploaded_gives_its_room_back) {
    struct test_child child;
    SPAWN(goes_every_way, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "the gated does not decode"));
}

static void losing_the_device(void) {
    gfx_api->set_image_decode_memory(0);
    loaded_atlas = create_atlas();
    const cog_gfx_sprite sprite = gfx_api->sprite_get("sprite");
    const cog_gfx_texture texture = gfx_api->texture_get("texture");
    while (gfx_api->sprite_get_state(sprite) != COG_RESOURCE_READY || !is_ready(texture))
        CHECK(platform_api->test_step());
    const cog_gfx_texture caught = create(0, 1);
    CHECK_BEGUN(1 << 0);
    is_ended[0] = true;
    lose();
    while (gfx_api->sprite_get_state(sprite) != COG_RESOURCE_READY || !is_ready(texture) || !is_ready(caught))
        CHECK(platform_api->test_step());
    check_all_room(1);
}

BODY(losing_the_device)

TEST_CHILD(loses_the_device_decoding) {
    run_gated(cog_gfx_builtin_register, body_losing_the_device);
}

TEST(images_decoded_again_after_a_device_loss_and_one_it_caught_decoding_give_their_room_back) {
    struct test_child child;
    SPAWN(loses_the_device_decoding, &child);
    check_child(&child);
}

// An array with one of its two layers uploaded as the device goes loads again whole, the images of before let go.
static void losing_half_an_array(void) {
    gfx_api->set_image_decode_memory(0);
    const cog_gfx_texture array = gfx_api->texture_get("array");
    STEP_UNTIL_BEGUN(0);
    is_ended[0] = true;
    STEP_UNTIL_BEGUN(1);
    begun = 0;
    is_ended[0] = false;
    lose();
    STEP_UNTIL_BEGUN(0);
    is_ended[0] = true;
    STEP_UNTIL_BEGUN(1);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->texture_get_state(array));
    is_ended[1] = true;
    while (!is_ready(array)) CHECK(platform_api->test_step());
    check_all_room(2);
}

BODY(losing_half_an_array)

TEST_CHILD(loses_half_an_array) {
    run_gated(cog_gfx_builtin_register, body_losing_half_an_array);
}

TEST(an_array_whose_device_is_lost_with_some_of_its_layers_uploaded_loads_again_whole) {
    struct test_child child;
    SPAWN(loses_half_an_array, &child);
    check_child(&child);
}
