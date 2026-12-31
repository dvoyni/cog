// cogtool through its command line (spec, Testing Decisions: the seams): its packs read back through
// fs_api->create_memory and checked against the format's reader in platform's private header, its listings,
// a resource set's files under their plain names, and its failures. The build passes cogtool's path and the fixture
// folder's as the arguments after the filter.

// ftruncate and fileno, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "scratch.h"

#include "cog.h"
#include "cogtool.h"
#include "platform/builtin/platform.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>

#include <sys/utime.h>
#include <winioctl.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>
#endif

// ---- the fixture

// The fixture's pack's FNV-1a hash, the same on every system.
constexpr uint64_t fixture_hash = 0xf82e967931c996ee;

static uint64_t fnv1a(const uint8_t *bytes, size_t size) {
    uint64_t hash = 0xcbf29ce484222325;
    for (size_t i = 0; i < size; i++) hash = (hash ^ bytes[i]) * 0x100000001b3;
    return hash;
}

// ---- the pack

// Sets a file's times to 2001's, far from the fixture's checkout.
static void set_old_times(const char *path) {
#if defined(_WIN32)
    wide_buffer w;
    struct _utimbuf times = {1000000000, 1000000000};
    _wutime(wide(path, w), &times);
#else
    struct utimbuf times = {1000000000, 1000000000};
    utime(path, &times);
#endif
}

// Packs the fixture into the scratch folder's name, giving the path.
#define PACK_FIXTURE(out, name)                                                           \
    do {                                                                                  \
        (out) = in_scratch(name);                                                         \
        struct test_child child_;                                                         \
        COGTOOL(&child_, "pack", fixture(), (out));                                       \
        CHECK_EQ_INT(0, child_.exit_code);                                                \
        CHECK_EQ_STR("", child_.output);                                                  \
    } while (0)

// ---- the pack read back

static bool same_bytes(cog_bytes data, const uint8_t *expected, size_t size) {
    return data.size == size && (size == 0 || memcmp(data.ptr, expected, size) == 0);
}

// What a list of path answers: its entries' names, a folder's with "/", a file's with its size.
static const char *list_text(const char *path) {
    static char text[256];
    cog_file f = fs_api->list(path);
    text[0] = '\0';
    uint32_t count = 0;
    const cog_fs_entry *entries = fs_api->get_entries(f, &count);
    if (fs_api->poll(f) != COG_FILE_READY) snprintf(text, sizeof text, "state %d", fs_api->poll(f));
    for (uint32_t i = 0; i < count; i++) {
        size_t length = strlen(text);
        if (entries[i].is_directory)
            snprintf(text + length, sizeof text - length, "%s%s/", i ? " " : "", entries[i].name);
        else
            snprintf(text + length, sizeof text - length, "%s%s:%llu", i ? " " : "", entries[i].name,
                     (unsigned long long)entries[i].size);
    }
    fs_api->close(f);
    return text;
}

static cog_file_state read_state(const char *path) {
    cog_file f = fs_api->read(path);
    cog_file_state state = fs_api->poll(f);
    fs_api->close(f);
    return state;
}

SCRATCH_TEST(a_packed_folder_reads_back_whole_through_a_memory_pack_without_its_dotfiles) {
    const char *out;
    PACK_FIXTURE(out, "fixture.pack");
    size_t size;
    uint8_t *pack = read_file(out, &size);
    CHECK(pack);
    // Only the pack answers, at once: the default disk mount at the root answers a listing later, on a background job.
    fs_api->unmount(fs_api->get_default());
    cog_fs fs = fs_api->create_memory((cog_bytes){pack, size});
    CHECK(fs.id != 0);
    fs_api->mount_read_only(fs, "fixture", 0);

    // Every file's bytes and size, as the folder has them.
    for (int i = 0; i < packed_count; i++) {
        path_buffer on_disk, in_pack;
        snprintf(on_disk, sizeof on_disk, "%s/%s", fixture(), packed[i].path);
        snprintf(in_pack, sizeof in_pack, "fixture/%s", packed[i].path);
        size_t expected_size;
        uint8_t *expected = read_file(on_disk, &expected_size);
        CHECK(expected);
        CHECK_EQ_UINT(packed[i].size, expected_size);
        cog_file read = fs_api->read(in_pack);
        cog_file stat = fs_api->stat(in_pack);
        CHECK_EQ_INT(COG_FILE_READY, fs_api->poll(read));
        CHECK(same_bytes(fs_api->get_data(read), expected, expected_size));
        CHECK_EQ_INT(COG_FILE_READY, fs_api->poll(stat));
        CHECK_EQ_UINT(expected_size, fs_api->get_info(stat).size);
        fs_api->close(read);
        fs_api->close(stat);
        free(expected);
    }
    // Its folders by their files, and no dotfile.
    CHECK_EQ_STR("B.txt:23 a.txt:25 empty:0 nested/ nested.txt:21", list_text("fixture"));
    CHECK_EQ_STR("deep/ z.txt:4 \xc3\xa9.txt:18", list_text("fixture/nested"));
    CHECK_EQ_STR("data.bin:37", list_text("fixture/nested/deep"));
    for (int i = 0; i < left_out_count; i++) {
        path_buffer in_pack;
        snprintf(in_pack, sizeof in_pack, "fixture/%s", left_out[i]);
        CHECK_EQ_INT(COG_FILE_NOT_FOUND, read_state(in_pack));
    }
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, read_state("fixture/.dotdir"));
    fs_api->destroy(fs);
    free(pack);
}

SCRATCH_TEST(every_data_offset_is_a_multiple_of_16_padded_with_zeros) {
    const char *out;
    PACK_FIXTURE(out, "fixture.pack");
    size_t size;
    uint8_t *pack = read_file(out, &size);
    CHECK(pack);
    cog_pack_toc toc;
    char reason[cog_pack_reason_size];
    CHECK(cog_pack_read((cog_bytes){pack, size}, size, &toc, reason));
    CHECK_EQ_UINT(packed_count, toc.count);
    // The data follows the table in the paths' order, each file's at the next boundary and the gaps zeros.
    size_t at = cog_pack_header_size;
    for (uint32_t i = 0; i < toc.count; i++) at += 12 + toc.files[i].path_length;
    for (uint32_t i = 0; i < toc.count; i++) {
        CHECK_EQ_UINT(strlen(packed[i].path), toc.files[i].path_length);
        CHECK(memcmp(packed[i].path, toc.files[i].path, toc.files[i].path_length) == 0);
        size_t offset = toc.files[i].offset;
        CHECK_EQ_UINT(0, offset % 16);
        CHECK_EQ_UINT((at + 15) / 16 * 16, offset);
        for (; at < offset; at++) CHECK_EQ_UINT(0, pack[at]);
        at = offset + toc.files[i].size;
    }
    CHECK_EQ_UINT(at, size);
    core_api->free(toc.files);
    free(pack);
}

SCRATCH_TEST(a_folder_packs_to_the_same_bytes_twice_and_from_a_copy_made_in_another_order_at_other_times) {
    const char *first, *second, *third;
    PACK_FIXTURE(first, "first.pack");
    PACK_FIXTURE(second, "second.pack");

    // The copy, made from the last file to the first, its dotfiles included, at 2001's times.
    const char *copy = in_scratch("copy/");
    in_scratch("copy/nested/");
    in_scratch("copy/nested/deep/");
    in_scratch("copy/.dotdir/");
    const char *all[packed_count + left_out_count];
    for (int i = 0; i < packed_count; i++) all[i] = packed[i].path;
    for (int i = 0; i < left_out_count; i++) all[packed_count + i] = left_out[i];
    for (int i = packed_count + left_out_count - 1; i >= 0; i--) {
        path_buffer from, name;
        snprintf(from, sizeof from, "%s/%s", fixture(), all[i]);
        snprintf(name, sizeof name, "copy/%s", all[i]);
        const char *to = in_scratch(name);
        size_t size;
        uint8_t *bytes = read_file(from, &size);
        CHECK(bytes);
        CHECK(write_file(to, bytes, size));
        set_old_times(to);
        free(bytes);
    }
    // Given with a separator at its end, which a Windows command line quotes before its closing quote.
#if defined(_WIN32)
    const char *ends = "\\";
#else
    const char *ends = "/";
#endif
    path_buffer copy_folder;
    snprintf(copy_folder, sizeof copy_folder, "%s%s", copy, ends);
    third = in_scratch("third.pack");
    struct test_child child;
    COGTOOL(&child, "pack", copy_folder, third);
    CHECK_EQ_INT(0, child.exit_code);

    size_t sizes[3];
    uint8_t *packs[3] = {read_file(first, &sizes[0]), read_file(second, &sizes[1]), read_file(third, &sizes[2])};
    CHECK(packs[0] && packs[1] && packs[2]);
    CHECK_EQ_UINT(sizes[0], sizes[1]);
    CHECK_EQ_UINT(sizes[0], sizes[2]);
    CHECK(memcmp(packs[0], packs[1], sizes[0]) == 0);
    CHECK(memcmp(packs[0], packs[2], sizes[0]) == 0);
    CHECK_EQ_UINT(fixture_hash, fnv1a(packs[0], sizes[0]));
    for (int i = 0; i < 3; i++) free(packs[i]);
}

SCRATCH_TEST(list_prints_each_path_in_order_with_its_size) {
    const char *out;
    PACK_FIXTURE(out, "fixture.pack");
    struct test_child child;
    COGTOOL(&child, "list", out);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("B.txt\t23\n"
                 "a.txt\t25\n"
                 "empty\t0\n"
                 "nested.txt\t21\n"
                 "nested/deep/data.bin\t37\n"
                 "nested/z.txt\t4\n"
                 "nested/\xc3\xa9.txt\t18\n",
                 child.output);
}

// ---- resource sets

// A folder of originals, a set's versions of two of them, another set's of one, and a file with no version. A version's
// own name sorts apart from the one it ships under: a.@web.z before a.m, and a.z after it.
static const char *folder_of_sets(void) {
    static const struct {
        const char *name, *text;
    } files[] = {
        {"folder/a.m", "a.m, the same in every build"},
        {"folder/a.z", "a.z, the original"},
        {"folder/a.@web.z", "a.z, the web's, longer than the original"},
        {"folder/sounds/some_sound.wav", "the sound, the original"},
        {"folder/sounds/some_sound.@web.wav", "the web's"},
        {"folder/sounds/some_sound.@phone.wav", "the phone's"},
    };
    for (size_t i = 0; i < sizeof files / sizeof *files; i++)
        if (!write_scratch(files[i].name, files[i].text)) return nullptr;
    return in_scratch("folder");
}

// Checks the packs at the scratch folder's names a and b hold the same bytes.
#define CHECK_SAME_PACK(a, b) CHECK(same_file(in_scratch(a), in_scratch(b)))

// The pack's hash, the same on every system, of folder_of_sets packed for web.
constexpr uint64_t web_set_hash = 0x44069bb48e77da30;

SCRATCH_TEST(a_set_ships_its_versions_under_the_originals_names_as_a_plain_folder_of_them_packs) {
    const char *folder = folder_of_sets();
    CHECK(folder);
    struct test_child child;
    COGTOOL(&child, "pack", "--resource-set", "web", folder, in_scratch("web.pack"));
    CHECK_EQ_STR("resource set web: 2 files replaced, 0 added\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);

    CHECK(write_scratch("plain/a.m", "a.m, the same in every build"));
    CHECK(write_scratch("plain/a.z", "a.z, the web's, longer than the original"));
    CHECK(write_scratch("plain/sounds/some_sound.wav", "the web's"));
    COGTOOL(&child, "pack", in_scratch("plain"), in_scratch("plain.pack"));
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_SAME_PACK("plain.pack", "web.pack");
    size_t size;
    uint8_t *pack = read_file(in_scratch("web.pack"), &size);
    CHECK(pack);
    CHECK_EQ_UINT(web_set_hash, fnv1a(pack, size));
    free(pack);

    // The flag after the paths, as bundle takes its own.
    COGTOOL(&child, "pack", folder, in_scratch("after.pack"), "--resource-set", "web");
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_SAME_PACK("web.pack", "after.pack");
}

SCRATCH_TEST(without_a_set_or_with_one_of_no_files_the_originals_alone_ship) {
    const char *folder = folder_of_sets();
    CHECK(folder);
    CHECK(write_scratch("plain/a.m", "a.m, the same in every build"));
    CHECK(write_scratch("plain/a.z", "a.z, the original"));
    CHECK(write_scratch("plain/sounds/some_sound.wav", "the sound, the original"));
    struct test_child child;
    COGTOOL(&child, "pack", in_scratch("plain"), in_scratch("plain.pack"));
    CHECK_EQ_INT(0, child.exit_code);

    COGTOOL(&child, "pack", folder, in_scratch("none.pack"));
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_SAME_PACK("plain.pack", "none.pack");
    // A set's name is matched whole.
    static const char *const sets[] = {"we", "webs", "Web"};
    for (size_t i = 0; i < sizeof sets / sizeof *sets; i++) {
        COGTOOL(&child, "pack", "--resource-set", sets[i], folder, in_scratch("other.pack"));
        path_buffer text;
        snprintf(text, sizeof text, "resource set %s: 0 files replaced, 0 added\n", sets[i]);
        CHECK_EQ_STR(text, child.output);
        CHECK_EQ_INT(0, child.exit_code);
        CHECK_SAME_PACK("plain.pack", "other.pack");
    }
    COGTOOL(&child, "pack", "--resource-set", "phone", folder, in_scratch("phone.pack"));
    CHECK_EQ_STR("resource set phone: 1 file replaced, 0 added\n", child.output);
}

SCRATCH_TEST(a_version_with_no_original_ships_under_its_plain_name_for_its_set_alone) {
    const char *folder = folder_of_sets();
    CHECK(folder);
    // Each sorts under its plain name: hero.png.traits between a.z and sounds/, b.txt before it.
    CHECK(write_scratch("folder/hero.png.@web.traits", "the web's traits"));
    CHECK(write_scratch("folder/b.@web.txt", "b"));
    CHECK(write_scratch("folder/sounds/some_sound.@web.mp3", "of another extension"));
    CHECK(write_scratch("folder/some_sound.@web.wav", "its namesake is in sounds/"));
    struct test_child child;
    COGTOOL(&child, "pack", "--resource-set", "web", folder, in_scratch("web.pack"));
    CHECK_EQ_STR("resource set web: 2 files replaced, 4 added\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);

    CHECK(write_scratch("plain/a.m", "a.m, the same in every build"));
    CHECK(write_scratch("plain/a.z", "a.z, the web's, longer than the original"));
    CHECK(write_scratch("plain/sounds/some_sound.wav", "the web's"));
    CHECK(write_scratch("plain/hero.png.traits", "the web's traits"));
    CHECK(write_scratch("plain/b.txt", "b"));
    CHECK(write_scratch("plain/sounds/some_sound.mp3", "of another extension"));
    CHECK(write_scratch("plain/some_sound.wav", "its namesake is in sounds/"));
    COGTOOL(&child, "pack", in_scratch("plain"), in_scratch("plain.pack"));
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_SAME_PACK("plain.pack", "web.pack");

    // Left out with no error for another set and for none.
    COGTOOL(&child, "pack", "--resource-set", "phone", folder, in_scratch("phone.pack"));
    CHECK_EQ_STR("resource set phone: 1 file replaced, 0 added\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    COGTOOL(&child, "list", in_scratch("phone.pack"));
    CHECK_EQ_STR("a.m\t28\na.z\t17\nsounds/some_sound.wav\t11\n", child.output);
    COGTOOL(&child, "pack", folder, in_scratch("none.pack"));
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    COGTOOL(&child, "list", in_scratch("none.pack"));
    CHECK_EQ_STR("a.m\t28\na.z\t17\nsounds/some_sound.wav\t23\n", child.output);
}

SCRATCH_TEST(a_name_of_no_versions_form_fails_naming_it_for_the_set_asked_for_another_and_none) {
    static const char *const wrong[] = {
        "folder/a.@web",
        "folder/a.@.z",
        "folder/a.@web.",
        "folder/a.@web.b.z",
        "folder/hero.@web.png.traits",
        "folder/a.@web.@hd.z", // a version of a version
        "folder/a.@@web.z",    // a set no flag can name
#if !defined(_WIN32)
        "folder/a.@web\\b", // a backslash in its name
#endif
    };
    const char *folder = folder_of_sets(), *out = in_scratch("out.pack");
    CHECK(folder);
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
#if defined(_WIN32)
        // Windows drops a dot that ends a name.
        if (strcmp(wrong[i], "folder/a.@web.") == 0) continue;
#endif
        const char *version = write_scratch(wrong[i], "x");
        CHECK(version);
        struct test_child children[3];
        COGTOOL(&children[0], "pack", "--resource-set", "web", folder, out);
        COGTOOL(&children[1], "pack", "--resource-set", "phone", folder, out);
        COGTOOL(&children[2], "pack", folder, out);
        for (int run = 0; run < 3; run++) {
            CHECK(failed_in_one_line(&children[run], 1));
            CHECK(strstr(children[run].output, version));
            CHECK(strstr(children[run].output, "<name>.@<set>.<extension>"));
        }
        CHECK(!exists(out));
        system_remove(version);
    }
}

SCRATCH_TEST(a_version_shipping_under_a_folders_name_fails_naming_both) {
    const char *folder = in_scratch("folder"), *out = in_scratch("out.pack");
    const char *version = write_scratch("folder/art.@web.d", "a file");
    // Between art.d and art.d/ in the paths' order.
    CHECK(version && write_scratch("folder/art.d-1.txt", "beside"));
    const char *inside = write_scratch("folder/art.d/a.@web.txt", "the web's");
    CHECK(inside);
    struct test_child child;
    COGTOOL(&child, "pack", "--resource-set", "web", folder, out);
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, version) && strstr(child.output, inside));
    CHECK(!exists(out));
    // Where neither ships, they are in no one's place.
    COGTOOL(&child, "pack", "--resource-set", "phone", folder, out);
    CHECK_EQ_INT(0, child.exit_code);
}

SCRATCH_TEST(a_name_holding_an_at_sign_elsewhere_is_a_plain_files) {
    CHECK(write_scratch("folder/icon@2x.png", "twice"));
    CHECK(write_scratch("folder/@home.txt", "home"));
    // A folder's name makes no version of what it holds.
    CHECK(write_scratch("folder/art.@web.d/a.txt", "a"));
    struct test_child child;
    COGTOOL(&child, "pack", "--resource-set", "web", in_scratch("folder"), in_scratch("out.pack"));
    CHECK_EQ_STR("resource set web: 0 files replaced, 0 added\n", child.output);
    COGTOOL(&child, "list", in_scratch("out.pack"));
    CHECK_EQ_STR("@home.txt\t4\nart.@web.d/a.txt\t1\nicon@2x.png\t5\n", child.output);
}

SCRATCH_TEST(a_set_given_twice_without_a_name_or_with_a_name_no_file_can_have_fails_writing_no_pack) {
    const char *folder = folder_of_sets(), *out = in_scratch("out.pack");
    CHECK(folder);
    struct test_child child;
    COGTOOL(&child, "pack", "--resource-set", "web", "--resource-set", "web", folder, out);
    CHECK(failed_in_one_line(&child, 2));
    COGTOOL(&child, "pack", folder, out, "--resource-set");
    CHECK(failed_in_one_line(&child, 2));
    static const char *const sets[] = {"", "@web", ".@web", "web.wav", "sounds/web", "sounds\\web"};
    for (size_t i = 0; i < sizeof sets / sizeof *sets; i++) {
        COGTOOL(&child, "pack", "--resource-set", sets[i], folder, out);
        CHECK(failed_in_one_line(&child, 1));
        CHECK(strstr(child.output, "--resource-set"));
    }
    CHECK(!exists(out));
}

// ---- failures

SCRATCH_TEST(packing_a_missing_folder_fails_in_one_line_writing_no_pack) {
    const char *missing = in_scratch("missing"), *out = in_scratch("out.pack"), *temporary = in_scratch("out.pack.tmp");
    struct test_child child;
    COGTOOL(&child, "pack", missing, out);
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, "missing"));
    CHECK(!exists(out));
    CHECK(!exists(temporary));
}

SCRATCH_TEST(packing_an_unreadable_file_fails_in_one_line_leaving_the_pack_there_as_it_was) {
    const char *folder = in_scratch("folder/");
    const char *readable = in_scratch("folder/a.txt"), *unreadable = in_scratch("folder/b.txt");
    const char *out = in_scratch("out.pack"), *temporary = in_scratch("out.pack.tmp");
    CHECK(write_file(readable, "fine", 4));
    CHECK(write_file(unreadable, "locked", 6));
    CHECK(write_file(out, "the old pack", 12));
    struct test_child child;
#if defined(_WIN32)
    // Held open with no sharing, b.txt cannot be opened by anyone else.
    wide_buffer w;
    HANDLE held = CreateFileW(wide(unreadable, w), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    COGTOOL(&child, "pack", folder, out);
    CloseHandle(held);
#else
    chmod(unreadable, 0);
    FILE *f = fopen(unreadable, "rb");
    if (f) {
        fclose(f);
        SKIP("this user reads files whatever their permissions: root");
    }
    COGTOOL(&child, "pack", folder, out);
    chmod(unreadable, 0644);
#endif
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, "b.txt"));
    size_t size;
    uint8_t *old = read_file(out, &size);
    CHECK(old && size == 12 && memcmp(old, "the old pack", 12) == 0);
    free(old);
    CHECK(!exists(temporary));
}

SCRATCH_TEST(packing_a_path_cog_refuses_fails_in_one_line_writing_no_pack) {
    const char *folder = in_scratch("folder/"), *file = in_scratch("folder/a..b.txt"), *out = in_scratch("out.pack");
    CHECK(write_file(file, "x", 1));
    struct test_child child;
    COGTOOL(&child, "pack", folder, out);
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, "\"..\""));
    CHECK(!exists(out));
}

SCRATCH_TEST(packing_past_4_gb_fails_in_one_line_writing_no_pack) {
    const char *folder = in_scratch("folder/"), *big = in_scratch("folder/big.bin"), *out = in_scratch("out.pack");
    // A sparse file of 4 GB, which takes no room on the disk and is never read.
    int64_t size = (int64_t)1 << 32;
#if defined(_WIN32)
    wide_buffer w;
    HANDLE file = CreateFileW(wide(big, w), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    CHECK(file != INVALID_HANDLE_VALUE);
    DWORD returned;
    bool ok = DeviceIoControl(file, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &returned, nullptr) &&
              SetFilePointerEx(file, (LARGE_INTEGER){.QuadPart = size}, nullptr, FILE_BEGIN) && SetEndOfFile(file);
    CloseHandle(file);
    CHECK(ok);
#else
    FILE *f = fopen(big, "wb");
    CHECK(f);
    bool ok = ftruncate(fileno(f), size) == 0;
    fclose(f);
    CHECK(ok);
#endif
    struct test_child child;
    COGTOOL(&child, "pack", folder, out);
    CHECK(failed_in_one_line(&child, 1));
    CHECK(strstr(child.output, "4 GB"));
    CHECK(!exists(out));
}

SCRATCH_TEST(listing_a_malformed_pack_fails_in_one_line) {
    const char *out = in_scratch("bad.pack");
    // Too short for its header; an older cogtool's, with no mark; a table that ends in its second file's path, and one
    // that goes on past its one file; a file whose data runs past the end.
    const uint8_t short_pack[] = {'c', 'o', 'g', 'p', 1, 0};
    const uint8_t older_pack[] = {1, 0, 0, 0, 1, 0, 0, 0, 'a', 17, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t cut_table[] = {'c', 'o', 'g', 'p', 26, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 'a', 12, 0, 0, 0,
                                 0,   0,   0,   0,   2,  0, 0, 0, 'b', 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t long_table[] = {'c', 'o', 'g', 'p', 15, 0, 0, 0, 1, 0, 0, 0, 1, 0,
                                  0,   0,   'a', 12,  0,  0, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t past_end[] = {'c', 'o', 'g', 'p', 13, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 'a', 25, 0, 0, 0, 1, 0, 0, 0};
    const struct {
        const uint8_t *bytes;
        size_t size;
        const char *says;
    } packs[] = {
        {short_pack, sizeof short_pack, "too short"},
        {older_pack, sizeof older_pack, "to be packed again"},
        {cut_table, sizeof cut_table, "cut off at file 1"},
        {long_table, sizeof long_table, "2 bytes longer than its 1 files take"},
        {past_end, sizeof past_end, "run past"},
    };
    for (size_t i = 0; i < sizeof packs / sizeof *packs; i++) {
        CHECK(write_file(out, packs[i].bytes, packs[i].size));
        struct test_child child;
        COGTOOL(&child, "list", out);
        CHECK(failed_in_one_line(&child, 1));
        CHECK(strstr(child.output, packs[i].says));
    }
    struct test_child child;
    COGTOOL(&child, "list", in_scratch("missing.pack"));
    CHECK(failed_in_one_line(&child, 1));
}

SCRATCH_TEST(wrong_arguments_fail_in_one_line_of_usage_writing_no_pack) {
    const char *out = in_scratch("out.pack");
    struct test_child child;
    COGTOOL(&child, nullptr);
    CHECK(failed_in_one_line(&child, 2));
    CHECK(strstr(child.output, "usage"));
    COGTOOL(&child, "pack", fixture());
    CHECK(failed_in_one_line(&child, 2));
    COGTOOL(&child, "list", out, out);
    CHECK(failed_in_one_line(&child, 2));
    COGTOOL(&child, "unpack", fixture(), out);
    CHECK(failed_in_one_line(&child, 2));
    CHECK(!exists(out));
}
