// cogtool bundle (architecture.md, Shipping): its checks through its command line, each failing in one line with
// nothing written, and its icons and the files it ships through cogtool's private header. The build passes cogtool's
// path, the fixture folder's and cog's own icon's as the arguments after the filter.

#include "scratch.h"

#include "cogtool.h"

#include <stdlib.h>
#include <string.h>

// ---- PNGs, written here, apart from cogtool's encoder

static void put_be32(uint8_t *at, uint32_t value) {
    at[0] = (uint8_t)(value >> 24), at[1] = (uint8_t)(value >> 16), at[2] = (uint8_t)(value >> 8), at[3] = (uint8_t)value;
}

static uint32_t crc32_of(const uint8_t *bytes, size_t size) {
    uint32_t crc = 0xffffffff;
    for (size_t i = 0; i < size; i++) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; bit++) crc = crc & 1 ? (crc >> 1) ^ 0xedb88320 : crc >> 1;
    }
    return ~crc;
}

// Appends a chunk of type, holding size bytes of data, at *at, moving *at past it.
static void put_chunk(uint8_t **at, const char *type, const uint8_t *data, size_t size) {
    put_be32(*at, (uint32_t)size);
    memcpy(*at + 4, type, 4);
    if (size) memcpy(*at + 8, data, size);
    put_be32(*at + 8 + size, crc32_of(*at + 4, 4 + size));
    *at += 12 + size;
}

// Writes width by height RGBA pixels at path as a PNG, its rows unfiltered and its zlib stream stored, not deflated.
static bool write_png(const char *path, int width, int height, const uint8_t *rgba) {
    size_t row = 1 + (size_t)width * 4, raw_size = row * (size_t)height;
    size_t blocks = raw_size / 65535 + 1;
    size_t zlib_size = 2 + raw_size + 5 * blocks + 4;
    uint8_t *zlib = malloc(zlib_size), *png = malloc(8 + 25 + 12 + zlib_size + 12);
    // The stream: its header, stored blocks of the rows, each led by filter 0, then the Adler-32 of the rows.
    uint8_t *z = zlib;
    *z++ = 0x78, *z++ = 0x01;
    uint32_t a = 1, b = 0;
    size_t done = 0;
    for (size_t block = 0; block < blocks; block++) {
        size_t length = raw_size - done < 65535 ? raw_size - done : 65535;
        *z++ = block + 1 == blocks;
        *z++ = (uint8_t)length, *z++ = (uint8_t)(length >> 8), *z++ = (uint8_t)~length, *z++ = (uint8_t)(~length >> 8);
        for (size_t i = 0; i < length; i++, done++) {
            size_t y = done / row, x = done % row;
            uint8_t byte = x == 0 ? 0 : rgba[y * (size_t)width * 4 + x - 1];
            *z++ = byte;
            a = (a + byte) % 65521, b = (b + a) % 65521;
        }
    }
    put_be32(z, b << 16 | a);
    uint8_t *at = png;
    memcpy(at, "\x89PNG\r\n\x1a\n", 8);
    at += 8;
    uint8_t header[13] = {0, 0, 0, 0, 0, 0, 0, 0, 8, 6, 0, 0, 0};
    put_be32(header, (uint32_t)width);
    put_be32(header + 4, (uint32_t)height);
    put_chunk(&at, "IHDR", header, sizeof header);
    put_chunk(&at, "IDAT", zlib, zlib_size);
    put_chunk(&at, "IEND", nullptr, 0);
    bool ok = write_file(path, png, (size_t)(at - png));
    free(zlib);
    free(png);
    return ok;
}

// width by height pixels whose channels differ from pixel to pixel, from malloc.
static uint8_t *pattern(int width, int height) {
    uint8_t *rgba = malloc((size_t)width * (size_t)height * 4);
    for (size_t i = 0; i < (size_t)width * (size_t)height * 4; i++) rgba[i] = (uint8_t)(i * 37 + i / 7);
    return rgba;
}

// Writes a size px PNG of pattern's pixels at the scratch folder's name, giving its path.
static const char *pattern_png(const char *name, int size) {
    const char *path = in_scratch(name);
    uint8_t *rgba = pattern(size, size);
    bool ok = write_png(path, size, size, rgba);
    free(rgba);
    return ok ? path : nullptr;
}

static bool same_image(image made, int size, const uint8_t *rgba) {
    return made.size == size && memcmp(made.rgba, rgba, (size_t)size * (size_t)size * 4) == 0;
}

// ---- a bundle's inputs, in the scratch folder

static const char notices_text[] = "cog's licence\n\nand every notice inside the libraries\n";

// A cog zip's folder, holding its NOTICES.txt.
static const char *cog_zip(void) {
    const char *cog = in_scratch("cog/");
    write_file(in_scratch("cog/NOTICES.txt"), notices_text, sizeof notices_text - 1);
    return cog;
}

// A built game's binary.
static const char *binary(void) {
    const char *path = in_scratch("game");
    write_file(path, "a game", 6);
    return path;
}

// Runs cogtool bundle macos with every flag it needs and the given ones, into *child; checks it fails in one line
// naming the given text, and writes no bundle.
#define BUNDLE_FAILS(names, ...)                                                          \
    do {                                                                                  \
        const char *out_ = in_scratch("out");                                             \
        struct test_child child_;                                                         \
        COGTOOL(&child_, "bundle", "macos", "--out", out_, "--cog", cog_zip(), "--name", "Game", "--version", "1.0", \
                __VA_ARGS__);                                                             \
        CHECK(failed_in_one_line(&child_, 1));                                            \
        for (const char *const *name_ = (names); *name_; name_++) {                       \
            if (!strstr(child_.output, *name_)) printf("    no \"%s\" in it\n", *name_);  \
            CHECK(strstr(child_.output, *name_));                                         \
        }                                                                                 \
        CHECK(!exists(out_));                                                             \
    } while (0)

#define NAMES(...) ((const char *const[]){__VA_ARGS__, nullptr})

// ---- the command line

SCRATCH_TEST(bundle_without_a_platform_or_with_an_unknown_one_names_the_six_platforms) {
    static const char *const platforms[] = {"windows", "linux", "macos", "ios", "android", "web"};
    struct test_child child;
    for (int run = 0; run < 3; run++) {
        if (run == 0) COGTOOL(&child, "bundle");
        if (run == 1) COGTOOL(&child, "bundle", "plan9", "--name", "Game", binary());
        if (run == 2) COGTOOL(&child, "bundle", "--name", "Game");
        CHECK(failed_in_one_line(&child, 1));
        for (int i = 0; i < 6; i++) CHECK(strstr(child.output, platforms[i]));
    }
}

SCRATCH_TEST(id_refuses_a_single_word_a_hyphen_and_a_word_led_by_a_digit_naming_the_value) {
    BUNDLE_FAILS(NAMES("--id game"), "--id", "game", binary());
    BUNDLE_FAILS(NAMES("--id com.example.my-game"), "--id", "com.example.my-game", binary());
    BUNDLE_FAILS(NAMES("--id com.1example.game"), "--id", "com.1example.game", binary());
    CHECK(id_problem("game"));
    CHECK(id_problem("com.example.my-game"));
    CHECK(id_problem("com.1example.game"));
    CHECK(id_problem("com..game"));
    CHECK(id_problem("com.example."));
    CHECK_EQ_PTR(nullptr, id_problem("com.example.game"));
    CHECK_EQ_PTR(nullptr, id_problem("Com.Example2.Game3"));
}

SCRATCH_TEST(a_missing_binary_a_files_path_not_a_folder_and_a_bad_icon_fail_naming_the_file_writing_nothing) {
    const char *game = binary();
    BUNDLE_FAILS(NAMES("missing game"), "--id", "com.example.game", in_scratch("missing game"));

    const char *not_folder = in_scratch("files.txt");
    CHECK(write_file(not_folder, "x", 1));
    BUNDLE_FAILS(NAMES("files.txt", "--files"), "--id", "com.example.game", "--files", not_folder, game);
    BUNDLE_FAILS(NAMES("no files"), "--id", "com.example.game", "--files", in_scratch("no files"), game);

    const char *text = in_scratch("icon.png");
    CHECK(write_file(text, "not a PNG at all", 16));
    BUNDLE_FAILS(NAMES("icon.png", "not a PNG"), "--id", "com.example.game", "--icon", text, game);

    const char *wide_png = in_scratch("wide.png");
    uint8_t *rgba = pattern(32, 16);
    CHECK(write_png(wide_png, 32, 16, rgba));
    free(rgba);
    BUNDLE_FAILS(NAMES("wide.png", "not square"), "--id", "com.example.game", "--icon", wide_png, game);

    const char *first = pattern_png("first.png", 32), *second = pattern_png("second.png", 32);
    CHECK(first && second);
    BUNDLE_FAILS(NAMES("first.png", "second.png", "32 px"), "--id", "com.example.game", "--icon", first, "--icon",
                 second, game);
}

SCRATCH_TEST(a_notices_txt_already_in_the_files_is_refused_naming_both_files) {
    const char *files = in_scratch("files/");
    CHECK(write_file(in_scratch("files/NOTICES.txt"), "the game's own", 14));
    // Beneath the top, it has a place of its own.
    in_scratch("files/sub/");
    CHECK(write_file(in_scratch("files/sub/NOTICES.txt"), "fine", 4));
    BUNDLE_FAILS(NAMES("files/NOTICES.txt", "cog/NOTICES.txt"), "--id", "com.example.game", "--files", files,
                 binary());
}

SCRATCH_TEST(each_platform_checks_category_against_its_own_list) {
    const char *game = binary();
    struct test_child child;
    COGTOOL(&child, "bundle", "linux", "--out", in_scratch("out"), "--cog", cog_zip(), "--name", "Game", "--category",
            "Games", game);
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, "--category Games"));
    CHECK(strstr(child.output, "AudioVideo"));
    COGTOOL(&child, "bundle", "windows", "--out", in_scratch("out"), "--cog", cog_zip(), "--name", "Game",
            "--category", "Game", game);
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, "--category Game"));
    BUNDLE_FAILS(NAMES("--category game", "puzzle-games"), "--id", "com.example.game", "--category", "game", game);
}

SCRATCH_TEST(macos_ios_and_android_do_not_take_plugin_files_yet) {
    static const char *const platforms[] = {"macos", "ios", "android"};
    const char *game = binary(), *cog = cog_zip(), *out = in_scratch("out"), *plugin = in_scratch("plugin/");
    for (int i = 0; i < 3; i++) {
        struct test_child child;
        COGTOOL(&child, "bundle", platforms[i], "--out", out, "--cog", cog, "--name", "Game", "--id", "a.b", "--version",
                "1", "--plugin-files", plugin, game);
        CHECK(failed_in_one_line(&child, 1));
        path_buffer expected;
        snprintf(expected, sizeof expected, "bundle %s does not take it yet", platforms[i]);
        CHECK(strstr(child.output, "--plugin-files") && strstr(child.output, expected));
        CHECK(!exists(out));
    }
}

SCRATCH_TEST(macos_ios_and_android_need_id_and_version_and_every_platform_a_name) {
    const char *game = binary(), *cog = cog_zip(), *out = in_scratch("out");
    struct test_child child;
    COGTOOL(&child, "bundle", "android", "--out", out, "--cog", cog, "--name", "Game", "--version", "1", game);
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, "--id"));
    COGTOOL(&child, "bundle", "ios", "--out", out, "--cog", cog, "--name", "Game", "--id", "a.b", game);
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, "--version"));
    COGTOOL(&child, "bundle", "web", "--out", out, "--cog", cog, game);
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, "--name"));
    COGTOOL(&child, "bundle", "web", "--out", out, "--cog", cog, "--name", "Game", "--name", "Other", game);
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, "twice"));
    COGTOOL(&child, "bundle", "web", "--out", out, "--cog", cog, "--name", "Game", "--sign", game);
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, "--sign"));
    CHECK(!exists(out));
}

SCRATCH_TEST(bundle_read_takes_every_input_checked) {
    const char *files = in_scratch("files/");
    CHECK(write_file(in_scratch("files/level.txt"), "level", 5));
    const char *icon = pattern_png("icon.png", 64), *game = in_scratch("game");
    CHECK(write_elf(game, 2, elf_x86_64, elf_exec, false, nullptr, nullptr));
    char *args[] = {"linux",   "--out",   (char *)in_scratch("out"), "--cog",   (char *)cog_zip(), "--name",
                    "My Game", "--files", (char *)files,             "--icon",  (char *)icon,      (char *)game};
    bundle b = bundle_read(sizeof args / sizeof *args, args);
    CHECK_EQ_STR("My Game", b.name);
    CHECK_EQ_STR("Game", b.category);
    CHECK_EQ_PTR(nullptr, b.id);
    CHECK_EQ_UINT(1, b.binary_count);
    CHECK_EQ_STR(args[11], b.binaries[0]);
    CHECK_EQ_UINT(1, b.icons.count);
    CHECK_EQ_INT(64, b.icons.sources[0].image.size);
    CHECK_EQ_UINT(2, b.shipped_count);
    CHECK_EQ_STR("level.txt", b.shipped[0].path);
    CHECK_EQ_STR("NOTICES.txt", b.shipped[1].path);
    CHECK(!exists(args[2]));

    const char *executable = in_scratch("arm64 game");
    CHECK(write_macho(executable, macho_arm64, macho_execute, macho_macos, nullptr));
    char *macos[] = {"macos",   "--out", (char *)in_scratch("out"), "--cog",     (char *)cog_zip(), "--name",
                     "Game",    "--id",  "com.example.game",        "--version", "1.2.3",           "--category",
                     "puzzle-games", (char *)executable};
    b = bundle_read(sizeof macos / sizeof *macos, macos);
    CHECK_EQ_STR("com.example.game", b.id);
    CHECK_EQ_STR("1.2.3", b.version);
    CHECK_EQ_STR("puzzle-games", b.category);
    CHECK_EQ_STR(cog_icon_name, b.icons.sources[0].name);
    CHECK_EQ_PTR(nullptr, b.library);
}

// ---- icons

SCRATCH_TEST(a_size_given_as_a_png_comes_out_pixel_for_pixel) {
    const char *paths[] = {pattern_png("48.png", 48), pattern_png("16.png", 16), pattern_png("32.png", 32)};
    CHECK(paths[0] && paths[1] && paths[2]);
    icons icons = icons_read(paths, 3);
    for (int size = 16; size <= 48; size += 16) {
        uint8_t *expected = pattern(size, size);
        image made = icons_make(&icons, size);
        CHECK(same_image(made, size, expected));
        free(expected);
        free(made.rgba);
    }
}

SCRATCH_TEST(a_solid_colour_512_px_png_scaled_to_48_px_keeps_its_colour_and_alpha) {
    static const uint8_t colours[][4] = {{200, 100, 50, 128}, {0, 255, 17, 255}, {255, 255, 255, 1}, {3, 2, 1, 254}};
    for (size_t c = 0; c < sizeof colours / sizeof *colours; c++) {
        uint8_t *rgba = malloc(512 * 512 * 4);
        for (int i = 0; i < 512 * 512; i++) memcpy(rgba + 4 * i, colours[c], 4);
        const char *path = in_scratch("solid.png");
        CHECK(write_png(path, 512, 512, rgba));
        free(rgba);
        icons icons = icons_read(&path, 1);
        image made = icons_make(&icons, 48);
        CHECK_EQ_INT(48, made.size);
        for (int i = 0; i < 48 * 48; i++) {
            if (memcmp(made.rgba + 4 * i, colours[c], 4) != 0)
                printf("    pixel %d: %u %u %u %u\n", i, made.rgba[4 * i], made.rgba[4 * i + 1], made.rgba[4 * i + 2],
                       made.rgba[4 * i + 3]);
            CHECK(memcmp(made.rgba + 4 * i, colours[c], 4) == 0);
        }
        free(made.rgba);
    }
}

// Asks a 32 px PNG for 64 px twice, then for 16 px, printing nothing else.
TEST_CHILD(scaling_up_from_32_px) {
    scratch();
    const char *path = pattern_png("small icon.png", 32);
    CHECK(path);
    icons icons = icons_read(&path, 1);
    CHECK_EQ_INT(64, icons_make(&icons, 64).size);
    CHECK_EQ_INT(64, icons_make(&icons, 64).size);
    CHECK_EQ_INT(16, icons_make(&icons, 16).size);
    remove_scratch();
}

TEST(a_size_above_the_largest_png_warns_once_naming_the_size_and_the_file) {
    struct test_child child;
    SPAWN(scaling_up_from_32_px, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *newline = strchr(child.output, '\n');
    CHECK(newline && newline[1] == '\0');
    CHECK(strncmp(child.output, "cogtool: warning: ", 18) == 0);
    CHECK(strstr(child.output, "64 px"));
    CHECK(strstr(child.output, "small icon.png"));
}

SCRATCH_TEST(without_an_icon_every_size_comes_from_cogs_own) {
    const char *own = test_arg(2);
    if (!own) SKIP("no icon given: zig build test passes cog's own icon's path");
    icons cogs = icons_read(nullptr, 0), given = icons_read(&own, 1);
    CHECK_EQ_UINT(1, cogs.count);
    CHECK_EQ_STR(cog_icon_name, cogs.sources[0].name);
    // Every size the platforms ask for, up to iOS's 1024 px, which is cog's icon's own.
    static const int sizes[] = {16, 20, 24, 29, 32, 40, 48, 58, 60, 64, 72, 76, 80, 87, 96, 120, 128, 144,
                                152, 167, 180, 192, 256, 512, 1024};
    for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        image from_cogs = icons_make(&cogs, sizes[i]), from_given = icons_make(&given, sizes[i]);
        CHECK(same_image(from_cogs, sizes[i], from_given.rgba));
        free(from_cogs.rgba);
        free(from_given.rgba);
    }
    CHECK_EQ_UINT(0, cogs.warned_count);
}

SCRATCH_TEST(an_icon_encoded_as_a_png_reads_back_pixel_for_pixel) {
    image original = {24, pattern(24, 24)};
    size_t size;
    uint8_t *png = png_encode(original, &size);
    const char *path = in_scratch("encoded.png");
    CHECK(write_file(path, png, size));
    icons icons = icons_read(&path, 1);
    image made = icons_make(&icons, 24);
    CHECK(same_image(made, 24, original.rgba));
    free(png);
    free(made.rgba);
    free(original.rgba);
}

// ---- the files

SCRATCH_TEST(the_files_keep_every_path_and_byte_without_dotfiles_beside_the_cog_zips_notices) {
    const char *cog = cog_zip(), *root = in_scratch("bundle/root");
    size_t count;
    found_file *shipped = shipped_files(fixture(), cog, &count);
    copy_files(shipped, count, root);

    CHECK_EQ_UINT(packed_count + 1, count);
    for (int i = 0; i < packed_count; i++) {
        CHECK_EQ_STR(packed[i].path, shipped[i].path);
        path_buffer from, to;
        snprintf(from, sizeof from, "%s/%s", fixture(), packed[i].path);
        snprintf(to, sizeof to, "%s/%s", root, packed[i].path);
        size_t expected_size, copied_size;
        uint8_t *expected = read_file(from, &expected_size), *copied = read_file(to, &copied_size);
        CHECK(expected && copied);
        CHECK_EQ_UINT(packed[i].size, copied_size);
        CHECK(memcmp(expected, copied, copied_size) == 0);
        free(expected);
        free(copied);
    }
    for (int i = 0; i < left_out_count; i++) {
        path_buffer to;
        snprintf(to, sizeof to, "%s/%s", root, left_out[i]);
        CHECK(!exists(to));
    }
    path_buffer notices;
    snprintf(notices, sizeof notices, "%s/NOTICES.txt", root);
    size_t size;
    uint8_t *copied = read_file(notices, &size);
    CHECK(copied);
    CHECK_EQ_UINT(sizeof notices_text - 1, size);
    CHECK(memcmp(notices_text, copied, size) == 0);
    free(copied);

    // With no files, the notices alone.
    shipped = shipped_files(nullptr, cog, &count);
    CHECK_EQ_UINT(1, count);
    CHECK_EQ_STR("NOTICES.txt", shipped[0].path);
}

SCRATCH_TEST(a_cog_folder_without_notices_txt_is_refused) {
    const char *empty = in_scratch("empty/"), *out = in_scratch("out");
    struct test_child child;
    COGTOOL(&child, "bundle", "web", "--out", out, "--cog", empty, "--name", "Game", binary());
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, "--cog"));
    CHECK(strstr(child.output, "NOTICES.txt"));
    CHECK(!exists(out));
}
