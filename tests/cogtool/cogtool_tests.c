// cogtool through its command line (spec, Testing Decisions: the seams): its packs read back through
// cog_fs_create_memory and checked against the format's reader in platform's private header, its listings, and its
// failures. The build passes cogtool's path and the fixture folder's as the arguments after the filter.

// ftruncate and fileno, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/core.h"
#include "platform/platform.h"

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

// The fixture's files, in their pack's order, with their sizes, then the ones it leaves out: names starting with a dot.
typedef struct fixture_file {
    const char *path;
    uint64_t size;
} fixture_file;

static const fixture_file packed[] = {
    {"B.txt", 23},
    {"a.txt", 25},
    {"empty", 0},
    {"nested.txt", 21},
    {"nested/deep/data.bin", 37},
    {"nested/z.txt", 4},
    {"nested/\xc3\xa9.txt", 18},
};
constexpr int packed_count = sizeof packed / sizeof *packed;

static const char *const left_out[] = {".hidden", ".dotdir/inside.txt", "nested/.secret"};
constexpr int left_out_count = sizeof left_out / sizeof *left_out;

// The fixture's pack's FNV-1a hash, the same on every system.
constexpr uint64_t fixture_hash = 0x900ec6c974098f11;

static uint64_t fnv1a(const uint8_t *bytes, size_t size) {
    uint64_t hash = 0xcbf29ce484222325;
    for (size_t i = 0; i < size; i++) hash = (hash ^ bytes[i]) * 0x100000001b3;
    return hash;
}

// ---- files, in UTF-8 paths

typedef char path_buffer[1024];

#if defined(_WIN32)
typedef wchar_t wide_buffer[1024];

static const wchar_t *wide(const char *path, wide_buffer out) {
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, out, 1024) == 0) out[0] = L'\0';
    return out;
}
#endif

static FILE *open_file(const char *path, const char *mode) {
#if defined(_WIN32)
    wide_buffer w, m;
    return _wfopen(wide(path, w), wide(mode, m));
#else
    return fopen(path, mode);
#endif
}

// The whole file at path, from malloc, its size in *size; NULL if it cannot be read.
static uint8_t *read_file(const char *path, size_t *size) {
    FILE *f = open_file(path, "rb");
    if (!f) return nullptr;
    size_t capacity = 4096, length = 0;
    uint8_t *bytes = malloc(capacity);
    for (size_t got; (got = fread(bytes + length, 1, capacity - length, f)) > 0;)
        if ((length += got) == capacity) bytes = realloc(bytes, capacity *= 2);
    fclose(f);
    *size = length;
    return bytes;
}

static bool write_file(const char *path, const void *bytes, size_t size) {
    FILE *f = open_file(path, "wb");
    if (!f) return false;
    bool ok = fwrite(bytes, 1, size, f) == size;
    return fclose(f) == 0 && ok;
}

static bool exists(const char *path) {
    FILE *f = open_file(path, "rb");
    if (f) fclose(f);
    return f != nullptr;
}

static void make_folder(const char *path) {
#if defined(_WIN32)
    wide_buffer w;
    CreateDirectoryW(wide(path, w), nullptr);
#else
    mkdir(path, 0755);
#endif
}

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

// ---- a scratch folder per test, removed at its end

static path_buffer scratch_root;
static path_buffer made[32];
static int made_count;

// Makes a new folder for the test, with a space in its name for the command line to quote.
static void scratch(void) {
#if defined(_WIN32)
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    char root[4 * MAX_PATH];
    WideCharToMultiByte(CP_UTF8, 0, temp, -1, root, sizeof root, nullptr, nullptr);
    unsigned long id = GetCurrentProcessId();
#else
    const char *root = getenv("TMPDIR");
    if (!root || !root[0]) root = "/tmp";
    unsigned long id = (unsigned long)getpid();
#endif
    size_t length = strlen(root);
    const char *separator = root[length - 1] == '/' || root[length - 1] == '\\' ? "" : "/";
    static int count;
    snprintf(scratch_root, sizeof scratch_root, "%s%scogtool test %lu-%d", root, separator, id, count++);
    make_folder(scratch_root);
    made_count = 0;
}

// The path of name in the scratch folder, remembered to be removed; a name ending in "/" is a folder, made here.
static const char *in_scratch(const char *name) {
    char *path = made[made_count++];
    snprintf(path, sizeof(path_buffer), "%s/%s", scratch_root, name);
    size_t length = strlen(path);
    if (path[length - 1] == '/') {
        path[length - 1] = '\0';
        make_folder(path);
    }
    return path;
}

// Removes what the test made in the scratch folder, the last first, then the folder.
static void remove_scratch(void) {
    while (made_count > 0) {
        const char *path = made[--made_count];
#if defined(_WIN32)
        wide_buffer w;
        if (!DeleteFileW(wide(path, w))) RemoveDirectoryW(w);
#else
        if (remove(path) != 0) rmdir(path);
#endif
    }
#if defined(_WIN32)
    wide_buffer w;
    RemoveDirectoryW(wide(scratch_root, w));
#else
    rmdir(scratch_root);
#endif
}

// Defines a test whose body runs with a new scratch folder, removed once it ends, however it ends.
#define SCRATCH_TEST(name)                                                                \
    static void name##_in_scratch(void);                                                  \
    TEST(name) {                                                                          \
        scratch();                                                                        \
        name##_in_scratch();                                                              \
        remove_scratch();                                                                 \
    }                                                                                     \
    static void name##_in_scratch(void)

// ---- running cogtool

// Runs cogtool with up to three arguments, the rest NULL, into *child; skips without cogtool's path.
#define COGTOOL(child, ...)                                                               \
    do {                                                                                  \
        if (!test_arg(0)) SKIP("no cogtool given: zig build test passes its path");      \
        const char *argv_[] = {test_arg(0), __VA_ARGS__, nullptr};                        \
        RUN_PROGRAM(argv_, (child));                                                      \
    } while (0)

// Whether a run failed with exit code 1 or 2 and one line of output, "cogtool: " and the message.
static bool failed_in_one_line(const struct test_child *child, int exit_code) {
    const char *newline = strchr(child->output, '\n');
    bool ok = child->exit_code == exit_code && strncmp(child->output, "cogtool: ", 9) == 0 && newline &&
              newline[1] == '\0';
    if (!ok) printf("    exit %d, output \"%s\"\n", child->exit_code, child->output);
    return ok;
}

// The fixture folder's path, given by the build.
static const char *fixture(void) {
    return test_arg(1);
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
    cog_file f = cog_file_list(path);
    text[0] = '\0';
    uint32_t count = 0;
    const cog_fs_entry *entries = cog_file_get_entries(f, &count);
    if (cog_file_poll(f) != COG_FILE_READY) snprintf(text, sizeof text, "state %d", cog_file_poll(f));
    for (uint32_t i = 0; i < count; i++) {
        size_t length = strlen(text);
        if (entries[i].is_directory)
            snprintf(text + length, sizeof text - length, "%s%s/", i ? " " : "", entries[i].name);
        else
            snprintf(text + length, sizeof text - length, "%s%s:%llu", i ? " " : "", entries[i].name,
                     (unsigned long long)entries[i].size);
    }
    cog_file_close(f);
    return text;
}

static cog_file_state read_state(const char *path) {
    cog_file f = cog_file_read(path);
    cog_file_state state = cog_file_poll(f);
    cog_file_close(f);
    return state;
}

SCRATCH_TEST(a_packed_folder_reads_back_whole_through_a_memory_pack_without_its_dotfiles) {
    const char *out;
    PACK_FIXTURE(out, "fixture.pack");
    size_t size;
    uint8_t *pack = read_file(out, &size);
    CHECK(pack);
    // Only the pack answers, at once: the default disk mount at the root answers a listing later, on a background job.
    cog_fs_unmount(cog_fs_get_default());
    cog_fs fs = cog_fs_create_memory((cog_bytes){pack, size});
    CHECK(fs.id != 0);
    cog_fs_mount_read_only(fs, "fixture", 0);

    // Every file's bytes and size, as the folder has them.
    for (int i = 0; i < packed_count; i++) {
        path_buffer on_disk, in_pack;
        snprintf(on_disk, sizeof on_disk, "%s/%s", fixture(), packed[i].path);
        snprintf(in_pack, sizeof in_pack, "fixture/%s", packed[i].path);
        size_t expected_size;
        uint8_t *expected = read_file(on_disk, &expected_size);
        CHECK(expected);
        CHECK_EQ_UINT(packed[i].size, expected_size);
        cog_file read = cog_file_read(in_pack);
        cog_file stat = cog_file_stat(in_pack);
        CHECK_EQ_INT(COG_FILE_READY, cog_file_poll(read));
        CHECK(same_bytes(cog_file_get_data(read), expected, expected_size));
        CHECK_EQ_INT(COG_FILE_READY, cog_file_poll(stat));
        CHECK_EQ_UINT(expected_size, cog_file_get_info(stat).size);
        cog_file_close(read);
        cog_file_close(stat);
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
    cog_fs_destroy(fs);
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
    CHECK(cog_pack_read((cog_bytes){pack, size}, &toc, reason));
    CHECK_EQ_UINT(packed_count, toc.count);
    // The data follows the table in the paths' order, each file's at the next boundary and the gaps zeros.
    size_t at = 4;
    for (uint32_t i = 0; i < toc.count; i++) at += 12 + toc.files[i].path_length;
    for (uint32_t i = 0; i < toc.count; i++) {
        CHECK_EQ_UINT(strlen(packed[i].path), toc.files[i].path_length);
        CHECK(memcmp(packed[i].path, toc.files[i].path, toc.files[i].path_length) == 0);
        size_t offset = (size_t)((const uint8_t *)toc.files[i].data.ptr - pack);
        CHECK_EQ_UINT(0, offset % 16);
        CHECK_EQ_UINT((at + 15) / 16 * 16, offset);
        for (; at < offset; at++) CHECK_EQ_UINT(0, pack[at]);
        at = offset + toc.files[i].data.size;
    }
    CHECK_EQ_UINT(at, size);
    cog_free(toc.files);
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
    // Too short for its count; a count of 2 with one file's table; a file whose data runs past the end.
    const uint8_t short_pack[] = {1, 0};
    const uint8_t cut_table[] = {2, 0, 0, 0, 1, 0, 0, 0, 'a', 16, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 'b'};
    const uint8_t past_end[] = {1, 0, 0, 0, 1, 0, 0, 0, 'a', 17, 0, 0, 0, 1, 0, 0, 0};
    const struct {
        const uint8_t *bytes;
        size_t size;
        const char *says;
    } packs[] = {
        {short_pack, sizeof short_pack, "too short"},
        {cut_table, sizeof cut_table, "cut off"},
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
