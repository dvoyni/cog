// Text layout (api.md, Fonts; architecture.md, Graphics, Fonts): UTF-8 text placed character by character through
// cog_gfx_font_place_char, left to right with the font's kerning, broken into lines at line breaks and, within
// max_width, at spaces, beside Chinese and Japanese characters, and between the characters of a word too wide for a
// line of its own, a word being what lies between two places a line may break. Each line is aligned within the block
// and the block placed around the origin by its pivot, +Y up, all in ems times the style's size, measured as it goes:
// the block, the widest word as it would be laid out at a line's start, and the first baseline. Only metrics are read,
// so it is exact at once, on any thread; placing a character asks for its glyph, which starts its rasterizing the first
// time. A pixel font keeps its pens, baselines, kerning, letter spacing and line height, and the lines' and the block's
// places, on whole design pixels. A character is a code point with its combining marks, laid out together and never
// broken apart, and a text's layout records a caret place at each character's pen and at its end, which the caret calls
// read. A style's mask lays out its code point in place of each character, a line break's included, so the caret places
// keep the real string's offsets.
//
// Markup: where a style asks for it and has no mask, read_character, which everything here reads a string through,
// reads the string's markers, each as the one character it shows, a run's into the character after it. What it cannot
// show it reads as written, and the first of those in a string is logged, once for each string and reason, those logged
// kept by their hashes.
//
// Names: sprites, for icons, and fonts, for runs, each kept by the names a game registers, under a lock of their own.
// What a string's markers name is looked up together, before it is laid out, so all it is laid out for, wrapped and
// not, shows each name as it was at one moment. The font of the run a character is in is the reader's, put back with it
// where a word is laid out again.
//
// Following: a text keeps what its string's markers name as it was last looked up, and is measured and laid out for
// that alone. The texts whose markers name anything are linked, and follow_texts, called after each change of a name,
// of a sprite or of a font, looks up again those of the texts that hold it: one for which that changed is asked for
// anew, its revision moved, before the call returns. Nothing tells of an id failing before its sprite or font was made,
// so a text naming one that loads looks again as it is measured, each frame it waits for a run's font, and as its
// layout, waiting for an icon's sprite, turns whole.
//
// Texts (base.h, Texts): a font, a string and a style kept as a resource, with an IME's composition shown inserted in
// the string, which its measures never hold, laid out by the main thread's work, queued by each create, update and
// change of the composition or of what its markers name, and again each frame while its font's id or a run's loads or
// the layout's glyphs are pending, which then swaps it in as the text's whole layout. One lock guards what every text
// was asked for, what its markers name, its measures, kept until any of these changes, and its whole layout; what the
// work takes and lays out is the main thread's. A text lives while its handle or its queued work holds it.

#include "gfx/builtin/base/base.h"
#include "platform/api.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

// What a string with markup holds that shows as written: where, in bytes, and why, NULL for nothing.
typedef struct mistake {
    uint32_t first, size;
    const char *why;
} mistake;

// What a string's marker names: an icon's sprite, or a run's font, or why it cannot be shown.
typedef struct marker_target {
    uint32_t first;   // where its marker starts, in bytes
    uint64_t handle;  // the sprite's or the font's
    float shape;      // an icon's: its sprite's width over its height, 1 while its size is not known
    cog_gfx_font run; // a run's: the font its letters come from, 0, the text's own, while the one named loads
    const char *why;  // NULL where it is shown
} marker_target;

// What a string's markers name, one for each, in order.
typedef struct target_list {
    marker_target *list; // from core_api->alloc, NULL for none
    uint32_t count, capacity;
    bool loading;      // one is of an id that still loads, holding no sprite or font yet
    bool font_loading; // and is a run's
} target_list;

// What reads a string a character at a time.
typedef struct reader {
    const char *string;
    const target_list *names;   // what its markers name, read where it reads them
    bool markup;               // whether it reads markers
    cog_gfx_font run;          // the font of the run it is in, 0 for the text's own
    const char *written_until; // the end of the last marker shown as written, before which nothing is read as a marker
    mistake wrong;             // its first
} reader;

// A character read: its first code point, and its marks, which run to where the next character starts.
typedef struct character {
    uint32_t codepoint; // a Latin letter for an icon, which lines break beside as beside one; 0 at the string's end
    const char *marks;
    const marker_target *icon;  // the icon shown in its place, NULL for none
} character;

// A layout under way, in ems: the lines laid out so far, and the one being laid out.
typedef struct layout {
    reader reader;              // of its string, as far as it is laid out
    cog_gfx_text_glyph *glyphs; // written so far: the lines before at their places in the block, from its left, and
                                // the line being laid out from its start
    cog_gfx_glyph_place *glyph_places; // each one's place in its atlas, NULL for none
    uint32_t written;
    cog_gfx_caret_place *places; // written so far as glyphs are, NULL for none: each character's start, at its pen
    uint32_t placed;
    float pixels;     // a pixel font's design pixels to the em, 0 for any other font
    float align;      // the part of what the block's width leaves of a line that goes before it: 0, 1/2 or 1
    uint32_t lines;   // the lines before the one being laid out
    float widest;     // their widest
    uint32_t first;   // the first glyph of the line being laid out
    uint32_t first_place; // and its first caret place
    float width;      // its width so far: where its last character other than a space ends
    bool inked;       // whether it has a character other than a space
    float pen;        // where its next character goes, from its start
    cog_gfx_font before_font; // the font of its last character's glyph, which kerns the next; 0 at its start
    uint32_t before_glyph;    // that glyph
    uint32_t before_codepoint; // and the character's first code point, 0 at its start
    const char *word;         // where the word its last character is in started, NULL after a space
    float word_end;           // where that word ends so far, laid out from the start of a line
    float widest_word;        // the widest word so far, laid out so
} layout;

// What laying a text out measures, in the units of its style's size.
typedef struct measures {
    bool ready;        // laid out, its font READY
    cog_vec2 size;     // the block
    float word_width;  // its widest word, whole where none breaks between characters
    float baseline;    // its first baseline, down from its top
    uint32_t placed;   // its caret places written
    uint32_t end;      // the offset from which one stands for its end: its length, or a last run's marker with no
                       // character after it
    float top;         // its top, +Y up, from the origin
    float line_height; // each line's height
    mistake wrong;     // the first of its string's markers shown as written
} measures;

// Ranges of code points in order, the last of each included. Chinese and Japanese characters, fullwidth and halfwidth
// forms among them, beside which a line may break, with the ideographs past U+FFFF, which is_wide adds. Hangul is left
// out, so Korean breaks at its spaces.
static const uint16_t wide_characters[][2] = {
    {0x2E80, 0x312F}, {0x3190, 0x31FF}, {0x3220, 0x325F}, {0x3280, 0xA4CF},
    {0xF900, 0xFAFF}, {0xFE30, 0xFE4F}, {0xFF01, 0xFF9F}, {0xFFE0, 0xFFE6},
};

// Those no line starts with beside a wide one, as Unicode's line breaking (UAX #14) has them.
static const uint16_t barred_line_starts[][2] = {
    // ! " % ' ) , - . / : ; ? ] }, no-break spaces, and Latin text's closing marks and units
    {0x21, 0x22}, {0x25, 0x25}, {0x27, 0x27}, {0x29, 0x29}, {0x2C, 0x2F}, {0x3A, 0x3B}, {0x3F, 0x3F}, {0x5D, 0x5D},
    {0x7D, 0x7D}, {0xA0, 0xA0}, {0xA2, 0xA2}, {0xB0, 0xB0}, {0xBB, 0xBB}, {0x2010, 0x2010}, {0x2013, 0x2013},
    {0x2019, 0x2019}, {0x201D, 0x201D}, {0x2025, 0x2026}, {0x202F, 0x202F}, {0x2030, 0x2030}, {0x2032, 0x2033},
    {0x203A, 0x203A}, {0x203C, 0x203C}, {0x2047, 0x2049}, {0x2103, 0x2103},
    // the ideographic space, comma and full stop, closing brackets and iteration marks
    {0x3000, 0x3002}, {0x3005, 0x3005}, {0x3009, 0x3009}, {0x300B, 0x300B}, {0x300D, 0x300D}, {0x300F, 0x300F},
    {0x3011, 0x3011}, {0x3015, 0x3015}, {0x3017, 0x3017}, {0x3019, 0x3019}, {0x301B, 0x301C}, {0x301E, 0x301F},
    {0x3035, 0x3035}, {0x303B, 0x303C},
    // small kana, their voicing, iteration and prolonging marks and middle dot
    {0x3041, 0x3041}, {0x3043, 0x3043}, {0x3045, 0x3045}, {0x3047, 0x3047}, {0x3049, 0x3049}, {0x3063, 0x3063},
    {0x3083, 0x3083}, {0x3085, 0x3085}, {0x3087, 0x3087}, {0x308E, 0x308E}, {0x3095, 0x3096}, {0x309B, 0x309E},
    {0x30A0, 0x30A1}, {0x30A3, 0x30A3}, {0x30A5, 0x30A5}, {0x30A7, 0x30A7}, {0x30A9, 0x30A9}, {0x30C3, 0x30C3},
    {0x30E3, 0x30E3}, {0x30E5, 0x30E5}, {0x30E7, 0x30E7}, {0x30EE, 0x30EE}, {0x30F5, 0x30F6}, {0x30FB, 0x30FE},
    {0x31F0, 0x31FF},
    // vertical text's closing brackets
    {0xFE36, 0xFE36}, {0xFE38, 0xFE38}, {0xFE3A, 0xFE3A}, {0xFE3C, 0xFE3C}, {0xFE3E, 0xFE3E}, {0xFE40, 0xFE40},
    {0xFE42, 0xFE42}, {0xFE44, 0xFE44}, {0xFE48, 0xFE48},
    // the fullwidth and halfwidth forms of them all
    {0xFF01, 0xFF01}, {0xFF05, 0xFF05}, {0xFF09, 0xFF09}, {0xFF0C, 0xFF0C}, {0xFF0E, 0xFF0E}, {0xFF1A, 0xFF1B},
    {0xFF1F, 0xFF1F}, {0xFF3D, 0xFF3D}, {0xFF5D, 0xFF5D}, {0xFF60, 0xFF61}, {0xFF63, 0xFF65}, {0xFF67, 0xFF70},
    {0xFF9E, 0xFF9F}, {0xFFE0, 0xFFE0},
};

// And those no line ends with beside a wide one.
static const uint16_t barred_line_ends[][2] = {
    // " $ ' ( + [ {, no-break spaces, and Latin text's opening quotes, currencies and numero sign
    {0x22, 0x22}, {0x24, 0x24}, {0x27, 0x28}, {0x2B, 0x2B}, {0x5B, 0x5B}, {0x7B, 0x7B}, {0xA0, 0xA0}, {0xA3, 0xA3},
    {0xA5, 0xA5}, {0xAB, 0xAB}, {0x2018, 0x2018}, {0x201C, 0x201C}, {0x202F, 0x202F}, {0x2039, 0x2039},
    {0x20A9, 0x20A9}, {0x20AC, 0x20AC}, {0x2116, 0x2116},
    // opening brackets
    {0x3008, 0x3008}, {0x300A, 0x300A}, {0x300C, 0x300C}, {0x300E, 0x300E}, {0x3010, 0x3010}, {0x3014, 0x3014},
    {0x3016, 0x3016}, {0x3018, 0x3018}, {0x301A, 0x301A}, {0x301D, 0x301D},
    // vertical text's
    {0xFE35, 0xFE35}, {0xFE37, 0xFE37}, {0xFE39, 0xFE39}, {0xFE3B, 0xFE3B}, {0xFE3D, 0xFE3D}, {0xFE3F, 0xFE3F},
    {0xFE41, 0xFE41}, {0xFE43, 0xFE43}, {0xFE47, 0xFE47},
    // the fullwidth and halfwidth forms of them all
    {0xFF04, 0xFF04}, {0xFF08, 0xFF08}, {0xFF3B, 0xFF3B}, {0xFF5B, 0xFF5B}, {0xFF5F, 0xFF5F}, {0xFF62, 0xFF62},
    {0xFFE1, 0xFFE1}, {0xFFE5, 0xFFE6},
};

// Whether codepoint is in one of count ranges, in order.
static bool is_in(const uint16_t (*ranges)[2], size_t count, uint32_t codepoint) {
    for (size_t i = 0; i < count && codepoint >= ranges[i][0]; i++)
        if (codepoint <= ranges[i][1]) return true;
    return false;
}

#define IS_IN(ranges, codepoint) is_in(ranges, sizeof ranges / sizeof *ranges, codepoint)

static bool is_wide(uint32_t codepoint) {
    return IS_IN(wide_characters, codepoint) || (codepoint >= 0x20000 && codepoint <= 0x3FFFD);
}

// Whether a line may break between two characters with no space between them, before and after their first code points.
static bool may_break_between(uint32_t before, uint32_t after) {
    return (is_wide(before) || is_wide(after)) && !IS_IN(barred_line_ends, before) &&
           !IS_IN(barred_line_starts, after);
}

static bool is_markup_read(const cog_gfx_text_style *style) {
    return style->markup && !style->mask;
}

static reader make_reader(const char *string, const target_list *names, const cog_gfx_text_style *style) {
    return (reader){.string = string, .names = names, .markup = is_markup_read(style), .written_until = string};
}

// Notes, unless one was before it, that the string shows as written from start to end.
static void note_mistake(reader *r, const char *start, const char *end, const char *why) {
    if (!r->wrong.why) r->wrong = (mistake){(uint32_t)(start - r->string), (uint32_t)(end - start), why};
}

// The brace closing the marker of a name that start, a backslash, starts: NULL where it starts none, or none closes it.
static const char *find_closing_brace(const char *start) {
    return (start[1] == 'i' || start[1] == 'l') && start[2] == '{' ? strchr(start, '}') : nullptr;
}

// What the marker at first names, one of those the string's names were gathered from.
static const marker_target *find_target(const target_list *names, uint32_t first) {
    const marker_target *n = names->list;
    while (n->first != first) n++;
    return n;
}

// The character at *at, *at moved past it with its marks. A marker is the character it shows, a run's is read into the
// character after it, and one that cannot be shown is its own characters, the whole of it up to its closing brace.
static character read_character(reader *r, const char **at) {
    const char *start = *at;
    while (r->markup && *start == '\\' && start >= r->written_until) {
        char kind = start[1];
        if (kind == '\\' || kind == '_') {
            // The marks after it are kept on it, as on the byte that ends it.
            *at = start + 1;
            cog_gfx_next_character(at);
            return (character){kind == '_' ? 0xA0 : '\\', start + 2, nullptr};
        }
        const char *end = start + 1, *brace = find_closing_brace(start);
        if (brace) {
            bool ends_run = kind == 'l' && brace == start + 3;
            const marker_target *n = ends_run ? nullptr : find_target(r->names, (uint32_t)(start - r->string));
            if (kind == 'l' && (ends_run || !n->why)) {
                r->run = ends_run ? (cog_gfx_font){} : n->run;
                start = brace + 1;
                continue;
            }
            if (!n->why) {
                *at = brace;
                cog_gfx_next_character(at);
                return (character){'i', brace + 1, n};
            }
            r->written_until = brace + 1;
            note_mistake(r, start, brace + 1, n->why);
        } else if ((kind == 'i' || kind == 'l') && start[2] == '{') {
            note_mistake(r, start, start + 3, "it has no closing brace");
        } else {
            if (kind) cog_gfx_next_character(&end);
            note_mistake(r, start, end, "it starts no marker");
        }
        break;
    }
    *at = start;
    if (!*start) return (character){};
    const char *marks = start;
    cog_gfx_next_codepoint(&marks);
    return (character){cog_gfx_next_character(at), marks, nullptr};
}

// ---- icons and fonts, by name

// A copy of string, from core_api->alloc.
static char *copy(const char *string) {
    size_t size = strlen(string) + 1;
    return memcpy(core_api->alloc(size), string, size);
}

// A name and what it is registered for: a sprite's handle or a font's, never 0.
typedef struct registered_name {
    char *name;
    uint64_t handle;
} registered_name;

typedef struct registered_list {
    registered_name *list; // sorted by name
    uint32_t count, capacity;
} registered_list;

static cog_mutex names_lock;
static registered_list registered_icons, registered_fonts; // under the names' lock

// Where the length bytes of name are in registered, or where they would go, and whether they are there.
static uint32_t find_name(const registered_list *registered, const char *name, size_t length, bool *found) {
    uint32_t low = 0, high = registered->count;
    *found = false;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        const char *other = registered->list[middle].name;
        int order = strncmp(other, name, length);
        if (!order && !other[length]) {
            *found = true;
            return middle;
        }
        if (order < 0)
            low = middle + 1;
        else
            high = middle;
    }
    return low;
}

static void follow_texts(const char *name, uint64_t handle);

// Registers name in registered for handle, a resource of type, or removes it for 0, and has the texts holding it
// follow.
static void register_name(registered_list *registered, const char *name, uint64_t handle, const cog_resource_type *type,
                          const char *call) {
    if (!name || !*name || strchr(name, '}')) {
        if (name && *name)
            core_api->fail_at_call(call, "name \"%s\" holds a }", name);
        else
            core_api->fail_at_call(call, "name is %s", name ? "empty" : "NULL");
        return;
    }
    // A stale handle, or one holding another type, is refused, logged as it is read; one that failed shows as written
    // where it is named.
    cog_resource_state state;
    char why[COG_RESOURCE_WHY_SIZE];
    if (handle && !core_api->resource_object_why(handle, type, call, &state, why) && state == COG_RESOURCE_FAILED &&
        !*why)
        return;
    core_api->mutex_lock(&names_lock);
    bool found;
    uint32_t at = find_name(registered, name, strlen(name), &found);
    registered_name *list = registered->list;
    bool changed = handle != (found ? list[at].handle : 0);
    if (found && handle) {
        list[at].handle = handle;
    } else if (found) {
        core_api->free(list[at].name);
        memmove(&list[at], &list[at + 1], (--registered->count - at) * sizeof *list);
    } else if (handle) {
        if (registered->count == registered->capacity) {
            registered->capacity = registered->capacity ? registered->capacity * 2 : 16;
            list = registered->list = core_api->realloc(list, registered->capacity * sizeof *list);
        }
        memmove(&list[at + 1], &list[at], (registered->count++ - at) * sizeof *list);
        list[at] = (registered_name){copy(name), handle};
    }
    core_api->mutex_unlock(&names_lock);
    if (changed) follow_texts(name, 0);
}

void gfx_icon_register(const char *name, cog_gfx_sprite sprite) {
    register_name(&registered_icons, name, sprite.id, &cog_gfx_sprite_resource, "gfx_api->icon_register");
}

void gfx_font_register(const char *name, cog_gfx_font font) {
    register_name(&registered_fonts, name, font.id, &cog_gfx_font_resource, "gfx_api->font_register");
}

// Looks up into *n the icon named by the length bytes of name, under the names' lock: one of the atlas *atlas names,
// which the first icon shown sets, 0 until then. An id still loading, its sprite not made, names no atlas yet and sets
// *loading.
static void find_icon(marker_target *n, const char *name, size_t length, cog_gfx_atlas *atlas, bool *loading) {
    bool found;
    uint32_t at = find_name(&registered_icons, name, length, &found);
    if (!found) {
        n->why = "no icon is registered under its name";
        return;
    }
    n->handle = registered_icons.list[at].handle;
    cog_resource_state state;
    cog_gfx_sprite_info info = cog_gfx_sprite_read((cog_gfx_sprite){n->handle}, nullptr, &state);
    if (state == COG_RESOURCE_FAILED)
        n->why = "its icon's sprite failed or was destroyed";
    else if (atlas->id && info.atlas.id && info.atlas.id != atlas->id)
        n->why = "its icon is in another atlas than the text's first";
    else if (info.atlas.id)
        *atlas = info.atlas;
    else
        *loading = true;
    cog_size design = info.design_size;
    if (design.w && design.h) n->shape = (float)design.w / (float)design.h;
}

// Looks up into *n the font named by the length bytes of name, as find_icon looks up an icon.
static void find_font(marker_target *n, const char *name, size_t length, bool *loading) {
    bool found;
    uint32_t at = find_name(&registered_fonts, name, length, &found);
    if (!found) {
        n->why = "no font is registered under its name";
        return;
    }
    n->handle = registered_fonts.list[at].handle;
    cog_resource_state state;
    core_api->resource_object(n->handle, &cog_gfx_font_resource, nullptr, &state, nullptr);
    if (state == COG_RESOURCE_FAILED)
        n->why = "its font failed or was destroyed";
    else if (state == COG_RESOURCE_READY)
        n->run.id = n->handle;
    else
        *loading = true;
}

// What string's markers name as it is now, at style, its list the caller's to free: nothing, taking no lock, where its
// markers are not read or name nothing. NULLs have none.
static target_list gather_names(const char *string, const cog_gfx_text_style *style) {
    target_list gathered = {};
    if (!string || !style || !is_markup_read(style) || (!strstr(string, "\\i{") && !strstr(string, "\\l{")))
        return gathered;
    cog_gfx_atlas atlas = {};
    core_api->mutex_lock(&names_lock);
    // Its backslashes in turn, as read_character reads them: each marker of a name whole, and any other one past what
    // follows it.
    for (const char *at = strchr(string, '\\'); at; at = strchr(at, '\\')) {
        const char *brace = find_closing_brace(at), *name = at + 3;
        if (brace && (at[1] == 'i' || brace > name)) {
            if (gathered.count == gathered.capacity) {
                gathered.capacity = gathered.capacity ? gathered.capacity * 2 : 4;
                gathered.list = core_api->realloc(gathered.list, gathered.capacity * sizeof *gathered.list);
            }
            marker_target *n = &gathered.list[gathered.count++];
            *n = (marker_target){.first = (uint32_t)(at - string), .shape = 1};
            if (at[1] == 'i')
                find_icon(n, name, (size_t)(brace - name), &atlas, &gathered.loading);
            else
                find_font(n, name, (size_t)(brace - name), &gathered.font_loading);
        }
        at = brace ? brace + 1 : at[1] == '\\' ? at + 2 : at + 1;
    }
    core_api->mutex_unlock(&names_lock);
    gathered.loading |= gathered.font_loading;
    return gathered;
}

// A copy of names, its list the caller's to free.
static target_list copy_names(const target_list *names) {
    target_list copied = *names;
    copied.capacity = copied.count;
    if (copied.count) {
        size_t size = copied.count * sizeof *copied.list;
        copied.list = memcpy(core_api->alloc(size), names->list, size);
    }
    return copied;
}

// Whether two lists of what one string's markers name are the same, and so lay it out the same.
static bool is_same_names(const target_list *a, const target_list *b) {
    if (a->count != b->count) return false;
    for (uint32_t i = 0; i < a->count; i++) {
        const marker_target *x = &a->list[i], *y = &b->list[i];
        if (x->first != y->first || x->handle != y->handle || x->shape != y->shape || x->run.id != y->run.id ||
            x->why != y->why)
            return false;
    }
    return true;
}

// ---- layout

// v on whole design pixels of a pixel font, as it is otherwise.
static float snap(float v, float pixels) {
    return pixels ? roundf(v * pixels) / pixels : v;
}

// Ends the line being laid out: its glyphs moved by the part of their alignment that its own width sets, the block's
// width setting the rest once every line is laid out; and starts the next.
static void end_line(layout *l) {
    float shift = -snap(l->align * l->width, l->pixels);
    if (shift) {
        for (uint32_t i = l->first; i < l->written; i++) l->glyphs[i].rect.x += shift;
        for (uint32_t i = l->first_place; i < l->placed; i++) l->places[i].x += shift;
    }
    l->lines++;
    l->widest = fmaxf(l->widest, l->width);
    l->first = l->written;
    l->first_place = l->placed;
    l->width = 0;
    l->inked = false;
    l->pen = 0;
    l->before_font = (cog_gfx_font){};
    l->before_codepoint = 0;
    l->word = nullptr;
}

// A caret place on the line being laid out, at x from its start, if places are written.
static void place(layout *l, uint32_t offset, float x) {
    if (l->places) l->places[l->placed++] = (cog_gfx_caret_place){offset, l->lines, x};
}

// A glyph c, drawn for the character at offset, into glyphs, and its place, if places are written.
static void write_glyph(layout *l, const cog_gfx_font_char *c, uint32_t offset) {
    if (l->glyph_places) l->glyph_places[l->written] = c->place;
    l->glyphs[l->written++] = (cog_gfx_text_glyph){c->sprite, c->rect, offset};
}

// icon placed at pen, on its line's baseline, as cog_gfx_font_place_char places a character: as tall as the line of a
// font of metrics, from where its ascent ends, and as wide as its shape makes it. It is of no font, so nothing kerns
// with it.
static cog_gfx_font_char place_icon(const marker_target *icon, cog_gfx_font_metrics metrics, cog_vec2 pen, float pixels) {
    float height = snap(metrics.line_height, pixels), width = snap(height * icon->shape, pixels);
    pen = (cog_vec2){snap(pen.x, pixels), snap(pen.y, pixels)};
    return (cog_gfx_font_char){.sprite = {icon->handle},
                               .pen = pen,
                               .advance = width,
                               .rect = {pen.x, pen.y + snap(metrics.ascent, pixels) - height, width, height}};
}

// font's text, whose markers name names, laid out for style: at most max of its glyphs written into glyphs, their count
// returned, and each one's place in its atlas into glyph_places, unless NULL; its caret places into places, unless
// NULL, which has room for twice as many as text has bytes and one more, as each character may add a line's end before
// its own; and what it measures, their count included, in *measured.
// Nothing and all 0 for font 0, silently, and for a font not READY; a stale font, a NULL text or style fails call.
static uint32_t lay_out(cog_gfx_font font, const char *text, const target_list *names, const cog_gfx_text_style *style,
                        cog_gfx_text_glyph *glyphs, cog_gfx_glyph_place *glyph_places, uint32_t max,
                        cog_gfx_caret_place *places, measures *measured, const char *call) {
    *measured = (measures){};
    if (!font.id) return 0;
    if (!text || !style) {
        core_api->fail_at_call(call, "%s is NULL", !text ? "text" : "style");
        return 0;
    }
    cog_gfx_font_object *held = cog_gfx_font_hold(font, call);
    if (!held) return 0;
    cog_gfx_font_face how = cog_gfx_font_get_face(font);
    cog_gfx_font_metrics metrics = gfx_font_get_metrics(font);
    layout l = {.reader = make_reader(text, names, style),
                .glyphs = glyphs,
                .glyph_places = glyph_places,
                .places = places,
                .pixels = how.rendering == COG_GFX_FONT_PIXEL ? how.raster_size : 0,
                .align = style->align == COG_GFX_TEXT_ALIGN_CENTER  ? 0.5f
                         : style->align == COG_GFX_TEXT_ALIGN_RIGHT ? 1
                                                                    : 0};
    float spacing = snap(style->letter_spacing, l.pixels);
    float line_height = snap((style->line_height ? style->line_height : 1) * metrics.line_height, l.pixels);
    // The first baseline below the block's top: a line's box is line_height high, its ascent and descent and the
    // font's line gap centred in it.
    float baseline = (line_height - metrics.line_height) / 2 + metrics.ascent;
    bool wraps = style->max_width > 0 && style->size > 0;
    // Each character placed at the pen, on its line's baseline from the block's top, +Y up, after the character before
    // it, which kerns it, unless it starts its line, its caret place at its pen, the kerning taken; its combining marks
    // after it, each placed after the one before by its own advance, kerning nothing, and letter spacing after them
    // all. A word that would end past max_width, and does not start its line, goes on to the next, laid out again from
    // its start with the line as it was there: what the word wrote is written over, and the width it gave the line
    // taken back. A word's own width is laid out beside it as it would be at a line's start, its first character
    // kerned by none, so that a max_width of the widest word fits it. A word that starts its line and still does not
    // fit breaks before the character that would end past max_width, which starts the next line, as a word of its own;
    // only a character alone on its line, wider than max_width, reaches past it. A line broken with no space ends with
    // a caret place after its last character.
    layout at_word = l; // the line where its word started
    const uint32_t length = (uint32_t)strlen(text);
    uint32_t text_end = length;
    for (const char *at = text; *at;) {
        const char *start = at;
        const reader before = l.reader; // put back where the character is read again, the run it is in with it
        character read = read_character(&l.reader, &at);
        if (!read.codepoint) { // a run's marker alone was left
            text_end = (uint32_t)(start - text);
            break;
        }
        // Under a mask its glyph is never looked up, its marks' and a line break's included.
        uint32_t codepoint = style->mask ? style->mask : read.codepoint;
        const char *end = at;
        uint32_t offset = (uint32_t)(start - text);
        if (codepoint < 0x20) {
            place(&l, offset, l.pen);
            if (codepoint == '\n') end_line(&l);
            continue;
        }
        bool space = codepoint == ' ';
        if (space) {
            l.word = nullptr;
        } else if (!l.word || may_break_between(l.before_codepoint, codepoint)) {
            l.word = start;
            l.word_end = 0;
            at_word = l;
            at_word.reader = before;
        }
        float y = -(baseline + (float)l.lines * line_height);
        cog_vec2 at_pen = {l.pen, y};
        const cog_gfx_font run = l.reader.run;
        cog_gfx_font_char c = read.icon ? place_icon(read.icon, metrics, at_pen, l.pixels)
                                        : cog_gfx_font_place_char(held, run, codepoint, at_pen, call);
        float kern = l.before_font.id == c.font.id ? cog_gfx_font_kern(held, c.font, l.before_glyph, c.glyph) : 0;
        float pen = c.pen.x + kern;
        uint32_t written = l.written, placed = l.placed; // what the character writes, taken back where it breaks
        place(&l, offset, pen);
        c.rect.x += kern;
        if (l.written < max) write_glyph(&l, &c, offset);
        float advance = c.advance; // the character's, its marks' included
        const char *mark = read.marks;
        while (!style->mask && mark < end) {
            uint32_t mark_offset = (uint32_t)(mark - text);
            cog_gfx_font_char placed_mark =
                cog_gfx_font_place_char(held, run, cog_gfx_next_codepoint(&mark), (cog_vec2){pen + advance, y}, call);
            if (l.written < max) write_glyph(&l, &placed_mark, mark_offset);
            advance += placed_mark.advance;
        }
        float end_x = pen + advance + spacing;
        if (!space && wraps && end_x * style->size > style->max_width && (at_word.inked || l.inked)) {
            if (at_word.inked) {
                l = at_word;
                at = l.word;
            } else {
                l.written = written;
                l.placed = placed;
                l.reader = before;
                at = start;
            }
            if (l.before_codepoint != ' ') place(&l, (uint32_t)(at - text), l.pen);
            end_line(&l);
            continue;
        }
        if (!space) {
            l.width = end_x;
            l.inked = true;
            l.word_end = snap(l.word_end, l.pixels) + (start == l.word ? 0 : kern) + advance + spacing;
            l.widest_word = fmaxf(l.widest_word, l.word_end);
        }
        l.pen = end_x;
        l.before_font = c.font;
        l.before_glyph = c.glyph;
        l.before_codepoint = codepoint;
    }
    cog_gfx_font_drop(held);
    if (places) place(&l, length, l.pen);
    end_line(&l);
    // The block: max_width wide when it wraps, else its widest line, and its lines high; its top left from the origin
    // where its pivot puts it, from its centre in block sizes, and each line moved by the rest of its alignment.
    cog_vec2 block = {wraps ? style->max_width / style->size : l.widest, (float)l.lines * line_height};
    cog_vec2 corner = {snap(-block.x / 2 - style->pivot.x * block.x + l.align * block.x, l.pixels),
                       snap(block.y / 2 - style->pivot.y * block.y, l.pixels)};
    for (uint32_t i = 0; i < l.written; i++) {
        cog_rect *r = &glyphs[i].rect;
        *r = (cog_rect){(corner.x + r->x) * style->size, (corner.y + r->y) * style->size, r->w * style->size,
                        r->h * style->size};
    }
    for (uint32_t i = 0; i < l.placed; i++) places[i].x = (corner.x + places[i].x) * style->size;
    *measured = (measures){.ready = true,
                           .size = {wraps ? style->max_width : block.x * style->size, block.y * style->size},
                           .word_width = l.widest_word * style->size,
                           .baseline = snap(baseline, l.pixels) * style->size,
                           .placed = l.placed,
                           .end = text_end,
                           .top = corner.y * style->size,
                           .line_height = line_height * style->size,
                           .wrong = l.reader.wrong};
    return l.written;
}

// Guards the strings logged, and the texts, below.
static cog_mutex lock;

// The strings whose mistake is logged, each with why, by their hashes, in a table of a power of two of slots, 0 for an
// empty one.
static struct {
    uint64_t *hashes;
    size_t capacity, count;
} logged;

// The slot of hash in the table: its own, or the empty one it goes into.
static uint64_t *find_logged(uint64_t hash) {
    size_t i = hash & (logged.capacity - 1);
    while (logged.hashes[i] && logged.hashes[i] != hash) i = (i + 1) & (logged.capacity - 1);
    return &logged.hashes[i];
}

// hash, FNV-1a's, moved on by string's bytes.
static uint64_t add_to_hash(uint64_t hash, const char *string) {
    for (const char *c = string; *c; c++) hash = (hash ^ (unsigned char)*c) * 1099511628211ull;
    return hash;
}

// Keeps string as logged for why, under the lock: whether it was not yet.
static bool add_logged(const char *string, const char *why) {
    uint64_t hash = add_to_hash(add_to_hash(14695981039346656037ull, string), why);
    hash += !hash; // 0 is an empty slot
    if (logged.count * 2 >= logged.capacity) {
        uint64_t *hashes = logged.hashes;
        size_t capacity = logged.capacity;
        logged.capacity = capacity ? capacity * 2 : 16;
        logged.hashes = core_api->alloc_zero(logged.capacity * sizeof *hashes);
        for (size_t i = 0; i < capacity; i++)
            if (hashes[i]) *find_logged(hashes[i]) = hashes[i];
        core_api->free(hashes);
    }
    uint64_t *slot = find_logged(hash);
    if (*slot) return false;
    *slot = hash;
    logged.count++;
    return true;
}

// Logs string's mistake, outside the lock, which a log's sink may need.
static void log_mistake(const char *string, mistake wrong) {
    core_api->fail_later("%.*s shows as written, since %s, in the text \"%s\"", (int)wrong.size, string + wrong.first,
                         wrong.why, string);
}

// Logs string's mistake, if it has one and none was logged for the string and the same reason before.
static void report_mistake(const char *string, mistake wrong) {
    if (!wrong.why) return;
    core_api->mutex_lock(&lock);
    bool added = add_logged(string, wrong.why);
    core_api->mutex_unlock(&lock);
    if (added) log_mistake(string, wrong);
}

uint32_t gfx_font_layout_text(cog_gfx_font font, const char *text, const cog_gfx_text_style *style,
                              cog_gfx_text_glyph *glyphs, uint32_t max_glyphs) {
    if (max_glyphs && !glyphs) {
        core_api->fail_at_call("gfx_api->font_layout_text", "glyphs is NULL");
        return 0;
    }
    measures measured;
    target_list names = gather_names(text, style);
    uint32_t count = lay_out(font, text, &names, style, glyphs, nullptr, max_glyphs, nullptr, &measured,
                             "gfx_api->font_layout_text");
    core_api->free(names.list);
    report_mistake(text, measured.wrong);
    return count;
}

// ---- texts as resources

typedef struct text {
    uint64_t handle;
    cog_gfx_font font;
    uint32_t refs;  // its handle's and its queued work's, atomically
    bool destroyed; // its handle let it go, atomically
    // Under the lock.
    char *string;             // the string last asked for, and its style
    cog_gfx_text_style style;
    char *composition;        // shown inserted in string at composition_offset, NULL for none
    uint32_t composition_offset;
    target_list names;         // what string's markers name, as last looked up
    target_list shown_names;   // what those of string with its composition inserted do, nothing without one
    struct text *previous, *next; // among the texts following what they name, while followed
    bool followed;
    uint64_t revision;        // moved by each change of string, style or names
    bool measured;            // whether measurement holds theirs, taken once its font is READY
    cog_gfx_text_info measurement;
    bool changed;             // asked for since the main thread last took them
    bool busy;                // what the main thread took is not whole yet
    bool queued;              // its work is queued on the main thread
    cog_gfx_text_layout *whole; // the layout drawn, NULL before the first
    // The main thread's.
    char *taken; // the string taken, with its style, to lay out once the font is ready; NULL once laid out
    cog_gfx_text_style taken_style;
    target_list taken_names;
    cog_gfx_text_layout *waiting; // laid out, waiting for its glyphs; NULL for none
    bool is_font_lost; // logged, and laid out as nothing
} text;

static text *followers; // the texts whose markers name anything, under the lock

// A text's whole layout as kept here: with measures' end, and what cog_gfx_text_layout_pending knows of it, the losses
// cog_gfx_losses_get's counts.
typedef struct kept_layout {
    cog_gfx_text_layout layout; // first
    uint32_t end;
    uint64_t laid_out_at;       // the losses as it was laid out, for which a glyph with a place is uploaded
    uint64_t checked_at;        // the losses checked stands for
    uint32_t checked;           // its glyphs no longer pending, from its first
} kept_layout;

void cog_gfx_text_layout_drop(const cog_gfx_text_layout *layout) {
    if (layout && !__atomic_sub_fetch(&((cog_gfx_text_layout *)layout)->refs, 1, __ATOMIC_ACQ_REL))
        core_api->free((void *)layout);
}

bool cog_gfx_text_layout_pending(const cog_gfx_text_layout *layout) {
    kept_layout *kept = (kept_layout *)layout;
    uint64_t losses = cog_gfx_losses_get();
    if (kept->checked_at != losses) {
        kept->checked_at = losses;
        kept->checked = 0;
    }
    bool placed_stand = kept->laid_out_at == losses;
    // A glyph that failed is drawn as none.
    for (cog_resource_state state; kept->checked < layout->count; kept->checked++) {
        cog_gfx_sprite sprite = layout->glyphs[kept->checked].sprite;
        if (!sprite.id || (placed_stand && layout->glyph_places[kept->checked].uv.w)) continue;
        core_api->resource_object(sprite.id, &cog_gfx_sprite_resource, nullptr, &state, nullptr);
        if (state == COG_RESOURCE_PENDING) return true;
    }
    return false;
}

// Lets go of what the main thread took of t.
static void drop_taken(text *t) {
    core_api->free(t->taken);
    core_api->free(t->taken_names.list);
    t->taken = nullptr;
    t->taken_names = (target_list){};
}

static void unref(text *t) {
    if (__atomic_sub_fetch(&t->refs, 1, __ATOMIC_ACQ_REL)) return;
    core_api->free(t->string);
    core_api->free(t->composition);
    core_api->free(t->names.list);
    core_api->free(t->shown_names.list);
    drop_taken(t);
    cog_gfx_text_layout_drop(t->whole);
    cog_gfx_text_layout_drop(t->waiting);
    core_api->free(t);
}

// Has t among the texts following what they name, or not, under the lock.
static void set_followed(text *t, bool followed) {
    if (t->followed == followed) return;
    t->followed = followed;
    if (followed) {
        t->previous = nullptr;
        t->next = followers;
        if (followers) followers->previous = t;
        followers = t;
        return;
    }
    if (t->previous)
        t->previous->next = t->next;
    else
        followers = t->next;
    if (t->next) t->next->previous = t->previous;
}

static void destroy_text(void *object) {
    text *t = object;
    core_api->mutex_lock(&lock);
    __atomic_store_n(&t->destroyed, true, __ATOMIC_RELEASE);
    set_followed(t, false);
    core_api->mutex_unlock(&lock);
    unref(t);
}

const cog_resource_type cog_gfx_text_resource = {.name = "text", .destroy = destroy_text};

// t's string as shown, from core_api->alloc: its composition inserted, if it has one, at its offset, moved back to the
// start of the character it falls inside and to the string's end past its last. Under the lock, its string's names
// looked up.
static char *shown(const text *t) {
    if (!t->composition) return copy(t->string);
    size_t length = strlen(t->string), inserted = strlen(t->composition), at = length;
    if (t->composition_offset < length) {
        reader reader = make_reader(t->string, &t->names, &t->style);
        for (const char *next = t->string; (size_t)(next - t->string) <= t->composition_offset;) {
            at = (size_t)(next - t->string);
            if (!read_character(&reader, &next).codepoint) at = length;
        }
    }
    char *string = core_api->alloc(length + inserted + 1);
    memcpy(string, t->string, at);
    memcpy(string + at, t->composition, inserted);
    memcpy(string + at + inserted, t->string + at, length - at + 1);
    return string;
}

// Looks up what string's markers name at style into *kept, in place of what it held: whether it changed.
static bool renew(target_list *kept, const char *string, const cog_gfx_text_style *style) {
    target_list names = gather_names(string, style);
    bool changed = !is_same_names(kept, &names);
    core_api->free(kept->list);
    *kept = names;
    return changed;
}

// Looks up what the markers of t's string and of what it shows name, under the lock, and has t follow it while they
// name anything: whether it changed, which moves its revision, and has it measured anew, where it is its string's.
static bool renew_names(text *t) {
    bool changed = renew(&t->names, t->string, &t->style);
    if (changed) {
        t->revision++;
        t->measured = false;
    }
    char *string = t->composition && is_markup_read(&t->style) ? shown(t) : nullptr;
    changed |= renew(&t->shown_names, string, &t->style);
    core_api->free(string);
    set_followed(t, !t->destroyed && (t->names.count || t->shown_names.count));
    return changed;
}

// t's taken string laid out by font, its own, ready, as gfx_api->font_layout_text lays it out, with its caret places:
// every glyph it asks for starts rasterizing. Nothing, with no caret place, for font 0.
static cog_gfx_text_layout *lay_out_taken(const text *t, cog_gfx_font font) {
    uint32_t max = (uint32_t)strlen(t->taken);
    kept_layout *kept = core_api->alloc_zero(sizeof *kept + max * sizeof *kept->layout.glyphs +
                                             max * sizeof *kept->layout.glyph_places +
                                             (2 * max + 1) * sizeof *kept->layout.places);
    kept->laid_out_at = kept->checked_at = cog_gfx_losses_get();
    cog_gfx_text_layout *layout = &kept->layout;
    layout->refs = 1;
    layout->font = font;
    // Its glyphs, then their places, then its caret places, follow it in the same allocation.
    cog_gfx_text_glyph *glyphs = (cog_gfx_text_glyph *)(kept + 1);
    cog_gfx_glyph_place *glyph_places = (cog_gfx_glyph_place *)&glyphs[max];
    cog_gfx_caret_place *places = (cog_gfx_caret_place *)&glyph_places[max];
    layout->glyphs = glyphs;
    layout->glyph_places = glyph_places;
    layout->places = places;
    measures measured;
    layout->count = lay_out(font, t->taken, &t->taken_names, &t->taken_style, glyphs, glyph_places, max, places,
                            &measured, "gfx_api->font_layout_text");
    report_mistake(t->taken, measured.wrong);
    layout->place_count = measured.placed;
    kept->end = measured.end;
    layout->top = measured.top;
    layout->line_height = measured.line_height;
    return layout;
}

// Marks t asked for anew, under the lock: whether its work is to start, holding t, as none is queued.
static bool ask(text *t) {
    t->changed = true;
    if (t->queued) return false;
    t->queued = true;
    __atomic_add_fetch(&t->refs, 1, __ATOMIC_ACQ_REL);
    return true;
}

static uint64_t layouts_made;

uint64_t cog_gfx_text_layouts_made(void) {
    return __atomic_load_n(&layouts_made, __ATOMIC_ACQUIRE);
}

// Fails t, whose font failed or went; an id's is only logged, once, and then laid out as nothing, since failing it would
// fail its id with all else it holds. Whether it is one.
static bool lose_font(text *t) {
    char number[sizeof "0x0123456789abcdef"];
    snprintf(number, sizeof number, "0x%016" PRIx64, t->font.id);
    if (!core_api->resource_managed(t->handle)) {
        core_api->resource_failed(t->handle, t, "its font %s failed or is gone", number);
        return false;
    }
    const char *font_id = core_api->resource_id_of(t->font.id);
    if (!t->is_font_lost)
        core_api->fail_later("\"%s\": text: it draws nothing: its font %s failed or is gone",
                             core_api->resource_id_of(t->handle), font_id ? font_id : number);
    return t->is_font_lost = true;
}

// Moves t on, on the main thread: lays out what it took once its font and its runs' are ready, or its own failed or
// went, and makes the layout whole once none of its glyphs is pending. Whether t is still busy.
static bool advance(text *t) {
    if (t->taken) {
        cog_resource_state state;
        core_api->resource_object(t->font.id, &cog_gfx_font_resource, nullptr, &state, nullptr);
        if (state == COG_RESOURCE_PENDING) return true;
        if (state == COG_RESOURCE_READY) {
            t->is_font_lost = false;
        } else if (!lose_font(t)) {
            drop_taken(t);
            return false;
        }
        if (t->taken_names.font_loading && !t->is_font_lost) {
            // Asked for anew once the run's font is ready, or here once its id failed, which nothing tells of.
            core_api->mutex_lock(&lock);
            if (renew_names(t)) ask(t);
            core_api->mutex_unlock(&lock);
            return true;
        }
        t->waiting = lay_out_taken(t, t->is_font_lost ? (cog_gfx_font){} : t->font);
        drop_taken(t);
    }
    cog_gfx_text_layout *layout = t->waiting;
    if (cog_gfx_text_layout_pending(layout)) return true;
    core_api->mutex_lock(&lock);
    // An icon's sprite that failed is pending no more, and is laid out again as written, never drawn as none, whether
    // that is found here or t was told of it since it was taken.
    if (t->followed && (renew_names(t) || t->changed)) {
        ask(t);
        core_api->mutex_unlock(&lock);
        return true;
    }
    t->waiting = nullptr;
    cog_gfx_text_layout *before = t->whole;
    t->whole = layout;
    layout->generation = before ? before->generation + 1 : 1;
    core_api->mutex_unlock(&lock);
    __atomic_add_fetch(&layouts_made, 1, __ATOMIC_RELEASE);
    cog_gfx_text_layout_drop(before);
    if (!before) core_api->resource_ready(t->handle, t);
    return false;
}

// t's work on the main thread: takes what was last asked for, and moves it on, queued again for the next frame while
// it is busy; then lets go of its hold.
static void work(void *data) {
    text *t = *(text **)data;
    bool destroyed = __atomic_load_n(&t->destroyed, __ATOMIC_ACQUIRE);
    core_api->mutex_lock(&lock);
    if (!destroyed && t->changed) {
        t->changed = false;
        t->busy = true;
        drop_taken(t);
        t->taken = shown(t);
        t->taken_style = t->style;
        t->taken_names = copy_names(t->composition ? &t->shown_names : &t->names);
        cog_gfx_text_layout_drop(t->waiting);
        t->waiting = nullptr;
    }
    core_api->mutex_unlock(&lock);
    bool busy = !destroyed && advance(t);
    core_api->mutex_lock(&lock);
    t->busy = busy;
    bool again = t->queued = !destroyed && (busy || t->changed);
    core_api->mutex_unlock(&lock);
    if (again)
        platform_api->loop_queue(work, &t, sizeof t);
    else
        unref(t);
}

// Runs t's work, which holds t, on the main thread: at once inside the render callback, else at step 2 of the next
// frame.
static void start_work(text *t) {
    if (cog_gfx_rendering())
        work(&t);
    else
        platform_api->loop_queue(work, &t, sizeof t);
}

cog_gfx_text gfx_text_create(cog_resource res, cog_gfx_font font, const char *string,
                             const cog_gfx_text_style *style) {
    static const char call[] = "gfx_api->text_create";
    if (!res.id || !font.id) return (cog_gfx_text){};
    if (!string || !style) {
        core_api->fail_at_call(call, "%s is NULL", !string ? "string" : "style");
        return (cog_gfx_text){};
    }
    // A stale font, or a handle holding another type, is refused, logged as it is read; one that failed, or an id's
    // not loaded, fails the text once its work reads it.
    cog_resource_state state;
    char why[COG_RESOURCE_WHY_SIZE];
    if (!core_api->resource_object_why(font.id, &cog_gfx_font_resource, call, &state, why) && state == COG_RESOURCE_FAILED &&
        !*why)
        return (cog_gfx_text){};
    text *t = core_api->alloc_zero(sizeof *t);
    // Its handle's hold and its work's, which outlives a put refused or dropped.
    t->refs = 2;
    t->font = font;
    t->string = copy(string);
    t->style = *style;
    t->changed = t->queued = true;
    core_api->mutex_lock(&lock);
    renew_names(t);
    t->revision = 1;
    core_api->mutex_unlock(&lock);
    uint64_t handle = t->handle = core_api->resource_put(res, &cog_gfx_text_resource, t, COG_RESOURCE_PENDING, call);
    if (handle)
        start_work(t);
    else
        unref(t);
    return (cog_gfx_text){handle};
}

// Has t, under the lock, follow what it names where that changed.
static void follow(text *t) {
    if (renew_names(t) && ask(t)) platform_api->loop_queue(work, &t, sizeof t);
}

// Whether one of names is of the sprite or the font handle holds.
static bool has_handle(const target_list *names, uint64_t handle) {
    for (uint32_t i = 0; i < names->count; i++)
        if (names->list[i].handle == handle) return true;
    return false;
}

// Has the texts that may hold name, or where it is NULL those naming the sprite or the font handle holds, follow what
// they name. A name may lie across a string and its composition.
static void follow_texts(const char *name, uint64_t handle) {
    core_api->mutex_lock(&lock);
    for (text *t = followers, *next; t; t = next) {
        next = t->next; // before t may stop following
        if (name ? t->composition || strstr(t->string, name)
                 : has_handle(&t->names, handle) || has_handle(&t->shown_names, handle))
            follow(t);
    }
    core_api->mutex_unlock(&lock);
}

void cog_gfx_texts_follow(uint64_t handle) {
    follow_texts(nullptr, handle);
}

// Whether two styles are the same, the padding after markup aside.
static bool is_same_style(const cog_gfx_text_style *a, const cog_gfx_text_style *b) {
    return !memcmp(a, b, offsetof(cog_gfx_text_style, markup)) && a->markup == b->markup;
}

void gfx_text_update(cog_gfx_text text, const char *string, const cog_gfx_text_style *style) {
    struct text *t = core_api->resource_object(text.id, &cog_gfx_text_resource, "gfx_api->text_update", nullptr, nullptr);
    if (!t) return;
    core_api->mutex_lock(&lock);
    // A NULL string or style keeps the text's own, and the same as last asked for changes nothing. The string is
    // copied before the one it replaces goes, which it may point into.
    bool new_string = string && strcmp(t->string, string), new_style = style && !is_same_style(&t->style, style);
    if (new_string) {
        char *kept = t->string;
        t->string = copy(string);
        core_api->free(kept);
    }
    if (new_style) t->style = *style;
    bool changed = new_string || new_style;
    if (changed) {
        t->revision++;
        t->measured = false;
        renew_names(t);
    }
    bool start = changed && ask(t);
    core_api->mutex_unlock(&lock);
    if (start) start_work(t);
}

void gfx_text_set_composition(cog_gfx_text text, uint32_t byte_offset, const char *utf8) {
    struct text *t = core_api->resource_object(text.id, &cog_gfx_text_resource, "gfx_api->text_set_composition", nullptr, nullptr);
    if (!t) return;
    if (utf8 && !*utf8) utf8 = nullptr;
    core_api->mutex_lock(&lock);
    // The same as shown already changes nothing; the string and its measures stay as they are.
    bool changed = utf8 ? !t->composition || t->composition_offset != byte_offset || strcmp(t->composition, utf8)
                    : t->composition != nullptr;
    if (changed) {
        core_api->free(t->composition);
        t->composition = utf8 ? copy(utf8) : nullptr;
        t->composition_offset = byte_offset;
        renew_names(t);
    }
    bool start = changed && ask(t);
    core_api->mutex_unlock(&lock);
    if (start) start_work(t);
}

void gfx_text_destroy(cog_gfx_text text) {
    core_api->resource_destroy(text.id, &cog_gfx_text_resource, "gfx_api->text_destroy");
}

cog_gfx_text_info gfx_text_get_info(cog_gfx_text text) {
    struct text *t = core_api->resource_object(text.id, &cog_gfx_text_resource, "gfx_api->text_get_info", nullptr, nullptr);
    if (!t) return (cog_gfx_text_info){};
    cog_resource_state font_state;
    core_api->resource_object(t->font.id, &cog_gfx_font_resource, nullptr, &font_state, nullptr);
    mistake wrong = {};
    char *wrong_string = nullptr; // a copy, as another thread may change the text's own once the lock is let go
    core_api->mutex_lock(&lock);
    // An id that fails to load its sprite or font tells no text.
    if (t->names.loading) follow(t);
    // Measured once its font is READY, and kept until the string, style or names change: the widest word and the first
    // baseline are the same wrapped or not.
    if (!t->measured && font_state == COG_RESOURCE_READY) {
        cog_gfx_text_style unwrapped = t->style;
        unwrapped.max_width = 0;
        measures whole, wrapped;
        lay_out(t->font, t->string, &t->names, &unwrapped, nullptr, nullptr, 0, nullptr, &whole,
                "gfx_api->text_get_info");
        wrapped = whole;
        if (t->style.max_width > 0)
            lay_out(t->font, t->string, &t->names, &t->style, nullptr, nullptr, 0, nullptr, &wrapped,
                    "gfx_api->text_get_info");
        t->measured = whole.ready && wrapped.ready;
        wrong = whole.wrong;
        if (wrong.why && add_logged(t->string, wrong.why)) wrong_string = copy(t->string);
        t->measurement = (cog_gfx_text_info){.size = wrapped.size,
                                      .unwrapped_size = whole.size,
                                      .word_width = whole.word_width,
                                      .baseline = whole.baseline};
    }
    cog_gfx_text_info info = t->measured ? t->measurement : (cog_gfx_text_info){};
    info.font = t->font;
    info.style = t->style;
    info.revision = t->revision;
    info.string = t->string;
    core_api->mutex_unlock(&lock);
    if (wrong_string) log_mistake(wrong_string, wrong);
    core_api->free(wrong_string);
    return info;
}

cog_resource_state gfx_text_get_state(cog_gfx_text text) {
    cog_resource_state state;
    core_api->resource_object(text.id, &cog_gfx_text_resource, "gfx_api->text_get_state", &state, nullptr);
    return state;
}

const cog_gfx_text_layout *cog_gfx_text_hold_layout(cog_gfx_text text, const char *call, bool *settled) {
    cog_resource_state state;
    struct text *t = core_api->resource_object(text.id, &cog_gfx_text_resource, call, &state, nullptr);
    *settled = !t || state == COG_RESOURCE_FAILED;
    if (*settled) return nullptr;
    core_api->mutex_lock(&lock);
    cog_gfx_text_layout *layout = t->whole;
    if (layout) __atomic_add_fetch(&layout->refs, 1, __ATOMIC_ACQ_REL);
    *settled = !t->changed && !t->busy;
    core_api->mutex_unlock(&lock);
    return layout;
}

// ---- carets

// The caret place of layout standing for offset: the last at or before it, so an offset inside a character stands
// for the character's start, and one past the end, or in a last run's marker with no character after it, for the end.
// Its first is at 0.
static const cog_gfx_caret_place *place_of(const cog_gfx_text_layout *layout, uint32_t offset) {
    if (offset >= ((const kept_layout *)layout)->end) return &layout->places[layout->place_count - 1];
    uint32_t low = 1, high = layout->place_count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (layout->places[middle].offset <= offset)
            low = middle + 1;
        else
            high = middle;
    }
    return &layout->places[low - 1];
}

// The first caret place of line in layout, as places run line by line.
static uint32_t first_of_line(const cog_gfx_text_layout *layout, uint32_t line) {
    uint32_t low = 0, high = layout->place_count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (layout->places[middle].line < line)
            low = middle + 1;
        else
            high = middle;
    }
    return low;
}

// text's whole layout, held, if it has caret places: NULL before its first, and for 0, a failed text silently and a
// stale one, failing call.
static const cog_gfx_text_layout *hold_places(cog_gfx_text text, const char *call) {
    bool settled;
    const cog_gfx_text_layout *layout = cog_gfx_text_hold_layout(text, call, &settled);
    if (layout && !layout->place_count) {
        cog_gfx_text_layout_drop(layout);
        return nullptr;
    }
    return layout;
}

cog_rect gfx_text_get_caret(cog_gfx_text text, uint32_t byte_offset) {
    const cog_gfx_text_layout *layout = hold_places(text, "gfx_api->text_get_caret");
    if (!layout) return (cog_rect){};
    const cog_gfx_caret_place *at = place_of(layout, byte_offset);
    cog_rect caret = {at->x, layout->top - (float)(at->line + 1) * layout->line_height, 0, layout->line_height};
    cog_gfx_text_layout_drop(layout);
    return caret;
}

uint32_t gfx_text_get_offset_at(cog_gfx_text text, cog_vec2 point) {
    const cog_gfx_text_layout *layout = hold_places(text, "gfx_api->text_get_offset_at");
    if (!layout) return 0;
    // The line point is on, or the nearest, and its place nearest across, the first of two as near.
    float row = layout->line_height > 0 ? (layout->top - point.y) / layout->line_height : 0;
    uint32_t last = layout->places[layout->place_count - 1].line;
    uint32_t line = !(row > 0) ? 0 : row >= (float)last ? last : (uint32_t)row;
    uint32_t nearest = first_of_line(layout, line);
    for (uint32_t i = nearest + 1; i < layout->place_count && layout->places[i].line == line; i++)
        if (fabsf(layout->places[i].x - point.x) < fabsf(layout->places[nearest].x - point.x)) nearest = i;
    uint32_t offset = layout->places[nearest].offset;
    cog_gfx_text_layout_drop(layout);
    return offset;
}

cog_gfx_text_line gfx_text_get_line(cog_gfx_text text, uint32_t byte_offset) {
    const cog_gfx_text_layout *layout = hold_places(text, "gfx_api->text_get_line");
    if (!layout) return (cog_gfx_text_line){};
    uint32_t line = place_of(layout, byte_offset)->line;
    cog_gfx_text_line found = {layout->places[first_of_line(layout, line)].offset,
                           layout->places[first_of_line(layout, line + 1) - 1].offset, line};
    cog_gfx_text_layout_drop(layout);
    return found;
}
