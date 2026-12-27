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
// handle and glyph index, each with all that placing it reads, which never changes, so one of its own is found with no
// lock, as are the glyph index of a character and the kerning of a pair, kept too. Fallbacks are kept by handle, so an id still loading can be one, and a font's chain is read
// as each glyph is looked up; an unmanaged font destroyed leaves every chain, its fallback taking its place. A font
// lives while its handle holds it and while a glyph rasterized from it lives, a fallback's in another font's atlas
// included; it holds its file, unless embedded, its face, and its atlas, which its destroy destroys with the glyphs'
// sprites. After a device loss its atlas makes each glyph's sprite again in its place, in the background, through the
// same glyph job, so the font rasterizes every glyph it had again by itself. A font named for runs of others' texts
// gives its glyphs as a fallback does, and has the texts naming it follow it as it is made, fails or is destroyed.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"
#include "core/traits.h"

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

// A glyph kept, by the font it is rasterized for: all that placing it reads, set as it is first asked for and never
// changed but for uploaded.
typedef struct kept_glyph {
    cog_gfx_sprite sprite;     // 0 for one that draws nothing, or found no room
    float advance;             // in ems, on whole design pixels for a pixel font
    cog_rect box;              // from its pen, in ems, +Y up; 0 wide for one that draws nothing
    cog_gfx_glyph_place place; // the sprite's in the atlas, which it keeps for good
    uint64_t uploaded;         // cog_gfx_losses_get's count and one as the sprite last read READY, 0 before, atomically
} kept_glyph;

// A fallback's glyph kept: the handle of the font it comes from, 0 for an empty slot, and its glyph index there.
typedef struct borrowed {
    uint64_t font;
    uint32_t glyph;
    kept_glyph *kept;
} borrowed;

// Code points of the basic plane by pages of 256, and the pairs of glyphs whose kerning a font keeps, a power of 2.
constexpr uint32_t index_pages = 256, index_page_size = 256, kept_kerns = 1024;

typedef struct cog_gfx_font_object font;

struct cog_gfx_font_object {
    cog_gfx_font_face how;        // published, first: its face, NULL if the file could not be read, and how it rasterizes
    uint64_t handle;              // the one it is put into, or was refused by
    void *file;                   // a copy, NULL for the embedded font's, which is never freed
    cog_gfx_font_metrics metrics;
    cog_gfx_atlas atlas;          // part of the font
    uint32_t glyph_count;
    kept_glyph **glyphs;          // its own by glyph index, each NULL until it is asked for: read atomically, set once,
                                  // under the lock
    // What the face answers, kept as it is asked, by any thread with no lock, since it always answers the same.
    uint32_t *indices[index_pages]; // the glyph index of each code point of a page and one, 0 until it is asked for;
                                    // each page NULL until one of it is
    uint64_t *kerns;              // by a pair's hash, the pair last asked for, 16 bits a glyph index, over its
                                  // kerning's bits, 0 for none; NULL where the face kerns nothing
    // Under the lock.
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
    // As many as create made, one at least.
    for (uint32_t i = 0; f->glyphs && (!i || i < f->glyph_count); i++) core_api->free(f->glyphs[i]);
    core_api->free(f->glyphs);
    for (uint32_t i = 0; i < index_pages; i++) core_api->free(f->indices[i]);
    core_api->free(f->kerns);
    for (uint32_t i = 0; i < f->borrowed_capacity; i++) core_api->free(f->borrowed[i].kept);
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

// Why no font can be created with desc's numbers, or NULL where one can.
static const char *get_number_problem(const cog_gfx_font_desc *desc) {
    // Comparisons written to fail for NaN.
    return !(desc->raster_size >= 0 && desc->raster_size <= 8192) ? "raster_size is not from 0 to 8192"
           : !(desc->max_outline >= 0 && desc->max_outline <= 1)  ? "max_outline is not from 0 to 1"
                                                                  : nullptr;
}

// Whether desc asks for what a font can be created with, failing call with why if not.
static bool valid(const char *call, cog_bytes file, const cog_gfx_font_desc *desc) {
    const char *wrong = !file.ptr || !file.size                ? "file is empty"
                        : desc->rendering > COG_GFX_FONT_PIXEL ? "rendering is no cog_gfx_font_rendering"
                                                               : get_number_problem(desc);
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
        if (cog_gfx_face_has_kerning(f->how.face)) f->kerns = core_api->alloc_zero(kept_kerns * sizeof *f->kerns);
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

static void load_default(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    create(res, default_file, &(cog_gfx_font_desc){.raster_size = default_font_raster_size}, true,
           "gfx_api->font_get");
}

// The default font's loader where the game has not registered it.
static void fail_default(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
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

static void read_rendering(cog_json *in, void *desc) {
    static const char *const names[] = {
        [COG_GFX_FONT_SDF] = "sdf", [COG_GFX_FONT_BITMAP] = "bitmap", [COG_GFX_FONT_PIXEL] = "pixel"};
    const cog_json_string name = cog_json_read_string(in);
    for (int i = 0; i <= COG_GFX_FONT_PIXEL; i++) {
        if (!cog_json_is_equal(name, names[i])) continue;
        ((cog_gfx_font_desc *)desc)->rendering = (cog_gfx_font_rendering)i;
        return;
    }
    cog_json_fail(in, "rendering is none of \"sdf\", \"bitmap\" and \"pixel\"");
}

// Reads the number due into number, one of desc's.
static void read_number(cog_json *in, const cog_gfx_font_desc *desc, float *number) {
    *number = cog_json_read_float(in);
    const char *problem = get_number_problem(desc);
    if (problem) cog_json_fail(in, "%s", problem);
}

static void read_raster_size(cog_json *in, void *desc) {
    read_number(in, desc, &((cog_gfx_font_desc *)desc)->raster_size);
}

static void read_max_outline(cog_json *in, void *desc) {
    read_number(in, desc, &((cog_gfx_font_desc *)desc)->max_outline);
}

bool gfx_font_read_traits(cog_resource res, const char *path, cog_bytes traits, cog_gfx_font_desc *desc) {
    static const cog_trait known[] = {
        {"rendering", read_rendering}, {"raster_size", read_raster_size}, {"max_outline", read_max_outline}};
    return cog_traits_read("gfx_api->font_read_traits", res, path, traits, known, sizeof known / sizeof *known, desc);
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
    const struct cog_gfx_font_object *f = font_of(font, "gfx_api->font_get_atlas", nullptr);
    return f ? f->atlas : (cog_gfx_atlas){};
}

cog_gfx_font_metrics gfx_font_get_metrics(cog_gfx_font font) {
    const struct cog_gfx_font_object *f = font_of(font, "gfx_api->font_get_metrics", nullptr);
    return f ? f->metrics : (cog_gfx_font_metrics){};
}

cog_gfx_font_face cog_gfx_font_get_face(cog_gfx_font font) {
    const struct cog_gfx_font_object *f = font_of(font, __func__, nullptr);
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
static kept_glyph **borrowed_slot(font *f, uint64_t from, uint32_t glyph) {
    if (4 * (f->borrowed_count + 1) > 3 * f->borrowed_capacity) {
        // Grown to keep it at most three quarters full, every glyph kept moved to its slot in the new one.
        borrowed *old = f->borrowed;
        uint32_t old_capacity = f->borrowed_capacity;
        f->borrowed_capacity = old_capacity ? 2 * old_capacity : 64;
        f->borrowed = core_api->alloc_zero(f->borrowed_capacity * sizeof *f->borrowed);
        f->borrowed_count = 0;
        for (uint32_t i = 0; i < old_capacity; i++) {
            if (old[i].font) *borrowed_slot(f, old[i].font, old[i].glyph) = old[i].kept;
        }
        core_api->free(old);
    }
    uint32_t mask = f->borrowed_capacity - 1;
    uint64_t hash = (from ^ (uint64_t)glyph * 0x9E3779B97F4A7C15u) * 0xBF58476D1CE4E5B9u;
    for (uint32_t i = (uint32_t)(hash >> 32) & mask;; i = (i + 1) & mask) {
        borrowed *slot = &f->borrowed[i];
        if (slot->font == from && slot->glyph == glyph) return &slot->kept;
        if (slot->font) continue;
        f->borrowed_count++;
        *slot = (borrowed){.font = from, .glyph = glyph};
        return &slot->kept;
    }
}

// from's glyph rasterized as f rasterizes its own, measured, and its sprite inserted into f's atlas: with none for a
// glyph that draws nothing or finds no room, and once f is destroyed. Under the lock.
static kept_glyph *make_kept(font *f, font *from, uint32_t glyph, const char *call) {
    cog_gfx_font_face how = f->how;
    how.face = from->how.face;
    cog_gfx_glyph_raster box = cog_gfx_font_face_box(how, glyph);
    kept_glyph *kept = core_api->alloc_zero(sizeof *kept);
    // A design pixel is an em over the raster size.
    float size = how.raster_size, w = (float)box.size.w, h = (float)box.size.h;
    kept->advance = cog_gfx_face_advance(how.face, glyph);
    if (how.rendering == COG_GFX_FONT_PIXEL) kept->advance = roundf(kept->advance * size) / size;
    if (!box.size.w) return kept;
    kept->box = (cog_rect){(float)box.x / size, -(float)(box.y + box.size.h) / size, w / size, h / size};
    if (f->destroyed) return kept;
    __atomic_add_fetch(&from->refs, 1, __ATOMIC_ACQ_REL);
    glyph_job *job = core_api->alloc(sizeof *job);
    *job = (glyph_job){.from = from, .glyph = glyph, .how = how};
    // The pen, from the sprite's centre, in sprite sizes, +Y up.
    cog_gfx_sprite_desc desc = {.pivot = {-((float)box.x + w / 2) / w, ((float)box.y + h / 2) / h}};
    kept->sprite =
        cog_gfx_atlas_insert_part(core_api->new_resource_id(), f->atlas, box.size, &desc, make_glyph, job, call);
    cog_gfx_sprite_info info = cog_gfx_sprite_read(kept->sprite, nullptr, nullptr);
    kept->place = (cog_gfx_glyph_place){info.uv, info.layer};
    return kept;
}

// from's glyph as f keeps it, made the first time it is asked for: f's own found with no lock.
static kept_glyph *keep_glyph(font *f, font *from, uint32_t glyph, const char *call) {
    kept_glyph *kept = from == f ? __atomic_load_n(&f->glyphs[glyph], __ATOMIC_ACQUIRE) : nullptr;
    if (kept) return kept;
    core_api->mutex_lock(&lock);
    kept_glyph **slot = from == f ? &f->glyphs[glyph] : borrowed_slot(f, from->handle, glyph);
    kept = *slot;
    if (!kept) {
        kept = make_kept(f, from, glyph, call);
        __atomic_store_n(slot, kept, __ATOMIC_RELEASE);
    }
    core_api->mutex_unlock(&lock);
    return kept;
}

// Whether kept's sprite is uploaded, its state looked up only until it reads READY, and again after a device loss. The
// losses are counted once the sprites they took read PENDING, so one read READY after the count stands for it.
static bool is_uploaded(kept_glyph *kept) {
    uint64_t losses = cog_gfx_losses_get() + 1;
    if (__atomic_load_n(&kept->uploaded, __ATOMIC_RELAXED) == losses) return true;
    cog_resource_state state;
    core_api->resource_object(kept->sprite.id, &cog_gfx_sprite_resource, nullptr, &state, nullptr);
    if (state != COG_RESOURCE_READY) return false;
    __atomic_store_n(&kept->uploaded, losses, __ATOMIC_RELAXED);
    return true;
}

cog_gfx_sprite cog_gfx_font_glyph(cog_gfx_font font, uint32_t glyph) {
    struct cog_gfx_font_object *f = font_of(font, __func__, nullptr);
    if (!f || !f->how.face || glyph >= f->glyph_count) return (cog_gfx_sprite){};
    return keep_glyph(f, f, glyph, __func__)->sprite;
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

// The glyph index f's face gives codepoint, 0 for one it lacks, a malformed file's index of no glyph among them.
static uint32_t read_index(const font *f, uint32_t codepoint) {
    uint32_t index = cog_gfx_face_glyph_index(f->how.face, codepoint);
    return index < f->glyph_count ? index : 0;
}

// read_index, kept for the basic plane's.
static uint32_t find_index(font *f, uint32_t codepoint) {
    if (codepoint >= index_pages * index_page_size) return read_index(f, codepoint);
    uint32_t **slot = &f->indices[codepoint / index_page_size], *page = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
    if (!page) {
        uint32_t *made = core_api->alloc_zero(index_page_size * sizeof *made);
        // Another thread's, where it was first.
        if (__atomic_compare_exchange_n(slot, &page, made, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) page = made;
        else core_api->free(made);
    }
    uint32_t *kept = &page[codepoint % index_page_size], index = __atomic_load_n(kept, __ATOMIC_RELAXED);
    if (!index) {
        index = read_index(f, codepoint) + 1;
        __atomic_store_n(kept, index, __ATOMIC_RELAXED);
    }
    return index - 1;
}

// find_index, but for U+00A0, the no-break space, its space's where it lacks that alone.
static uint32_t find_glyph(font *f, uint32_t codepoint) {
    uint32_t glyph = find_index(f, codepoint);
    return !glyph && codepoint == 0xA0 ? find_index(f, ' ') : glyph;
}

// The kerning of f's face between two of its glyphs, in ems, the pairs last asked for kept.
static float find_kern(const font *f, uint32_t left, uint32_t right) {
    if (!f->kerns) return 0;
    uint32_t pair = left << 16 | right;
    // A font has 65 535 glyphs at most; the pair of two missing ones is the empty entry's.
    if (!pair || left > 0xFFFF || right > 0xFFFF) return cog_gfx_face_kern(f->how.face, left, right);
    uint64_t *slot = &f->kerns[pair * 0x9E3779B1u >> 16 & (kept_kerns - 1)];
    uint64_t entry = __atomic_load_n(slot, __ATOMIC_RELAXED);
    if (entry >> 32 == pair) return __builtin_bit_cast(float, (uint32_t)entry);
    float kern = cog_gfx_face_kern(f->how.face, left, right);
    __atomic_store_n(slot, (uint64_t)pair << 32 | __builtin_bit_cast(uint32_t, kern), __ATOMIC_RELAXED);
    return kern;
}

// The first font of the chain from the font in handle on that has codepoint, held, with its glyph index in *glyph:
// NULL, and 0, where none has. Those that are destroyed, still loading or failed have none; reading one stale fails
// call.
static font *find_in_chain(uint64_t handle, uint32_t codepoint, uint32_t *glyph, const char *call) {
    *glyph = 0;
    while (handle) {
        font *from = hold(core_api->resource_object(handle, &cog_gfx_font_resource, call, nullptr, nullptr));
        if (from) {
            if (from->how.face && (*glyph = find_glyph(from, codepoint))) return from;
            unref_font(from);
        }
        handle = locked_fallback_get(handle);
    }
    return nullptr;
}

// The font codepoint's glyph comes from in a run of f's text, held unless it is f, which the caller holds, with its
// glyph index in *glyph: the first that has it of run's chain, silently none for 0 and for a font that is gone, then of
// f's own, and f itself with its missing glyph, 0, when none has it.
static font *find_glyph_font(font *f, cog_gfx_font run, uint32_t codepoint, uint32_t *glyph, const char *call) {
    font *from = run.id ? find_in_chain(run.id, codepoint, glyph, nullptr) : nullptr;
    if (!from && !(*glyph = find_glyph(f, codepoint)))
        from = find_in_chain(locked_fallback_get(f->handle), codepoint, glyph, call);
    if (from == f) unref_font(from);
    return from ? from : f;
}

font *cog_gfx_font_hold(cog_gfx_font font, const char *call) {
    cog_resource_state state;
    struct cog_gfx_font_object *f = hold(font_of(font, call, &state));
    if (f && state == COG_RESOURCE_READY) return f;
    if (f) unref_font(f);
    return nullptr;
}

void cog_gfx_font_drop(font *held) {
    if (held) unref_font(held);
}

cog_gfx_font_char cog_gfx_font_place_char(font *f, cog_gfx_font run, uint32_t codepoint, cog_vec2 pen,
                                          const char *call) {
    // One of f's own, outside a run, is found with no lock.
    uint32_t glyph;
    font *from = find_glyph_font(f, run, codepoint, &glyph, call);
    kept_glyph *kept = keep_glyph(f, from, glyph, call);
    cog_gfx_font_char placed = {
        .sprite = kept->sprite, .font = {from->handle}, .glyph = glyph, .pen = pen, .advance = kept->advance};
    if (from != f) unref_font(from);
    if (f->how.rendering == COG_GFX_FONT_PIXEL) {
        float size = f->how.raster_size;
        placed.pen = (cog_vec2){roundf(pen.x * size) / size, roundf(pen.y * size) / size};
    }
    cog_rect box = kept->box;
    placed.rect = box.w ? (cog_rect){placed.pen.x + box.x, placed.pen.y + box.y, box.w, box.h}
                        : (cog_rect){placed.pen.x, placed.pen.y, placed.advance, 0};
    if (kept->sprite.id && is_uploaded(kept)) placed.place = kept->place;
    return placed;
}

float cog_gfx_font_kern(font *f, cog_gfx_font from, uint32_t left, uint32_t right) {
    if (!from.id) return 0;
    // A fallback's or a run's is held while read, silently none where it went since it was placed.
    font *owner = from.id == f->handle ? f
                                       : hold(core_api->resource_object(from.id, &cog_gfx_font_resource, nullptr,
                                                                        nullptr, nullptr));
    if (!owner) return 0;
    float kern = find_kern(owner, left, right);
    if (owner != f) unref_font(owner);
    float size = f->how.raster_size;
    return f->how.rendering == COG_GFX_FONT_PIXEL ? roundf(kern * size) / size : kern;
}

void gfx_font_preload(cog_gfx_font font, const char *text) {
    if (!font.id) return;
    if (!text) {
        core_api->fail_at_call("gfx_api->font_preload", "text is NULL");
        return;
    }
    struct cog_gfx_font_object *f = cog_gfx_font_hold(font, "gfx_api->font_preload");
    // Each character asked for once starts its glyph's rasterizing; control characters, such as line breaks, have none.
    while (f && *text) {
        uint32_t codepoint = cog_gfx_next_codepoint(&text);
        if (codepoint >= 0x20)
            cog_gfx_font_place_char(f, (cog_gfx_font){}, codepoint, (cog_vec2){}, "gfx_api->font_preload");
    }
    cog_gfx_font_drop(f);
}
