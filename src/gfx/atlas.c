// Atlases that grow by pages, and sprites inserted into them from raw pixels (api.md, Atlases; architecture.md,
// Graphics, Atlases and Resources; gfx.h). An atlas's pages are the layers of a 2D array texture, put as the atlas's
// part into a handle of its own before the atlas, so every write into it, queued after, finds it made; the atlas reads
// PENDING until a write of nothing queued after the texture has run. A sprite is placed by the packer from any thread,
// on the first page with room for it, and its pixels written to its place on the main thread; one inserted into an
// atlas whose id still loads waits in a background job item until the atlas exists, and one whose pixels are made, such
// as a font's glyph, is placed at once and waits in one for its pixels. A page added raises the texture's layers, and
// the next write into it grows its GPU texture under the same object and handle. An atlas or a sprite that is part of
// another resource is put as its part.
//
// A sprite's write fills its whole cell: the sprite, and its padding from its own edge pixels, or from its opposite
// edges when it wraps, so filtering never reads a neighbour. An atlas of N mips aligns its cells to 2^(N-1) pixels and
// pads each sprite by at least as many, so no level bleeds either, and its writes have their page's mips generated
// once a frame, however many land on it.
//
// One lock guards every atlas's pages, sprites and references, and the placement of every sprite. An atlas lives
// while its handle holds it, its texture's first write is pending, or any sprite placed in it lives; it holds its
// texture. A sprite lives while its handle holds it and while its write or its wait is pending; one whose pixels are
// made calls what makes them once, with none if it goes first. Destroying an atlas destroys its texture and its
// unmanaged sprites, and fails its managed ones, which goes with their id. Images, sprite states, updates and freed
// space are still to come.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

constexpr uint32_t default_page_size = 2048, max_page_size = 8192;

typedef struct sprite sprite;

typedef struct atlas {
    uint64_t handle;
    cog_gfx_format format;
    cog_gfx_filter filter;
    cog_gfx_texture texture; // the pages' handle, for good
    cog_gfx_object *object;  // the texture's, held
    // Under the lock.
    cog_gfx_pages pages;
    sprite **sprites; // placed, their handles not yet letting them go
    uint32_t sprite_count, sprite_capacity;
    uint32_t refs;
    bool destroyed;
} atlas;

struct sprite {
    uint64_t handle;
    uint64_t atlas; // its atlas's handle, as its insert was given it
    cog_size size;
    cog_gfx_sprite_desc desc;
    void *pixels; // a copy while it waits for its atlas
    size_t bytes; // its pixels'
    cog_gfx_sprite_make_fn make; // what makes its pixels, until called
    void *make_payload;
    uint32_t refs; // atomically
    // Under the lock.
    atlas *placed_in; // holding a reference on it
    uint32_t slot;    // its index in placed_in's sprites
    int32_t x, y;     // its top left pixel on the page
    uint32_t layer;
    bool gone; // its handle let it go
};

static cog_mutex lock;

// How an atlas or a sprite is put into its handle: cog_resource_put, or cog_resource_put_part for a part.
typedef uint64_t (*put_fn)(cog_resource res, const cog_resource_type *type, void *object, cog_resource_state state,
                           const char *call);

static void free_atlas(atlas *a) {
    cog_gfx_pages_release(&a->pages);
    cog_free(a->sprites);
    cog_gfx_object_drop(a->object);
    cog_free(a);
}

// Gives up one reference to a, freeing it with the last.
static void unref_atlas(atlas *a) {
    cog_mutex_lock(&lock);
    bool last = !--a->refs;
    cog_mutex_unlock(&lock);
    if (last) free_atlas(a);
}

// Gives up one reference to s, freeing it with the last.
static void unref_sprite(sprite *s) {
    if (__atomic_sub_fetch(&s->refs, 1, __ATOMIC_ACQ_REL)) return;
    if (s->make) s->make(s->make_payload, nullptr);
    if (s->placed_in) unref_atlas(s->placed_in);
    cog_free(s->pixels);
    cog_free(s);
}

// A sprite of an atlas destroyed: the handle it was in, and the object it was, which the handle may no longer hold.
typedef struct doomed {
    uint64_t handle;
    const void *object;
} doomed;

static void destroy_atlas(void *object) {
    atlas *a = object;
    cog_mutex_lock(&lock);
    a->destroyed = true;
    uint32_t count = a->sprite_count;
    doomed *sprites = cog_alloc((count ? count : 1) * sizeof *sprites);
    for (uint32_t i = 0; i < count; i++) sprites[i] = (doomed){a->sprites[i]->handle, a->sprites[i]};
    a->sprite_count = 0;
    cog_mutex_unlock(&lock);
    static const char call[] = "cog_gfx_atlas_destroy";
    cog_resource_destroy(a->texture.id, &cog_gfx_texture_resource, call);
    for (uint32_t i = 0; i < count; i++) {
        if (cog_resource_managed(sprites[i].handle))
            cog_resource_failed(sprites[i].handle, sprites[i].object, "its atlas was destroyed");
        else
            cog_resource_destroy(sprites[i].handle, &cog_gfx_sprite_resource, call);
    }
    cog_free(sprites);
    unref_atlas(a);
}

static void destroy_sprite(void *object) {
    sprite *s = object;
    cog_mutex_lock(&lock);
    s->gone = true;
    atlas *a = s->placed_in;
    if (a && s->slot < a->sprite_count && a->sprites[s->slot] == s) {
        sprite *moved = a->sprites[--a->sprite_count];
        a->sprites[s->slot] = moved;
        moved->slot = s->slot;
    }
    cog_mutex_unlock(&lock);
    unref_sprite(s);
}

const cog_resource_type cog_gfx_atlas_resource = {.name = "atlas", .destroy = destroy_atlas};
const cog_resource_type cog_gfx_sprite_resource = {.name = "sprite", .destroy = destroy_sprite};

// An atlas's pages as its desc asks for them, with its defaults: their size, mips and the padding around each sprite.
typedef struct layout {
    uint32_t page_size, mips, padding;
} layout;

// Whether desc describes an atlas, failing call with why if not; its pages in *pages.
static bool valid(const char *call, const cog_gfx_atlas_desc *desc, layout *pages) {
    const char *wrong = !desc                                    ? "desc is NULL"
                        : desc->format == COG_GFX_FORMAT_NONE    ? "format is NONE"
                        : desc->format > COG_GFX_FORMAT_ASTC_4X4 ? "format is no cog_gfx_format"
                        : !cog_gfx_pixel_bytes(desc->format)     ? "format is compressed or depth, not uncompressed"
                        : desc->filter > COG_GFX_FILTER_NEAREST  ? "filter is no cog_gfx_filter"
                                                                 : nullptr;
    if (wrong) {
        cog_fail_at_call(call, "%s", wrong);
        return false;
    }
    uint32_t page_size = desc->page_size ? desc->page_size : default_page_size, mips = desc->mips ? desc->mips : 1;
    if (page_size > max_page_size) {
        cog_fail_at_call(call, "page_size %" PRIu32 " is above %" PRIu32, page_size, max_page_size);
        return false;
    }
    uint32_t chain = cog_gfx_full_chain(page_size);
    if (mips > chain) {
        cog_fail_at_call(call, "mips is %" PRIu32 ", more than the %" PRIu32 " of a full chain of page_size %" PRIu32,
                         mips, chain, page_size);
        return false;
    }
    char why[128];
    cog_gfx_texture_shape shape = {.type = COG_GFX_TEXTURE_2D_ARRAY, .format = desc->format, .samples = 1};
    if (mips > 1 && !cog_gfx_mips_generated(&shape, why, sizeof why)) {
        cog_fail_at_call(call, "mips is %" PRIu32 ", but %s", mips, why);
        return false;
    }
    // Sprites are padded by a pixel for filtering, and 2^(N-1) for N mips: a larger padding is kept.
    uint32_t needed = 1u << (mips - 1), padding = desc->padding > needed ? desc->padding : needed;
    if (padding >= page_size / 2) {
        if (desc->padding >= needed)
            cog_fail_at_call(call, "padding %" PRIu32 " leaves no room on a page of %" PRIu32, padding, page_size);
        else
            cog_fail_at_call(call, "mips %" PRIu32 " pads each sprite by %" PRIu32 ", leaving no room on a page of %"
                             PRIu32, mips, padding, page_size);
        return false;
    }
    *pages = (layout){page_size, mips, padding};
    return true;
}

// The texture's first write has run: the atlas is ready, or failed with its texture.
static void texture_made(void *payload, bool ok, const char *why) {
    atlas *a = payload;
    if (ok)
        cog_resource_ready(a->handle, a);
    else
        cog_resource_failed(a->handle, a, "%s", why);
    unref_atlas(a);
}

// Creates an atlas into res, put with put, failing call where it is refused.
static cog_gfx_atlas create(cog_resource res, const cog_gfx_atlas_desc *desc, put_fn put, const char *call) {
    layout pages;
    if (!res.id || !valid(call, desc, &pages)) return (cog_gfx_atlas){};
    cog_gfx_object *object = cog_gfx_object_new(COG_GFX_KIND_TEXTURE, nullptr, 0);
    object->texture = (cog_gfx_texture_shape){.type = COG_GFX_TEXTURE_2D_ARRAY,
                                              .format = desc->format,
                                              .size = {(int32_t)pages.page_size, (int32_t)pages.page_size},
                                              .layers = 1,
                                              .mips = pages.mips,
                                              .samples = 1};
    cog_gfx_object_hold(object);
    atlas *a = cog_alloc(sizeof *a);
    // Its handle's reference, and its texture's first write's.
    *a = (atlas){.handle = res.id,
                 .format = desc->format,
                 .filter = desc->filter,
                 .texture = {cog_new_resource_id().id},
                 .object = object,
                 .refs = 2};
    cog_gfx_pages_init(&a->pages,
                       (cog_gfx_cells){(int32_t)pages.page_size, (int32_t)pages.padding, 1 << (pages.mips - 1)},
                       cog_gfx_max_pages);
    // The texture first, so every write into it queues after its upload.
    if (!cog_gfx_put_part((cog_resource){a->texture.id}, &cog_gfx_texture_resource, object, call)) {
        free_atlas(a);
        return (cog_gfx_atlas){};
    }
    // Refused, the atlas is destroyed, and its texture with it.
    uint64_t handle = put(res, &cog_gfx_atlas_resource, a, COG_RESOURCE_PENDING, call);
    if (!handle) {
        unref_atlas(a);
        return (cog_gfx_atlas){};
    }
    cog_gfx_queue_write(&(cog_gfx_write){.texture = object, .done = texture_made, .payload = a});
    return (cog_gfx_atlas){handle};
}

cog_gfx_atlas cog_gfx_atlas_create(cog_resource res, const cog_gfx_atlas_desc *desc) {
    return create(res, desc, cog_resource_put, __func__);
}

cog_gfx_atlas cog_gfx_atlas_create_part(cog_resource res, const cog_gfx_atlas_desc *desc, const char *call) {
    return create(res, desc, cog_resource_put_part, call);
}

cog_gfx_texture cog_gfx_atlas_get_texture(cog_gfx_atlas atlas) {
    const struct atlas *a = cog_resource_object(atlas.id, &cog_gfx_atlas_resource, __func__, nullptr, nullptr);
    return a ? a->texture : (cog_gfx_texture){};
}

cog_gfx_filter cog_gfx_atlas_get_filter(cog_gfx_atlas atlas) {
    const struct atlas *a = cog_resource_object(atlas.id, &cog_gfx_atlas_resource, __func__, nullptr, nullptr);
    return a ? a->filter : COG_GFX_FILTER_LINEAR;
}

cog_gfx_atlas cog_gfx_atlas_get(const char *id) {
    return (cog_gfx_atlas){cog_resource_get(id, &cog_gfx_atlas_resource, __func__, nullptr).id};
}

void cog_gfx_atlas_destroy(cog_gfx_atlas atlas) {
    cog_resource_destroy(atlas.id, &cog_gfx_atlas_resource, __func__);
}

// Places s on a's first page with room for it, adding a page when none has: false, with why, when its pixels, of
// bytes, are not of its size in the atlas's format, its cell does not fit a page, or every page is full.
static bool place(atlas *a, sprite *s, size_t bytes, char *why, size_t why_size) {
    uint64_t want = (uint64_t)s->size.w * (uint64_t)s->size.h * cog_gfx_pixel_bytes(a->format);
    // Pixels still to be made are made to fit.
    if (s->make) s->bytes = bytes = want;
    if (bytes != want) {
        snprintf(why, why_size,
                 "pixels are %zu bytes, not the %" PRIu64 " of {%" PRId32 ", %" PRId32 "} in the atlas's format",
                 bytes, want, s->size.w, s->size.h);
        return false;
    }
    cog_gfx_cell cell;
    if (!cog_gfx_cell_of(a->pages.cells, s->size, &cell)) {
        snprintf(why, why_size,
                 "{%" PRId32 ", %" PRId32 "} with its padding is larger than the atlas's page of %" PRIu32, s->size.w,
                 s->size.h, a->pages.cells.page_size);
        return false;
    }
    cog_mutex_lock(&lock);
    bool placed = !a->destroyed && cog_gfx_pages_place(&a->pages, s->size, &s->layer, &s->x, &s->y);
    if (placed) {
        // A page added is a layer more, which the write into it grows the texture to.
        __atomic_store_n(&a->object->texture.layers, a->pages.count, __ATOMIC_RELEASE);
        if (a->sprite_count == a->sprite_capacity) {
            a->sprite_capacity = a->sprite_capacity ? a->sprite_capacity * 2 : 16;
            a->sprites = cog_realloc(a->sprites, a->sprite_capacity * sizeof *a->sprites);
        }
        s->slot = a->sprite_count;
        a->sprites[a->sprite_count++] = s;
        a->refs++;
        s->placed_in = a;
    }
    bool destroyed = a->destroyed;
    cog_mutex_unlock(&lock);
    if (destroyed)
        snprintf(why, why_size, "the atlas was destroyed");
    else if (!placed)
        snprintf(why, why_size, "every one of the atlas's %" PRIu32 " pages is full", cog_gfx_max_pages);
    return placed;
}

// A sprite's pixels written: it is ready, or failed with its atlas's texture.
static void sprite_written(void *payload, bool ok, const char *why) {
    sprite *s = payload;
    if (ok)
        cog_resource_ready(s->handle, s);
    else
        cog_resource_failed(s->handle, s, "%s", why);
    unref_sprite(s);
}

// Queues the write of s's pixels, tightly packed in its atlas's format, to its cell, filled around them, which gives up
// the reference its write or its wait held. Every write of a sprite's pixels comes through here.
static void write_pixels(sprite *s, const void *pixels) {
    atlas *a = s->placed_in;
    cog_gfx_cell cell;
    cog_gfx_cell_of(a->pages.cells, s->size, &cell);
    uint32_t pixel_bytes = cog_gfx_pixel_bytes(a->format);
    size_t bytes = (size_t)cell.size.w * (size_t)cell.size.h * pixel_bytes;
    void *filled = cog_alloc(bytes);
    cog_gfx_fill_cell(filled, cell, pixels, s->size, pixel_bytes, s->desc.flags & COG_GFX_SPRITE_WRAP);
    cog_gfx_queue_write_taking(&(cog_gfx_write){.texture = a->object,
                                                .layer = s->layer,
                                                .x = s->x - cell.lead,
                                                .y = s->y - cell.lead,
                                                .size = cell.size,
                                                .data = filled,
                                                .bytes = bytes,
                                                .layer_mips = true,
                                                .done = sprite_written,
                                                .payload = s});
}

// The background job item a sprite waits in, inserted into an atlas whose id still loads or with its pixels to make:
// returns false while its atlas is still to come, then places the sprite, unless placed already, and writes its
// pixels, made now if they are to be, or fails it. Gives up its wait once its handle let it go.
static bool fill(void *payload, uint32_t) {
    sprite *s = payload;
    cog_mutex_lock(&lock);
    bool gone = s->gone;
    cog_mutex_unlock(&lock);
    if (gone) {
        unref_sprite(s);
        return true;
    }
    if (!s->placed_in) {
        cog_resource_state state;
        atlas *a = cog_resource_object(s->atlas, &cog_gfx_atlas_resource, "cog_gfx_atlas_insert", &state, nullptr);
        if (!a && state == COG_RESOURCE_PENDING) return false;
        char why[256] = "its atlas failed, or its id was unloaded";
        if (!a || !place(a, s, s->bytes, why, sizeof why)) {
            cog_resource_failed(s->handle, s, "%s", why);
            unref_sprite(s);
            return true;
        }
    }
    if (s->make) {
        s->pixels = cog_alloc(s->bytes);
        s->make(s->make_payload, s->pixels);
        s->make = nullptr;
    }
    write_pixels(s, s->pixels);
    cog_free(s->pixels);
    s->pixels = nullptr;
    return true;
}

// Whether a sprite of size may be inserted into atlas, from pixels unless its pixels are made, failing call with why if
// not: its atlas in *a, NULL while the atlas's id still loads.
static bool insertable(cog_resource res, cog_gfx_atlas atlas, cog_bytes pixels, cog_size size,
                       const cog_gfx_sprite_desc *desc, bool made, const char *call, struct atlas **a) {
    if (!res.id || !atlas.id || !cog_size_ok(call, size)) return false;
    if (!made && !pixels.ptr) {
        cog_fail_at_call(call, "pixels.ptr is NULL");
        return false;
    }
    if (desc && desc->flags & ~(uint32_t)COG_GFX_SPRITE_WRAP) {
        cog_fail_at_call(call, "desc->flags 0x%" PRIx32 " has flags no cog_gfx_sprite_flags names", desc->flags);
        return false;
    }
    cog_resource_state state;
    *a = cog_resource_object(atlas.id, &cog_gfx_atlas_resource, call, &state, nullptr);
    // A stale atlas failed the call; one of an id not loaded does nothing.
    return *a || state == COG_RESOURCE_PENDING;
}

// Inserts a sprite of size into atlas, put with put, from pixels, or with its pixels to come from make, which is called
// once whatever happens; fails call where it is refused.
static cog_gfx_sprite insert(cog_resource res, cog_gfx_atlas atlas, cog_bytes pixels, cog_size size,
                             const cog_gfx_sprite_desc *desc, cog_gfx_sprite_make_fn make, void *make_payload,
                             put_fn put, const char *call) {
    struct atlas *a;
    if (!insertable(res, atlas, pixels, size, desc, make, call, &a)) {
        if (make) make(make_payload, nullptr);
        return (cog_gfx_sprite){};
    }
    sprite *s = cog_alloc(sizeof *s);
    // Its handle's reference, and its write's or its wait's.
    *s = (sprite){.handle = res.id, .atlas = atlas.id, .size = size, .desc = desc ? *desc : (cog_gfx_sprite_desc){},
                  .bytes = pixels.size, .make = make, .make_payload = make_payload, .refs = 2};
    char why[256];
    if (a && !place(a, s, pixels.size, why, sizeof why)) {
        cog_fail_at_call(call, "%s", why);
        s->refs = 1;
        unref_sprite(s);
        return (cog_gfx_sprite){};
    }
    // Pixels given for an atlas whose id still loads wait with the sprite until it is placed.
    if (!a && !make) s->pixels = memcpy(cog_alloc(pixels.size), pixels.ptr, pixels.size);
    // Refused, the sprite is destroyed, giving up its handle's reference.
    uint64_t handle = put(res, &cog_gfx_sprite_resource, s, COG_RESOURCE_PENDING, call);
    if (!handle)
        unref_sprite(s);
    else if (a && !make)
        write_pixels(s, pixels.ptr);
    else
        cog_job_release(cog_job_run(fill, s, 1, COG_JOB_BACKGROUND));
    return (cog_gfx_sprite){handle};
}

cog_gfx_sprite cog_gfx_atlas_insert(cog_resource res, cog_gfx_atlas atlas, cog_bytes pixels, cog_size size,
                                    const cog_gfx_sprite_desc *desc) {
    return insert(res, atlas, pixels, size, desc, nullptr, nullptr, cog_resource_put, __func__);
}

cog_gfx_sprite cog_gfx_atlas_insert_part(cog_resource res, cog_gfx_atlas atlas, cog_size size,
                                         const cog_gfx_sprite_desc *desc, cog_gfx_sprite_make_fn make, void *payload,
                                         const char *call) {
    return insert(res, atlas, (cog_bytes){}, size, desc, make, payload, cog_resource_put_part, call);
}

cog_gfx_sprite cog_gfx_sprite_get(const char *id) {
    return (cog_gfx_sprite){cog_resource_get(id, &cog_gfx_sprite_resource, __func__, nullptr).id};
}

// s's info. Under the lock.
static cog_gfx_sprite_info info_of(const sprite *s) {
    cog_gfx_sprite_info info = {.atlas = {s->atlas}, .size = s->size, .desc = s->desc};
    if (s->placed_in) {
        float page = (float)s->placed_in->pages.cells.page_size;
        info.layer = s->layer;
        info.uv = (cog_rect){s->x / page, s->y / page, s->size.w / page, s->size.h / page};
    }
    return info;
}

cog_gfx_sprite_info cog_gfx_sprite_get_info(cog_gfx_sprite sprite) {
    const struct sprite *s = cog_resource_object(sprite.id, &cog_gfx_sprite_resource, __func__, nullptr, nullptr);
    if (!s) return (cog_gfx_sprite_info){};
    cog_mutex_lock(&lock);
    cog_gfx_sprite_info info = info_of(s);
    cog_mutex_unlock(&lock);
    return info;
}

bool cog_gfx_sprite_placed(cog_gfx_sprite sprite, const char *call, cog_gfx_sprite_info *info) {
    const struct sprite *s = cog_resource_object(sprite.id, &cog_gfx_sprite_resource, call, nullptr, nullptr);
    if (!s) return false;
    cog_mutex_lock(&lock);
    bool placed = s->placed_in;
    if (placed) *info = info_of(s);
    cog_mutex_unlock(&lock);
    return placed;
}
