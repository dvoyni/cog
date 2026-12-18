// Text layout (api.md, Fonts; architecture.md, Graphics, Fonts): UTF-8 text placed character by character through
// cog_gfx_font_place_char, left to right with the font's kerning, broken into lines at line breaks and, within
// max_width, at spaces, and between the characters of a word too wide for a line of its own, each line aligned within
// the block and the block placed around the origin by its pivot, +Y up, all in ems times the style's size, measured as
// it goes: the block, the widest word as it would be laid out at a line's start, and the first baseline. Only metrics
// are read, so it is exact at once, on any thread; placing a character asks for its glyph, which starts its
// rasterizing the first time. A pixel font keeps its pens, baselines, kerning, letter spacing and line height, and the
// lines' and the block's places, on whole design pixels.
//
// Texts (gfx.h, Texts): a font, a string and a style kept as a resource, laid out by the main thread's work, queued by
// each create and update and again each frame while the font's id loads or the layout's glyphs are pending, which then
// swaps it in as the text's whole layout. One lock guards what every text was asked for, its measures, kept until
// either changes, and its whole layout; what the work takes and lays out is the main thread's. A text lives while its
// handle or its queued work holds it.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

// A layout under way, in ems: the lines laid out so far, and the one being laid out.
typedef struct layout {
    cog_gfx_text_glyph *glyphs; // written so far: the lines before at their places in the block, from its left, and
                                // the line being laid out from its start
    uint32_t written;
    float pixels;     // a pixel font's design pixels to the em, 0 for any other font
    float align;      // the part of what the block's width leaves of a line that goes before it: 0, 1/2 or 1
    uint32_t lines;   // the lines before the one being laid out
    float widest;     // their widest
    uint32_t first;   // the first glyph of the line being laid out
    float width;      // its width so far: where its last character other than a space ends
    bool inked;       // whether it has a character other than a space
    float pen;        // where its next character goes, from its start
    cog_gfx_font_char before; // its last character, which kerns the next; all 0 at its start
    const char *word;         // where the word its last character ends started, NULL after a space
    float word_end;           // where that word ends so far, laid out from the start of a line
    float widest_word;        // the widest word so far, laid out so
} layout;

// What laying a text out measures, in the units of its style's size.
typedef struct measures {
    bool ready;        // laid out, its font READY
    cog_vec2 size;     // the block
    float word_width;  // its widest word, whole where none breaks between characters
    float baseline;    // its first baseline, down from its top
} measures;

// v on whole design pixels of a pixel font, as it is otherwise.
static float snap(float v, float pixels) {
    return pixels ? roundf(v * pixels) / pixels : v;
}

// Ends the line being laid out: its glyphs moved by the part of their alignment that its own width sets, the block's
// width setting the rest once every line is laid out; and starts the next.
static void end_line(layout *l) {
    float shift = -snap(l->align * l->width, l->pixels);
    for (uint32_t i = l->first; i < l->written; i++) l->glyphs[i].rect.x += shift;
    l->lines++;
    l->widest = fmaxf(l->widest, l->width);
    l->first = l->written;
    l->width = 0;
    l->inked = false;
    l->pen = 0;
    l->before = (cog_gfx_font_char){};
    l->word = nullptr;
}

// font's text laid out for style: at most max of its glyphs written into glyphs, their count returned, and what it
// measures in *measured. Nothing and all 0 for font 0, silently, and for a font not READY; a stale font, a NULL text
// or style fails call.
static uint32_t lay_out(cog_gfx_font font, const char *text, const cog_gfx_text_style *style,
                        cog_gfx_text_glyph *glyphs, uint32_t max, measures *measured, const char *call) {
    *measured = (measures){};
    if (!font.id) return 0;
    if (!text || !style) {
        cog_fail_at_call(call, "%s is NULL", !text ? "text" : "style");
        return 0;
    }
    cog_resource_state state;
    if (!cog_resource_object(font.id, &cog_gfx_font_resource, call, &state, nullptr) || state != COG_RESOURCE_READY)
        return 0;
    cog_gfx_font_face how = cog_gfx_font_get_face(font);
    cog_gfx_font_metrics metrics = cog_gfx_font_get_metrics(font);
    layout l = {.glyphs = glyphs,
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
    // it, which kerns it, unless it starts its line. A word that would end past max_width, and does not start its
    // line, goes on to the next, laid out again from its start with the line as it was there: what the word wrote is
    // written over, and the width it gave the line taken back. A word's own width is laid out beside it as it would be
    // at a line's start, its first character kerned by none, so that a max_width of the widest word fits it. A word
    // that starts its line and still does not fit breaks before the character that would end past max_width, which
    // starts the next line, as a word of its own; only a character alone on its line, wider than max_width, reaches
    // past it.
    layout at_word = l; // the line where its word started
    for (const char *at = text; *at;) {
        const char *start = at;
        uint32_t codepoint = cog_gfx_next_codepoint(&at);
        if (codepoint == '\n') {
            end_line(&l);
            continue;
        }
        if (codepoint < 0x20) continue;
        bool space = codepoint == ' ';
        if (space) {
            l.word = nullptr;
        } else if (!l.word) {
            l.word = start;
            l.word_end = 0;
            at_word = l;
        }
        cog_vec2 at_pen = {l.pen, -(baseline + (float)l.lines * line_height)};
        cog_gfx_font_char c = cog_gfx_font_place_char(font, codepoint, at_pen, call);
        if (!c.font.id) break; // the font went while laid out
        float kern = cog_gfx_font_kern(font, l.before, c, call);
        float end = c.pen.x + kern + c.advance + spacing;
        if (!space && wraps && end * style->size > style->max_width && (at_word.inked || l.inked)) {
            if (at_word.inked) {
                l = at_word;
                at = l.word;
            } else {
                at = start;
            }
            end_line(&l);
            continue;
        }
        if (!space) {
            l.width = end;
            l.inked = true;
            l.word_end = snap(l.word_end, l.pixels) + (start == l.word ? 0 : kern) + c.advance + spacing;
            l.widest_word = fmaxf(l.widest_word, l.word_end);
        }
        c.rect.x += kern;
        if (l.written < max) glyphs[l.written++] = (cog_gfx_text_glyph){c.sprite, c.rect, (uint32_t)(start - text)};
        l.pen = end;
        l.before = c;
    }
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
    *measured = (measures){.ready = true,
                           .size = {wraps ? style->max_width : block.x * style->size, block.y * style->size},
                           .word_width = l.widest_word * style->size,
                           .baseline = snap(baseline, l.pixels) * style->size};
    return l.written;
}

uint32_t cog_gfx_font_layout_text(cog_gfx_font font, const char *text, const cog_gfx_text_style *style,
                                  cog_gfx_text_glyph *glyphs, uint32_t max_glyphs) {
    if (max_glyphs && !glyphs) {
        cog_fail_at_call(__func__, "glyphs is NULL");
        return 0;
    }
    measures measured;
    return lay_out(font, text, style, glyphs, max_glyphs, &measured, __func__);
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
    uint64_t revision;        // moved by each change of either
    bool measured;            // whether measurement holds theirs, taken once its font is READY
    cog_gfx_text_info measurement;
    bool changed;             // asked for since the main thread last took them
    bool busy;                // what the main thread took is not whole yet
    bool queued;              // its work is queued on the main thread
    cog_gfx_text_layout *whole; // the layout drawn, NULL before the first
    // The main thread's.
    char *taken; // the string taken, with its style, to lay out once the font is ready; NULL once laid out
    cog_gfx_text_style taken_style;
    cog_gfx_text_layout *waiting; // laid out, waiting for its glyphs; NULL for none
    uint32_t checked;             // its glyphs no longer pending, from its first
} text;

static cog_mutex lock;

void cog_gfx_text_layout_drop(const cog_gfx_text_layout *layout) {
    if (layout && !__atomic_sub_fetch(&((cog_gfx_text_layout *)layout)->refs, 1, __ATOMIC_ACQ_REL))
        cog_free((void *)layout);
}

bool cog_gfx_text_layout_pending(const cog_gfx_text_layout *layout, uint32_t *from) {
    // A glyph that failed is drawn as none.
    for (cog_resource_state state; *from < layout->count; ++*from) {
        cog_gfx_sprite sprite = layout->glyphs[*from].sprite;
        if (sprite.id && cog_resource_object(sprite.id, &cog_gfx_sprite_resource, nullptr, &state, nullptr) &&
            state == COG_RESOURCE_PENDING)
            return true;
    }
    return false;
}

static void unref(text *t) {
    if (__atomic_sub_fetch(&t->refs, 1, __ATOMIC_ACQ_REL)) return;
    cog_free(t->string);
    cog_free(t->taken);
    cog_gfx_text_layout_drop(t->whole);
    cog_gfx_text_layout_drop(t->waiting);
    cog_free(t);
}

static void destroy_text(void *object) {
    text *t = object;
    __atomic_store_n(&t->destroyed, true, __ATOMIC_RELEASE);
    unref(t);
}

const cog_resource_type cog_gfx_text_resource = {.name = "text", .destroy = destroy_text};

// A copy of string, from cog_alloc.
static char *copy(const char *string) {
    size_t size = strlen(string) + 1;
    return memcpy(cog_alloc(size), string, size);
}

// t's taken string laid out by its font, ready, as cog_gfx_font_layout_text lays it out: every glyph it asks for
// starts rasterizing.
static cog_gfx_text_layout *lay_out_taken(const text *t) {
    uint32_t max = (uint32_t)strlen(t->taken);
    cog_gfx_text_layout *layout = cog_alloc_zero(sizeof *layout + max * sizeof *layout->glyphs);
    layout->refs = 1;
    layout->font = t->font;
    layout->count = cog_gfx_font_layout_text(t->font, t->taken, &t->taken_style, layout->glyphs, max);
    return layout;
}

static uint64_t layouts_made;

uint64_t cog_gfx_text_layouts_made(void) {
    return __atomic_load_n(&layouts_made, __ATOMIC_ACQUIRE);
}

// Moves t on, on the main thread: lays out what it took once its font is ready, failing t if its font failed or went,
// and makes the layout whole once none of its glyphs is pending. Whether t is still busy.
static bool advance(text *t) {
    if (t->taken) {
        cog_resource_state state;
        cog_resource_object(t->font.id, &cog_gfx_font_resource, nullptr, &state, nullptr);
        if (state == COG_RESOURCE_FAILED) {
            cog_free(t->taken);
            t->taken = nullptr;
            cog_resource_failed(t->handle, t, "its font 0x%016" PRIx64 " failed or is gone", t->font.id);
            return false;
        }
        if (state == COG_RESOURCE_PENDING) return true;
        t->waiting = lay_out_taken(t);
        t->checked = 0;
        cog_free(t->taken);
        t->taken = nullptr;
    }
    cog_gfx_text_layout *layout = t->waiting;
    if (cog_gfx_text_layout_pending(layout, &t->checked)) return true;
    t->waiting = nullptr;
    cog_mutex_lock(&lock);
    cog_gfx_text_layout *before = t->whole;
    t->whole = layout;
    layout->generation = before ? before->generation + 1 : 1;
    cog_mutex_unlock(&lock);
    __atomic_add_fetch(&layouts_made, 1, __ATOMIC_RELEASE);
    cog_gfx_text_layout_drop(before);
    if (!before) cog_resource_ready(t->handle, t);
    return false;
}

// t's work on the main thread: takes what was last asked for, and moves it on, queued again for the next frame while
// it is busy; then lets go of its hold.
static void work(void *data) {
    text *t = *(text **)data;
    bool destroyed = __atomic_load_n(&t->destroyed, __ATOMIC_ACQUIRE);
    cog_mutex_lock(&lock);
    if (!destroyed && t->changed) {
        t->changed = false;
        t->busy = true;
        cog_free(t->taken);
        t->taken = copy(t->string);
        t->taken_style = t->style;
        cog_gfx_text_layout_drop(t->waiting);
        t->waiting = nullptr;
    }
    cog_mutex_unlock(&lock);
    bool busy = !destroyed && advance(t);
    cog_mutex_lock(&lock);
    t->busy = busy;
    bool again = t->queued = !destroyed && (busy || t->changed);
    cog_mutex_unlock(&lock);
    if (again)
        cog_loop_queue(work, &t, sizeof t);
    else
        unref(t);
}

// Runs t's work, which holds t, on the main thread: at once inside the render callback, else at step 2 of the next
// frame.
static void start_work(text *t) {
    if (cog_gfx_rendering())
        work(&t);
    else
        cog_loop_queue(work, &t, sizeof t);
}

cog_gfx_text cog_gfx_text_create(cog_resource res, cog_gfx_font font, const char *string,
                                 const cog_gfx_text_style *style) {
    static const char call[] = "cog_gfx_text_create";
    if (!res.id || !font.id) return (cog_gfx_text){};
    if (!string || !style) {
        cog_fail_at_call(call, "%s is NULL", !string ? "string" : "style");
        return (cog_gfx_text){};
    }
    // A stale font, or a handle holding another type, is refused, logged as it is read; one that failed, or an id's
    // not loaded, fails the text once its work reads it.
    cog_resource_state state;
    char why[cog_resource_why_size];
    if (!cog_resource_object_why(font.id, &cog_gfx_font_resource, call, &state, why) && state == COG_RESOURCE_FAILED &&
        !*why)
        return (cog_gfx_text){};
    text *t = cog_alloc_zero(sizeof *t);
    // Its handle's hold and its work's, which outlives a put refused or dropped.
    t->refs = 2;
    t->font = font;
    t->string = copy(string);
    t->style = *style;
    t->revision = 1;
    t->changed = t->queued = true;
    uint64_t handle = t->handle = cog_resource_put(res, &cog_gfx_text_resource, t, COG_RESOURCE_PENDING, call);
    if (handle)
        start_work(t);
    else
        unref(t);
    return (cog_gfx_text){handle};
}

void cog_gfx_text_update(cog_gfx_text text, const char *string, const cog_gfx_text_style *style) {
    struct text *t = cog_resource_object(text.id, &cog_gfx_text_resource, __func__, nullptr, nullptr);
    if (!t) return;
    cog_mutex_lock(&lock);
    // A NULL string or style keeps the text's own, and the same as last asked for changes nothing. The string is
    // copied before the one it replaces goes, which it may point into.
    bool new_string = string && strcmp(t->string, string), new_style = style && memcmp(&t->style, style, sizeof *style);
    if (new_string) {
        char *kept = t->string;
        t->string = copy(string);
        cog_free(kept);
    }
    if (new_style) t->style = *style;
    bool changed = new_string || new_style;
    if (changed) {
        t->changed = true;
        t->revision++;
        t->measured = false;
    }
    bool start = changed && !t->queued;
    if (start) {
        t->queued = true;
        __atomic_add_fetch(&t->refs, 1, __ATOMIC_ACQ_REL);
    }
    cog_mutex_unlock(&lock);
    if (start) start_work(t);
}

void cog_gfx_text_destroy(cog_gfx_text text) {
    cog_resource_destroy(text.id, &cog_gfx_text_resource, __func__);
}

cog_gfx_text_info cog_gfx_text_get_info(cog_gfx_text text) {
    struct text *t = cog_resource_object(text.id, &cog_gfx_text_resource, __func__, nullptr, nullptr);
    if (!t) return (cog_gfx_text_info){};
    cog_resource_state font_state;
    cog_resource_object(t->font.id, &cog_gfx_font_resource, nullptr, &font_state, nullptr);
    cog_mutex_lock(&lock);
    // Measured once its font is READY, and kept until the string or style changes: the widest word and the first
    // baseline are the same wrapped or not.
    if (!t->measured && font_state == COG_RESOURCE_READY) {
        cog_gfx_text_style unwrapped = t->style;
        unwrapped.max_width = 0;
        measures whole, wrapped;
        lay_out(t->font, t->string, &unwrapped, nullptr, 0, &whole, __func__);
        wrapped = whole;
        if (t->style.max_width > 0) lay_out(t->font, t->string, &t->style, nullptr, 0, &wrapped, __func__);
        t->measured = whole.ready && wrapped.ready;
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
    cog_mutex_unlock(&lock);
    return info;
}

cog_resource_state cog_gfx_text_get_state(cog_gfx_text text) {
    cog_resource_state state;
    cog_resource_object(text.id, &cog_gfx_text_resource, __func__, &state, nullptr);
    return state;
}

const cog_gfx_text_layout *cog_gfx_text_hold_layout(cog_gfx_text text, const char *call, bool *settled) {
    cog_resource_state state;
    struct text *t = cog_resource_object(text.id, &cog_gfx_text_resource, call, &state, nullptr);
    *settled = !t || state == COG_RESOURCE_FAILED;
    if (*settled) return nullptr;
    cog_mutex_lock(&lock);
    cog_gfx_text_layout *layout = t->whole;
    if (layout) __atomic_add_fetch(&layout->refs, 1, __ATOMIC_ACQ_REL);
    *settled = !t->changed && !t->busy;
    cog_mutex_unlock(&lock);
    return layout;
}
