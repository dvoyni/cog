// Text layout (api.md, Fonts; architecture.md, Graphics, Fonts): UTF-8 text placed character by character through
// cog_gfx_font_place_char, left to right with the font's kerning, broken into lines at line breaks and, within
// max_width, at spaces, each line aligned within the block and the block placed around the origin by its pivot, +Y
// up, all in ems times the style's size. Only metrics are read, so it is exact at once, on any thread; placing a
// character asks for its glyph, which starts its rasterizing the first time. A pixel font keeps its pens, baselines,
// kerning, letter spacing and line height, and the lines' and the block's places, on whole design pixels.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"

#include <math.h>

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
} layout;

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

// font's text laid out for style: at most max of its glyphs written into glyphs, their count returned, and the
// block's size in *size. Nothing and {0, 0} for font 0, silently, and for a font not READY; a stale font, a NULL text
// or style fails call.
static uint32_t lay_out(cog_gfx_font font, const char *text, const cog_gfx_text_style *style,
                        cog_gfx_text_glyph *glyphs, uint32_t max, cog_vec2 *size, const char *call) {
    *size = (cog_vec2){};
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
    // written over, and the width it gave the line taken back.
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
            at_word = l;
        }
        cog_vec2 at_pen = {l.pen, -(baseline + (float)l.lines * line_height)};
        cog_gfx_font_char c = cog_gfx_font_place_char(font, codepoint, at_pen, call);
        if (!c.font.id) break; // the font went while laid out
        float kern = cog_gfx_font_kern(font, l.before, c, call);
        float end = c.pen.x + kern + c.advance + spacing;
        if (!space && wraps && end * style->size > style->max_width && at_word.inked) {
            l = at_word;
            at = l.word;
            end_line(&l);
            continue;
        }
        if (!space) {
            l.width = end;
            l.inked = true;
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
    *size = (cog_vec2){wraps ? style->max_width : block.x * style->size, block.y * style->size};
    return l.written;
}

cog_vec2 cog_gfx_font_measure_text(cog_gfx_font font, const char *text, const cog_gfx_text_style *style) {
    cog_vec2 size;
    lay_out(font, text, style, nullptr, 0, &size, __func__);
    return size;
}

uint32_t cog_gfx_font_layout_text(cog_gfx_font font, const char *text, const cog_gfx_text_style *style,
                                  cog_gfx_text_glyph *glyphs, uint32_t max_glyphs) {
    if (max_glyphs && !glyphs) {
        cog_fail_at_call(__func__, "glyphs is NULL");
        return 0;
    }
    cog_vec2 size;
    return lay_out(font, text, style, glyphs, max_glyphs, &size, __func__);
}
