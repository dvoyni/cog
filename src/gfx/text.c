// Text layout (api.md, Fonts; architecture.md, Graphics, Fonts): one line of UTF-8 text, its characters placed left
// to right by advance through cog_gfx_font_place_char, on one baseline, the block of its advances and the font's line
// height centred on the origin, +Y up, all times the style's size. Only metrics are read, so it is exact at once, on
// any thread; placing a character asks for its glyph, which starts its rasterizing the first time. Kerning, wrapping at max_width and at line breaks, alignment, line height, letter spacing and pivot are
// still to come (#1539); control characters, line breaks among them, place nothing yet.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"

// One line of font's text laid out for style: at most max of its glyphs written into glyphs, their count returned,
// and the block's size in *size. Nothing and {0, 0} for font 0, silently, and for a font not READY; a stale font, a
// NULL text or style fails call.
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
    // Each glyph written in ems from the line's start on its baseline, then moved and scaled into the block.
    uint32_t written = 0;
    float pen = 0;
    for (const char *at = text; *at;) {
        uint32_t offset = (uint32_t)(at - text), codepoint = cog_gfx_next_codepoint(&at);
        if (codepoint < 0x20) continue;
        cog_gfx_font_char c = cog_gfx_font_place_char(font, codepoint, (cog_vec2){pen, 0}, call);
        if (!c.font.id) break; // the font went while laid out
        if (written < max) glyphs[written++] = (cog_gfx_text_glyph){c.sprite, c.rect, offset};
        pen = c.pen.x + c.advance;
    }
    // The block: its advances wide and a line high, its top the ascent above the baseline, centred on the origin.
    cog_gfx_font_metrics metrics = cog_gfx_font_get_metrics(font);
    cog_vec2 block = {pen, metrics.line_height};
    cog_vec2 origin = {-block.x / 2, block.y / 2 - metrics.ascent};
    for (uint32_t i = 0; i < written; i++) {
        cog_rect *r = &glyphs[i].rect;
        *r = (cog_rect){(origin.x + r->x) * style->size, (origin.y + r->y) * style->size, r->w * style->size,
                        r->h * style->size};
    }
    *size = (cog_vec2){block.x * style->size, block.y * style->size};
    return written;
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
