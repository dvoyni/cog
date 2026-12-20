// stb_truetype, compiled into cog with internal linkage, so that a game with
// its own copy links without a clash (architecture.md, Libraries). Internal
// linkage reaches no other file, so the font code that calls it belongs in
// this one: faces, a font file's metrics, advances, kerning, character map and
// glyph rasters (gfx.h, Fonts). It allocates through cog's allocator
// (architecture.md, Errors).

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"
#include "core/api.h"

#include <stdio.h>
#include <string.h>

#define STBTT_malloc(size, user) ((void)(user), core_api->alloc(size))
#define STBTT_free(ptr, user) ((void)(user), core_api->free(ptr))
// A malformed composite glyph reaches stb_truetype's checks, so a failed one logs rather than stops the game.
#define STBTT_assert(x)                                                                                                \
    ((x) ? (void)0 : core_api->log(COG_LOG_ERROR, "stb_truetype: a malformed font fails its check \"%s\"", #x))
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

// Only reads follow stbtt_InitFont, so one face serves any number of threads.
struct cog_gfx_face {
    stbtt_fontinfo info;
    float units_per_em;
};

static uint32_t be16(const uint8_t *p) {
    return (uint32_t)p[0] << 8 | p[1];
}

static uint32_t be32(const uint8_t *p) {
    return be16(p) << 16 | be16(p + 2);
}

// The phrase why a font file of size bytes, whose font starts at offset, is no font stb_truetype can read, or NULL:
// its table directory, and each table it lists, must lie inside it.
static const char *directory_problem(const uint8_t *data, size_t size, int offset, char *why, size_t why_size) {
    if (offset < 0 || (size_t)offset + 12 > size || !stbtt__isfont((stbtt_uint8 *)data + offset))
        return "not a TrueType or OpenType font";
    const uint8_t *directory = data + offset;
    uint32_t tables = be16(directory + 4);
    if ((size_t)offset + 12 + (size_t)tables * 16 > size) return "its table directory runs past its end";
    for (uint32_t i = 0; i < tables; i++) {
        const uint8_t *record = directory + 12 + i * 16;
        if ((uint64_t)be32(record + 8) + be32(record + 12) <= size) continue;
        snprintf(why, why_size, "its table \"%.4s\" runs past its end", (const char *)record);
        return why;
    }
    return nullptr;
}

cog_gfx_face *cog_gfx_face_open(cog_bytes file, char *why, size_t why_size) {
    const uint8_t *data = file.ptr;
    // A collection's header is 4 bytes longer than a font's, and its first font's offset follows it.
    bool collection = file.size >= 4 && memcmp(data, "ttcf", 4) == 0;
    int offset = file.size < (collection ? 16u : 12u) ? -1 : stbtt_GetFontOffsetForIndex(data, 0);
    const char *problem = directory_problem(data, file.size, offset, why, why_size);
    cog_gfx_face *face = problem ? nullptr : core_api->alloc(sizeof *face);
    if (!problem && !stbtt_InitFont(&face->info, data, offset))
        problem = "stb_truetype cannot read it: a table it needs is missing, or its outlines are CFF2";
    if (!problem) {
        face->units_per_em = (float)be16(data + face->info.head + 18);
        if (!face->units_per_em) problem = "its head table gives an em of 0 units";
    }
    if (!problem) return face;
    if (problem != why) snprintf(why, why_size, "%s", problem);
    core_api->free(face);
    return nullptr;
}

void cog_gfx_face_close(cog_gfx_face *face) {
    core_api->free(face);
}

cog_gfx_font_metrics cog_gfx_face_metrics(const cog_gfx_face *face) {
    int ascent, descent, gap;
    stbtt_GetFontVMetrics(&face->info, &ascent, &descent, &gap);
    float em = face->units_per_em;
    return (cog_gfx_font_metrics){(float)ascent / em, (float)-descent / em, (float)(ascent - descent + gap) / em};
}

uint32_t cog_gfx_face_glyph_count(const cog_gfx_face *face) {
    return (uint32_t)face->info.numGlyphs;
}

uint32_t cog_gfx_face_glyph_index(const cog_gfx_face *face, uint32_t codepoint) {
    return codepoint > 0x10FFFF ? 0 : (uint32_t)stbtt_FindGlyphIndex(&face->info, (int)codepoint);
}

float cog_gfx_face_advance(const cog_gfx_face *face, uint32_t glyph) {
    if (glyph >= cog_gfx_face_glyph_count(face)) return 0;
    int advance, bearing;
    stbtt_GetGlyphHMetrics(&face->info, (int)glyph, &advance, &bearing);
    return (float)advance / face->units_per_em;
}

float cog_gfx_face_kern(const cog_gfx_face *face, uint32_t left, uint32_t right) {
    uint32_t count = cog_gfx_face_glyph_count(face);
    if (left >= count || right >= count) return 0;
    return (float)stbtt_GetGlyphKernAdvance(&face->info, (int)left, (int)right) / face->units_per_em;
}

// glyph's box at scale, pixels per font unit, grown by padding on every side: its top left in *x and *y, from the pen
// on the baseline, +Y down, and its size. False for a glyph that draws nothing and a glyph index the face lacks.
static bool box(const cog_gfx_face *face, uint32_t glyph, float scale, int32_t padding, int32_t *x, int32_t *y,
                cog_size *size) {
    if (glyph >= cog_gfx_face_glyph_count(face) || stbtt_IsGlyphEmpty(&face->info, (int)glyph)) return false;
    int x0, y0, x1, y1;
    stbtt_GetGlyphBitmapBox(&face->info, (int)glyph, scale, scale, &x0, &y0, &x1, &y1);
    if (x1 <= x0 || y1 <= y0) return false;
    *x = x0 - padding;
    *y = y0 - padding;
    *size = (cog_size){x1 - x0 + 2 * padding, y1 - y0 + 2 * padding};
    return true;
}

cog_gfx_glyph_raster cog_gfx_face_box(const cog_gfx_face *face, uint32_t glyph, float raster_size, int32_t padding) {
    cog_gfx_glyph_raster raster = {};
    box(face, glyph, stbtt_ScaleForMappingEmToPixels(&face->info, raster_size), padding, &raster.x, &raster.y,
        &raster.size);
    return raster;
}

// glyph's coverage at scale into the box of raster, at its own box's place in it, rows stride bytes apart.
static void cover(const cog_gfx_face *face, uint32_t glyph, float scale, uint8_t *pixels, int32_t box_x, int32_t box_y,
                  int32_t stride) {
    int32_t x, y;
    cog_size size;
    if (!box(face, glyph, scale, 0, &x, &y, &size)) return;
    stbtt_MakeGlyphBitmap(&face->info, pixels + (y - box_y) * stride + (x - box_x), size.w, size.h, stride, scale,
                          scale, (int)glyph);
}

cog_gfx_glyph_raster cog_gfx_face_coverage(const cog_gfx_face *face, uint32_t glyph, float raster_size,
                                           int32_t padding) {
    float scale = stbtt_ScaleForMappingEmToPixels(&face->info, raster_size);
    cog_gfx_glyph_raster raster = {};
    if (!box(face, glyph, scale, padding, &raster.x, &raster.y, &raster.size)) return raster;
    raster.pixels = core_api->alloc_zero((size_t)raster.size.w * (size_t)raster.size.h);
    cover(face, glyph, scale, raster.pixels, raster.x, raster.y, raster.size.w);
    return raster;
}

cog_gfx_glyph_raster cog_gfx_face_sdf(const cog_gfx_face *face, uint32_t glyph, float raster_size, float spread) {
    float scale = stbtt_ScaleForMappingEmToPixels(&face->info, raster_size);
    cog_gfx_glyph_raster raster = {};
    if (!box(face, glyph, scale, cog_gfx_sdf_padding(spread), &raster.x, &raster.y, &raster.size)) return raster;
    // At twice the scale the box doubles, and the glyph's own box lies inside it: stb_truetype floors and ceils its
    // corners, and the floor of half the floor of 2a is the floor of a.
    size_t width = 2 * (size_t)raster.size.w, height = 2 * (size_t)raster.size.h;
    uint8_t *coverage = core_api->alloc_zero(width * height);
    cover(face, glyph, 2 * scale, coverage, 2 * raster.x, 2 * raster.y, (int32_t)width);
    raster.pixels = core_api->alloc((size_t)raster.size.w * (size_t)raster.size.h);
    cog_gfx_sdf_from_coverage(coverage, raster.size, spread, raster.pixels);
    core_api->free(coverage);
    return raster;
}
