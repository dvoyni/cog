// Fonts: a TTF or OTF file read into a face by stb_truetype at its create, its metrics, and an R8 atlas of its own
// without mips, part of it, into which each glyph, kept by glyph index, is rasterized as an SDF sprite by a background
// job item the first time it is asked for; and "cog:fonts/default", embedded (api.md, Fonts; architecture.md,
// Graphics, Fonts; gfx.h, Fonts). Bitmap and pixel fonts, fallbacks, preloading and layout are still to come.
//
// A font is READY once its file is read, so its metrics need no device; its glyphs' sprites turn ready as they are
// uploaded. One that cannot be read is put and failed at once: its reason is logged, and no last error is set. One lock
// guards every font's glyphs and whether it was destroyed, and is held over a glyph's insert, so a destroyed font's
// atlas is never inserted into. A font lives while its handle holds it and while a glyph's job is pending; it holds
// its file, unless embedded, its face and its atlas, which its destroy destroys with the glyphs' sprites.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"

#include <string.h>

constexpr float default_raster_size = 48, default_max_outline = 1.0f / 8;

static const char default_id[] = "cog:fonts/default";
static const unsigned char default_file[] = {
#embed "../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf"
};
constexpr float default_font_raster_size = 32;

uint32_t cog_gfx_glyphs_rasterized;

// What a glyph that draws nothing keeps in place of its sprite's handle: no handle's, since a handle's tag is never 0.
constexpr uint64_t draws_nothing = 1;

typedef struct font {
    void *file;          // a copy, NULL for the embedded font's, which is never freed
    cog_gfx_face *face;  // NULL if the file could not be read
    cog_gfx_font_metrics metrics;
    float raster_size;   // pixels to the em
    float spread;        // pixels the SDF reaches each side of the edge
    cog_gfx_atlas atlas; // part of the font
    uint32_t glyph_count;
    uint64_t *glyphs; // each glyph's sprite handle, 0 until it is asked for, draws_nothing for none; under the lock
    uint32_t refs;    // its handle's and each pending glyph job's, atomically
    bool destroyed;   // under the lock
} font;

static cog_mutex lock;

static void unref_font(font *f) {
    if (__atomic_sub_fetch(&f->refs, 1, __ATOMIC_ACQ_REL)) return;
    if (f->face) cog_gfx_face_close(f->face);
    cog_free(f->file);
    cog_free(f->glyphs);
    cog_free(f);
}

static void destroy_font(void *object) {
    font *f = object;
    cog_mutex_lock(&lock);
    f->destroyed = true;
    cog_mutex_unlock(&lock);
    cog_resource_destroy(f->atlas.id, &cog_gfx_atlas_resource, "cog_gfx_font_destroy");
    unref_font(f);
}

const cog_resource_type cog_gfx_font_resource = {.name = "font", .destroy = destroy_font};

// Whether desc asks for what a font can be created with, failing call with why if not.
static bool valid(const char *call, cog_bytes file, const cog_gfx_font_desc *desc) {
    // Comparisons written to fail for NaN.
    const char *wrong = !file.ptr || !file.size                   ? "file is empty"
                        : desc->rendering > COG_GFX_FONT_PIXEL    ? "rendering is no cog_gfx_font_rendering"
                        : desc->rendering != COG_GFX_FONT_SDF     ? "rendering BITMAP or PIXEL is not supported yet"
                        : !(desc->raster_size >= 0 && desc->raster_size <= 8192) ? "raster_size is not from 0 to 8192"
                        : !(desc->max_outline >= 0 && desc->max_outline <= 1)    ? "max_outline is not from 0 to 1"
                                                                                 : nullptr;
    if (wrong) cog_fail_at_call(call, "%s", wrong);
    return !wrong;
}

// Creates a font of file into res, a copy of it unless embedded, failing call where it is refused.
static cog_gfx_font create(cog_resource res, cog_bytes file, const cog_gfx_font_desc *desc, bool embedded,
                           const char *call) {
    cog_gfx_font_desc defaults = desc ? *desc : (cog_gfx_font_desc){};
    if (!res.id || !valid(call, file, &defaults)) return (cog_gfx_font){};
    font *f = cog_alloc_zero(sizeof *f);
    f->refs = 1;
    f->raster_size = defaults.raster_size ? defaults.raster_size : default_raster_size;
    f->spread = f->raster_size * (defaults.max_outline ? defaults.max_outline : default_max_outline);
    if (!embedded) f->file = memcpy(cog_alloc(file.size), file.ptr, file.size);
    char why[256];
    f->face = cog_gfx_face_open((cog_bytes){embedded ? file.ptr : f->file, file.size}, why, sizeof why);
    if (f->face) {
        f->metrics = cog_gfx_face_metrics(f->face);
        f->glyph_count = cog_gfx_face_glyph_count(f->face);
        f->glyphs = cog_alloc_zero((f->glyph_count ? f->glyph_count : 1) * sizeof *f->glyphs);
        f->atlas = cog_gfx_atlas_create_part(cog_new_resource_id(),
                                             &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8}, call);
    }
    // Refused or dropped, the font is destroyed, and its atlas with it.
    cog_resource_state state = f->face ? COG_RESOURCE_READY : COG_RESOURCE_PENDING;
    uint64_t handle = cog_resource_put(res, &cog_gfx_font_resource, f, state, call);
    if (handle && !f->face) cog_resource_failed(handle, f, "%s", why);
    return (cog_gfx_font){handle};
}

static void load_default(void *, cog_resource res, const char *, cog_bytes, bool) {
    create(res, (cog_bytes){default_file, sizeof default_file},
           &(cog_gfx_font_desc){.raster_size = default_font_raster_size}, true, "cog_gfx_font_get");
}

// Embeds "cog:fonts/default" once, before any font call reads a font.
static void embed_default(void) {
    static uint32_t embedded;
    static cog_mutex embedding;
    if (__atomic_load_n(&embedded, __ATOMIC_ACQUIRE)) return;
    cog_mutex_lock(&embedding);
    if (!embedded) {
        cog_resource_embed(default_id, load_default, nullptr);
        __atomic_store_n(&embedded, 1, __ATOMIC_RELEASE);
    }
    cog_mutex_unlock(&embedding);
}

// The font font holds, its state in *state, failing call for a stale handle.
static font *font_of(cog_gfx_font font, const char *call, cog_resource_state *state) {
    embed_default();
    return cog_resource_object(font.id, &cog_gfx_font_resource, call, state, nullptr);
}

cog_gfx_font cog_gfx_font_create(cog_resource res, cog_bytes file, const cog_gfx_font_desc *desc) {
    embed_default();
    return create(res, file, desc, false, __func__);
}

cog_gfx_font cog_gfx_font_get(const char *id) {
    embed_default();
    return (cog_gfx_font){cog_resource_get(id, &cog_gfx_font_resource, __func__, nullptr).id};
}

void cog_gfx_font_destroy(cog_gfx_font font) {
    cog_resource_destroy(font.id, &cog_gfx_font_resource, __func__);
}

cog_resource_state cog_gfx_font_get_state(cog_gfx_font font) {
    cog_resource_state state;
    font_of(font, __func__, &state);
    return state;
}

cog_gfx_atlas cog_gfx_font_get_atlas(cog_gfx_font font) {
    const struct font *f = font_of(font, __func__, nullptr);
    return f ? f->atlas : (cog_gfx_atlas){};
}

cog_gfx_font_metrics cog_gfx_font_get_metrics(cog_gfx_font font) {
    const struct font *f = font_of(font, __func__, nullptr);
    return f ? f->metrics : (cog_gfx_font_metrics){};
}

cog_gfx_font_face cog_gfx_font_get_face(cog_gfx_font font) {
    const struct font *f = font_of(font, __func__, nullptr);
    return f ? (cog_gfx_font_face){f->face, f->raster_size, f->spread} : (cog_gfx_font_face){};
}

// A glyph whose pixels are to be made: its font, held until they are, and its glyph index.
typedef struct glyph_job {
    font *font;
    uint32_t glyph;
} glyph_job;

// Rasterizes a glyph's SDF into its sprite's pixels, from a background job item, unless it never will be.
static void make_glyph(void *payload, void *pixels) {
    glyph_job *job = payload;
    font *f = job->font;
    if (pixels) {
        cog_gfx_glyph_raster raster = cog_gfx_face_sdf(f->face, job->glyph, f->raster_size, f->spread);
        memcpy(pixels, raster.pixels, (size_t)raster.size.w * (size_t)raster.size.h);
        cog_free(raster.pixels);
        __atomic_add_fetch(&cog_gfx_glyphs_rasterized, 1, __ATOMIC_RELAXED);
    }
    unref_font(f);
    cog_free(job);
}

cog_gfx_sprite cog_gfx_font_glyph(cog_gfx_font font, uint32_t glyph) {
    struct font *f = font_of(font, __func__, nullptr);
    if (!f || !f->face || glyph >= f->glyph_count) return (cog_gfx_sprite){};
    cog_mutex_lock(&lock);
    uint64_t sprite = f->destroyed ? draws_nothing : f->glyphs[glyph];
    if (!sprite) {
        // Asked for the first time. A glyph that draws nothing, or finds no room, is never asked about again.
        cog_gfx_glyph_raster box = cog_gfx_face_box(f->face, glyph, f->raster_size, cog_gfx_sdf_padding(f->spread));
        if (box.size.w) {
            __atomic_add_fetch(&f->refs, 1, __ATOMIC_ACQ_REL);
            glyph_job *job = cog_alloc(sizeof *job);
            *job = (glyph_job){.font = f, .glyph = glyph};
            // The pen, from the sprite's centre, in sprite sizes, +Y up.
            float w = (float)box.size.w, h = (float)box.size.h;
            cog_gfx_sprite_desc desc = {.pivot = {-((float)box.x + w / 2) / w, ((float)box.y + h / 2) / h}};
            sprite = cog_gfx_atlas_insert_part(cog_new_resource_id(), f->atlas, box.size, &desc, make_glyph, job,
                                               __func__)
                         .id;
        }
        sprite = f->glyphs[glyph] = sprite ? sprite : draws_nothing;
    }
    cog_mutex_unlock(&lock);
    return (cog_gfx_sprite){sprite == draws_nothing ? 0 : sprite};
}
