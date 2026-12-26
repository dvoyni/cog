// Fonts: a TTF or OTF file read into a face by stb_truetype at its create, its metrics, its rendering, and an R8
// atlas of its own without mips, part of it, filtered NEAREST for a pixel font, into which each glyph is rasterized as
// a sprite by a background job item the first time it is asked for; fallbacks, chained, whose glyphs are rasterized
// into the atlas of the font in use; preloading; and "cog:fonts/default", embedded from the file default_font.c gives
// (api.md, Fonts; architecture.md, Graphics, Fonts; base.h, Fonts). Layout, text.c's, is built on
// cog_gfx_font_place_char.
//
// A font is READY once its file is read, so its metrics need no device; its glyphs' sprites turn ready as they are
// uploaded. One that cannot be read is put and failed at once: its reason is logged, and no last error is set. One lock
// guards every font's glyphs and whether it was destroyed, and the fallbacks, and is held over a glyph's insert, so a
// destroyed font's atlas is never inserted into. Its own glyphs are kept by glyph index, a fallback's by its font's
// handle and glyph index. Fallbacks are kept by handle, so an id still loading can be one, and a font's chain is read
// as each glyph is looked up; an unmanaged font destroyed leaves every chain, its fallback taking its place. A font
// lives while its handle holds it and while a glyph rasterized from it lives, a fallback's in another font's atlas
// included; it holds its file, unless embedded, its face, and its atlas, which its destroy destroys with the glyphs'
// sprites. After a device loss its atlas makes each glyph's sprite again in its place, in the background, through the
// same glyph job, so the font rasterizes every glyph it had again by itself. A font named for runs of others' texts
// gives its glyphs as a fallback does, and has the texts naming it follow it as it is made, fails or is destroyed.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

constexpr float default_sdf_raster_size = 48, default_raster_size = 16, default_max_outline = 1.0f / 8;

static const char default_id[] = "cog:fonts/default";
constexpr float default_font_raster_size = 32;

// The default font's file, empty where the game has not registered it: set before cog_run starts any other thread. And
// whether it was asked for before, and failed.
static cog_bytes default_file;
static bool default_failed;

uint32_t cog_gfx_glyphs_rasterized;

// What a glyph that draws nothing keeps in place of its sprite's handle: no handle's, since a handle's tag is never 0.
constexpr uint64_t draws_nothing = 1;

// A fallback's glyph kept: the handle of the font it comes from, 0 for an empty slot, its glyph index there, and its
// sprite's handle, or draws_nothing.
typedef struct borrowed {
    uint64_t font;
    uint32_t glyph;
    uint64_t sprite;
} borrowed;

typedef struct font font;

struct font {
    cog_gfx_font_face how;        // published, first: its face, NULL if the file could not be read, and how it rasterizes
    uint64_t handle;              // the one it is put into, or was refused by
    void *file;                   // a copy, NULL for the embedded font's, which is never freed
    cog_gfx_font_metrics metrics;
    cog_gfx_atlas atlas;          // part of the font
    uint32_t glyph_count;
    // Under the lock.
    uint64_t *glyphs;             // each own glyph's sprite handle, 0 until it is asked for, draws_nothing for none
    borrowed *borrowed;           // an open-addressed table of fallbacks' glyphs, its capacity a power of 2
    uint32_t borrowed_count, borrowed_capacity;
    bool destroyed;
    uint32_t refs;                // its handle's, each glyph job's and each lookup's, atomically
};

// A font's handle and its fallback's, each set once and never 0.
typedef struct fallback {
    uint64_t font, to;
} fallback;

static cog_mutex lock;
static struct {
    fallback *list;
    uint32_t count, capacity;
} fallbacks; // under the lock

// The fallback of the font in handle, 0 for none, under the lock.
static uint64_t fallback_of(uint64_t handle) {
    for (uint32_t i = 0; i < fallbacks.count; i++)
        if (fallbacks.list[i].font == handle) return fallbacks.list[i].to;
    return 0;
}

// Sets handle's fallback to to, 0 for none, under the lock.
static void set_fallback(uint64_t handle, uint64_t to) {
    for (uint32_t i = 0; i < fallbacks.count; i++) {
        if (fallbacks.list[i].font != handle) continue;
        if (to)
            fallbacks.list[i].to = to;
        else
            fallbacks.list[i] = fallbacks.list[--fallbacks.count];
        return;
    }
    if (!to) return;
    if (fallbacks.count == fallbacks.capacity) {
        fallbacks.capacity = fallbacks.capacity ? 2 * fallbacks.capacity : 8;
        fallbacks.list = core_api->realloc(fallbacks.list, fallbacks.capacity * sizeof *fallbacks.list);
    }
    fallbacks.list[fallbacks.count++] = (fallback){handle, to};
}

// fallback_of, taking the lock.
static uint64_t locked_fallback_get(uint64_t handle) {
    core_api->mutex_lock(&lock);
    uint64_t to = fallback_of(handle);
    core_api->mutex_unlock(&lock);
    return to;
}

static void unref_font(font *f) {
    if (__atomic_sub_fetch(&f->refs, 1, __ATOMIC_ACQ_REL)) return;
    if (f->how.face) cog_gfx_face_close((cog_gfx_face *)f->how.face);
    core_api->free(f->file);
    core_api->free(f->glyphs);
    core_api->free(f->borrowed);
    core_api->free(f);
}

static void destroy_font(void *object) {
    font *f = object;
    // An id's handle stays its own, chains and all, and may hold its font again; another's is gone for good, but where
    // it refused f, holding another font.
    bool gone = !core_api->resource_managed(f->handle) &&
                !core_api->resource_object(f->handle, &cog_gfx_font_resource, nullptr, nullptr, nullptr);
    core_api->mutex_lock(&lock);
    f->destroyed = true;
    if (gone) {
        uint64_t to = fallback_of(f->handle);
        set_fallback(f->handle, 0);
        for (uint32_t i = 0; i < fallbacks.count;) {
            if (fallbacks.list[i].to != f->handle)
                i++;
            else if (to)
                fallbacks.list[i++].to = to;
            else
                fallbacks.list[i] = fallbacks.list[--fallbacks.count];
        }
    }
    core_api->mutex_unlock(&lock);
    core_api->resource_destroy(f->atlas.id, &cog_gfx_atlas_resource, "gfx_api->font_destroy");
    cog_gfx_texts_follow(f->handle);
    unref_font(f);
}

const cog_resource_type cog_gfx_font_resource = {.name = "font", .destroy = destroy_font};

// Whether desc asks for what a font can be created with, failing call with why if not.
static bool valid(const char *call, cog_bytes file, const cog_gfx_font_desc *desc) {
    // Comparisons written to fail for NaN.
    const char *wrong = !file.ptr || !file.size                   ? "file is empty"
                        : desc->rendering > COG_GFX_FONT_PIXEL    ? "rendering is no cog_gfx_font_rendering"
                        : !(desc->raster_size >= 0 && desc->raster_size <= 8192) ? "raster_size is not from 0 to 8192"
                        : !(desc->max_outline >= 0 && desc->max_outline <= 1)    ? "max_outline is not from 0 to 1"
                                                                                 : nullptr;
    if (wrong) core_api->fail_at_call(call, "%s", wrong);
    return !wrong;
}

// Creates a font of file into res, a copy of it unless embedded, failing call where it is refused.
static cog_gfx_font create(cog_resource res, cog_bytes file, const cog_gfx_font_desc *desc, bool embedded,
                           const char *call) {
    cog_gfx_font_desc defaults = desc ? *desc : (cog_gfx_font_desc){};
    if (!res.id || !valid(call, file, &defaults)) return (cog_gfx_font){};
    font *f = core_api->alloc_zero(sizeof *f);
    f->refs = 1;
    f->how.rendering = defaults.rendering;
    f->how.raster_size = defaults.raster_size                       ? defaults.raster_size
                         : defaults.rendering == COG_GFX_FONT_SDF ? default_sdf_raster_size
                                                                    : default_raster_size;
    if (defaults.rendering == COG_GFX_FONT_SDF)
        f->how.spread = f->how.raster_size * (defaults.max_outline ? defaults.max_outline : default_max_outline);
    if (!embedded) f->file = memcpy(core_api->alloc(file.size), file.ptr, file.size);
    char why[256];
    f->how.face = cog_gfx_face_open((cog_bytes){embedded ? file.ptr : f->file, file.size}, why, sizeof why);
    if (f->how.face) {
        f->metrics = cog_gfx_face_metrics(f->how.face);
        f->glyph_count = cog_gfx_face_glyph_count(f->how.face);
        f->glyphs = core_api->alloc_zero((f->glyph_count ? f->glyph_count : 1) * sizeof *f->glyphs);
        cog_gfx_filter filter =
            defaults.rendering == COG_GFX_FONT_PIXEL ? COG_GFX_FILTER_NEAREST : COG_GFX_FILTER_LINEAR;
        f->atlas = cog_gfx_atlas_create_part(core_api->new_resource_id(),
                                             &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_R8, .filter = filter}, call);
    }
    // Its handle is set before it is put, READY at once and so read by any thread. Refused or dropped, the font is
    // destroyed, and its atlas with it, and f is read no more.
    f->handle = res.id;
    cog_resource_state state = f->how.face ? COG_RESOURCE_READY : COG_RESOURCE_PENDING;
    uint64_t handle = core_api->resource_put(res, &cog_gfx_font_resource, f, state, call);
    if (handle && state == COG_RESOURCE_PENDING) core_api->resource_failed(handle, f, "%s", why);
    // The default font is made with its embedding's lock held, which a text may wait for holding the texts': one naming
    // it already looks again by itself, as at an id that failed.
    if (handle && !embedded) cog_gfx_texts_follow(handle);
    return (cog_gfx_font){handle};
}

static void load_default(void *, cog_resource res, const char *, cog_bytes, bool) {
    create(res, default_file, &(cog_gfx_font_desc){.raster_size = default_font_raster_size}, true,
           "gfx_api->font_get");
}

// The default font's loader where the game has not registered it.
static void fail_default(void *, cog_resource res, const char *, cog_bytes, bool) {
    __atomic_store_n(&default_failed, true, __ATOMIC_RELEASE);
    core_api->resource_fail(res, "font: it is not registered: call cog_gfx_default_font_register");
}

void cog_gfx_font_set_default(cog_bytes file) {
    if (__atomic_load_n(&default_failed, __ATOMIC_ACQUIRE)) {
        core_api->fail_at_call("cog_gfx_default_font_register", "\"%s\" was asked for before, and failed", default_id);
        return;
    }
    default_file = file;
}

// Embeds "cog:fonts/default" once, before any font call reads a font, where the game has registered it.
static void embed_default(void) {
    if (!default_file.size) return;
    static uint32_t embedded;
    static cog_mutex embedding;
    if (__atomic_load_n(&embedded, __ATOMIC_ACQUIRE)) return;
    core_api->mutex_lock(&embedding);
    if (!embedded) {
        core_api->resource_embed(default_id, load_default, nullptr);
        __atomic_store_n(&embedded, 1, __ATOMIC_RELEASE);
    }
    core_api->mutex_unlock(&embedding);
}

// The font font holds, its state in *state, failing call for a stale handle.
static font *font_of(cog_gfx_font font, const char *call, cog_resource_state *state) {
    embed_default();
    return core_api->resource_object(font.id, &cog_gfx_font_resource, call, state, nullptr);
}

cog_gfx_font gfx_font_create(cog_resource res, cog_bytes file, const cog_gfx_font_desc *desc) {
    embed_default();
    return create(res, file, desc, false, "gfx_api->font_create");
}

cog_gfx_font gfx_font_get(const char *id) {
    embed_default();
    // One not registered fails as it is asked for, so a game that never does logs nothing of it.
    if (!default_file.size && id && strcmp(id, default_id) == 0)
        core_api->resource_embed(default_id, fail_default, nullptr);
    return (cog_gfx_font){core_api->resource_get(id, &cog_gfx_font_resource, "gfx_api->font_get", nullptr).id};
}

void gfx_font_destroy(cog_gfx_font font) {
    core_api->resource_destroy(font.id, &cog_gfx_font_resource, "gfx_api->font_destroy");
}

cog_resource_state gfx_font_get_state(cog_gfx_font font) {
    cog_resource_state state;
    font_of(font, "gfx_api->font_get_state", &state);
    return state;
}

cog_gfx_atlas gfx_font_get_atlas(cog_gfx_font font) {
    const struct font *f = font_of(font, "gfx_api->font_get_atlas", nullptr);
    return f ? f->atlas : (cog_gfx_atlas){};
}

cog_gfx_font_metrics gfx_font_get_metrics(cog_gfx_font font) {
    const struct font *f = font_of(font, "gfx_api->font_get_metrics", nullptr);
    return f ? f->metrics : (cog_gfx_font_metrics){};
}

cog_gfx_font_face cog_gfx_font_get_face(cog_gfx_font font) {
    const struct font *f = font_of(font, __func__, nullptr);
    return f && f->how.face ? f->how : (cog_gfx_font_face){};
}

// Whether handle holds a font or will, as an id loading: false for 0, and for a stale handle or one holding another
// type, failing call.
static bool fontlike(cog_gfx_font font, const char *call) {
    cog_resource_state state;
    return font.id && (font_of(font, call, &state) || state == COG_RESOURCE_PENDING);
}

void gfx_font_set_fallback(cog_gfx_font font, cog_gfx_font fallback) {
    if (!fontlike(font, "gfx_api->font_set_fallback") || (fallback.id && !fontlike(fallback, "gfx_api->font_set_fallback"))) return;
    core_api->mutex_lock(&lock);
    bool cycle = false;
    for (uint64_t in = fallback.id; in && !cycle; in = fallback_of(in)) cycle = in == font.id;
    if (!cycle) set_fallback(font.id, fallback.id);
    core_api->mutex_unlock(&lock);
    if (cycle) core_api->fail_at_call("gfx_api->font_set_fallback", "the fallback would close a cycle: the font is in its chain");
}

cog_gfx_glyph_raster cog_gfx_font_face_box(cog_gfx_font_face how, uint32_t glyph) {
    int32_t padding = how.rendering == COG_GFX_FONT_SDF ? cog_gfx_sdf_padding(how.spread) : 0;
    return cog_gfx_face_box(how.face, glyph, how.raster_size, padding);
}

cog_gfx_glyph_raster cog_gfx_font_face_raster(cog_gfx_font_face how, uint32_t glyph) {
    if (how.rendering == COG_GFX_FONT_SDF) return cog_gfx_face_sdf(how.face, glyph, how.raster_size, how.spread);
    // stb_truetype rasterizes from the pen at the origin of whole pixels, so a pixel font's design pixels fall on them.
    cog_gfx_glyph_raster raster = cog_gfx_face_coverage(how.face, glyph, how.raster_size, 0);
    if (how.rendering == COG_GFX_FONT_PIXEL) {
        size_t count = (size_t)raster.size.w * (size_t)raster.size.h;
        for (size_t i = 0; i < count; i++) raster.pixels[i] = raster.pixels[i] >= 128 ? 255 : 0;
    }
    return raster;
}

// A glyph whose pixels are made, at its first write and again after each device loss: the font it comes from, held
// while its sprite lives, its glyph index there, and how the font in use rasterizes it.
typedef struct glyph_job {
    font *from;
    uint32_t glyph;
    cog_gfx_font_face how;
} glyph_job;

// Rasterizes a glyph into its sprite's pixels, from a background job item; with none, its sprite has gone.
static void make_glyph(void *payload, void *pixels) {
    glyph_job *job = payload;
    if (!pixels) {
        unref_font(job->from);
        core_api->free(job);
        return;
    }
    cog_gfx_glyph_raster raster = cog_gfx_font_face_raster(job->how, job->glyph);
    memcpy(pixels, raster.pixels, (size_t)raster.size.w * (size_t)raster.size.h);
    core_api->free(raster.pixels);
    __atomic_add_fetch(&cog_gfx_glyphs_rasterized, 1, __ATOMIC_RELAXED);
}

// The slot of f's table of fallbacks' glyphs keeping the glyph of the font in handle from, taken for it if empty,
// under the lock.
static uint64_t *borrowed_slot(font *f, uint64_t from, uint32_t glyph) {
    if (4 * (f->borrowed_count + 1) > 3 * f->borrowed_capacity) {
        // Grown to keep it at most three quarters full, every glyph kept moved to its slot in the new one.
        borrowed *old = f->borrowed;
        uint32_t old_capacity = f->borrowed_capacity;
        f->borrowed_capacity = old_capacity ? 2 * old_capacity : 64;
        f->borrowed = core_api->alloc_zero(f->borrowed_capacity * sizeof *f->borrowed);
        f->borrowed_count = 0;
        for (uint32_t i = 0; i < old_capacity; i++) {
            if (old[i].font) *borrowed_slot(f, old[i].font, old[i].glyph) = old[i].sprite;
        }
        core_api->free(old);
    }
    uint32_t mask = f->borrowed_capacity - 1;
    uint64_t hash = (from ^ (uint64_t)glyph * 0x9E3779B97F4A7C15u) * 0xBF58476D1CE4E5B9u;
    for (uint32_t i = (uint32_t)(hash >> 32) & mask;; i = (i + 1) & mask) {
        borrowed *slot = &f->borrowed[i];
        if (slot->font == from && slot->glyph == glyph) return &slot->sprite;
        if (slot->font) continue;
        f->borrowed_count++;
        *slot = (borrowed){.font = from, .glyph = glyph};
        return &slot->sprite;
    }
}

// The sprite in f's atlas of from's glyph, rasterized as f rasterizes its own, inserted the first time it is asked
// for: 0 for a glyph that draws nothing or finds no room, and once f is destroyed. Its box, in f's rendering, in *box.
static cog_gfx_sprite glyph_sprite(font *f, font *from, uint32_t glyph, const char *call, cog_gfx_glyph_raster *box) {
    cog_gfx_font_face how = f->how;
    how.face = from->how.face;
    *box = cog_gfx_font_face_box(how, glyph);
    core_api->mutex_lock(&lock);
    uint64_t *slot = f->destroyed ? nullptr : from == f ? &f->glyphs[glyph] : borrowed_slot(f, from->handle, glyph);
    uint64_t sprite = slot ? *slot : draws_nothing;
    // Asked for the first time. A glyph that draws nothing, or finds no room, is never asked about again.
    if (!sprite) {
        if (box->size.w) {
            __atomic_add_fetch(&from->refs, 1, __ATOMIC_ACQ_REL);
            glyph_job *job = core_api->alloc(sizeof *job);
            *job = (glyph_job){.from = from, .glyph = glyph, .how = how};
            // The pen, from the sprite's centre, in sprite sizes, +Y up.
            float w = (float)box->size.w, h = (float)box->size.h;
            cog_gfx_sprite_desc desc = {.pivot = {-((float)box->x + w / 2) / w, ((float)box->y + h / 2) / h}};
            sprite = cog_gfx_atlas_insert_part(core_api->new_resource_id(), f->atlas, box->size, &desc, make_glyph, job, call)
                         .id;
        }
        sprite = *slot = sprite ? sprite : draws_nothing;
    }
    core_api->mutex_unlock(&lock);
    return (cog_gfx_sprite){sprite == draws_nothing ? 0 : sprite};
}

cog_gfx_sprite cog_gfx_font_glyph(cog_gfx_font font, uint32_t glyph) {
    struct font *f = font_of(font, __func__, nullptr);
    if (!f || !f->how.face || glyph >= f->glyph_count) return (cog_gfx_sprite){};
    cog_gfx_glyph_raster box;
    return glyph_sprite(f, f, glyph, __func__, &box);
}

// f, read, held while it is not destroyed: NULL for none.
static font *hold(font *f) {
    if (!f) return nullptr;
    core_api->mutex_lock(&lock);
    bool held = !f->destroyed;
    if (held) __atomic_add_fetch(&f->refs, 1, __ATOMIC_ACQ_REL);
    core_api->mutex_unlock(&lock);
    return held ? f : nullptr;
}

// The glyph index face gives codepoint, 0 for one it lacks; for U+00A0, the no-break space, its space's where it lacks
// that alone.
static uint32_t find_glyph(const cog_gfx_face *face, uint32_t codepoint) {
    uint32_t glyph = cog_gfx_face_glyph_index(face, codepoint);
    return !glyph && codepoint == 0xA0 ? cog_gfx_face_glyph_index(face, ' ') : glyph;
}

// The first font of the chain from the font in handle on that has codepoint, held, with its glyph index in *glyph:
// NULL, and 0, where none has. Those that are destroyed, still loading or failed have none; reading one stale fails
// call.
static font *find_in_chain(uint64_t handle, uint32_t codepoint, uint32_t *glyph, const char *call) {
    *glyph = 0;
    while (handle) {
        font *from = hold(core_api->resource_object(handle, &cog_gfx_font_resource, call, nullptr, nullptr));
        if (from) {
            if (from->how.face && (*glyph = find_glyph(from->how.face, codepoint))) return from;
            unref_font(from);
        }
        handle = locked_fallback_get(handle);
    }
    return nullptr;
}

// The font codepoint's glyph comes from in a run of f's text, held, with its glyph index in *glyph: the first that has
// it of run's chain, silently none for 0 and for a font that is gone, then of f's own, and f itself with its missing
// glyph, 0, when none has it.
static font *find_glyph_font(font *f, cog_gfx_font run, uint32_t codepoint, uint32_t *glyph, const char *call) {
    font *from = find_in_chain(run.id, codepoint, glyph, nullptr);
    if (!from && !(*glyph = find_glyph(f->how.face, codepoint)))
        from = find_in_chain(locked_fallback_get(f->handle), codepoint, glyph, call);
    if (from) return from;
    __atomic_add_fetch(&f->refs, 1, __ATOMIC_ACQ_REL);
    return f;
}

cog_gfx_font_char cog_gfx_font_place_char(cog_gfx_font font, cog_gfx_font run, uint32_t codepoint, cog_vec2 pen,
                                          const char *call) {
    struct font *f = font_of(font, call, nullptr);
    if (!f || !f->how.face) return (cog_gfx_font_char){};
    uint32_t glyph;
    struct font *from = find_glyph_font(f, run, codepoint, &glyph, call);
    cog_gfx_glyph_raster box;
    cog_gfx_font_char placed = {.sprite = glyph_sprite(f, from, glyph, call, &box),
                                .font = {from->handle},
                                .glyph = glyph,
                                .pen = pen,
                                .advance = cog_gfx_face_advance(from->how.face, glyph)};
    unref_font(from);
    // A design pixel is an em over the raster size.
    float size = f->how.raster_size;
    if (f->how.rendering == COG_GFX_FONT_PIXEL) {
        placed.pen = (cog_vec2){roundf(pen.x * size) / size, roundf(pen.y * size) / size};
        placed.advance = roundf(placed.advance * size) / size;
    }
    placed.rect = box.size.w ? (cog_rect){placed.pen.x + (float)box.x / size,
                                          placed.pen.y - (float)(box.y + box.size.h) / size, (float)box.size.w / size,
                                          (float)box.size.h / size}
                             : (cog_rect){placed.pen.x, placed.pen.y, placed.advance, 0};
    return placed;
}

float cog_gfx_font_kern(cog_gfx_font font, cog_gfx_font_char left, cog_gfx_font_char right, const char *call) {
    if (!left.font.id || left.font.id != right.font.id) return 0;
    struct font *f = font_of(font, call, nullptr);
    if (!f || !f->how.face) return 0;
    // The font's own pair reads its face as placing does; a fallback's or a run's is held while read, silently none
    // where it went since it was placed.
    struct font *from = left.font.id == font.id ? f
                                                : hold(core_api->resource_object(left.font.id, &cog_gfx_font_resource,
                                                                                 nullptr, nullptr, nullptr));
    if (!from) return 0;
    float kern = from->how.face ? cog_gfx_face_kern(from->how.face, left.glyph, right.glyph) : 0;
    if (from != f) unref_font(from);
    float size = f->how.raster_size;
    return f->how.rendering == COG_GFX_FONT_PIXEL ? roundf(kern * size) / size : kern;
}

void gfx_font_preload(cog_gfx_font font, const char *text) {
    if (!font.id) return;
    if (!text) {
        core_api->fail_at_call("gfx_api->font_preload", "text is NULL");
        return;
    }
    // Each character asked for once starts its glyph's rasterizing; control characters, such as line breaks, have none.
    while (*text) {
        uint32_t codepoint = cog_gfx_next_codepoint(&text);
        if (codepoint >= 0x20 &&
            !cog_gfx_font_place_char(font, (cog_gfx_font){}, codepoint, (cog_vec2){}, "gfx_api->font_preload").font.id)
            return;
    }
}
