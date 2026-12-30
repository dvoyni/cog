// cogtool's tests' shared helpers: files in UTF-8 paths, a scratch folder per test, and cogtool's runs.

#pragma once

#include "cog/core.h"
#include "test.h"

#include <stdint.h>
#include <stdio.h>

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

// ---- files, in UTF-8 paths

typedef char path_buffer[1024];

#if defined(_WIN32)
typedef wchar_t wide_buffer[1024];

// path in UTF-16, in out.
const wchar_t *wide(const char *path, wide_buffer out);
#endif

FILE *open_file(const char *path, const char *mode);

// The whole file at path, from malloc, its size in *size; NULL if it cannot be read.
uint8_t *read_file(const char *path, size_t *size);

bool write_file(const char *path, const void *bytes, size_t size);
bool exists(const char *path);
void make_folder(const char *path);

// Whether the file at path holds exactly the size bytes, printing its path where it does not.
bool holds(const char *path, const void *bytes, size_t size);

// Whether the file at path holds exactly text, as holds.
bool has_text(const char *path, const char *text);

// Whether the files at a and b hold the same bytes.
bool same_file(const char *a, const char *b);

// The big-endian 32-bit number at at, as PNGs and .icns files hold them.
uint32_t read_be32(const uint8_t *at);

// Whether the size bytes at png are a PNG of size by size pixels.
bool png_of_size(const uint8_t *png, size_t size, uint32_t pixels);

// Writes width by height pixels at path as a PNG, grey for 1 channel, RGB for 3 and RGBA for 4, of bits each, 8 or 16,
// the high byte first, its rows unfiltered and its zlib stream stored, not deflated.
bool write_png(const char *path, int width, int height, int channels, int bits, const uint8_t *samples);

typedef uint8_t (*sample_fn)(uint32_t channel, uint32_t x, uint32_t z);

// Writes a PNG of 8 bits in the scratch folder at name, its channels get_sample's from first on.
bool write_picture(const char *name, uint32_t width, uint32_t depth, uint32_t channels, uint32_t first,
                   sample_fn get_sample);

// ---- Mach-O

// The CPU types, file types and platforms of Mach-O headers.
enum : uint32_t {
    macho_arm64 = 0x0100000c,
    macho_x86_64 = 0x01000007,
    macho_execute = 2,
    macho_dylib = 6,
    macho_macos = 1,
    macho_ios = 2,
    macho_ios_simulator = 7,
};

// Writes a 64-bit Mach-O's header at path, for cpu and of file_type, with no load commands but a build version naming
// platform, where not 0, and one loading the library at library's path, where given.
bool write_macho(const char *path, uint32_t cpu, uint32_t file_type, uint32_t platform, const char *library);

// ---- PE and ELF

// The machines of PE headers and ELF headers.
enum : uint16_t { pe_amd64 = 0x8664, pe_arm64 = 0xaa64, pe_i386 = 0x14c };
enum : uint16_t { elf_x86_64 = 62, elf_aarch64 = 183, elf_arm = 40 };

// Writes a PE's headers at path, PE32+ for machine, an executable or, where dll, a DLL, importing the DLL named
// import where given.
bool write_pe(const char *path, uint16_t machine, bool dll, const char *import);

// The types of ELF files.
enum : uint16_t { elf_exec = 2, elf_dyn = 3 };

// Writes a little-endian ELF's headers at path, 64-bit unless the class is 1, for machine and of type, naming an
// interpreter where interpreter, with a dynamic section needing the library named needed and with the runpath, where
// either is given.
bool write_elf(const char *path, int elf_class, uint16_t machine, uint16_t type, bool interpreter, const char *needed,
               const char *runpath);

// ---- a game that uses Steam's plugin

// Adds to the file write_macho, write_pe or write_elf wrote at path, given a library it loads, an import of name from
// that library.
bool add_import(const char *path, const char *name);

// Adds to the file at path the mark Steam's plugin keeps in a program it is linked into.
bool add_steam_mark(const char *path);

// ---- Apple's tools

#if defined(__APPLE__)
#define ON_A_MAC()
#else
#define ON_A_MAC() SKIP("Apple's tools run on a Mac alone")
#endif

// Runs one of Apple's tools, at its path, with its arguments, into *child.
#define APPLE(child, ...)                                                                                            \
    do {                                                                                                             \
        const char *argv_[] = {__VA_ARGS__, nullptr};                                                                \
        RUN_PROGRAM(argv_, (child));                                                                                 \
    } while (0)

// Whether plutil reads key from the plist at path as raw, printing what it read where it does not.
bool plutil_reads(const char *path, const char *key, const char *raw);

// ---- a code-signing identity, in a keychain of the test's own

// The name of the self-signed code-signing identity make_signer makes.
#define SIGNER "cogtool test signer"

// Whether the tests run on GitHub Actions' disposable runner, where a test may put a keychain on the user's search
// list.
bool on_disposable_runner(void);

// Skips the test unless on GitHub Actions' disposable runner.
#define NEEDS_A_DISPOSABLE_RUNNER()                                                                                  \
    do {                                                                                                             \
        if (!on_disposable_runner())                                                                                 \
            SKIP("it puts a temporary keychain on the user's search list, so it runs on GitHub Actions' disposable " \
                 "macOS runner alone");                                                                              \
    } while (0)

// Makes the key and the self-signed code-signing certificate of SIGNER with openssl, in the scratch folder as
// signer.key and signer.pem: whether it made them.
bool make_signer_certificate(void);

// Makes SIGNER's key and certificate as make_signer_certificate does, and the identity they are in a new keychain in
// the scratch folder, which it puts first on the user's search list. At the test's end, however it ends, the search
// list is as it was and the keychain deleted. Whether it was all made.
bool make_signer(void);

// ---- a scratch folder per test, removed at its end

// The test's scratch folder.
extern path_buffer scratch_root;

// Makes a new folder for the test, with a space in its name for the command line to quote.
void scratch(void);

// The path of name in the scratch folder; a name ending in "/" is a folder, made here.
const char *in_scratch(const char *name);

// What the file at path in the scratch folder holds, for mount_file_bytes, kept until the child ends; ptr NULL where it
// is not there.
cog_bytes get_scratch_file(const char *path);

// Writes text at name in the scratch folder, making the folders it is in; its path.
const char *write_scratch(const char *name, const char *text);

// Removes the scratch folder and everything in it.
void remove_scratch(void);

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

// Runs cogtool with its arguments, into *child; skips without cogtool's path.
#define COGTOOL(child, ...)                                                               \
    do {                                                                                  \
        if (!test_arg(0)) SKIP("no cogtool given: zig build test passes its path");      \
        const char *argv_[] = {test_arg(0), __VA_ARGS__, nullptr};                        \
        RUN_PROGRAM(argv_, (child));                                                      \
    } while (0)

// Whether a run failed with exit code 1 or 2 and one line of output, "cogtool: " and the message.
bool failed_in_one_line(const struct test_child *child, int exit_code);

// The fixture folder's path, given by the build.
const char *fixture(void);
