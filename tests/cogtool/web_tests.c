// cogtool bundle web (architecture.md, Shipping: Web), through its command line: its refusals, each in one line with
// nothing written, and the folder it writes, read through cogtool's private header. The page itself runs in
// Chromium in the web's smoke run, tests/web/smoke.js.

#include "scratch.h"

#include "cogtool.h"

#include <stdlib.h>
#include <string.h>

// ---- the inputs, in the scratch folder

static const char notices_text[] = "cog's licence, and every notice inside the libraries";
static const char cog_js_text[] = "export async function run() {}\n";
static const char level_text[] = "the first level";

// The game's name, which titles the page, with what HTML escapes.
#define GAME_NAME "Tom & Jerry's"

// A wasm module of one function, exported under the name: the type section, one type, () -> ();
// the function section, one function of it; the export section, the function exported; and the code section, its
// body, empty.
static const uint8_t *module_exporting(const char *name, size_t *size) {
    static uint8_t module[64];
    static const uint8_t start[] = {0, 'a', 's', 'm', 1, 0, 0, 0, 1, 4, 1, 0x60, 0, 0, 3, 2, 1, 0};
    static const uint8_t code[] = {10, 4, 1, 2, 0, 0x0b};
    uint8_t length = (uint8_t)strlen(name), *at = module;
    memcpy(at, start, sizeof start), at += sizeof start;
    // The export section: one export, the name, kind 0 for a function, and its index.
    *at++ = 7, *at++ = (uint8_t)(length + 4), *at++ = 1, *at++ = length;
    memcpy(at, name, length), at += length;
    *at++ = 0, *at++ = 0;
    memcpy(at, code, sizeof code), at += sizeof code;
    *size = (size_t)(at - module);
    return module;
}

// A reactor's game.wasm, which exports _initialize, at the scratch folder's name.
static const char *reactor(const char *name) {
    size_t size;
    const uint8_t *module = module_exporting("_initialize", &size);
    const char *path = in_scratch(name);
    return write_file(path, module, size) ? path : nullptr;
}

// Where a bundle is written, and from what.
typedef struct inputs {
    const char *out, *cog, *files, *game;
} inputs;

// A bundle into out, of a reactor, from a cog zip's folder holding NOTICES.txt and cog.js, and a files folder holding
// level.txt and sub/data.bin.
static inputs make_inputs(void) {
    inputs in = {in_scratch("out"), in_scratch("cog/"), in_scratch("files/"), reactor("my game.wasm")};
    write_file(in_scratch("cog/NOTICES.txt"), notices_text, sizeof notices_text - 1);
    write_file(in_scratch("cog/cog.js"), cog_js_text, sizeof cog_js_text - 1);
    write_file(in_scratch("files/level.txt"), level_text, sizeof level_text - 1);
    in_scratch("files/sub/");
    write_file(in_scratch("files/sub/data.bin"), "\x00\x01\x02", 3);
    return in;
}

// The path of name in the bundle.
static const char *in_bundle(const inputs *in, const char *name) {
    static path_buffer paths[8];
    static int next;
    char *path = paths[next++ % 8];
    snprintf(path, sizeof(path_buffer), "%s/%s", in->out, name);
    return path;
}

// Runs cogtool bundle web for in, with the given flags and the binary, into *child.
#define BUNDLE(child, in, ...)                                                                                       \
    COGTOOL(child, "bundle", "web", "--out", (in).out, "--cog", (in).cog, "--name", GAME_NAME, "--files",           \
            (in).files, __VA_ARGS__)

// Checks bundling in with the given flags and binary fails in one line naming each text, and writes nothing.
#define BUNDLE_FAILS(in, texts, ...)                                                                                 \
    do {                                                                                                             \
        struct test_child child_;                                                                                    \
        BUNDLE(&child_, in, __VA_ARGS__);                                                                            \
        CHECK(failed_in_one_line(&child_, 1));                                                                       \
        for (const char *const *text_ = (texts); *text_; text_++) {                                                  \
            if (!strstr(child_.output, *text_)) printf("    no \"%s\" in it\n", *text_);                             \
            CHECK(strstr(child_.output, *text_));                                                                    \
        }                                                                                                            \
        CHECK(!exists((in).out));                                                                                    \
    } while (0)

#define TEXTS(...) ((const char *const[]){__VA_ARGS__, nullptr})

// Bundles in, checking cogtool exits with 0.
#define BUNDLE_OK(in, ...)                                                                                           \
    do {                                                                                                             \
        struct test_child child_;                                                                                    \
        BUNDLE(&child_, in, __VA_ARGS__);                                                                            \
        if (child_.exit_code != 0) printf("    %s", child_.output);                                                  \
        CHECK_EQ_INT(0, child_.exit_code);                                                                           \
    } while (0)

// ---- refusals

SCRATCH_TEST(bundle_web_refuses_a_binary_not_wasm_and_a_command_saying_how_to_link_a_reactor) {
    inputs in = make_inputs();
    const char *text = in_scratch("text.wasm");
    CHECK(write_file(text, "#!/bin/sh\n", 10));
    BUNDLE_FAILS(in, TEXTS("text.wasm: not a wasm module", "-mexec-model=reactor"), text);
    const char *empty = in_scratch("empty.wasm");
    CHECK(write_file(empty, "", 0));
    BUNDLE_FAILS(in, TEXTS("empty.wasm: not a wasm module", "-mexec-model=reactor"), empty);

    // A command exports _start, not _initialize.
    size_t size;
    const uint8_t *module = module_exporting("_start", &size);
    const char *command = in_scratch("command.wasm");
    CHECK(write_file(command, module, size));
    BUNDLE_FAILS(in, TEXTS("command.wasm: exports no _initialize", "not a reactor", "-mexec-model=reactor"), command);
    // A section running past the module's end.
    const char *cut = in_scratch("cut.wasm");
    CHECK(write_file(cut, module, size - 3));
    BUNDLE_FAILS(in, TEXTS("cut.wasm: a wasm module cut short"), cut);
}

SCRATCH_TEST(bundle_web_refuses_a_cog_folder_without_cog_js_a_category_and_the_pages_names_atop_the_files) {
    inputs in = make_inputs();
    system_remove(in_scratch("cog/cog.js"));
    BUNDLE_FAILS(in, TEXTS("--cog", "cog.js"), in.game);

    in = make_inputs();
    BUNDLE_FAILS(in, TEXTS("--category game"), "--category", "game", in.game);

    static const char *const reserved[] = {"index.html", "cog.js", "game.wasm", "favicon.png"};
    for (size_t i = 0; i < sizeof reserved / sizeof *reserved; i++) {
        path_buffer name;
        snprintf(name, sizeof name, "files/%s", reserved[i]);
        CHECK(write_file(in_scratch(name), "mine", 4));
        BUNDLE_FAILS(in, TEXTS(name), in.game);
        system_remove(in_scratch(name));
    }
    // Beneath the top, they have places of their own.
    CHECK(write_file(in_scratch("files/sub/index.html"), "mine", 4));
    BUNDLE_OK(in, in.game);
}

SCRATCH_TEST(bundle_web_ships_the_plugin_files_res_beside_the_page_and_refuses_a_library_and_the_pages_names) {
    inputs in = make_inputs();
    const char *plugin = in_scratch("plugin");
    CHECK(write_scratch("plugin/all/res/licenses/font.txt", "every system's"));
    CHECK(write_scratch("plugin/web/res/web.txt", "the web's"));
    CHECK(write_scratch("plugin/web-wasm32/res/wasm32.txt", "the web's CPU's"));
    CHECK(write_scratch("plugin/linux/res/linux.txt", "linux's"));
    CHECK(write_scratch("plugin/linux-x86_64/lib/libsteam_api.so", "a stand-in"));
    BUNDLE_OK(in, "--plugin-files", plugin, in.game);
    CHECK(has_text(in_bundle(&in, "licenses/font.txt"), "every system's"));
    CHECK(has_text(in_bundle(&in, "web.txt"), "the web's"));
    CHECK(has_text(in_bundle(&in, "wasm32.txt"), "the web's CPU's"));
    CHECK(holds(in_bundle(&in, "level.txt"), level_text, sizeof level_text - 1));
    CHECK(!exists(in_bundle(&in, "linux.txt")));
    CHECK(!exists(in_bundle(&in, "libsteam_api.so")));
    CHECK(system_remove_tree(in.out));

    const char *library = write_scratch("plugin/web/lib/library.wasm", "x");
    BUNDLE_FAILS(in, TEXTS(library, "bundle web takes no library", "statically"), "--plugin-files", plugin, in.game);
    system_remove(library);
    const char *page = write_scratch("plugin/all/res/index.html", "mine");
    BUNDLE_FAILS(in, TEXTS(page, "in the place of index.html"), "--plugin-files", plugin, in.game);
    system_remove(page);
    page = write_scratch("plugin/all/res/index.html/inside.txt", "mine");
    BUNDLE_FAILS(in, TEXTS(page, "in the place of index.html"), "--plugin-files", plugin, in.game);
}

SCRATCH_TEST(a_resource_set_reaches_the_files_and_the_plugin_files_folders_alike) {
    inputs in = make_inputs();
    CHECK(write_scratch("files/sub/sound.wav", "the original"));
    CHECK(write_scratch("files/sub/sound.@web.wav", "the web's"));
    CHECK(write_scratch("files/sub/sound.@phone.wav", "the phone's"));
    const char *plugin = in_scratch("plugin");
    CHECK(write_scratch("plugin/all/res/art/logo.png", "the original logo"));
    CHECK(write_scratch("plugin/all/res/art/logo.@web.png", "the web's logo"));
    CHECK(write_scratch("plugin/web-wasm32/res/font.ttf", "the original font"));
    CHECK(write_scratch("plugin/web-wasm32/res/font.@web.ttf", "the web's font"));
    // With no original beside them.
    CHECK(write_scratch("files/sub/hero.png.@web.traits", "the web's traits"));
    CHECK(write_scratch("plugin/web/res/art/icon.@web.png", "the web's icon"));

    struct test_child child;
    BUNDLE(&child, in, "--plugin-files", plugin, "--resource-set", "web", in.game);
    CHECK_EQ_STR("resource set web: 3 files replaced, 2 added\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(has_text(in_bundle(&in, "sub/sound.wav"), "the web's"));
    CHECK(has_text(in_bundle(&in, "art/logo.png"), "the web's logo"));
    CHECK(has_text(in_bundle(&in, "font.ttf"), "the web's font"));
    CHECK(has_text(in_bundle(&in, "sub/hero.png.traits"), "the web's traits"));
    CHECK(has_text(in_bundle(&in, "art/icon.png"), "the web's icon"));
    CHECK(has_text(in_bundle(&in, "level.txt"), level_text));
    static const char *const versions[] = {"sub/sound.@web.wav", "sub/sound.@phone.wav",     "art/logo.@web.png",
                                           "font.@web.ttf",      "sub/hero.png.@web.traits", "art/icon.@web.png"};
    for (size_t i = 0; i < sizeof versions / sizeof *versions; i++) CHECK(!exists(in_bundle(&in, versions[i])));
    CHECK(system_remove_tree(in.out));

    // Without the flag, the originals alone.
    BUNDLE(&child, in, "--plugin-files", plugin, in.game);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(has_text(in_bundle(&in, "sub/sound.wav"), "the original"));
    CHECK(has_text(in_bundle(&in, "art/logo.png"), "the original logo"));
    CHECK(has_text(in_bundle(&in, "font.ttf"), "the original font"));
    CHECK(!exists(in_bundle(&in, "sub/hero.png.traits")) && !exists(in_bundle(&in, "art/icon.png")));
    for (size_t i = 0; i < sizeof versions / sizeof *versions; i++) CHECK(!exists(in_bundle(&in, versions[i])));
}

SCRATCH_TEST(bundle_refuses_a_version_in_anothers_place_or_ill_named_and_a_set_given_twice_or_ill_named) {
    inputs in = make_inputs();
    const char *plugin = in_scratch("plugin/");
    BUNDLE_FAILS(in, TEXTS("--resource-set: given twice"), "--resource-set", "web", "--resource-set", "web", in.game);
    BUNDLE_FAILS(in, TEXTS("--resource-set: needs a value"), in.game, "--resource-set");
    BUNDLE_FAILS(in, TEXTS("--resource-set web.wav"), "--resource-set", "web.wav", in.game);
    // A file of its plain name in another part of the folder is no original of it, and has its place.
    const char *logo = write_scratch("plugin/all/res/logo.png", "the original");
    const char *version = write_scratch("plugin/web/res/logo.@web.png", "the web's");
    CHECK(logo && version);
    BUNDLE_FAILS(in, TEXTS(version, "in the place of", logo), "--plugin-files", plugin, "--resource-set", "web",
                 in.game);
    system_remove(version);
    version = write_scratch("files/hero.@web.png.traits", "the web's");
    BUNDLE_FAILS(in, TEXTS(version, "<name>.@<set>.<extension>"), "--resource-set", "web", in.game);
    BUNDLE_FAILS(in, TEXTS(version, "<name>.@<set>.<extension>"), in.game);
}

// ---- wasm-opt

// The stand-in for Binaryen's wasm-opt the build gives, wasm_opt.c.
static const char *wasm_opt(void) {
    return test_arg(8);
}

SCRATCH_TEST(bundle_web_ships_what_wasm_opt_makes_of_the_game_and_leaves_the_rest_as_without_it) {
    inputs in = make_inputs();
    // Something there already, replaced.
    make_folder(in.out);
    CHECK(write_file(in_bundle(&in, "game.wasm"), "stale", 5));
    BUNDLE_OK(in, "--wasm-opt", wasm_opt(), in.game);
    size_t size;
    uint8_t *game = read_file(in.game, &size);
    CHECK(game);
    // The stand-in's custom section, after the module.
    static const uint8_t mark[] = {0, 10, 9, 'o', 'p', 't', 'i', 'm', 'i', 'z', 'e', 'd'};
    game = realloc(game, size + sizeof mark);
    memcpy(game + size, mark, sizeof mark);
    CHECK(holds(in_bundle(&in, "game.wasm"), game, size + sizeof mark));
    free(game);
    CHECK(!exists(in_bundle(&in, "game.wasm.tmp")));
    static const char *const others[] = {"index.html", "cog.js", "favicon.png", "NOTICES.txt", "sub/data.bin"};
    for (size_t i = 0; i < sizeof others / sizeof *others; i++) CHECK(exists(in_bundle(&in, others[i])));
}

SCRATCH_TEST(bundle_web_refuses_a_wasm_opt_that_is_missing_or_cannot_be_run_and_makes_no_folder) {
    inputs in = make_inputs();
    BUNDLE_FAILS(in, TEXTS("--wasm-opt", "no such program: cannot find it"), "--wasm-opt",
                 in_scratch("no such program"), in.game);
    // Not looked for on PATH.
    BUNDLE_FAILS(in, TEXTS("--wasm-opt wasm-opt: cannot find it"), "--wasm-opt", "wasm-opt", in.game);
    BUNDLE_FAILS(in, TEXTS("--wasm-opt", "not a file"), "--wasm-opt", in_scratch("a folder/"), in.game);
    in.out = in_scratch("above/out");
    BUNDLE_FAILS(in, TEXTS("no program.txt: cannot run it"), "--wasm-opt", write_scratch("no program.txt", "text"),
                 in.game);
    CHECK(!exists(in_scratch("above")));
}

SCRATCH_TEST(a_wasm_opt_that_fails_is_heard_and_leaves_no_folder_or_the_one_there_as_it_was) {
    inputs in = make_inputs();
    in.out = in_scratch("above/out");
    const char *broken = reactor("broken.wasm");
    struct test_child child;
    BUNDLE(&child, in, "--wasm-opt", wasm_opt(), broken);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK(strstr(child.output, "[wasm-validator error in function 3]"));
    CHECK(strstr(child.output, "cogtool: "));
    CHECK(strstr(child.output, "exited with 1"));
    CHECK(!exists(in_scratch("above")));

    in.out = in_scratch("out/");
    CHECK(write_file(in_bundle(&in, "game.wasm"), "the last one", 12));
    BUNDLE(&child, in, "--wasm-opt", wasm_opt(), broken);
    CHECK_EQ_INT(1, child.exit_code);
    CHECK(has_text(in_bundle(&in, "game.wasm"), "the last one"));
    CHECK(!exists(in_bundle(&in, "game.wasm.tmp")));
    CHECK(!exists(in_bundle(&in, "index.html")));
}

// ---- the folder

// Whether the file at path is image, as cogtool encodes it.
static bool holds_png(const char *path, image image) {
    size_t size;
    uint8_t *png = png_encode(image, &size);
    bool same = holds(path, png, size);
    free(png);
    return same;
}

SCRATCH_TEST(the_web_bundle_holds_the_page_cog_js_game_wasm_the_favicon_the_files_and_the_notices) {
    inputs in = make_inputs();
    // Something there already, replaced, and something else beside it, kept.
    make_folder(in.out);
    CHECK(write_file(in_bundle(&in, "index.html"), "stale", 5));
    CHECK(write_file(in_bundle(&in, "beside.txt"), "kept", 4));
    BUNDLE_OK(in, "--version", "1.2.3", in.game);

    size_t size;
    uint8_t *game = read_file(in.game, &size);
    CHECK(game && holds(in_bundle(&in, "game.wasm"), game, size));
    free(game);
    CHECK(!exists(in_bundle(&in, "my game.wasm")));
    CHECK(holds(in_bundle(&in, "cog.js"), cog_js_text, sizeof cog_js_text - 1));
    CHECK(holds(in_bundle(&in, "NOTICES.txt"), notices_text, sizeof notices_text - 1));
    CHECK(holds(in_bundle(&in, "level.txt"), level_text, sizeof level_text - 1));
    CHECK(holds(in_bundle(&in, "sub/data.bin"), "\x00\x01\x02", 3));
    CHECK(holds(in_bundle(&in, "beside.txt"), "kept", 4));

    char *page = (char *)read_file(in_bundle(&in, "index.html"), &size);
    CHECK(page);
    page = realloc(page, size + 1);
    page[size] = '\0';
    CHECK(strncmp(page, "<!DOCTYPE html>", 15) == 0);
    CHECK(strstr(page, "<title>Tom &amp; Jerry&#39;s</title>"));
    CHECK(strstr(page, "<link rel=\"icon\" type=\"image/png\" href=\"favicon.png\">"));
    CHECK(strstr(page, "import { run } from \"./cog.js\";"));
    CHECK(strstr(page, "wasmUrl: \"game.wasm\""));
    CHECK(!strstr(page, "{{"));
    free(page);

    // With no --icon, cog's own, at 32 px.
    icons own = icons_read(nullptr, 0);
    image expected = icons_make(&own, 32);
    CHECK(holds_png(in_bundle(&in, "favicon.png"), expected));
    free(expected.rgba);
}

SCRATCH_TEST(the_favicon_is_the_icons_32_px_png_pixel_for_pixel) {
    inputs in = make_inputs();
    image given = {32, malloc(32 * 32 * 4)};
    for (size_t i = 0; i < 32 * 32 * 4; i++) given.rgba[i] = (uint8_t)(i * 37 + i / 7);
    size_t png_size;
    uint8_t *png = png_encode(given, &png_size);
    const char *icon = in_scratch("icon 32.png");
    CHECK(write_file(icon, png, png_size));
    free(png);
    BUNDLE_OK(in, "--icon", icon, in.game);
    CHECK(holds_png(in_bundle(&in, "favicon.png"), given));
    free(given.rgba);
}
