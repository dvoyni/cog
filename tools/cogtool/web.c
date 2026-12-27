// cogtool bundle web (architecture.md, Shipping: Web): a folder any static host serves, written into --out,
//
//     index.html   the page, from index.html beside this file: a full-window canvas titled --name, whose cog.js
//                  shows a message in the canvas's place when the browser lacks WebGPU
//     cog.js       from the web cog zip, given as --cog
//     game.wasm    the game, a reactor, made smaller by Binaryen's wasm-opt where --wasm-opt gives its path
//     favicon.png  the icon, at favicon_size px
//     the --files folder's files, the --plugin-files folders' res and NOTICES.txt, where fs_api->create_disk("") reads,
//                  the page's URL
//
// served over HTTPS or on localhost, with no COOP or COEP headers. cogtool has no server.

#include "cogtool.h"

#include <stdlib.h>
#include <string.h>

// The favicon's width and height, in pixels: a tab's 16 px icon on a screen at twice its scale.
constexpr int favicon_size = 32;

// The page, whose title is {{name}}, as a string.
static const char page_template[] = {
#embed "index.html"
    , '\0'};

static const char title_placeholder[] = "{{name}}";

// How a web game links, which a binary that is no reactor lacks.
static const char how_to_link[] = "link the game for wasm32-wasi with -mexec-model=reactor against the web cog zip's "
                                  "libcog.a";

// ---- the binary

// The unsigned LEB128 number at *at, before end, moving *at past it; false where it runs past end or 32 bits.
static bool read_leb128(const uint8_t **at, const uint8_t *end, uint32_t *value) {
    *value = 0;
    for (int shift = 0; shift < 35; shift += 7) {
        if (*at == end) return false;
        uint8_t byte = *(*at)++;
        *value |= (uint32_t)(byte & 0x7f) << shift;
        if (!(byte & 0x80)) return true;
    }
    return false;
}

// Whether the export section's size bytes at at export a function named _initialize, which libc's reactor start
// gives; false where they are cut short.
static bool exports_initialize(const uint8_t *at, const uint8_t *end) {
    static const char name[] = "_initialize";
    uint32_t count;
    if (!read_leb128(&at, end, &count)) return false;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t length, index;
        if (!read_leb128(&at, end, &length) || length > (size_t)(end - at)) return false;
        const uint8_t *export_name = at;
        at += length;
        // Its kind, 0 for a function, then its index.
        if (at == end) return false;
        uint8_t kind = *at++;
        if (!read_leb128(&at, end, &index)) return false;
        if (kind == 0 && length == sizeof name - 1 && memcmp(export_name, name, length) == 0) return true;
    }
    return false;
}

// Fails naming path, and how to link it, unless it is a wasm module exporting _initialize, as a reactor does.
static void check_reactor(const char *path) {
    size_t length;
    uint8_t *module = read_whole(path, &length);
    static const uint8_t header[8] = {0, 'a', 's', 'm', 1, 0, 0, 0};
    if (length < sizeof header || memcmp(module, header, sizeof header) != 0)
        fail("%s: not a wasm module; %s", path, how_to_link);
    // Each section: its id, its size and its contents. The export section's id is 7.
    const uint8_t *at = module + sizeof header, *end = module + length;
    bool reactor = false;
    while (at < end && !reactor) {
        uint8_t id = *at++;
        uint32_t size;
        if (!read_leb128(&at, end, &size) || size > (size_t)(end - at)) fail("%s: a wasm module cut short", path);
        if (id == 7) reactor = exports_initialize(at, at + size);
        at += size;
    }
    free(module);
    if (!reactor) fail("%s: exports no _initialize, so it is a command, not a reactor; %s", path, how_to_link);
}

void web_check(bundle *b) {
    check_reactor(b->binaries[0]);
    ship_plugin_files(b, "web-wasm32");
    char *cog_js = join(b->cog, "cog.js");
    if (system_kind(cog_js) != entry_file)
        fail("--cog %s: holds no cog.js; give the folder the web cog zip was unpacked into", b->cog);
    free(cog_js);
    if (!b->wasm_opt) return;
    entry_kind kind = system_kind(b->wasm_opt);
    if (kind == entry_missing) fail("--wasm-opt %s: cannot find it: %s", b->wasm_opt, system_error());
    if (kind != entry_file) fail("--wasm-opt %s: not a file", b->wasm_opt);
}

// ---- the game

// Writes the game into b->out as game.wasm, made smaller by wasm-opt. A failure removes what this run made, --out and
// the folders above it included, so it is called before anything else is written.
static void write_optimized_game(const bundle *b) {
    char *made_out = find_outermost_missing(b->out);
    remove_on_failure(made_out);
    make_folders(b->out);
    // Written beside its place, then moved there, so a failure leaves a game.wasm there already as it is.
    char *game = join(b->out, "game.wasm"), *partial = join(b->out, "game.wasm.tmp");
    if (!made_out) remove_on_failure(partial);
    // The features Zig's wasm for cog's web build uses, which a stripped module does not name.
    system_run((const char *const[]){b->wasm_opt, "-O3", "--enable-simd", "--enable-bulk-memory", "--enable-sign-ext",
                                     "--enable-nontrapping-float-to-int", "--enable-mutable-globals",
                                     "--enable-multivalue", "--enable-reference-types", b->binaries[0], "-o", partial,
                                     nullptr});
    if (!system_replace(partial, game)) fail("%s: cannot write it: %s", game, system_error());
    remove_on_failure(nullptr);
    free(partial);
    free(game);
    free(made_out);
}

// ---- the page

// The page with its title, name escaped as HTML text, from allocate.
static char *page_titled(const char *name) {
    const char *title = strstr(page_template, title_placeholder);
    // Each character, at its longest escaped.
    char *text = allocate(sizeof page_template + strlen(name) * 6);
    size_t length = (size_t)(title - page_template);
    memcpy(text, page_template, length);
    for (const char *at = name; *at; at++) {
        const char *escaped = *at == '&'   ? "&amp;"
                              : *at == '<' ? "&lt;"
                              : *at == '>' ? "&gt;"
                              : *at == '"' ? "&quot;"
                              : *at == '\'' ? "&#39;"
                                            : nullptr;
        if (escaped) {
            memcpy(text + length, escaped, strlen(escaped));
            length += strlen(escaped);
        } else {
            text[length++] = *at;
        }
    }
    strcpy(text + length, title + sizeof title_placeholder - 1);
    return text;
}

void web_write(bundle *b) {
    if (b->wasm_opt) write_optimized_game(b);
    char *cog_js = join(b->cog, "cog.js");
    // The game last, which wasm-opt has written where given.
    found_file code[] = {file_at(cog_js, "cog.js"), file_at(b->binaries[0], "game.wasm")};
    copy_files(code, b->wasm_opt ? 1 : 2, b->out);
    copy_files(b->shipped, b->shipped_count, b->out);

    char *html = page_titled(b->name);
    char *index = join(b->out, "index.html");
    write_whole(index, html, strlen(html));

    image favicon = icons_make(&b->icons, favicon_size);
    size_t png_size;
    uint8_t *png = png_encode(favicon, &png_size);
    char *favicon_path = join(b->out, "favicon.png");
    write_whole(favicon_path, png, png_size);

    free(favicon_path);
    free(png);
    free(favicon.rgba);
    free(index);
    free(html);
    free(code[1].path);
    free(code[0].path);
    free(cog_js);
}
