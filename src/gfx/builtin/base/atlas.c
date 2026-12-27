// Atlases that grow by pages, and sprites inserted into them from raw pixels (api.md, Atlases; architecture.md,
// Graphics, Atlases and Resources; base.h). An atlas's pages are the layers of a 2D array texture, put as the atlas's
// part into a handle of its own before the atlas, so every write into it, queued after, finds it made; the atlas reads
// PENDING until a write of nothing queued after the texture has run. A sprite is placed by the packer from any thread,
// on the first page with room for it, and its pixels written to its place on the main thread; one inserted into an
// atlas whose id still loads waits in a background job item until the atlas exists, and one whose pixels are made, such
// as a font's glyph, is placed at once and waits in one for its pixels. A sprite from an image file waits in one with
// its file until the atlas exists, then is decoded there through cog_gfx_image_decode, running again while its decoder
// is still working, as the browser is on the web, its channels kept in order into the atlas's format, and placed once
// its size is known; one inserted with a transform has its pixels, on the web copied back from the browser, go through
// it in that item, and is placed with what it gives. On the web, without one, its first write copies the browser's
// decoded image in, its padding from the image's own edges on the GPU. A page added raises the texture's layers, and
// the next write into it grows its GPU texture under the same object and handle. An atlas or a sprite that is part of
// another resource is put as its part.
//
// A sprite's write fills its whole cell: the sprite, and its padding from its own edge pixels, or from its opposite
// edges when it wraps, so filtering never reads a neighbour. An atlas of N mips aligns its cells to 2^(N-1) pixels and
// pads each sprite by at least as many, so no level bleeds either, and its writes have their page's mips generated
// once a frame, however many land on it. An update rewrites the sprite's cell the same way; one given before the
// sprite's first write is queued is held, and queued after it, in order.
//
// A device loss keeps every atlas, its layout and its sprites: its pages, kept, are made again empty under the same
// object, and each sprite whose pixels were written is refilled into its place. A managed sprite is marked lost, so
// its id is requested again, and the reload's insert into its handle keeps it and writes its pixels again, or fails it
// where they are of another size; one whose pixels are made is made again by a background job item. Their updates are
// held until then, as before a first write. Unmanaged sprites stay as they are, empty, for the game to update.
//
// A prebaked atlas's pixels are one image, a sheet packed ahead: its part is an image texture, image.c's, a 2D array of
// one layer, and its sprites are regions, rectangles of it, with no pixels, cell or write of their own. A region is
// listed in its atlas as it is added, laid out, its size and UV published, once the image's size is known, or failed
// where its rectangle leaves it, and turns READY with the atlas once the image is uploaded. A device loss
// makes the texture again empty, as pages are, and loses the atlas and its regions; the reload's create, or the game's
// into an unmanaged one's handle, finds the atlas kept and decodes its image again into the texture.
//
// One lock guards every atlas's pages, sprites and references, and the placement of every sprite. An atlas lives
// while its handle holds it, its texture's first write is pending, or any sprite placed in it lives; it holds its
// texture. A sprite lives while its handle holds it and while any of its writes or its wait is pending; one whose
// pixels are made calls what makes them each time they are written, and once with none as it goes. A sprite gives its
// cell back as it goes, so none of its writes can land on a later sprite's. Destroying an atlas destroys its texture
// and its unmanaged sprites, and fails its managed ones, which goes with their id.

#include "gfx/builtin/base/base.h"
#include "platform/api.h"
#include "cog.h"
#include "core/api.h"
#include "core/traits.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

constexpr uint32_t default_page_size = 2048;
// Of a design size, whose sides a CogSprite holds in 16 bits each.
constexpr int32_t largest_design_side = UINT16_MAX;

typedef struct sprite sprite;

// An update held until its sprite's first write is queued: its pixels, copied.
typedef struct held {
    void *pixels;
    size_t bytes;
} held;

// What a sprite's decoded image goes through on its way into the atlas: fn, called with payload, the game's; none where
// fn is NULL.
typedef struct image_transform {
    cog_gfx_image_transform_fn fn;
    void *payload;
} image_transform;

typedef struct atlas {
    cog_gfx_atlas_head head; // published, first: the pages' handle, for good, and its filter
    uint64_t handle;
    cog_gfx_format format;
    cog_gfx_object *object;  // the texture's, held
    bool prebaked;           // its pixels are an image's, and its sprites regions of it
    cog_gfx_atlas_image_desc image_desc; // a prebaked one's
    // Under the lock.
    cog_size image_size; // a prebaked one's, {0, 0} until first decoded, then for good
    bool uploaded;       // a prebaked one's image is on the device
    bool failed;         // a prebaked one's image failed
    bool lost;           // an unmanaged prebaked one lost its image, and waits for the game to create it again
    cog_gfx_pages pages;
    sprite **sprites; // placed, their handles not yet letting them go
    uint32_t sprite_count, sprite_capacity;
    uint32_t refs;
    bool destroyed;
    struct atlas *prev, *next; // every atlas alive, for a device loss
} atlas;

struct sprite {
    cog_gfx_sprite_head head; // published, first: its placement, set once under the lock, its flag stored last
    uint64_t handle;
    uint64_t atlas; // its atlas's handle, as its insert was given it
    bool region;    // a rectangle of a prebaked atlas's image, with no pixels of its own
    cog_rect rect;  // a region's, in the image's pixels
    cog_size size;  // {0, 0} until its image, or its atlas's, decodes, set under the lock
    cog_size design_size; // set with it
    cog_gfx_sprite_desc desc;
    void *pixels; // a copy while it waits for its atlas, or its image's file until decoded
    size_t bytes; // its pixels'
    bool image;   // pixels is an image file, still to decode
    image_transform transform; // its image's
    cog_decoded_image *decoded; // its image being decoded, then the browser's, until its first write; or NULL
    uint64_t claimed; // its image's, of the memory images decode within, until its first write
    cog_gfx_sprite_make_fn make; // what makes its pixels, set once
    void *make_payload;
    uint32_t refs; // atomically
    cog_gfx_part part; // its writes' order, and gone, set under the lock, once its handle let it go
    // Under the lock.
    atlas *placed_in; // holding a reference on it
    uint32_t slot;    // its index in placed_in's sprites
    int32_t x, y;     // its top left pixel on the page
    uint32_t layer;
    bool filled;  // its pixels' first write is queued, or about to be, so a device loss refills it
    bool written; // its first write is queued, or its refill's after a loss, so its updates queue as they come
    held *updates; // until then, in order
    uint32_t update_count, update_capacity;
};

static cog_mutex lock;
static atlas *atlases; // under the lock

// How an atlas or a sprite is put into its handle: core_api->resource_put, or core_api->resource_put_part for a part.
typedef uint64_t (*put_fn)(cog_resource res, const cog_resource_type *type, void *object, cog_resource_state state,
                           const char *call);

// Lists a, new, among the atlases alive.
static void list_atlas(atlas *a) {
    core_api->mutex_lock(&lock);
    a->next = atlases;
    if (atlases) atlases->prev = a;
    atlases = a;
    core_api->mutex_unlock(&lock);
}

static void free_atlas(atlas *a) {
    core_api->mutex_lock(&lock);
    if (a->prev)
        a->prev->next = a->next;
    else
        atlases = a->next;
    if (a->next) a->next->prev = a->prev;
    core_api->mutex_unlock(&lock);
    cog_gfx_pages_release(&a->pages);
    core_api->free(a->sprites);
    cog_gfx_object_drop(a->object);
    core_api->free(a);
}

// Gives up one reference to a, freeing it with the last.
static void unref_atlas(atlas *a) {
    core_api->mutex_lock(&lock);
    bool last = !--a->refs;
    core_api->mutex_unlock(&lock);
    if (last) free_atlas(a);
}

// The atlas handle holds, looked up silently, with a reference on it for the caller, so it outlives its destruction by
// another thread: NULL, with its state, where it holds none.
static atlas *hold_atlas(uint64_t handle, cog_resource_state *state) {
    const atlas *found = core_api->resource_object(handle, &cog_gfx_atlas_resource, nullptr, state, nullptr);
    // Freed, perhaps, since it was found: only one still listed is read.
    core_api->mutex_lock(&lock);
    atlas *a = atlases;
    while (a && (a != found || a->handle != handle)) a = a->next;
    if (a && a->destroyed) a = nullptr;
    if (a) a->refs++;
    core_api->mutex_unlock(&lock);
    return a;
}

// Gives up one reference to s, freeing it with the last, which gives its cell back.
static void unref_sprite(sprite *s) {
    if (__atomic_sub_fetch(&s->refs, 1, __ATOMIC_ACQ_REL)) return;
    if (s->make) s->make(s->make_payload, nullptr);
    if (s->placed_in) {
        atlas *a = s->placed_in;
        core_api->mutex_lock(&lock);
        if (!a->destroyed && !s->region) cog_gfx_pages_free(&a->pages, s->layer, s->x, s->y);
        core_api->mutex_unlock(&lock);
        unref_atlas(a);
    }
    for (uint32_t i = 0; i < s->update_count; i++) core_api->free(s->updates[i].pixels);
    core_api->free(s->updates);
    core_api->free(s->pixels);
    cog_gfx_image_free(s->decoded);
    cog_gfx_image_return_memory(s->claimed);
    core_api->free(s);
}

// A sprite of an atlas destroyed: the handle it was in, and the object it was, which the handle may no longer hold.
typedef struct doomed {
    uint64_t handle;
    const void *object;
} doomed;

// Has the texts that name s look at it again, its state, size or atlas changed. A glyph, whose pixels are made, is named
// by none, and is inserted with the texts' lock held. Outside the lock.
static void tell_texts(const sprite *s) {
    if (!s->make) cog_gfx_texts_follow(s->handle);
}

static void destroy_atlas(void *object) {
    atlas *a = object;
    core_api->mutex_lock(&lock);
    a->destroyed = true;
    uint32_t count = a->sprite_count;
    doomed *sprites = core_api->alloc((count ? count : 1) * sizeof *sprites);
    for (uint32_t i = 0; i < count; i++) sprites[i] = (doomed){a->sprites[i]->handle, a->sprites[i]};
    a->sprite_count = 0;
    core_api->mutex_unlock(&lock);
    static const char call[] = "gfx_api->atlas_destroy";
    core_api->resource_destroy(a->head.texture.id, &cog_gfx_texture_resource, call);
    for (uint32_t i = 0; i < count; i++) {
        if (core_api->resource_managed(sprites[i].handle))
            core_api->resource_failed(sprites[i].handle, sprites[i].object, "its atlas was destroyed");
        else
            core_api->resource_destroy(sprites[i].handle, &cog_gfx_sprite_resource, call);
    }
    core_api->free(sprites);
    unref_atlas(a);
}

static void destroy_sprite(void *object) {
    sprite *s = object;
    core_api->mutex_lock(&lock);
    __atomic_store_n(&s->part.gone, true, __ATOMIC_RELEASE);
    atlas *a = s->placed_in;
    if (a && s->slot < a->sprite_count && a->sprites[s->slot] == s) {
        sprite *moved = a->sprites[--a->sprite_count];
        a->sprites[s->slot] = moved;
        moved->slot = s->slot;
    }
    core_api->mutex_unlock(&lock);
    tell_texts(s);
    unref_sprite(s);
}

const cog_resource_type cog_gfx_atlas_resource = {.name = "atlas", .destroy = destroy_atlas};
const cog_resource_type cog_gfx_sprite_resource = {.name = "sprite", .destroy = destroy_sprite};

// Whether images go into an atlas of format: those of 8-bit channels, which a decoded image's are.
static bool takes_images(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_R8:
    case COG_GFX_FORMAT_RG8:
    case COG_GFX_FORMAT_RGBA8:
    case COG_GFX_FORMAT_RGBA8_SRGB:
    case COG_GFX_FORMAT_BGRA8:
    case COG_GFX_FORMAT_BGRA8_SRGB:
        return true;
    default:
        return false;
    }
}

// An atlas's pages as its desc asks for them, with its defaults: their size, mips and the padding around each sprite.
typedef struct layout {
    uint32_t page_size, mips, padding;
} layout;

// Whether desc describes an atlas, failing call with why if not; its pages in *pages.
static bool valid(const char *call, const cog_gfx_atlas_desc *desc, layout *pages) {
    const char *wrong = !desc                                    ? "desc is NULL"
                        : desc->format == COG_GFX_FORMAT_NONE    ? "format is NONE"
                        : desc->format > cog_gfx_last_format     ? "format is no cog_gfx_format"
                        : !cog_gfx_pixel_bytes(desc->format)     ? "format is compressed or depth, not uncompressed"
                        : desc->filter > COG_GFX_FILTER_NEAREST  ? "filter is no cog_gfx_filter"
                                                                 : nullptr;
    if (wrong) {
        core_api->fail_at_call(call, "%s", wrong);
        return false;
    }
    uint32_t page_size = desc->page_size ? desc->page_size : default_page_size, mips = desc->mips ? desc->mips : 1;
    if (page_size > cog_gfx_max_page_size) {
        core_api->fail_at_call(call, "page_size %" PRIu32 " is above %" PRIu32, page_size, cog_gfx_max_page_size);
        return false;
    }
    uint32_t chain = cog_gfx_full_chain(page_size);
    if (mips > chain) {
        core_api->fail_at_call(call, "mips is %" PRIu32 ", more than the %" PRIu32 " of a full chain of page_size %" PRIu32,
                         mips, chain, page_size);
        return false;
    }
    char why[128];
    cog_gfx_texture_shape shape = {.type = COG_GFX_TEXTURE_2D_ARRAY, .format = desc->format, .samples = 1};
    if (mips > 1 && !cog_gfx_mips_generated(&shape, why, sizeof why)) {
        core_api->fail_at_call(call, "mips is %" PRIu32 ", but %s", mips, why);
        return false;
    }
    // Sprites are padded by a pixel for filtering, and 2^(N-1) for N mips: a larger padding is kept.
    uint32_t needed = 1u << (mips - 1), padding = desc->padding > needed ? desc->padding : needed;
    if (padding >= page_size / 2) {
        if (desc->padding >= needed)
            core_api->fail_at_call(call, "padding %" PRIu32 " leaves no room on a page of %" PRIu32, padding, page_size);
        else
            core_api->fail_at_call(call, "mips %" PRIu32 " pads each sprite by %" PRIu32 ", leaving no room on a page of %"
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
        core_api->resource_ready(a->handle, a);
    else
        core_api->resource_failed(a->handle, a, "%s", why);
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
                                              .samples = 1,
                                              .images = takes_images(desc->format)};
    object->kept = true;
    cog_gfx_object_hold(object);
    atlas *a = core_api->alloc(sizeof *a);
    // Its handle's reference, and its texture's first write's.
    *a = (atlas){.head = {.texture = {core_api->new_resource_id().id}, .filter = desc->filter},
                 .handle = res.id,
                 .format = desc->format,
                 .object = object,
                 .refs = 2};
    cog_gfx_pages_init(&a->pages,
                       (cog_gfx_cells){(int32_t)pages.page_size, (int32_t)pages.padding, 1 << (pages.mips - 1)},
                       cog_gfx_max_pages);
    list_atlas(a);
    // The texture first, so every write into it queues after its upload.
    if (!cog_gfx_put_part((cog_resource){a->head.texture.id}, &cog_gfx_texture_resource, object, call)) {
        free_atlas(a);
        return (cog_gfx_atlas){};
    }
    // Refused, the atlas is destroyed, and its texture with it.
    uint64_t handle = put(res, &cog_gfx_atlas_resource, a, COG_RESOURCE_PENDING, call);
    if (!handle) {
        unref_atlas(a);
        return (cog_gfx_atlas){};
    }
    cog_gfx_queue_write(&(cog_gfx_write){.object = object, .done = texture_made, .payload = a});
    return (cog_gfx_atlas){handle};
}

cog_gfx_atlas gfx_atlas_create(cog_resource res, const cog_gfx_atlas_desc *desc) {
    return create(res, desc, core_api->resource_put, "gfx_api->atlas_create");
}

cog_gfx_atlas cog_gfx_atlas_create_part(cog_resource res, const cog_gfx_atlas_desc *desc, const char *call) {
    return create(res, desc, core_api->resource_put_part, call);
}

cog_gfx_texture gfx_atlas_get_texture(cog_gfx_atlas atlas) {
    const struct atlas *a = core_api->resource_object(atlas.id, &cog_gfx_atlas_resource, "gfx_api->atlas_get_texture", nullptr, nullptr);
    return a ? a->head.texture : (cog_gfx_texture){};
}

cog_gfx_atlas gfx_atlas_get(const char *id) {
    return (cog_gfx_atlas){core_api->resource_get(id, &cog_gfx_atlas_resource, "gfx_api->atlas_get", nullptr).id};
}

void gfx_atlas_destroy(cog_gfx_atlas atlas) {
    core_api->resource_destroy(atlas.id, &cog_gfx_atlas_resource, "gfx_api->atlas_destroy");
}

// Whether pixels of bytes are those of a sprite of size in a's format: false, with why, if not.
static bool pixels_fit(const atlas *a, cog_size size, size_t bytes, char *why, size_t why_size) {
    uint64_t want = (uint64_t)size.w * (uint64_t)size.h * cog_gfx_pixel_bytes(a->format);
    if (bytes == want) return true;
    snprintf(why, why_size,
             "pixels are %zu bytes, not the %" PRIu64 " of {%" PRId32 ", %" PRId32 "} in the atlas's format", bytes,
             want, size.w, size.h);
    return false;
}

static cog_gfx_sprite_info info_of(const sprite *s);

// The side of the design size of a side of an image, in its own pixels, at scale, 0 for 1: whole, at least 1.
static float get_design_side(int32_t pixels, float scale) {
    return fmaxf(1, roundf((float)pixels * (scale != 0 ? scale : 1)));
}

// Whether a sprite of size at scale has a design size no larger than one may be, then in *design: false, with why, if
// not.
static bool find_design_size(cog_size size, float scale, cog_size *design, char *why, size_t why_size) {
    float w = get_design_side(size.w, scale), h = get_design_side(size.h, scale);
    if (w <= largest_design_side && h <= largest_design_side) {
        *design = (cog_size){(int32_t)w, (int32_t)h};
        return true;
    }
    snprintf(why, why_size, "its scale of %g gives {%" PRId32 ", %" PRId32 "} the design size {%g, %g}, a side above %" PRId32,
             (double)scale, size.w, size.h, (double)w, (double)h, largest_design_side);
    return false;
}

// Gives s its size and its design size: false, with why, leaving it with none where the design size is too large. Under
// the lock once s is in its handle.
static bool set_size(sprite *s, cog_size size, char *why, size_t why_size) {
    if (!find_design_size(size, s->desc.scale, &s->design_size, why, why_size)) return false;
    s->size = size;
    return true;
}

// Lists s among a's sprites, holding a. Under the lock.
static void list_sprite(atlas *a, sprite *s) {
    if (a->sprite_count == a->sprite_capacity) {
        a->sprite_capacity = a->sprite_capacity ? a->sprite_capacity * 2 : 16;
        a->sprites = core_api->realloc(a->sprites, a->sprite_capacity * sizeof *a->sprites);
    }
    s->slot = a->sprite_count;
    a->sprites[a->sprite_count++] = s;
    a->refs++;
    s->placed_in = a;
}

// Publishes s's placement for cog_gfx_sprite_placement, which reads it with no lock: the flag stored after the info.
// Under the lock.
static void publish(sprite *s) {
    s->head.info = info_of(s);
    __atomic_store_n(&s->head.placed, 1, __ATOMIC_RELEASE);
}

// Places s on a's first page with room for it, adding a page when none has: false, with why, when its pixels, of
// bytes, are not of its size in the atlas's format, its cell does not fit a page, every page is full, or its handle
// let it go, as while its image was decoded, when a must not list it.
static bool place(atlas *a, sprite *s, size_t bytes, char *why, size_t why_size) {
    // Pixels still to be made are made to fit.
    if (s->make) s->bytes = bytes = (size_t)s->size.w * (size_t)s->size.h * cog_gfx_pixel_bytes(a->format);
    if (!pixels_fit(a, s->size, bytes, why, why_size)) return false;
    cog_gfx_cell cell;
    if (!cog_gfx_cell_of(a->pages.cells, s->size, &cell)) {
        snprintf(why, why_size,
                 "{%" PRId32 ", %" PRId32 "} with its padding is larger than the atlas's page of %" PRIu32, s->size.w,
                 s->size.h, a->pages.cells.page_size);
        return false;
    }
    core_api->mutex_lock(&lock);
    bool gone = s->part.gone, destroyed = a->destroyed;
    bool placed = !gone && !destroyed && cog_gfx_pages_place(&a->pages, s->size, &s->layer, &s->x, &s->y);
    if (placed) {
        // A page added is a layer more, which the write into it grows the texture to.
        __atomic_store_n(&a->object->texture.layers, a->pages.count, __ATOMIC_RELEASE);
        list_sprite(a, s);
        publish(s);
    }
    core_api->mutex_unlock(&lock);
    if (destroyed)
        snprintf(why, why_size, "the atlas was destroyed");
    else if (gone)
        snprintf(why, why_size, "it was destroyed");
    else if (!placed)
        snprintf(why, why_size, "every one of the atlas's %" PRIu32 " pages is full", cog_gfx_max_pages);
    return placed;
}

// Why an image does not go into an atlas of format, into why.
static void refuses_images(cog_gfx_format format, char *why, size_t why_size) {
    snprintf(why, why_size,
             "the atlas is %s, and images go only into R8, RG8, RGBA8, RGBA8_SRGB, BGRA8 and BGRA8_SRGB atlases",
             cog_gfx_format_name(format));
}

// Turns count RGBA8 pixels, in place, into format's, one takes_images names, each channel kept in its place: R alone,
// R and G, or all four, in B, G, R, A order for the BGRA formats.
static void into_format(uint8_t *pixels, size_t count, cog_gfx_format format) {
    uint32_t channels = cog_gfx_pixel_bytes(format);
    bool bgra = format == COG_GFX_FORMAT_BGRA8 || format == COG_GFX_FORMAT_BGRA8_SRGB;
    for (size_t i = 0; i < count; i++) {
        const uint8_t *from = pixels + i * 4;
        uint8_t r = from[0], g = from[1], b = from[2], alpha = from[3];
        uint8_t *to = pixels + i * channels;
        to[0] = bgra ? b : r;
        if (channels > 1) to[1] = g;
        if (channels > 2) to[2] = bgra ? r : b, to[3] = alpha;
    }
}

// Replaces image, decoded, by the pixels transform makes of its own, and their size: false, with why, where it gives
// none.
static bool transform_image(cog_decoded_image *image, image_transform transform, char *why, size_t why_size) {
    if (!cog_decoder_take_pixels(image)) {
        snprintf(why, why_size, "%s", image->why);
        return false;
    }
    cog_size size = {};
    void *made = transform.fn(transform.payload, image->data, image->size, &size);
    core_api->free(image->data);
    image->data = made;
    image->size = size;
    if (!made) {
        snprintf(why, why_size, "its transform returned NULL");
        return false;
    }
    if (size.w > 0 && size.h > 0) return true;
    snprintf(why, why_size, "its transform gave the size {%" PRId32 ", %" PRId32 "}, a side 0 or less", size.w, size.h);
    return false;
}

// Decodes file into image, as cog_gfx_image_decode does, its pixels through transform, or, with none, turned into
// a's format; the copy of an image the browser keeps keeps the channels a's format has. BROKEN, with why, for an atlas
// no image goes into with no transform too, for a transform that gives nothing, for a compressed image, which has
// no pixels, and for image_make_sdf into any format but R8.
static cog_decoder_answer decode(const atlas *a, cog_bytes file, image_transform transform, cog_decoded_image *image,
                                 uint64_t *claimed, char *why, size_t why_size) {
    if (!transform.fn && !takes_images(a->format)) {
        refuses_images(a->format, why, why_size);
        return COG_DECODER_BROKEN;
    }
    // cog's own transform makes R8 alone; a game's makes what it says.
    if (transform.fn == gfx_image_make_sdf && a->format != COG_GFX_FORMAT_R8) {
        snprintf(why, why_size, "the atlas is %s, and gfx_api->image_make_sdf's fields go only into R8 atlases",
                 cog_gfx_format_name(a->format));
        return COG_DECODER_BROKEN;
    }
    cog_decoder_answer answer = cog_gfx_image_decode(file, image, claimed, why, why_size);
    if (answer != COG_DECODER_DONE) return answer;
    if (cog_gfx_format_layout_of(image->format).compressed) {
        snprintf(why, why_size,
                 "it is %s, compressed, with no pixels %s: gfx_api->atlas_create_image makes an atlas of one",
                 cog_gfx_format_name(image->format), transform.fn ? "for a transform" : "for an atlas cog packs");
        return COG_DECODER_BROKEN;
    }
    if (transform.fn) return transform_image(image, transform, why, why_size) ? answer : COG_DECODER_BROKEN;
    if (image->data) into_format(image->data, (size_t)image->size.w * (size_t)image->size.h, a->format);
    return answer;
}

// Decodes s's image, its file in its pixels, into its pixels in a's format, or into s->decoded where the browser keeps
// it, and its size, as decode does.
static cog_decoder_answer decode_image(const atlas *a, sprite *s, char *why, size_t why_size) {
    cog_decoder_answer answer =
        decode(a, (cog_bytes){s->pixels, s->bytes}, s->transform, s->decoded, &s->claimed, why, why_size);
    if (answer == COG_DECODER_WORKING) return answer;
    core_api->free(s->pixels);
    s->pixels = nullptr;
    s->image = false;
    if (answer != COG_DECODER_DONE) return answer;
    cog_size size = s->decoded->size;
    s->pixels = cog_gfx_image_take_data(&s->decoded);
    s->bytes = (size_t)size.w * (size_t)size.h * cog_gfx_pixel_bytes(a->format);
    core_api->mutex_lock(&lock);
    const bool sized = set_size(s, size, why, why_size);
    core_api->mutex_unlock(&lock);
    if (!sized) return COG_DECODER_BROKEN;
    tell_texts(s);
    return answer;
}

// A sprite's first write has run: it is ready, or failed with its atlas's texture.
static void sprite_written(void *payload, bool ok, const char *why) {
    sprite *s = payload;
    if (ok) {
        core_api->resource_ready(s->handle, s);
    } else {
        core_api->resource_failed(s->handle, s, "%s", why);
        tell_texts(s);
    }
    unref_sprite(s);
}

// A sprite's update has run.
static void update_written(void *payload, bool, const char *) {
    unref_sprite(payload);
}

// Queues the write of s's pixels, tightly packed in its atlas's format, or on the web of the browser's image, which it
// takes, to its cell, filled around them, with done called once it has run, which gives up a reference to s the
// caller holds, and claimed, its image's memory, given back then. Every write of a sprite's pixels comes through here.
static void write_pixels(sprite *s, const void *pixels, cog_decoded_image *in_browser, uint64_t claimed,
                         void (*done)(void *payload, bool ok, const char *why)) {
    atlas *a = s->placed_in;
    cog_gfx_cell cell;
    cog_gfx_cell_of(a->pages.cells, s->size, &cell);
    bool wrap = s->desc.flags & COG_GFX_SPRITE_WRAP;
    cog_gfx_write write = {.object = a->object,
                           .part = &s->part,
                           .layer = s->layer,
                           .x = s->x - cell.lead,
                           .y = s->y - cell.lead,
                           .size = cell.size,
                           .claimed = claimed,
                           .layer_mips = true,
                           .done = done,
                           .payload = s};
    if (in_browser) {
        write.bitmap = (cog_gfx_bitmap_write){.image = in_browser, .lead = cell.lead, .wrap = wrap};
        cog_gfx_queue_write(&write);
        return;
    }
    uint32_t pixel_bytes = cog_gfx_pixel_bytes(a->format);
    size_t bytes = (size_t)cell.size.w * (size_t)cell.size.h * pixel_bytes;
    void *filled = core_api->alloc(bytes);
    cog_gfx_fill_cell(filled, cell, pixels, s->size, pixel_bytes, wrap);
    write.data = filled;
    write.bytes = bytes;
    cog_gfx_queue_write_taking(&write);
}

// Queues s's first write, of pixels, or on the web of the browser's image, which it takes, or its refill's after a
// device loss, then the updates held for it, in order, until none is left, from when on its updates queue as they
// come. The first write gives up the reference its write or its wait held, and claimed, its image's memory.
static void write_first(sprite *s, const void *pixels, cog_decoded_image *in_browser, uint64_t claimed) {
    // Its own, while it queues, since the first write may run, and give up its reference, before it is done.
    __atomic_add_fetch(&s->refs, 1, __ATOMIC_ACQ_REL);
    bool first = pixels || in_browser;
    for (;;) {
        core_api->mutex_lock(&lock);
        if (first) s->filled = true;
        held *updates = s->updates;
        uint32_t count = s->part.gone ? 0 : s->update_count;
        if (count) {
            s->updates = nullptr;
            s->update_count = s->update_capacity = 0;
            // Each queued holds a reference, taken before its handle can let it go.
            __atomic_add_fetch(&s->refs, count, __ATOMIC_ACQ_REL);
        } else if (!first) {
            s->written = true;
        }
        core_api->mutex_unlock(&lock);
        if (!count && !first) break;
        // Those not of its size are logged before anything of the round is queued, so before it can read READY.
        for (uint32_t i = 0; i < count; i++) {
            char why[256];
            if (pixels_fit(s->placed_in, s->size, updates[i].bytes, why, sizeof why)) continue;
            core_api->fail_later("gfx_api->sprite_update: sprite 0x%016" PRIx64 ": %s", s->handle, why);
            core_api->free(updates[i].pixels);
            updates[i].pixels = nullptr;
            unref_sprite(s);
        }
        if (first) write_pixels(s, pixels, in_browser, claimed, sprite_written);
        first = false;
        for (uint32_t i = 0; i < count; i++) {
            if (!updates[i].pixels) continue;
            write_pixels(s, updates[i].pixels, nullptr, 0, update_written);
            core_api->free(updates[i].pixels);
        }
        core_api->free(updates);
    }
    unref_sprite(s);
}

// Fails s for why, naming its atlas.
static void fail_sprite(const sprite *s, const char *why) {
    const char *id = core_api->resource_id_of(s->atlas);
    if (id)
        core_api->resource_failed(s->handle, s, "into atlas \"%s\": %s", id, why);
    else
        core_api->resource_failed(s->handle, s, "into atlas 0x%016" PRIx64 ": %s", s->atlas, why);
    tell_texts(s);
}

// Fails s, waiting in a background job item, as fail_sprite does, letting go of what it waited with first, and gives up
// its wait's reference.
static void fail_waiting(sprite *s, const char *why) {
    core_api->free(s->pixels);
    s->pixels = nullptr;
    cog_gfx_image_free(s->decoded);
    s->decoded = nullptr;
    cog_gfx_image_return_memory(s->claimed);
    s->claimed = 0;
    fail_sprite(s, why);
    unref_sprite(s);
}

// Why a takes no sprite of the other kind than its own: a region where cog packs it, pixels where it is prebaked.
static const char *why_other_kind(const atlas *a) {
    return a->prebaked ? "the atlas is prebaked, its pixels never change: gfx_api->atlas_add_region adds its sprites"
                       : "the atlas is one cog packs, not prebaked: only one of gfx_api->atlas_create_image has regions";
}

// ---- a prebaked atlas's regions

// Whether s, a region, may lie on an image of size: false, with why, where its rectangle leaves the image or its design
// size is too large.
static bool can_lay_out(const sprite *s, cog_size size, char *why, size_t why_size) {
    cog_rect r = s->rect;
    cog_size design;
    if (r.x >= 0 && r.y >= 0 && (double)r.x + r.w <= size.w && (double)r.y + r.h <= size.h)
        return find_design_size((cog_size){(int32_t)r.w, (int32_t)r.h}, s->desc.scale, &design, why, why_size);
    snprintf(why, why_size, "rect {%g, %g, %g, %g} leaves the image of {%" PRId32 ", %" PRId32 "}", (double)r.x,
             (double)r.y, (double)r.w, (double)r.h, size.w, size.h);
    return false;
}

// Lays s, a region, out on a's image, decoded, and publishes it: false where it does not fit, when its size stays 0.
// Under the lock.
static bool lay_out(const atlas *a, sprite *s) {
    if (!can_lay_out(s, a->image_size, nullptr, 0)) return false;
    cog_rect r = s->rect;
    s->x = (int32_t)r.x;
    s->y = (int32_t)r.y;
    set_size(s, (cog_size){(int32_t)r.w, (int32_t)r.h}, nullptr, 0);
    publish(s);
    return true;
}

// Fails s, a region that does not fit an image of size.
static void fail_region(const sprite *s, cog_size size) {
    char why[256];
    can_lay_out(s, size, why, sizeof why);
    fail_sprite(s, why);
}

// Lists s, a region put into its handle, in a, prebaked: laid out where a's image has decoded, READY where it is
// uploaded, and failed where it does not fit it, or a is failed or destroyed. Gives up the caller's references to both.
static void add_to(atlas *a, sprite *s) {
    core_api->mutex_lock(&lock);
    const char *why = a->destroyed ? "the atlas was destroyed" : a->failed ? "the atlas failed" : nullptr;
    cog_size size = a->image_size;
    bool misfit = false;
    if (!a->destroyed && !s->part.gone) {
        list_sprite(a, s);
        misfit = !why && size.w && !lay_out(a, s);
        // Under the lock, so no loss comes between.
        if (s->size.w && a->uploaded) core_api->resource_ready(s->handle, s);
    }
    core_api->mutex_unlock(&lock);
    if (why)
        fail_sprite(s, why);
    else if (misfit)
        fail_region(s, size);
    else
        tell_texts(s);
    unref_sprite(s);
    unref_atlas(a);
}

// a's sprites, each held, for release_held, in core_api->alloc's memory, their count in *count. Under the lock.
static sprite **hold_sprites(const atlas *a, uint32_t *count) {
    *count = a->sprite_count;
    sprite **sprites = core_api->alloc((*count ? *count : 1) * sizeof *sprites);
    for (uint32_t i = 0; i < *count; i++) {
        sprites[i] = a->sprites[i];
        __atomic_add_fetch(&sprites[i]->refs, 1, __ATOMIC_ACQ_REL);
    }
    return sprites;
}

static void release_held(sprite **sprites, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) unref_sprite(sprites[i]);
    core_api->free(sprites);
}

// A prebaked atlas's image has decoded: its regions are laid out, those that do not fit it failed. One decoded again, after a
// loss, has them laid out already: false, with why, where it is of another size.
static bool image_decoded(void *payload, cog_size size, char *why, size_t why_size) {
    atlas *a = payload;
    core_api->mutex_lock(&lock);
    cog_size had = a->image_size;
    if (had.w) {
        core_api->mutex_unlock(&lock);
        if (had.w == size.w && had.h == size.h) return true;
        snprintf(why, why_size,
                 "its reload's image is {%" PRId32 ", %" PRId32 "}, not the {%" PRId32 ", %" PRId32 "} it had", size.w,
                 size.h, had.w, had.h);
        return false;
    }
    a->image_size = size;
    uint32_t count;
    sprite **sprites = hold_sprites(a, &count);
    for (uint32_t i = 0; i < count; i++) lay_out(a, sprites[i]);
    core_api->mutex_unlock(&lock);
    for (uint32_t i = 0; i < count; i++) {
        if (sprites[i]->size.w)
            tell_texts(sprites[i]);
        else
            fail_region(sprites[i], size);
    }
    release_held(sprites, count);
    return true;
}

// A prebaked atlas's image is uploaded: it and its regions laid out are ready; or it failed, and they with it. Gives up
// the image's reference to the atlas.
static void image_done(void *payload, bool ok, const char *why) {
    atlas *a = payload;
    uint32_t count = 0;
    sprite **sprites = nullptr;
    core_api->mutex_lock(&lock);
    a->uploaded = ok;
    a->failed = !ok;
    if (ok) {
        // Under the lock, so none added meanwhile is missed and no loss comes between.
        core_api->resource_ready(a->handle, a);
        for (uint32_t i = 0; i < a->sprite_count; i++)
            if (a->sprites[i]->size.w) core_api->resource_ready(a->sprites[i]->handle, a->sprites[i]);
    } else {
        sprites = hold_sprites(a, &count);
        // A managed atlas goes as it fails, and would take its unmanaged regions, which are to read FAILED, with it.
        if (core_api->resource_managed(a->handle)) a->sprite_count = 0;
    }
    core_api->mutex_unlock(&lock);
    if (!ok) {
        core_api->resource_failed(a->handle, a, "%s", why);
        for (uint32_t i = 0; i < count; i++) fail_sprite(sprites[i], why);
        release_held(sprites, count);
    }
    unref_atlas(a);
}

// Decodes file, a's image, into its texture, with a reference of the caller's to a, given up once it is done.
static void decode_into(atlas *a, cog_bytes file) {
    cog_gfx_image_texture_decode(a->object, file, a->image_desc.mips, (cog_gfx_image_owner){image_decoded, image_done, a});
}

// The unmanaged prebaked atlas handle holds, held, where a loss took its image and the game has not created it again
// since, now taken as created: NULL for any other.
static atlas *take_lost(uint64_t handle) {
    atlas *a = hold_atlas(handle, nullptr);
    if (!a) return nullptr;
    core_api->mutex_lock(&lock);
    bool was_lost = a->lost;
    a->lost = false;
    core_api->mutex_unlock(&lock);
    if (was_lost) return a;
    unref_atlas(a);
    return nullptr;
}

cog_gfx_atlas gfx_atlas_create_image(cog_resource res, cog_bytes file, const cog_gfx_atlas_image_desc *desc) {
    static const char call[] = "gfx_api->atlas_create_image";
    if (!res.id || !cog_gfx_image_file_ok(file, call)) return (cog_gfx_atlas){};
    if (desc && desc->filter > COG_GFX_FILTER_NEAREST) {
        core_api->fail_at_call(call, "desc->filter is no cog_gfx_filter");
        return (cog_gfx_atlas){};
    }
    // A reload's create keeps the atlas, and its regions with it: a lost one loads its image again.
    bool lost;
    atlas *kept = core_api->resource_awaited(res.id, &cog_gfx_atlas_resource, &lost), *again = nullptr;
    if (kept)
        again = core_api->resource_keep(res.id, kept) && lost ? hold_atlas(res.id, nullptr) : nullptr;
    else
        again = take_lost(res.id);
    if (again) decode_into(again, file);
    if (kept || again) return (cog_gfx_atlas){res.id};
    cog_gfx_atlas_image_desc made = desc ? *desc : (cog_gfx_atlas_image_desc){};
    cog_gfx_object *object = cog_gfx_image_texture_new(COG_GFX_TEXTURE_2D_ARRAY, made.linear, file);
    object->kept = true;
    cog_gfx_object_hold(object);
    atlas *a = core_api->alloc(sizeof *a);
    // Its handle's reference, and its image's.
    *a = (atlas){.head = {.texture = {core_api->new_resource_id().id}, .filter = made.filter},
                 .handle = res.id,
                 .object = object,
                 .prebaked = true,
                 .image_desc = made,
                 .refs = 2};
    list_atlas(a);
    if (!cog_gfx_put_part((cog_resource){a->head.texture.id}, &cog_gfx_texture_resource, object, call)) {
        free_atlas(a);
        return (cog_gfx_atlas){};
    }
    // Refused, the atlas is destroyed, and its texture with it, whose decode then only lets it go. Decoded only once the
    // atlas is put, so it is there to be made ready.
    uint64_t handle = core_api->resource_put(res, &cog_gfx_atlas_resource, a, COG_RESOURCE_PENDING, call);
    decode_into(a, file);
    return (cog_gfx_atlas){handle};
}

// The background job item a sprite waits in, inserted into an atlas whose id still loads, from an image or with its
// pixels to make, or a region added to one: returns false while its atlas is still to come, or while images are held,
// then, where its image has no room yet, waits for it in no job (cog_gfx_image_decode_later), then decodes its image, places the sprite, unless placed already, and writes its pixels, made now if they are to be,
// or fails it. Gives up its wait once its handle let it go.
static bool fill(void *payload, uint32_t) {
    sprite *s = payload;
    core_api->mutex_lock(&lock);
    bool gone = s->part.gone;
    core_api->mutex_unlock(&lock);
    if (gone) {
        unref_sprite(s);
        return true;
    }
    if (!s->placed_in) {
        // One gone while the sprite still waits fails the sprite, logged as its failure; where the sprite was destroyed
        // by then, core drops the failure.
        cog_resource_state state;
        atlas *a = hold_atlas(s->atlas, &state);
        if (!a) {
            if (state == COG_RESOURCE_PENDING) return false;
            fail_waiting(s, "it failed, was destroyed, or its id was unloaded");
            return true;
        }
        if (s->region != a->prebaked) {
            const char *why = why_other_kind(a);
            unref_atlas(a);
            fail_waiting(s, why);
            return true;
        }
        if (s->region) {
            add_to(a, s);
            return true;
        }
        if (s->image && __atomic_load_n(&cog_gfx_image_decodes_held, __ATOMIC_ACQUIRE)) {
            unref_atlas(a);
            return false;
        }
        if (s->image && !s->claimed) {
            unref_atlas(a);
            cog_gfx_image_decode_later(&s->claimed, (cog_bytes){s->pixels, s->bytes}, fill, s);
            return true;
        }
        char why[256];
        cog_decoder_answer decoded = s->image ? decode_image(a, s, why, sizeof why) : COG_DECODER_DONE;
        bool placed = decoded == COG_DECODER_DONE && place(a, s, s->bytes, why, sizeof why);
        unref_atlas(a);
        if (decoded == COG_DECODER_WORKING) return false;
        if (!placed) {
            fail_waiting(s, why);
            return true;
        }
    }
    if (s->make) {
        s->pixels = core_api->alloc(s->bytes);
        s->make(s->make_payload, s->pixels);
    }
    // Taken out of s first: the first write gives up the wait's reference, after which s may be gone.
    void *pixels = s->pixels;
    cog_decoded_image *in_browser = s->decoded;
    const uint64_t claimed = s->claimed;
    s->pixels = nullptr;
    s->decoded = nullptr;
    s->claimed = 0;
    write_first(s, pixels, in_browser, claimed);
    core_api->free(pixels);
    return true;
}

// ---- refills after a device loss

// A sprite refilled by a background job item: its image's file, to decode, its transform and its decode, or NULL for
// one whose pixels are made.
typedef struct refilling {
    sprite *s; // held
    cog_bytes file;
    image_transform transform;
    cog_decoded_image *image;
    uint64_t claimed; // of the memory images decode within
} refilling;

// The background job item refilling a sprite after a device loss: its pixels made again, or its image decoded again,
// in its atlas's format and of its size, and written to its place; one of another size, or that fails to decode, fails
// it. Returns false while images are held, or while its decoder is still working. Gives up its reference once done.
static bool refill(void *payload, uint32_t) {
    refilling *r = payload;
    sprite *s = r->s;
    if (r->file.ptr && __atomic_load_n(&cog_gfx_image_decodes_held, __ATOMIC_ACQUIRE)) return false;
    core_api->mutex_lock(&lock);
    bool gone = s->part.gone;
    core_api->mutex_unlock(&lock);
    if (gone) {
        unref_sprite(s);
    } else if (!r->file.ptr) {
        void *pixels = core_api->alloc(s->bytes);
        s->make(s->make_payload, pixels);
        write_first(s, pixels, nullptr, 0);
        core_api->free(pixels);
    } else {
        char why[256];
        cog_decoder_answer decoded =
            decode(s->placed_in, r->file, r->transform, r->image, &r->claimed, why, sizeof why);
        if (decoded == COG_DECODER_WORKING) return false;
        cog_size size = r->image->size;
        if (decoded == COG_DECODER_DONE && (size.w != s->size.w || size.h != s->size.h)) {
            snprintf(why, sizeof why,
                     "its reload's %s {%" PRId32 ", %" PRId32 "}, not the {%" PRId32 ", %" PRId32 "} of its place",
                     r->transform.fn ? "transform gave" : "image is", size.w, size.h, s->size.w, s->size.h);
            decoded = COG_DECODER_BROKEN;
        }
        if (decoded == COG_DECODER_DONE) {
            uint8_t *pixels = cog_gfx_image_take_data(&r->image);
            write_first(s, pixels, r->image, r->claimed);
            r->image = nullptr;
            r->claimed = 0;
            core_api->free(pixels);
        } else {
            // Its first insert's pixels are not this job's to let go of.
            fail_sprite(s, why);
            unref_sprite(s);
        }
    }
    cog_gfx_image_free(r->image);
    cog_gfx_image_return_memory(r->claimed);
    core_api->free((void *)r->file.ptr);
    core_api->free(r);
    return true;
}

// Refills s in a background job item, with file, copied, through transform, or with its pixels made when NULL, holding
// a reference on s.
static void refill_later(sprite *s, cog_bytes file, image_transform transform) {
    refilling *r = core_api->alloc(sizeof *r);
    *r = (refilling){.s = s, .file = file, .transform = transform};
    if (file.ptr) {
        r->file.ptr = memcpy(core_api->alloc(file.size), file.ptr, file.size);
        r->image = cog_gfx_image_new();
    }
    __atomic_add_fetch(&s->refs, 1, __ATOMIC_ACQ_REL);
    if (file.ptr)
        cog_gfx_image_decode_later(&r->claimed, r->file, refill, r);
    else
        core_api->job_release(core_api->job_run(refill, r, 1, COG_JOB_BACKGROUND));
}

// The sprite the handle of res holds, held, where its id's reload has not created into it yet, with whether it is lost:
// NULL for any other.
static sprite *hold_awaited(cog_resource res, bool *lost) {
    sprite *s = core_api->resource_awaited(res.id, &cog_gfx_sprite_resource, lost);
    if (!s) return nullptr;
    // Its id may have failed or been unloaded since. A handle emptied has its sprite destroyed after, under the lock, so
    // one still in its handle under it is there to be held.
    core_api->mutex_lock(&lock);
    bool there = core_api->resource_object(res.id, &cog_gfx_sprite_resource, nullptr, nullptr, nullptr) == s;
    if (there) __atomic_add_fetch(&s->refs, 1, __ATOMIC_ACQ_REL);
    core_api->mutex_unlock(&lock);
    return there ? s : nullptr;
}

// Fails s, a lost region, whose reload inserted pixels or an image into its handle.
static void fail_region_replaced(const sprite *s) {
    core_api->resource_failed(s->handle, s, "its reload inserted pixels where its region of a prebaked atlas was");
}

// A reload's insert of pixels of size into res, whose handle holds s, kept, lost when lost: s is kept, its new pixels
// dropped unless it is lost, when they are written again to its place, or fail it where they are of another size.
// Gives res's handle, or 0 for pixels not of size in the atlas's format, failing call. A lost region is no longer one,
// which fails it.
static uint64_t keep(cog_resource res, sprite *s, bool lost, cog_bytes pixels, cog_size size, const char *call) {
    char why[256];
    bool sized = size.w == s->size.w && size.h == s->size.h;
    if (lost && !s->region && sized && !pixels_fit(s->placed_in, size, pixels.size, why, sizeof why)) {
        core_api->fail_at_call(call, "%s", why);
        return 0;
    }
    // Dropped, as an unloaded id's create is.
    if (!core_api->resource_keep(res.id, s) || !lost) return res.id;
    if (s->region) {
        fail_region_replaced(s);
    } else if (!sized) {
        core_api->resource_failed(res.id, s,
                            "its reload's pixels are {%" PRId32 ", %" PRId32 "}, not the {%" PRId32 ", %" PRId32
                            "} of its place",
                            size.w, size.h, s->size.w, s->size.h);
    } else {
        __atomic_add_fetch(&s->refs, 1, __ATOMIC_ACQ_REL);
        write_first(s, pixels.ptr, nullptr, 0);
    }
    return res.id;
}

// Marks handle's object lost, for its id's reload to bring back, or, unmanaged, PENDING until its atlas's image is.
// Under the lock.
static void lose_part(uint64_t handle, const void *object) {
    if (core_api->resource_managed(handle))
        core_api->resource_lost(handle, object);
    else
        core_api->resource_pending(handle, object);
}

// The image of a, prebaked, went with the device, and a and its regions laid out are lost with it. One not uploaded yet
// goes to the new device as it comes. Under the lock.
static void lose_image(atlas *a) {
    if (!a->uploaded) return;
    a->uploaded = false;
    a->lost = !core_api->resource_managed(a->handle);
    lose_part(a->handle, a);
    for (uint32_t i = 0; i < a->sprite_count; i++)
        if (a->sprites[i]->size.w) lose_part(a->sprites[i]->handle, a->sprites[i]);
}

void cog_gfx_atlases_lose(void) {
    // Every sprite placed and written, held, gathered under the lock and refilled outside it.
    core_api->mutex_lock(&lock);
    uint32_t count = 0;
    for (atlas *a = atlases; a; a = a->next) {
        if (a->prebaked && !a->destroyed) lose_image(a);
        count += a->destroyed ? 0 : a->sprite_count;
    }
    sprite **sprites = core_api->alloc((count ? count : 1) * sizeof *sprites);
    count = 0;
    for (atlas *a = atlases; a; a = a->next) {
        for (uint32_t i = 0; !a->destroyed && i < a->sprite_count; i++) {
            sprite *s = a->sprites[i];
            if (s->part.gone || !s->filled) continue;
            __atomic_add_fetch(&s->refs, 1, __ATOMIC_ACQ_REL);
            sprites[count++] = s;
        }
    }
    core_api->mutex_unlock(&lock);
    for (uint32_t i = 0; i < count; i++) {
        sprite *s = sprites[i];
        // Unmanaged sprites of the game's pixels are the game's to update.
        if (!s->make && !core_api->resource_managed(s->handle)) {
            unref_sprite(s);
            continue;
        }
        // Its updates held until it is refilled, then queued after it.
        core_api->mutex_lock(&lock);
        s->written = false;
        core_api->mutex_unlock(&lock);
        // A managed one is refilled by its id's reload; one whose pixels are made reads PENDING until made again.
        if (s->make) {
            core_api->resource_pending(s->handle, s);
            refill_later(s, (cog_bytes){}, (image_transform){});
        } else {
            core_api->resource_lost(s->handle, s);
        }
        unref_sprite(s);
    }
    core_api->free(sprites);
}

// ---- inserts

// What is wrong with scale as a sprite's, NULL for nothing.
static const char *get_scale_problem(float scale) {
    return scale >= 0 && isfinite(scale) ? nullptr : "below 0 or not finite";
}

// Whether a sprite with desc, a region or one with pixels, may go into atlas, failing call with why if not: its atlas in
// *a, NULL while the atlas's id still loads.
static bool insertable(cog_gfx_atlas atlas, const cog_gfx_sprite_desc *desc, bool region, const char *call,
                       struct atlas **a) {
    if (desc && desc->flags & ~(uint32_t)COG_GFX_SPRITE_WRAP) {
        core_api->fail_at_call(call, "desc->flags 0x%" PRIx32 " has flags no COG_GFX_SPRITE_* names", desc->flags);
        return false;
    }
    const char *problem = desc ? get_scale_problem(desc->scale) : nullptr;
    if (problem) {
        core_api->fail_at_call(call, "desc->scale %g is %s", (double)desc->scale, problem);
        return false;
    }
    cog_resource_state state;
    *a = core_api->resource_object(atlas.id, &cog_gfx_atlas_resource, call, &state, nullptr);
    if (*a && (*a)->prebaked != region) {
        core_api->fail_at_call(call, "%s", why_other_kind(*a));
        return false;
    }
    // A stale atlas failed the call; one of an id not loaded does nothing.
    return *a || state == COG_RESOURCE_PENDING;
}

// Puts s, holding its handle's reference and its write's or its wait's, into res with put, and gives its handle, or 0
// when refused; then writes its pixels when it is placed with them, and otherwise waits in a background job item.
static uint64_t put_sprite(cog_resource res, sprite *s, const void *pixels, put_fn put, const char *call) {
    // Refused, the sprite is destroyed, giving up its handle's reference.
    uint64_t handle = put(res, &cog_gfx_sprite_resource, s, COG_RESOURCE_PENDING, call);
    if (!handle) {
        unref_sprite(s);
        return 0;
    }
    tell_texts(s);
    if (s->placed_in && !s->make)
        write_first(s, pixels, nullptr, 0);
    else if (s->image && core_api->resource_object(s->atlas, &cog_gfx_atlas_resource, nullptr, nullptr, nullptr))
        cog_gfx_image_decode_later(&s->claimed, (cog_bytes){s->pixels, s->bytes}, fill, s);
    else
        core_api->job_release(core_api->job_run(fill, s, 1, COG_JOB_BACKGROUND));
    return handle;
}

// Inserts a sprite of size into atlas, put with put, from pixels, or with its pixels to come from make, which is called
// once whatever happens; fails call where it is refused.
static cog_gfx_sprite insert(cog_resource res, cog_gfx_atlas atlas, cog_bytes pixels, cog_size size,
                             const cog_gfx_sprite_desc *desc, cog_gfx_sprite_make_fn make, void *make_payload,
                             put_fn put, const char *call) {
    bool ok = res.id && atlas.id && platform_api->size_ok(call, size);
    if (ok && !make && !pixels.ptr) {
        core_api->fail_at_call(call, "pixels.ptr is NULL");
        ok = false;
    }
    struct atlas *a;
    if (!ok || !insertable(atlas, desc, false, call, &a)) {
        if (make) make(make_payload, nullptr);
        return (cog_gfx_sprite){};
    }
    // A reload's insert into a sprite it keeps takes no new place.
    bool lost;
    sprite *kept = make ? nullptr : hold_awaited(res, &lost);
    if (kept) {
        uint64_t handle = keep(res, kept, lost, pixels, size, call);
        unref_sprite(kept);
        return (cog_gfx_sprite){handle};
    }
    sprite *s = core_api->alloc(sizeof *s);
    *s = (sprite){.handle = res.id, .atlas = atlas.id, .desc = desc ? *desc : (cog_gfx_sprite_desc){},
                  .bytes = pixels.size, .make = make, .make_payload = make_payload, .refs = 2};
    char why[256];
    if (!set_size(s, size, why, sizeof why) || (a && !place(a, s, pixels.size, why, sizeof why))) {
        core_api->fail_at_call(call, "%s", why);
        s->refs = 1;
        unref_sprite(s);
        return (cog_gfx_sprite){};
    }
    // Pixels given for an atlas whose id still loads wait with the sprite until it is placed.
    if (!a && !make) s->pixels = memcpy(core_api->alloc(pixels.size), pixels.ptr, pixels.size);
    return (cog_gfx_sprite){put_sprite(res, s, pixels.ptr, put, call)};
}

cog_gfx_sprite gfx_atlas_insert(cog_resource res, cog_gfx_atlas atlas, cog_bytes pixels, cog_size size,
                                const cog_gfx_sprite_desc *desc) {
    return insert(res, atlas, pixels, size, desc, nullptr, nullptr, core_api->resource_put, "gfx_api->atlas_insert");
}

cog_gfx_sprite cog_gfx_atlas_insert_part(cog_resource res, cog_gfx_atlas atlas, cog_size size,
                                         const cog_gfx_sprite_desc *desc, cog_gfx_sprite_make_fn make, void *payload,
                                         const char *call) {
    return insert(res, atlas, (cog_bytes){}, size, desc, make, payload, core_api->resource_put_part, call);
}

// Inserts a sprite from file, an image, into atlas, through transform where it has one; fails call where it is refused.
static cog_gfx_sprite insert_image(cog_resource res, cog_gfx_atlas atlas, cog_bytes file, image_transform transform,
                                   const cog_gfx_sprite_desc *desc, const char *call) {
    struct atlas *a;
    if (!res.id || !atlas.id || !cog_gfx_image_file_ok(file, call) || !insertable(atlas, desc, false, call, &a))
        return (cog_gfx_sprite){};
    if (a && !transform.fn && !takes_images(a->format)) {
        char why[160];
        refuses_images(a->format, why, sizeof why);
        core_api->fail_at_call(call, "%s", why);
        return (cog_gfx_sprite){};
    }
    bool lost;
    sprite *kept = hold_awaited(res, &lost);
    // A reload's insert into a sprite it keeps takes no new place: a lost one decodes its image again.
    if (kept) {
        if (core_api->resource_keep(res.id, kept) && lost) {
            if (kept->region)
                fail_region_replaced(kept);
            else
                refill_later(kept, file, transform);
        }
        unref_sprite(kept);
        return (cog_gfx_sprite){res.id};
    }
    sprite *s = core_api->alloc(sizeof *s);
    // Its size is known once its file has decoded, in the background job item it waits in.
    *s = (sprite){.handle = res.id, .atlas = atlas.id, .desc = desc ? *desc : (cog_gfx_sprite_desc){},
                  .pixels = memcpy(core_api->alloc(file.size), file.ptr, file.size), .bytes = file.size, .image = true,
                  .transform = transform, .decoded = cog_gfx_image_new(), .refs = 2};
    return (cog_gfx_sprite){put_sprite(res, s, nullptr, core_api->resource_put, call)};
}

cog_gfx_sprite gfx_atlas_insert_image(cog_resource res, cog_gfx_atlas atlas, cog_bytes file,
                                      const cog_gfx_sprite_desc *desc) {
    return insert_image(res, atlas, file, (image_transform){}, desc, "gfx_api->atlas_insert_image");
}

cog_gfx_sprite gfx_atlas_insert_image_transformed(cog_resource res, cog_gfx_atlas atlas, cog_bytes file,
                                                  cog_gfx_image_transform_fn transform, void *payload,
                                                  const cog_gfx_sprite_desc *desc) {
    static const char call[] = "gfx_api->atlas_insert_image_transformed";
    if (!transform) {
        core_api->fail_at_call(call, "transform is NULL");
        return (cog_gfx_sprite){};
    }
    return insert_image(res, atlas, file, (image_transform){transform, payload}, desc, call);
}

// A reload's region of atlas at rect into s's handle, which held s, lost, now kept: READY once the atlas's image is
// back, or failed where it is not the region s is.
static void restore_region(sprite *s, cog_gfx_atlas atlas, cog_rect rect) {
    core_api->mutex_lock(&lock);
    bool same = s->region && s->atlas == atlas.id && !memcmp(&s->rect, &rect, sizeof rect);
    bool failed = same && (s->placed_in->failed || s->placed_in->destroyed);
    if (same && s->placed_in->uploaded) core_api->resource_ready(s->handle, s);
    core_api->mutex_unlock(&lock);
    if (failed)
        fail_sprite(s, "the atlas failed");
    else if (!same)
        fail_sprite(s, "its reload added a region of another rect or atlas than it had");
}

cog_gfx_sprite gfx_atlas_add_region(cog_resource res, cog_gfx_atlas atlas, cog_rect rect,
                                    const cog_gfx_sprite_desc *desc) {
    static const char call[] = "gfx_api->atlas_add_region";
    if (!res.id || !atlas.id) return (cog_gfx_sprite){};
    if (floorf(rect.x) != rect.x || floorf(rect.y) != rect.y || floorf(rect.w) != rect.w || floorf(rect.h) != rect.h ||
        rect.w < 1 || rect.h < 1) {
        core_api->fail_at_call(call, "rect {%g, %g, %g, %g} is not whole pixels, of at least 1 a side", (double)rect.x,
                               (double)rect.y, (double)rect.w, (double)rect.h);
        return (cog_gfx_sprite){};
    }
    struct atlas *a;
    if (!insertable(atlas, desc, true, call, &a)) return (cog_gfx_sprite){};
    bool lost;
    sprite *kept = hold_awaited(res, &lost);
    if (kept) {
        if (core_api->resource_keep(res.id, kept) && lost) restore_region(kept, atlas, rect);
        unref_sprite(kept);
        return (cog_gfx_sprite){res.id};
    }
    sprite *s = core_api->alloc(sizeof *s);
    *s = (sprite){.handle = res.id, .atlas = atlas.id, .region = true, .rect = rect,
                  .desc = desc ? *desc : (cog_gfx_sprite_desc){}, .refs = 2};
    if (!core_api->resource_put(res, &cog_gfx_sprite_resource, s, COG_RESOURCE_PENDING, call)) {
        unref_sprite(s);
        return (cog_gfx_sprite){};
    }
    a = hold_atlas(atlas.id, nullptr);
    if (a) {
        add_to(a, s);
    } else {
        // Its atlas's id still loads, or it has gone since, which fails it there.
        tell_texts(s);
        core_api->job_release(core_api->job_run(fill, s, 1, COG_JOB_BACKGROUND));
    }
    return (cog_gfx_sprite){res.id};
}

cog_gfx_sprite gfx_sprite_get(const char *id) {
    cog_gfx_embed_defaults();
    return (cog_gfx_sprite){core_api->resource_get(id, &cog_gfx_sprite_resource, "gfx_api->sprite_get", nullptr).id};
}

// Holds an update of pixels, copied, for s until its first write is queued. Under the lock.
static void hold(sprite *s, cog_bytes pixels) {
    if (s->update_count == s->update_capacity) {
        s->update_capacity = s->update_capacity ? s->update_capacity * 2 : 4;
        s->updates = core_api->realloc(s->updates, s->update_capacity * sizeof *s->updates);
    }
    void *copy = memcpy(core_api->alloc(pixels.size ? pixels.size : 1), pixels.ptr, pixels.size);
    s->updates[s->update_count++] = (held){copy, pixels.size};
}

void gfx_sprite_update(cog_gfx_sprite sprite, cog_bytes pixels) {
    cog_resource_state state;
    struct sprite *s = core_api->resource_object(sprite.id, &cog_gfx_sprite_resource, "gfx_api->sprite_update", &state, nullptr);
    // One that failed takes no pixels.
    if (!s || state == COG_RESOURCE_FAILED) return;
    if (s->region) {
        core_api->fail_at_call("gfx_api->sprite_update",
                               "the sprite is a region of a prebaked atlas, whose pixels never change");
        return;
    }
    if (!pixels.ptr) {
        core_api->fail_at_call("gfx_api->sprite_update", "pixels.ptr is NULL");
        return;
    }
    char why[256] = "";
    core_api->mutex_lock(&lock);
    // A sprite not placed yet has its pixels checked once it is: its image may still decode, or its atlas still load.
    bool takes = !s->part.gone && (!s->placed_in || pixels_fit(s->placed_in, s->size, pixels.size, why, sizeof why));
    bool now = takes && s->written;
    if (now)
        __atomic_add_fetch(&s->refs, 1, __ATOMIC_ACQ_REL);
    else if (takes)
        hold(s, pixels);
    core_api->mutex_unlock(&lock);
    if (*why) core_api->fail_at_call("gfx_api->sprite_update", "%s", why);
    if (now) write_pixels(s, pixels.ptr, nullptr, 0, update_written);
}

void gfx_sprite_destroy(cog_gfx_sprite sprite) {
    core_api->resource_destroy(sprite.id, &cog_gfx_sprite_resource, "gfx_api->sprite_destroy");
}

// s's info. Under the lock.
static cog_gfx_sprite_info info_of(const sprite *s) {
    cog_gfx_sprite_info info = {.atlas = {s->atlas}, .size = s->size, .design_size = s->design_size, .desc = s->desc};
    // A region is in its atlas before it is laid out.
    if (s->placed_in && s->size.w) {
        const atlas *a = s->placed_in;
        float w = (float)(a->prebaked ? a->image_size.w : a->pages.cells.page_size),
              h = (float)(a->prebaked ? a->image_size.h : a->pages.cells.page_size);
        info.layer = s->layer;
        info.uv = (cog_rect){s->x / w, s->y / h, s->size.w / w, s->size.h / h};
    }
    return info;
}

cog_gfx_sprite_info cog_gfx_sprite_read(cog_gfx_sprite sprite, const char *call, cog_resource_state *state) {
    const struct sprite *s = core_api->resource_object(sprite.id, &cog_gfx_sprite_resource, call, state, nullptr);
    if (!s) return (cog_gfx_sprite_info){};
    core_api->mutex_lock(&lock);
    cog_gfx_sprite_info info = info_of(s);
    core_api->mutex_unlock(&lock);
    return info;
}

cog_gfx_sprite_info gfx_sprite_get_info(cog_gfx_sprite sprite) {
    return cog_gfx_sprite_read(sprite, "gfx_api->sprite_get_info", nullptr);
}

static void read_scale(cog_json *in, void *desc) {
    const float scale = cog_json_read_float(in);
    const char *problem = get_scale_problem(scale);
    if (problem) cog_json_fail(in, "scale is %s", problem);
    ((cog_gfx_sprite_desc *)desc)->scale = scale;
}

// Reads the array due, of count numbers, into numbers, a problem where it has more or fewer.
static void read_numbers(cog_json *in, const char *name, float *numbers, uint32_t count) {
    uint32_t given = 0;
    cog_json_begin_array(in);
    for (; cog_json_take_item(in); given++) {
        const float number = cog_json_read_float(in);
        if (given < count) numbers[given] = number;
    }
    if (given != count) cog_json_fail(in, "%s has %" PRIu32 " numbers, not %" PRIu32, name, given, count);
}

static void read_pivot(cog_json *in, void *desc) {
    float at[2] = {};
    read_numbers(in, "pivot", at, 2);
    ((cog_gfx_sprite_desc *)desc)->pivot = (cog_vec2){at[0], at[1]};
}

static void read_nine_slice(cog_json *in, void *desc) {
    float from[4] = {};
    read_numbers(in, "nine_slice", from, 4);
    ((cog_gfx_sprite_desc *)desc)->nine_slice = (cog_insets){from[0], from[1], from[2], from[3]};
}

static void read_wrap(cog_json *in, void *desc) {
    uint32_t *flags = &((cog_gfx_sprite_desc *)desc)->flags;
    *flags = cog_json_read_bool(in) ? *flags | COG_GFX_SPRITE_WRAP : *flags & ~COG_GFX_SPRITE_WRAP;
}

bool gfx_sprite_read_traits(cog_resource res, const char *path, cog_bytes traits, cog_gfx_sprite_desc *desc) {
    // A texture's are read by its own reader, gfx_image_read_traits.
    static const cog_trait known[] = {
        {"scale", read_scale}, {"pivot", read_pivot}, {"nine_slice", read_nine_slice}, {"wrap", read_wrap},
        {"linear"}, {"mips"},
    };
    return cog_traits_read("gfx_api->sprite_read_traits", res, path, traits, known, sizeof known / sizeof *known, desc);
}

cog_resource_state gfx_sprite_get_state(cog_gfx_sprite sprite) {
    cog_resource_state state;
    core_api->resource_object(sprite.id, &cog_gfx_sprite_resource, "gfx_api->sprite_get_state", &state, nullptr);
    return state;
}
