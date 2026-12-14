// cogtool bundle windows and cogtool bundle linux (architecture.md, Shipping: Windows and Linux): a folder from a
// built executable,
//
//     <out>/
//         <executable>, and cog.dll or libcog.so beside it where it loads one, which Windows finds beside the exe and
//             Linux through the executable's rpath of $ORIGIN
//         the --files folder's files and NOTICES.txt, where cog_fs_create_disk("") reads
//         on Linux, <executable>.desktop and icons/hicolor/<size>x<size>/apps/<executable>.png
//
// On Windows, --resources <folder> also writes icon.ico and resources.rc into that folder, for the game's build to
// link into the exe; given --resources and no exe, the bundle writes only those two.

#include "cogtool.h"

#include <stdlib.h>
#include <string.h>

static uint16_t read_le16(const uint8_t *at) {
    return (uint16_t)(at[0] | at[1] << 8);
}

static uint64_t read_le64(const uint8_t *at) {
    return read_le32(at) | (uint64_t)read_le32(at + 4) << 32;
}

// The whole file at path, from allocate, its size in *size; fails naming it where it cannot be read.
static uint8_t *read_whole(const char *path, size_t *size) {
    FILE *in = system_open(path, "rb");
    uint64_t length;
    if (!in || !system_size(in, &length)) fail("%s: cannot read it: %s", path, system_error());
    uint8_t *bytes = allocate(length ? (size_t)length : 1);
    if (fread(bytes, 1, (size_t)length, in) != length) fail("%s: cannot read it: %s", path, system_error());
    fclose(in);
    *size = (size_t)length;
    return bytes;
}

// Fails where a file the bundle ships from the files folder is in the place of path, which it writes: at path, in a
// folder path needs, or beneath path as a folder.
static void check_place(const bundle *b, const char *path) {
    size_t length = strlen(path);
    for (size_t i = 0; i < b->shipped_count; i++) {
        const char *shipped = b->shipped[i].path;
        size_t shipped_length = strlen(shipped);
        bool same = strcmp(shipped, path) == 0;
        bool above = shipped_length < length && path[shipped_length] == '/' && memcmp(shipped, path, shipped_length) == 0;
        bool beneath = length < shipped_length && shipped[length] == '/' && memcmp(shipped, path, length) == 0;
        if (same || above || beneath)
            fail("%s: in the place of %s, which the bundle writes beside the files; rename it", b->shipped[i].source,
                 path);
    }
}

// Where the executable loads the dynamic libcog, named library: b->library, the cog zip's lib/<library>, which fails
// where --cog holds none; and the place beside the executable it ships in.
static void find_library(bundle *b, const char *library) {
    char *zip_path = join("lib", library), *path = join(b->cog, zip_path);
    free(zip_path);
    if (system_kind(path) != entry_file)
        fail("%s: it loads %s, and --cog %s holds no lib/%s; give the folder the cog zip it linked against was "
             "unpacked into",
             b->binaries[0], library, b->cog, library);
    b->library = path;
    check_place(b, library);
}

// Writes the folder into b->out: the executable, the library beside it as library_name, then the files and the
// notices.
static void write_folder(const bundle *b, const char *library_name) {
    copy_executable_and_library(b, b->out, library_name);
    copy_files(b->shipped, b->shipped_count, b->out);
}

// The PNGs of an icon at each of its sizes, eight at most, each from allocate.
typedef struct icon_pngs {
    uint8_t *png[8];
    size_t byte_size[8];
} icon_pngs;

// The icon at each of the count sizes, as PNGs.
static icon_pngs make_pngs(icons *icons, const int *sizes, size_t count) {
    icon_pngs pngs = {};
    for (size_t i = 0; i < count; i++) {
        image made = icons_make(icons, sizes[i]);
        pngs.png[i] = png_encode(made, &pngs.byte_size[i]);
        free(made.rgba);
    }
    return pngs;
}

// ---- Windows: the exe, icon.ico and resources.rc

// What a PE's headers hold, from <winnt.h>.
enum : uint16_t {
    pe_machine_amd64 = 0x8664,
    pe_machine_arm64 = 0xaa64,
    pe_executable_image = 0x0002,
    pe_dll = 0x2000,
    pe_magic_pe32_plus = 0x20b,
};

// The name of the dynamic libcog, in the Windows zip's lib/ and beside the exe.
static const char cog_dll[] = "cog.dll";

[[noreturn]] static void not_exe(const char *path, const char *why) {
    fail("%s: not a PE executable for x86_64 or arm64: %s", path, why);
}

// Whether a and b are the same name, ASCII letters in either case, as Windows compares a DLL's.
static bool same_name(const char *a, const char *b) {
    for (;; a++, b++) {
        char x = *a >= 'A' && *a <= 'Z' ? *a - 'A' + 'a' : *a, y = *b >= 'A' && *b <= 'Z' ? *b - 'A' + 'a' : *b;
        if (x != y) return false;
        if (!x) return true;
    }
}

// The offset in the PE's size bytes of the address, in the section of the count at sections holding it; 0 where none
// does.
static size_t pe_offset(const uint8_t *pe, size_t size, size_t sections, uint16_t count, uint32_t address) {
    for (size_t i = 0; i < count; i++) {
        const uint8_t *section = pe + sections + 40 * i;
        uint32_t start = read_le32(section + 12), length = read_le32(section + 8), raw = read_le32(section + 20);
        if (length < read_le32(section + 16)) length = read_le32(section + 16);
        if (address >= start && address - start < length) {
            size_t offset = (size_t)raw + (address - start);
            return offset < size ? offset : 0;
        }
    }
    return 0;
}

// Fails naming path unless it is a PE executable for x86_64 or arm64; whether it imports cog.dll.
static bool check_exe(const char *path) {
    size_t size;
    uint8_t *pe = read_whole(path, &size);
    if (size < 64 || pe[0] != 'M' || pe[1] != 'Z') not_exe(path, "not a PE file");
    uint32_t header = read_le32(pe + 0x3c);
    if (header > size - 24 || memcmp(pe + header, "PE\0\0", 4) != 0) not_exe(path, "not a PE file");
    uint16_t machine = read_le16(pe + header + 4), section_count = read_le16(pe + header + 6),
             optional_size = read_le16(pe + header + 20), characteristics = read_le16(pe + header + 22);
    if (characteristics & pe_dll) not_exe(path, "a DLL");
    if (!(characteristics & pe_executable_image)) not_exe(path, "not an executable image");
    if (machine != pe_machine_amd64 && machine != pe_machine_arm64) {
        char why[64];
        snprintf(why, sizeof why, "a PE for machine %#x", machine);
        not_exe(path, why);
    }
    // The optional header, PE32+, and its data directories, the import table's the second.
    size_t optional = header + 24, sections = optional + optional_size;
    if (optional_size < 120 || sections + 40 * (size_t)section_count > size) not_exe(path, "its headers are cut short");
    if (read_le16(pe + optional) != pe_magic_pe32_plus) not_exe(path, "not a 64-bit PE");
    uint32_t directory_count = read_le32(pe + optional + 108);
    if (directory_count < 2 || optional_size < 112 + 16) {
        free(pe);
        return false;
    }
    uint32_t imports = read_le32(pe + optional + 112 + 8);

    // Each import descriptor, 20 bytes, its DLL's name's address at 12, until one with none.
    bool loads = false;
    for (uint32_t descriptor = imports; imports; descriptor += 20) {
        size_t at = pe_offset(pe, size, sections, section_count, descriptor);
        if (!at || at > size - 20) not_exe(path, "its imports are cut short");
        uint32_t name = read_le32(pe + at + 12);
        if (!name) break;
        at = pe_offset(pe, size, sections, section_count, name);
        if (!at || !memchr(pe + at, '\0', size - at)) not_exe(path, "its imports are cut short");
        loads = loads || same_name((const char *)pe + at, cog_dll);
    }
    free(pe);
    return loads;
}

// The fixed version Windows gives a file: the leading numbers of version, up to four, the rest 0, so that 1.2.3-beta
// gives 1.2.3.0. Fails naming a number above 65535, the most each of the four holds.
static void fixed_version(const char *version, unsigned numbers[4]) {
    memset(numbers, 0, 4 * sizeof *numbers);
    const char *at = version;
    for (int i = 0; i < 4 && *at >= '0' && *at <= '9'; i++) {
        const char *start = at, *digits = at;
        while (*at >= '0' && *at <= '9') at++;
        while (digits < at - 1 && *digits == '0') digits++;
        unsigned long number = at - digits > 5 ? 65536 : strtoul(digits, nullptr, 10);
        if (number > 65535)
            fail("--version %s: %.*s is above 65535, the most each of a Windows version's four numbers holds", version,
                 (int)(at - start), start);
        numbers[i] = (unsigned)number;
        if (*at == '.') at++;
    }
}

void windows_check(bundle *b) {
    if (b->version) {
        for (const char *at = b->version; *at; at++)
            if ((unsigned char)*at < 0x20 || *at == 0x7f) fail("--version: holds a control character");
        unsigned numbers[4];
        fixed_version(b->version, numbers);
    }
    // Given --resources alone, there is no exe to bundle.
    if (b->binary_count == 0) return;
    check_place(b, base_name(b->binaries[0]));
    if (check_exe(b->binaries[0])) find_library(b, cog_dll);
}

// The sizes of the exe's icon: the small and large icons at 100, 125, 150 and 200 percent, and Explorer's largest,
// as the Go engine's cogship made them.
static const int ico_sizes[] = {16, 20, 24, 32, 40, 48, 64, 256};
constexpr size_t ico_size_count = sizeof ico_sizes / sizeof *ico_sizes;

static void put_le16(uint8_t *at, uint16_t value) {
    at[0] = (uint8_t)value, at[1] = (uint8_t)(value >> 8);
}

static void put_le32(uint8_t *at, uint32_t value) {
    put_le16(at, (uint16_t)value), put_le16(at + 2, (uint16_t)(value >> 16));
}

// Writes the icon at path: an ICONDIR, an ICONDIRENTRY for each size, then each size's PNG, which Windows reads at
// every size since Vista.
static void write_ico(icons *icons, const char *path) {
    icon_pngs pngs = make_pngs(icons, ico_sizes, ico_size_count);
    size_t length = 6 + 16 * ico_size_count;
    for (size_t i = 0; i < ico_size_count; i++) length += pngs.byte_size[i];
    uint8_t *ico = allocate(length);
    put_le16(ico, 0);                        // reserved
    put_le16(ico + 2, 1);                    // an icon
    put_le16(ico + 4, (uint16_t)ico_size_count);
    size_t offset = 6 + 16 * ico_size_count;
    for (size_t i = 0; i < ico_size_count; i++) {
        uint8_t *entry = ico + 6 + 16 * i;
        // Its width and height, 0 for 256, no palette, a reserved byte, one plane, 32 bits a pixel, the PNG's size
        // and where it starts.
        entry[0] = entry[1] = (uint8_t)ico_sizes[i];
        entry[2] = entry[3] = 0;
        put_le16(entry + 4, 1);
        put_le16(entry + 6, 32);
        put_le32(entry + 8, (uint32_t)pngs.byte_size[i]);
        put_le32(entry + 12, (uint32_t)offset);
        memcpy(ico + offset, pngs.png[i], pngs.byte_size[i]);
        offset += pngs.byte_size[i];
        free(pngs.png[i]);
    }
    write_whole(path, ico, length);
    free(ico);
}

// Writes text as a string of a resource script: quoted, a quote doubled and a backslash escaped.
static void put_rc_string(FILE *out, const char *text) {
    fputc('"', out);
    for (const char *at = text; *at; at++) {
        if (*at == '"' || *at == '\\') fputc(*at, out);
        fputc(*at, out);
    }
    fputc('"', out);
}

// Writes the resource script at path: the icon, icon.ico beside it, as resource 1, which cog's window class loads,
// and the version resource, its strings in UTF-8, the game's name and --version as given, and its fixed numbers
// --version's leading ones.
static void write_rc(const bundle *b, const char *path) {
    FILE *out = system_open(path, "wb");
    if (!out) fail("%s: cannot write it: %s", path, system_error());
    unsigned numbers[4] = {};
    if (b->version) fixed_version(b->version, numbers);
    fprintf(out,
            "// cogtool bundle windows wrote this resource script: the exe's icon, which cog's window class loads as "
            "resource 1,\n"
            "// and its version. The game's build compiles it with zig rc, windres or rc, and links it into the exe.\n"
            "#pragma code_page(65001)\n"
            "\n"
            "1 ICON \"icon.ico\"\n"
            "\n"
            "1 VERSIONINFO\n"
            "FILEVERSION %u,%u,%u,%u\n"
            "PRODUCTVERSION %u,%u,%u,%u\n"
            "FILEFLAGSMASK 0x3F\n"
            "FILEFLAGS 0\n"
            "FILEOS 0x40004\n"
            "FILETYPE 1\n"
            "FILESUBTYPE 0\n"
            "BEGIN\n"
            "    BLOCK \"StringFileInfo\"\n"
            "    BEGIN\n"
            "        BLOCK \"040904B0\"\n"
            "        BEGIN\n",
            numbers[0], numbers[1], numbers[2], numbers[3], numbers[0], numbers[1], numbers[2], numbers[3]);
    const char *keys[] = {"FileDescription", "ProductName", "FileVersion", "ProductVersion"};
    for (size_t i = 0; i < 4; i++) {
        const char *value = i < 2 ? b->name : b->version;
        if (!value) continue;
        fprintf(out, "            VALUE \"%s\", ", keys[i]);
        put_rc_string(out, value);
        fputc('\n', out);
    }
    fprintf(out, "        END\n"
                 "    END\n"
                 "    BLOCK \"VarFileInfo\"\n"
                 "    BEGIN\n"
                 "        VALUE \"Translation\", 0x409, 1200\n"
                 "    END\n"
                 "END\n");
    if (fclose(out) != 0) fail("%s: cannot write it: %s", path, system_error());
}

void windows_write(bundle *b) {
    if (b->resources) {
        make_folders(b->resources);
        char *ico = join(b->resources, "icon.ico"), *rc = join(b->resources, "resources.rc");
        write_ico(&b->icons, ico);
        write_rc(b, rc);
        free(rc);
        free(ico);
    }
    if (b->binary_count) write_folder(b, cog_dll);
}

// ---- Linux: the executable, the .desktop entry and the hicolor icons

// What an ELF's headers hold, from <elf.h>.
enum : uint64_t {
    elf_class_64 = 2,
    elf_data_little = 1,
    elf_exec = 2,
    elf_dyn = 3,
    elf_machine_x86_64 = 62,
    elf_machine_aarch64 = 183,
    elf_load = 1,
    elf_dynamic = 2,
    elf_interp = 3,
    elf_needed = 1,
    elf_strtab = 5,
    elf_rpath = 15,
    elf_runpath = 29,
    elf_flags_1 = 0x6ffffffb,
    elf_flag_1_pie = 0x08000000,
};

// The name of the dynamic libcog, in the Linux zip's lib/ and beside the executable.
static const char libcog_so[] = "libcog.so";

[[noreturn]] static void not_elf(const char *path, const char *why) {
    fail("%s: not an ELF executable for x86_64 or arm64: %s", path, why);
}

// Whether an rpath's list, its entries split by colons, holds $ORIGIN.
static bool has_origin(const char *list) {
    for (const char *at = list;;) {
        size_t length = strcspn(at, ":");
        if ((length == 7 && memcmp(at, "$ORIGIN", 7) == 0) || (length == 9 && memcmp(at, "${ORIGIN}", 9) == 0))
            return true;
        if (!at[length]) return false;
        at += length + 1;
    }
}

// Fails naming path unless it is a 64-bit little-endian ELF executable for x86_64 or arm64, or one that loads
// libcog.so without an rpath of $ORIGIN, where the bundle puts it; whether it loads libcog.so.
static bool check_elf(const char *path) {
    size_t size;
    uint8_t *elf = read_whole(path, &size);
    if (size < 64 || memcmp(elf, "\x7f" "ELF", 4) != 0) not_elf(path, "not an ELF file");
    if (elf[4] != elf_class_64) not_elf(path, "a 32-bit ELF");
    if (elf[5] != elf_data_little) not_elf(path, "a big-endian ELF");
    uint16_t type = read_le16(elf + 16), machine = read_le16(elf + 18);
    if (machine != elf_machine_x86_64 && machine != elf_machine_aarch64) {
        char why[64];
        snprintf(why, sizeof why, "an ELF for machine %u", machine);
        not_elf(path, why);
    }
    if (type != elf_exec && type != elf_dyn) not_elf(path, "an object file");
    uint64_t headers = read_le64(elf + 32);
    uint16_t header_size = read_le16(elf + 54), header_count = read_le16(elf + 56);
    if (header_size < 56 || headers > size || (size - headers) / header_size < header_count)
        not_elf(path, "its program headers are cut short");

    // The segments: whether one names an interpreter, the dynamic section, and what is loaded where.
    bool interpreter = false;
    uint64_t dynamic = 0, dynamic_size = 0;
    for (uint16_t i = 0; i < header_count; i++) {
        const uint8_t *header = elf + headers + (size_t)i * header_size;
        uint32_t kind = read_le32(header);
        if (kind == elf_interp) interpreter = true;
        if (kind == elf_dynamic) dynamic = read_le64(header + 8), dynamic_size = read_le64(header + 32);
    }
    if (dynamic > size || dynamic_size > size - dynamic) not_elf(path, "its dynamic section is cut short");
    uint64_t strings = 0, flags = 0;
    for (uint64_t at = dynamic; at + 16 <= dynamic + dynamic_size; at += 16) {
        uint64_t tag = read_le64(elf + at);
        if (tag == elf_strtab) strings = read_le64(elf + at + 8);
        if (tag == elf_flags_1) flags = read_le64(elf + at + 8);
    }
    // A shared library has no interpreter, unless it is a position-independent executable that says so.
    if (type == elf_dyn && !interpreter && !(flags & elf_flag_1_pie)) not_elf(path, "a shared library");

    // The string table's file offset: in the loaded segment holding its address.
    uint64_t table = 0;
    for (uint16_t i = 0; i < header_count && strings && !table; i++) {
        const uint8_t *header = elf + headers + (size_t)i * header_size;
        uint64_t offset = read_le64(header + 8), address = read_le64(header + 16), length = read_le64(header + 32);
        if (read_le32(header) == elf_load && strings >= address && strings - address < length)
            table = offset + (strings - address);
    }
    if (dynamic_size && (!table || table >= size)) not_elf(path, "its dynamic section names no string table");
    bool loads = false, origin = false;
    for (uint64_t at = dynamic; at + 16 <= dynamic + dynamic_size; at += 16) {
        uint64_t tag = read_le64(elf + at), value = read_le64(elf + at + 8);
        if (tag != elf_needed && tag != elf_rpath && tag != elf_runpath) continue;
        if (value >= size - table || !memchr(elf + table + value, '\0', size - table - value))
            not_elf(path, "its dynamic section is cut short");
        const char *text = (const char *)elf + table + value;
        if (tag == elf_needed) loads = loads || strcmp(text, libcog_so) == 0;
        else origin = origin || has_origin(text);
    }
    free(elf);
    if (loads && !origin)
        fail("%s: it loads %s without an rpath of $ORIGIN, so it would not find it beside it in the bundle; link it "
             "with -Wl,-rpath,'$ORIGIN'",
             path, libcog_so);
    return loads;
}

// The sizes of the hicolor icons.
static const int hicolor_sizes[] = {16, 24, 32, 48, 64, 128, 256, 512};
constexpr size_t hicolor_size_count = sizeof hicolor_sizes / sizeof *hicolor_sizes;

// The path in the folder of the size px hicolor icon of the executable, from allocate.
static char *hicolor_path(const char *executable, int size) {
    char folder[64];
    snprintf(folder, sizeof folder, "icons/hicolor/%dx%d/apps/", size, size);
    char *path = allocate(strlen(folder) + strlen(executable) + sizeof ".png");
    strcat(strcat(strcpy(path, folder), executable), ".png");
    return path;
}

// The desktop entry's name, from allocate.
static char *desktop_name(const char *executable) {
    char *name = allocate(strlen(executable) + sizeof ".desktop");
    return strcat(strcpy(name, executable), ".desktop");
}

void linux_check(bundle *b) {
    const char *executable = base_name(b->binaries[0]);
    check_place(b, executable);
    char *desktop = desktop_name(executable);
    check_place(b, desktop);
    free(desktop);
    for (size_t i = 0; i < hicolor_size_count; i++) {
        char *icon = hicolor_path(executable, hicolor_sizes[i]);
        check_place(b, icon);
        free(icon);
    }
    if (check_elf(b->binaries[0])) find_library(b, libcog_so);
}

// Writes text as a desktop entry's string: a backslash, a newline, a tab and a carriage return escaped, and a leading
// space as \s (the Desktop Entry Specification).
static void put_desktop_string(FILE *out, const char *text) {
    if (text[0] == ' ') fputs("\\s", out), text++;
    for (const char *at = text; *at; at++) {
        const char *escape = *at == '\\' ? "\\\\" : *at == '\n' ? "\\n" : *at == '\t' ? "\\t" : *at == '\r' ? "\\r" : nullptr;
        if (escape) fputs(escape, out);
        else fputc(*at, out);
    }
}

// Writes the executable as the Exec key's program, before put_desktop_string escapes it, into text: a percent sign
// doubled, and quoted where it holds a reserved character, its quote, backtick, dollar sign and backslash escaped.
static char *exec_argument(const char *executable) {
    char *text = allocate(strlen(executable) * 2 + 3), *at = text;
    bool quoted = strpbrk(executable, " \t\n\"'\\><~|&;$*?#()`") != nullptr;
    if (quoted) *at++ = '"';
    for (const char *c = executable; *c; c++) {
        if (*c == '%') *at++ = '%';
        else if (quoted && strchr("\"`$\\", *c)) *at++ = '\\';
        *at++ = *c;
    }
    if (quoted) *at++ = '"';
    *at = '\0';
    return text;
}

// Writes the desktop entry at path: an application named --name, run and drawn by the executable's name, in the
// category, AudioVideo before Audio and Video as the Desktop Menu Specification asks.
static void write_desktop_entry(const bundle *b, const char *executable, const char *path) {
    FILE *out = system_open(path, "wb");
    if (!out) fail("%s: cannot write it: %s", path, system_error());
    fputs("[Desktop Entry]\nType=Application\nName=", out);
    put_desktop_string(out, b->name);
    fputs("\nExec=", out);
    char *exec = exec_argument(executable);
    put_desktop_string(out, exec);
    free(exec);
    fputs("\nIcon=", out);
    put_desktop_string(out, executable);
    bool audio_video = strcmp(b->category, "Audio") == 0 || strcmp(b->category, "Video") == 0;
    fprintf(out, "\nCategories=%s%s;\n", audio_video ? "AudioVideo;" : "", b->category);
    if (fclose(out) != 0) fail("%s: cannot write it: %s", path, system_error());
}

void linux_write(bundle *b) {
    write_folder(b, libcog_so);
    const char *executable = base_name(b->binaries[0]);
    char *desktop = desktop_name(executable), *entry = join(b->out, desktop);
    write_desktop_entry(b, executable, entry);
    icon_pngs pngs = make_pngs(&b->icons, hicolor_sizes, hicolor_size_count);
    for (size_t i = 0; i < hicolor_size_count; i++) {
        char *icon = hicolor_path(executable, hicolor_sizes[i]), *path = join(b->out, icon);
        *strrchr(path, '/') = '\0';
        make_folders(path);
        path[strlen(path)] = '/';
        write_whole(path, pngs.png[i], pngs.byte_size[i]);
        free(pngs.png[i]);
        free(path);
        free(icon);
    }
    free(entry);
    free(desktop);
}
