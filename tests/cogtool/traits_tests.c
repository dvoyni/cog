// cogtool write-traits through its command line: the traits it writes beside a folder's models' images, and those it
// leaves alone.

#include "scratch.h"

#include "cogtool.h"

#include <string.h>

#define MODEL_START "{\"asset\": {\"version\": \"2.0\"}, "

static const char linear_traits[] = "{\"linear\": true}\n";

// Writes at name a .glb of json alone, padded with spaces as the format asks: whether it could.
static bool write_glb(const char *name, const char *json) {
    char glb[512];
    const int json_size = (int)(strlen(json) + 3) / 4 * 4, size = 20 + json_size;
    if (size >= (int)sizeof glb) return false;
    memcpy(glb, (const uint8_t[]){'g', 'l', 'T', 'F', 2, 0, 0, 0, (uint8_t)size, (uint8_t)(size >> 8), 0, 0,
                                  (uint8_t)json_size, (uint8_t)(json_size >> 8), 0, 0, 'J', 'S', 'O', 'N'}, 20);
    snprintf(glb + 20, sizeof glb - 20, "%-*s", json_size, json);
    return write_file(in_scratch(name), glb, (size_t)size);
}

SCRATCH_TEST(write_traits_writes_those_of_each_image_used_as_data_that_has_none) {
    // One normal map, named by both models, one inside the .gltf, an image of colour, and one that no material uses.
    CHECK(write_scratch("pack/models/rock.gltf",
                        MODEL_START "\"images\": [{\"uri\": \"rock.png\"}, {\"uri\": \"../maps/rock%20normal.png\"}, "
                                    "{\"uri\": \"orm.png\"}, {\"uri\": \"data:image/png;base64,AAAA\"}, "
                                    "{\"uri\": \"unused.png\"}], "
                                    "\"textures\": [{\"source\": 0}, {\"source\": 1}, {\"source\": 2}, "
                                    "{\"source\": 3}], \"materials\": [{\"pbrMetallicRoughness\": {\"baseColorTexture\": {\"index\": 0}, "
                                    "\"metallicRoughnessTexture\": {\"index\": 2}}, \"normalTexture\": {\"index\": 1}, "
                                    "\"occlusionTexture\": {\"index\": 2}}, {\"normalTexture\": {\"index\": 3}}]}"));
    CHECK(write_glb("pack/moss.glb", MODEL_START "\"images\": [{\"uri\": \"maps/rock%20normal.png\"}], \"textures\": "
                                                 "[{\"source\": 0}], \"materials\": [{\"normalTexture\": {\"index\": "
                                                 "0}}]}"));
    CHECK(write_scratch("pack/models/rock.png", "") && write_scratch("pack/maps/rock normal.png", "") &&
          write_scratch("pack/models/orm.png", "") && write_scratch("pack/models/unused.png", ""));
    const char *normal = in_scratch("pack/maps/rock normal.png.traits"),
               *orm = in_scratch("pack/models/orm.png.traits");

    // Asked only to show them, it prints what the run after it does, and writes nothing.
    struct test_child shown, child;
    COGTOOL(&shown, "write-traits", "--dry-run", in_scratch("pack"));
    CHECK_EQ_INT(0, shown.exit_code);
    CHECK(!exists(normal) && !exists(orm));
    COGTOOL(&child, "write-traits", in_scratch("pack"));
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR(shown.output, child.output);
    char expected[2100];
    snprintf(expected, sizeof expected, "%s\n%s\n", normal, orm);
    CHECK_EQ_STR(expected, child.output);
    CHECK(has_text(normal, linear_traits) && has_text(orm, linear_traits));
    // They are there now, so there is nothing to write or to say.
    COGTOOL(&child, "write-traits", in_scratch("pack"));
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("", child.output);
}

SCRATCH_TEST(write_traits_names_what_it_leaves_alone_and_goes_on_past_a_damaged_model) {
    CHECK(write_scratch("a_damaged.gltf", MODEL_START "\"images\": 3}"));
    // An image that another model has as colour, one with traits of its own, one that is not there and one outside.
    CHECK(write_scratch("rock.gltf",
                        MODEL_START "\"images\": [{\"uri\": \"both.png\"}, {\"uri\": \"own.png\"}, {\"uri\": "
                                    "\"missing.png\"}, {\"uri\": \"../outside.png\"}, {\"uri\": \"normal.png\"}], "
                                    "\"textures\": [{\"source\": 0}, {\"source\": 1}, {\"source\": 2}, "
                                    "{\"source\": 3}, {\"source\": 4}], \"materials\": [{\"normalTexture\": {\"index\": 0}}, "
                                    "{\"normalTexture\": {\"index\": 1}}, {\"normalTexture\": {\"index\": 2}}, "
                                    "{\"normalTexture\": {\"index\": 3}}, {\"normalTexture\": {\"index\": 4}}]}"));
    CHECK(write_scratch("sign.gltf", MODEL_START "\"images\": [{\"uri\": \"both.png\"}], \"textures\": "
                                                 "[{\"source\": 0}], \"materials\": [{\"emissiveTexture\": {\"index\": 0}}]}"));
    CHECK(write_scratch("both.png", "") && write_scratch("own.png", "") && write_scratch("normal.png", ""));
    const char *own = write_scratch("own.png.traits", "{\"mips\": false}");
    CHECK(own);
    struct test_child child;
    COGTOOL(&child, "write-traits", scratch_root);
    // The damaged one fails the run, once the others are done.
    CHECK_EQ_INT(1, child.exit_code);
    CHECK(strstr(child.output, "a_damaged.gltf: line 1: "));
    CHECK(strstr(child.output, "/normal.png.traits\n"));
    CHECK(has_text(in_scratch("normal.png.traits"), linear_traits));
    CHECK(strstr(child.output, "both.png: it is colour in "));
    CHECK(!exists(in_scratch("both.png.traits")));
    CHECK(strstr(child.output, "own.png.traits: it lacks \"linear\": true"));
    CHECK(has_text(own, "{\"mips\": false}"));
    CHECK(strstr(child.output, "missing.png: "));
    CHECK(!exists(in_scratch("missing.png.traits")));
    CHECK(strstr(child.output, "images[3]: its uri leaves the game's root"));
}
