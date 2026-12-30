// cogtool's tests' shared helpers (scratch.h).

// getenv and getpid, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "scratch.h"

#include "cogtool.h"
#include "storefront/steam/mark.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

// ---- files, in UTF-8 paths

#if defined(_WIN32)
const wchar_t *wide(const char *path, wide_buffer out) {
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, out, 1024) == 0) out[0] = L'\0';
    return out;
}
#endif

FILE *open_file(const char *path, const char *mode) {
#if defined(_WIN32)
    wide_buffer w, m;
    return _wfopen(wide(path, w), wide(mode, m));
#else
    return fopen(path, mode);
#endif
}

// The whole file at path, from malloc, its size in *size; NULL if it cannot be read.
uint8_t *read_file(const char *path, size_t *size) {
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

bool write_file(const char *path, const void *bytes, size_t size) {
    FILE *f = open_file(path, "wb");
    if (!f) return false;
    bool ok = fwrite(bytes, 1, size, f) == size;
    return fclose(f) == 0 && ok;
}

bool exists(const char *path) {
#if defined(_WIN32)
    // A folder too, which fopen cannot open there.
    wide_buffer w;
    return GetFileAttributesW(wide(path, w)) != INVALID_FILE_ATTRIBUTES;
#else
    FILE *f = open_file(path, "rb");
    if (f) fclose(f);
    return f != nullptr;
#endif
}

void make_folder(const char *path) {
#if defined(_WIN32)
    wide_buffer w;
    CreateDirectoryW(wide(path, w), nullptr);
#else
    mkdir(path, 0755);
#endif
}

bool holds(const char *path, const void *bytes, size_t size) {
    size_t got;
    uint8_t *read = read_file(path, &got);
    bool same = read && got == size && memcmp(read, bytes, size) == 0;
    if (!same) printf("    %s does not hold what it should\n", path);
    free(read);
    return same;
}

bool has_text(const char *path, const char *text) {
    return holds(path, text, strlen(text));
}

bool same_file(const char *a, const char *b) {
    size_t size;
    uint8_t *bytes = read_file(a, &size);
    bool same = bytes && holds(b, bytes, size);
    free(bytes);
    return same;
}

uint32_t read_be32(const uint8_t *at) {
    return (uint32_t)at[0] << 24 | (uint32_t)at[1] << 16 | (uint32_t)at[2] << 8 | (uint32_t)at[3];
}

bool png_of_size(const uint8_t *png, size_t size, uint32_t pixels) {
    bool ok = size >= 24 && memcmp(png, "\x89PNG\r\n\x1a\n", 8) == 0 && memcmp(png + 12, "IHDR", 4) == 0 &&
              read_be32(png + 16) == pixels && read_be32(png + 20) == pixels;
    if (!ok) printf("    not a PNG of %u px\n", pixels);
    return ok;
}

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

bool write_png(const char *path, int width, int height, int channels, int bits, const uint8_t *samples) {
    size_t row_size = (size_t)width * (size_t)channels * (size_t)bits / 8;
    size_t row = 1 + row_size, raw_size = row * (size_t)height;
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
            uint8_t byte = x == 0 ? 0 : samples[y * row_size + x - 1];
            *z++ = byte;
            a = (a + byte) % 65521, b = (b + a) % 65521;
        }
    }
    put_be32(z, b << 16 | a);
    uint8_t *at = png;
    memcpy(at, "\x89PNG\r\n\x1a\n", 8);
    at += 8;
    uint8_t header[13] = {0, 0, 0, 0, 0, 0, 0, 0, (uint8_t)bits, channels == 1 ? 0 : channels == 3 ? 2 : 6, 0, 0, 0};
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

bool write_picture(const char *name, uint32_t width, uint32_t depth, uint32_t channels, uint32_t first,
                   sample_fn get_sample) {
    uint8_t *samples = malloc((size_t)width * depth * channels), *to = samples;
    for (uint32_t z = 0; z < depth; z++)
        for (uint32_t x = 0; x < width; x++)
            for (uint32_t i = 0; i < channels; i++) *to++ = get_sample(first + i, x, z);
    const bool is_written = write_png(in_scratch(name), (int)width, (int)depth, (int)channels, 8, samples);
    free(samples);
    return is_written;
}

// ---- Mach-O, PE and ELF

static void put_le16(uint8_t *at, uint16_t value) {
    at[0] = (uint8_t)value, at[1] = (uint8_t)(value >> 8);
}

static void put_le32(uint8_t *at, uint32_t value) {
    put_le16(at, (uint16_t)value), put_le16(at + 2, (uint16_t)(value >> 16));
}

static void put_le64(uint8_t *at, uint64_t value) {
    put_le32(at, (uint32_t)value), put_le32(at + 4, (uint32_t)(value >> 32));
}

bool write_macho(const char *path, uint32_t cpu, uint32_t file_type, uint32_t platform, const char *library) {
    uint8_t bytes[512] = {};
    put_le32(bytes, 0xfeedfacf);
    put_le32(bytes + 4, cpu);
    put_le32(bytes + 12, file_type);
    size_t size = 32;
    uint32_t count = 0;
    if (platform) {
        // LC_BUILD_VERSION: its kind and size, the platform, the oldest version and the SDK's, and no tools.
        put_le32(bytes + size, 0x32);
        put_le32(bytes + size + 4, 24);
        put_le32(bytes + size + 8, platform);
        size += 24, count++;
    }
    if (library) {
        // LC_LOAD_DYLIB: its kind and size, its name's offset, a timestamp and two versions, then the name, padded
        // to 8 bytes.
        size_t command_size = (24 + strlen(library) + 1 + 7) / 8 * 8;
        put_le32(bytes + size, 0x0c);
        put_le32(bytes + size + 4, (uint32_t)command_size);
        put_le32(bytes + size + 8, 24);
        memcpy(bytes + size + 24, library, strlen(library));
        size += command_size, count++;
    }
    put_le32(bytes + 16, count);
    put_le32(bytes + 20, (uint32_t)(size - 32));
    return write_file(path, bytes, size);
}

bool write_pe(const char *path, uint16_t machine, bool dll, const char *import) {
    uint8_t bytes[0x400] = {'M', 'Z'};
    put_le32(bytes + 0x3c, 0x40);
    // The PE header: its machine, one section, a 240-byte optional header, and executable, large address aware, and
    // a DLL where dll.
    memcpy(bytes + 0x40, "PE\0\0", 4);
    put_le16(bytes + 0x44, machine);
    put_le16(bytes + 0x46, 1);
    put_le16(bytes + 0x54, 240);
    put_le16(bytes + 0x56, 0x0022 | (dll ? 0x2000 : 0));
    // The optional header, PE32+, with 16 data directories, the import table's the second.
    uint8_t *optional = bytes + 0x58;
    put_le16(optional, 0x20b);
    put_le32(optional + 108, 16);
    // .idata: 0x200 bytes at address 0x1000, from offset 0x200 in the file.
    uint8_t *section = optional + 240;
    memcpy(section, ".idata", 6);
    put_le32(section + 8, 0x200);
    put_le32(section + 12, 0x1000);
    put_le32(section + 16, 0x200);
    put_le32(section + 20, 0x200);
    if (import) {
        put_le32(optional + 120, 0x1000);
        put_le32(optional + 124, 40);
        // A descriptor naming the DLL at 0x1040, then one of zeros.
        put_le32(bytes + 0x200 + 12, 0x1040);
        memcpy(bytes + 0x240, import, strlen(import));
    }
    return write_file(path, bytes, sizeof bytes);
}

bool write_elf(const char *path, int elf_class, uint16_t machine, uint16_t type, bool interpreter, const char *needed,
               const char *runpath) {
    uint8_t bytes[0x400] = {0x7f, 'E', 'L', 'F', (uint8_t)elf_class, 1, 1};
    put_le16(bytes + 16, type);
    put_le16(bytes + 18, machine);
    put_le32(bytes + 20, 1);
    // Three program headers, of 56 bytes, after the 64 of the header.
    put_le64(bytes + 32, 64);
    put_le16(bytes + 52, 64);
    put_le16(bytes + 54, 56);
    put_le16(bytes + 56, 3);
    // The whole file loaded at 0x400000.
    uint8_t *load = bytes + 64;
    put_le32(load, 1);
    put_le64(load + 16, 0x400000);
    put_le64(load + 32, sizeof bytes);
    put_le64(load + 40, sizeof bytes);
    // The dynamic section at 0x200, its strings at 0x300, and the interpreter's path at 0x380.
    uint8_t *dynamic = bytes + 0x200, *strings = bytes + 0x300;
    size_t entries = 0, string_size = 1;
    const char *named[] = {needed, runpath};
    const uint64_t tags[] = {1, 29};
    for (int i = 0; i < 2; i++) {
        if (!named[i]) continue;
        put_le64(dynamic + 16 * entries, tags[i]);
        put_le64(dynamic + 16 * entries++ + 8, string_size);
        memcpy(strings + string_size, named[i], strlen(named[i]));
        string_size += strlen(named[i]) + 1;
    }
    if (entries) {
        put_le64(dynamic + 16 * entries, 5);
        put_le64(dynamic + 16 * entries++ + 8, 0x400300);
        uint8_t *header = bytes + 64 + 56;
        put_le32(header, 2);
        put_le64(header + 8, 0x200);
        put_le64(header + 16, 0x400200);
        put_le64(header + 32, 16 * (entries + 1));
    }
    if (interpreter) {
        static const char interpreter_path[] = "/lib64/ld-linux-x86-64.so.2";
        uint8_t *header = bytes + 64 + 2 * 56;
        put_le32(header, 3);
        put_le64(header + 8, 0x380);
        put_le64(header + 32, sizeof interpreter_path);
        memcpy(bytes + 0x380, interpreter_path, sizeof interpreter_path);
    }
    return write_file(path, bytes, sizeof bytes);
}

// ---- a game that uses Steam's plugin

bool add_import(const char *path, const char *name) {
    size_t size, name_size = strlen(name) + 1;
    uint8_t *bytes = read_file(path, &size);
    if (!bytes) return false;
    bytes = realloc(bytes, size + 24 + 2 + name_size);
    if (bytes[0] == 'M') {
        // The descriptor's lookup table at 0x1080: an import by ordinal, then the name's address, before which are two
        // bytes of hint, then zeros.
        put_le32(bytes + 0x200, 0x1080);
        put_le64(bytes + 0x280, 0x8000000000000001);
        put_le32(bytes + 0x288, 0x10a0);
        memcpy(bytes + 0x2a2, name, name_size);
    } else if (bytes[0] == 0x7f) {
        // The name among the strings, and their size in the dynamic section's first free entry.
        memcpy(bytes + 0x340, name, name_size);
        uint8_t *entry = bytes + 0x200;
        while (read_le32(entry)) entry += 16;
        put_le64(entry, 10);
        put_le64(entry + 8, 0x80);
    } else {
        // LC_SYMTAB: its kind and size, no symbols, and the names after it, the first empty, C's with an underscore.
        put_le32(bytes + 16, read_le32(bytes + 16) + 1);
        put_le32(bytes + 20, read_le32(bytes + 20) + 24);
        const uint32_t command[] = {0x02, 24, 0, 0, (uint32_t)size + 24, (uint32_t)name_size + 2};
        for (int i = 0; i < 6; i++) put_le32(bytes + size + 4 * i, command[i]);
        memcpy(bytes + size + 24, "\0_", 2);
        memcpy(bytes + size + 26, name, name_size);
        size += 26 + name_size;
    }
    bool ok = write_file(path, bytes, size);
    free(bytes);
    return ok;
}

bool add_steam_mark(const char *path) {
    FILE *f = open_file(path, "ab");
    if (!f) return false;
    bool ok = fwrite(COG_STEAM_MARK, sizeof COG_STEAM_MARK, 1, f) == 1;
    return fclose(f) == 0 && ok;
}

// ---- Apple's tools

bool plutil_reads(const char *path, const char *key, const char *raw) {
    struct test_child child;
    const char *argv[] = {"/usr/bin/plutil", "-extract", key, "raw", "-o", "-", path, nullptr};
    if (!test_run_program(argv, &child, __FILE__, __LINE__)) return false;
    char *newline = strchr(child.output, '\n');
    if (newline) *newline = '\0';
    bool reads = child.exit_code == 0 && strcmp(child.output, raw) == 0;
    if (!reads) printf("    plutil reads %s as \"%s\", not \"%s\"\n", key, child.output, raw);
    return reads;
}

// ---- a code-signing identity, in a keychain of the test's own

static const char signer_config[] = "[req]\n"
                                    "distinguished_name = dn\n"
                                    "x509_extensions = ext\n"
                                    "prompt = no\n"
                                    "[dn]\n"
                                    "CN = " SIGNER "\n"
                                    "[ext]\n"
                                    "basicConstraints = critical,CA:false\n"
                                    "keyUsage = critical,digitalSignature\n"
                                    "extendedKeyUsage = critical,codeSigning\n";

// The user's keychain search list as it was before the test, given back at its end, and the test's keychain.
static path_buffer search_list[16];
static int search_list_count;
static path_buffer signer_keychain;

// Runs the program at argv[0] with its arguments, printing its output unless it exits with 0: whether it did.
static bool run_ok(const char *const *argv) {
    struct test_child child;
    if (!test_run_program(argv, &child, __FILE__, __LINE__)) return false;
    if (child.exit_code != 0) printf("    %s: %s", argv[0], child.output);
    return child.exit_code == 0;
}

// Reads the user's keychain search list into search_list: security prints each keychain on its line, quoted.
static bool read_search_list(void) {
    struct test_child child;
    const char *argv[] = {"/usr/bin/security", "list-keychains", "-d", "user", nullptr};
    if (!test_run_program(argv, &child, __FILE__, __LINE__) || child.exit_code != 0) return false;
    search_list_count = 0;
    for (const char *at = child.output; (at = strchr(at, '"')) && search_list_count < 16;) {
        const char *end = strchr(at + 1, '"');
        if (!end) break;
        snprintf(search_list[search_list_count++], sizeof(path_buffer), "%.*s", (int)(end - at - 1), at + 1);
        at = end + 1;
    }
    return search_list_count > 0;
}

// Sets the user's keychain search list to first, where given, then search_list.
static void set_search_list(const char *first) {
    const char *argv[24] = {"/usr/bin/security", "list-keychains", "-d", "user", "-s"};
    int count = 5;
    if (first) argv[count++] = first;
    for (int i = 0; i < search_list_count; i++) argv[count++] = search_list[i];
    run_ok(argv);
}

// Gives the user's search list back as it was, and deletes the test's keychain.
static void remove_signer(void) {
    set_search_list(nullptr);
    struct test_child child;
    const char *argv[] = {"/usr/bin/security", "delete-keychain", signer_keychain, nullptr};
    test_run_program(argv, &child, __FILE__, __LINE__);
}

bool on_disposable_runner(void) {
    const char *actions = getenv("GITHUB_ACTIONS");
    return actions && strcmp(actions, "true") == 0;
}

bool make_signer_certificate(void) {
    const char *config = in_scratch("signer.cnf"), *key = in_scratch("signer.key"),
               *certificate = in_scratch("signer.pem");
    return write_file(config, signer_config, sizeof signer_config - 1) &&
           run_ok((const char *const[]){"/usr/bin/openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout",
                                        key, "-out", certificate, "-days", "2", "-config", config, nullptr});
}

bool make_signer(void) {
    const char *key = in_scratch("signer.key"), *certificate = in_scratch("signer.pem"),
               *p12 = in_scratch("signer.p12");
    if (!make_signer_certificate() ||
        !run_ok((const char *const[]){"/usr/bin/openssl", "pkcs12", "-export", "-inkey", key, "-in", certificate,
                                      "-out", p12, "-passout", "pass:cogtool", nullptr}) ||
        !read_search_list())
        return false;
    snprintf(signer_keychain, sizeof signer_keychain, "%s/cogtool.keychain-db", scratch_root);
    if (!run_ok((const char *const[]){"/usr/bin/security", "create-keychain", "-p", "cogtool", signer_keychain,
                                      nullptr}))
        return false;
    test_at_end(remove_signer);
    set_search_list(signer_keychain);
    return run_ok((const char *const[]){"/usr/bin/security", "unlock-keychain", "-p", "cogtool", signer_keychain,
                                        nullptr}) &&
           run_ok((const char *const[]){"/usr/bin/security", "import", p12, "-k", signer_keychain, "-P", "cogtool",
                                        "-T", "/usr/bin/codesign", nullptr}) &&
           run_ok((const char *const[]){"/usr/bin/security", "set-key-partition-list", "-S",
                                        "apple-tool:,apple:,codesign:", "-s", "-k", "cogtool", signer_keychain,
                                        nullptr});
}

// ---- a scratch folder per test, removed at its end

path_buffer scratch_root;
static path_buffer made[128];
static int made_count;

// Makes a new folder for the test, with a space in its name for the command line to quote.
void scratch(void) {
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

// The path of name in the scratch folder; a name ending in "/" is a folder, made here.
const char *in_scratch(const char *name) {
    char *path = made[made_count++ % (sizeof made / sizeof *made)];
    snprintf(path, sizeof(path_buffer), "%s/%s", scratch_root, name);
    size_t length = strlen(path);
    if (path[length - 1] == '/') {
        path[length - 1] = '\0';
        make_folder(path);
    }
    return path;
}

cog_bytes get_scratch_file(const char *path) {
    size_t size;
    const uint8_t *bytes = read_file(in_scratch(path), &size);
    return bytes ? (cog_bytes){bytes, size} : (cog_bytes){};
}

const char *write_scratch(const char *name, const char *text) {
    const char *path = in_scratch(name);
    path_buffer folder;
    snprintf(folder, sizeof folder, "%s", path);
    *strrchr(folder, '/') = '\0';
    make_folders(folder);
    return write_file(path, text, strlen(text)) ? path : nullptr;
}

void remove_scratch(void) {
    // cogtool's own, which bundles replace an app with.
    system_remove_tree(scratch_root);
}

// ---- running cogtool

// Whether a run failed with exit code 1 or 2 and one line of output, "cogtool: " and the message.
bool failed_in_one_line(const struct test_child *child, int exit_code) {
    const char *newline = strchr(child->output, '\n');
    bool ok = child->exit_code == exit_code && strncmp(child->output, "cogtool: ", 9) == 0 && newline &&
              newline[1] == '\0';
    if (!ok) printf("    exit %d, output \"%s\"\n", child->exit_code, child->output);
    return ok;
}

// The fixture folder's path, given by the build.
const char *fixture(void) {
    return test_arg(1);
}

