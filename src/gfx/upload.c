// Buffers', textures' and samplers' uploads, and writes into textures: an object put into its handle from any thread,
// its GPU object made on the main thread at step 2 of the next frame, or at once inside the render callback, and
// released there once its handle lets it go; a write runs there too, after the uploads queued before it
// (architecture.md, Graphics, Resources and Threading; gfx.h).
//
// An object has two references: its handle's, which its type's destroy gives up through its release, and its upload's,
// and one more for each cog_gfx_object_hold, as each write queued into it holds. Uploads, writes and releases run on
// the main thread, at once inside the render callback and otherwise in the order they were queued, so a release first,
// as when a refused or dropped create destroyed the object inside its put, leaves the upload nothing to make.
// The last to give up its reference frees the object. Uploads and writes that find no device yet wait, in order, until
// it opens.
//
// A texture's update into a handle holding no texture yet while its id loads, or whose id reloads and has not created
// into it yet, is held, under the held lock, until a create puts into that handle; the put takes the same lock, so an
// update either finds the texture, and its write queues after the upload, or is held and queued by the put after it.
// An image texture's updates are held the same way while its file decodes, and queued once it has, after its upload
// and its mips. A generation of mips is queued and held as an update is. The layers layer_mips writes land on have
// their mips generated once a frame, however many writes land on each.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"

#include <inttypes.h>
#include <string.h>

// An upload or a write.
typedef struct work {
    cog_gfx_object *upload; // NULL for a write
    cog_gfx_write *write;
} work;

// The uploads and writes waiting for the device, in order: the main thread's.
static struct {
    work *items;
    uint32_t count, capacity;
} waiting;

cog_gfx_object *cog_gfx_object_new(cog_gfx_kind kind, const void *data, size_t size) {
    cog_gfx_object *object = cog_alloc(sizeof *object);
    *object = (cog_gfx_object){.kind = kind, .size = size, .refs = 2};
    if (data) object->data = memcpy(cog_alloc(size), data, size);
    return object;
}

static void free_data(cog_gfx_object *object) {
    cog_free((void *)object->data);
    object->data = nullptr;
}

void cog_gfx_object_hold(cog_gfx_object *object) {
    __atomic_add_fetch(&object->refs, 1, __ATOMIC_ACQ_REL);
}

void cog_gfx_object_drop(cog_gfx_object *object) {
    if (__atomic_sub_fetch(&object->refs, 1, __ATOMIC_ACQ_REL)) return;
    free_data(object);
    cog_free(object);
}

// Makes object's GPU object, unless its handle let it go, and gives up the upload's reference. The main thread's.
static void upload(cog_gfx_object *object) {
    if (!object->released) {
        char why[cog_gfx_why_size];
        if (cog_gfx_make(object, why))
            cog_resource_ready(object->handle, object);
        else
            cog_resource_failed(object->handle, object, "%s", why);
    }
    free_data(object);
    cog_gfx_object_drop(object);
}

// The textures with layers written by layer_mips writes since their mips were last generated, each held, with those
// layers a bit each: the main thread's.
typedef struct written {
    cog_gfx_object *texture;
    uint64_t layers[cog_gfx_max_pages / 64];
} written;

static struct {
    written *items;
    uint32_t count, capacity;
} written_mips;

uint32_t cog_gfx_layer_mips_generated[cog_gfx_max_pages];

// Notes texture's layer as written, its mips to be generated with the frame. The main thread's.
static void note_written(cog_gfx_object *texture, uint32_t layer) {
    if (texture->texture.mips < 2) return;
    written *w = nullptr;
    for (uint32_t i = 0; i < written_mips.count && !w; i++)
        if (written_mips.items[i].texture == texture) w = &written_mips.items[i];
    if (!w) {
        if (written_mips.count == written_mips.capacity) {
            written_mips.capacity = written_mips.capacity ? written_mips.capacity * 2 : 8;
            written_mips.items = cog_realloc(written_mips.items, written_mips.capacity * sizeof *written_mips.items);
        }
        w = &written_mips.items[written_mips.count++];
        *w = (written){.texture = texture};
        cog_gfx_object_hold(texture);
    }
    w->layers[layer / 64] |= 1ull << (layer % 64);
}

static bool has_layer(const written *w, uint32_t layer) {
    return layer < cog_gfx_max_pages && w->layers[layer / 64] >> (layer % 64) & 1;
}

void cog_gfx_generate_written_mips(void) {
    for (uint32_t i = 0; i < written_mips.count; i++) {
        written *w = &written_mips.items[i];
        // Each run of layers written in one generation; none for a texture let go since, no longer made.
        for (uint32_t layer = 0; w->texture->gpu && layer < cog_gfx_max_pages; layer++) {
            if (!has_layer(w, layer)) continue;
            uint32_t end = layer + 1;
            while (has_layer(w, end)) end++;
            char why[cog_gfx_why_size];
            if (cog_gfx_generate_mips(w->texture, layer, end - layer, why))
                for (uint32_t counted = layer; counted < end; counted++) cog_gfx_layer_mips_generated[counted]++;
            else
                cog_fail_later("texture 0x%016" PRIx64 ": the mips of layers %" PRIu32 " to %" PRIu32 ": %s",
                               w->texture->handle, layer, end - 1, why);
            layer = end;
        }
        cog_gfx_object_drop(w->texture);
    }
    written_mips.count = 0;
}

// Writes into write's texture, if made, grown first to the layers it now has, tells done how it went, and frees the
// write. The main thread's.
static void run_write(cog_gfx_write *write) {
    char why[cog_gfx_why_size] = "its texture was not made";
    cog_gfx_object *texture = write->texture;
    bool ok = texture->gpu && cog_gfx_grow_texture(texture, why) &&
              (write->mips ? cog_gfx_generate_mips(texture, 0, cog_gfx_mip_layers(&texture->texture, 0), why)
                           : !write->data || cog_gfx_write_texture(write, why));
    if (ok && write->layer_mips) note_written(texture, write->layer);
    write->done(write->payload, ok, why);
    cog_gfx_object_drop(texture);
    cog_free((void *)write->data);
    cog_free(write);
}

static void run(work w) {
    if (w.upload)
        upload(w.upload);
    else
        run_write(w.write);
}

static void run_or_wait(work w) {
    if (cog_gfx_has_device()) {
        run(w);
        return;
    }
    if (waiting.count == waiting.capacity) {
        waiting.capacity = waiting.capacity ? waiting.capacity * 2 : 16;
        waiting.items = cog_realloc(waiting.items, waiting.capacity * sizeof *waiting.items);
    }
    waiting.items[waiting.count++] = w;
}

// The pointer on_main was given, from the bytes it copied.
static void *pointer_at(const void *data) {
    void *pointer;
    memcpy(&pointer, data, sizeof pointer);
    return pointer;
}

static void upload_queued(void *data) {
    run_or_wait((work){.upload = pointer_at(data)});
}

static void write_queued(void *data) {
    run_or_wait((work){.write = pointer_at(data)});
}

void cog_gfx_upload_waiting(void) {
    for (uint32_t i = 0; i < waiting.count; i++) run(waiting.items[i]);
    cog_free(waiting.items);
    waiting.items = nullptr;
    waiting.count = waiting.capacity = 0;
}

// Runs fn with pointer on the main thread: at once inside the render callback, else at step 2 of the next frame, after
// the work queued before it.
static void on_main(void (*fn)(void *data), void *pointer) {
    if (cog_gfx_rendering())
        fn(&pointer);
    else
        cog_loop_queue(fn, &pointer, sizeof pointer);
}

// An update held for its texture's create: the handle it was given, its region and its data, copied; or a
// generation of mips.
typedef struct held {
    uint64_t handle;
    cog_gfx_texture_region region;
    void *data;
    size_t bytes;
    bool mips;
} held;

// The updates held, in the order they were given.
static struct {
    cog_mutex lock;
    held *items;
    uint32_t count, capacity;
} holding;

// The call an update or a generation of mips was queued by, in messages.
static const char *call_of(bool mips) {
    return mips ? "cog_gfx_texture_generate_mips" : "cog_gfx_texture_update";
}

// An update or a generation of mips has run: one into a texture made that the device refused is logged; one into a
// texture not made, which failed, does nothing.
static void updated(const cog_gfx_object *texture, bool mips, bool ok, const char *why) {
    if (!ok && texture->gpu) cog_fail_later("%s: texture 0x%016" PRIx64 ": %s", call_of(mips), texture->handle, why);
}

static void data_written(void *payload, bool ok, const char *why) {
    updated(payload, false, ok, why);
}

static void mips_made(void *payload, bool ok, const char *why) {
    updated(payload, true, ok, why);
}

// Resolves a change into a texture of shape: write's region for an update of bytes, NULL region and 0 bytes for a
// generation of mips, as cog_gfx_write_resolve and cog_gfx_mips_generated tell.
static bool change_resolve(const cog_gfx_texture_shape *shape, const cog_gfx_texture_region *region, size_t bytes,
                           bool mips, cog_gfx_write *write, char *why, size_t why_size) {
    if (!mips) return cog_gfx_write_resolve(shape, region, bytes, write, why, why_size);
    write->mips = true;
    return cog_gfx_mips_generated(shape, why, why_size);
}

// Queues write, holding its texture, with a copy of its data, or its data itself when not copy.
static void queue(const cog_gfx_write *write, bool copy) {
    cog_gfx_write *queued = cog_alloc(sizeof *queued);
    *queued = *write;
    if (write->data && copy) queued->data = memcpy(cog_alloc(write->bytes), write->data, write->bytes);
    cog_gfx_object_hold(write->texture);
    on_main(write_queued, queued);
}

// Queues write, resolved, of data, which it takes, or of mips, into texture.
static void queue_update(cog_gfx_object *texture, cog_gfx_write *write, void *data, size_t bytes) {
    write->texture = texture;
    write->data = data;
    write->bytes = bytes;
    write->done = write->mips ? mips_made : data_written;
    write->payload = texture;
    queue(write, false);
}

// Queues the updates held for handle, which now holds what a create put, after its upload, or drops them where it
// holds no texture; logs those its texture refuses. An image texture still decoding keeps them. Under the held lock.
static void queue_held(uint64_t handle) {
    if (!holding.count) return;
    cog_gfx_object *texture = cog_resource_object(handle, &cog_gfx_texture_resource, nullptr, nullptr, nullptr);
    if (texture && texture->decoding) return;
    uint32_t kept = 0;
    for (uint32_t i = 0; i < holding.count; i++) {
        held *h = &holding.items[i];
        if (h->handle != handle) {
            holding.items[kept++] = *h;
            continue;
        }
        cog_gfx_write write = {};
        char why[cog_gfx_why_size];
        if (texture && change_resolve(&texture->texture, &h->region, h->bytes, h->mips, &write, why, sizeof why)) {
            queue_update(texture, &write, h->data, h->bytes);
            continue;
        }
        if (texture) cog_fail_later("%s: texture 0x%016" PRIx64 ": %s", call_of(h->mips), handle, why);
        cog_free(h->data);
    }
    holding.count = kept;
}

// Drops the updates held for handle. Under the held lock.
static void drop_held(uint64_t handle) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < holding.count; i++) {
        if (holding.items[i].handle == handle)
            cog_free(holding.items[i].data);
        else
            holding.items[kept++] = holding.items[i];
    }
    holding.count = kept;
}

// Drops the updates held for handles that will take none: no longer loading, reloading nor decoding, their ids
// unloaded or failed. Under the held lock.
static void drop_abandoned(void) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < holding.count; i++) {
        held *h = &holding.items[i];
        cog_resource_state state;
        bool reloading;
        cog_gfx_object *object = cog_resource_object(h->handle, &cog_gfx_texture_resource, nullptr, &state, &reloading);
        if (object ? reloading || object->decoding : state == COG_RESOURCE_PENDING)
            holding.items[kept++] = *h;
        else
            cog_free(h->data);
    }
    holding.count = kept;
}

// Holds an update of data, which it takes, or a generation of mips, for handle; the abandoned ones are dropped only
// when the list is full. Under the held lock.
static void hold(uint64_t handle, const cog_gfx_texture_region *region, void *data, size_t bytes, bool mips) {
    if (holding.count == holding.capacity) drop_abandoned();
    if (holding.count == holding.capacity) {
        holding.capacity = holding.capacity ? holding.capacity * 2 : 16;
        holding.items = cog_realloc(holding.items, holding.capacity * sizeof *holding.items);
    }
    holding.items[holding.count++] = (held){
        .handle = handle,
        .region = region ? *region : (cog_gfx_texture_region){},
        .data = data,
        .bytes = bytes,
        .mips = mips,
    };
}

// Queues or holds the update of data, or with mips the generation of mips, into texture handle.
static void queue_change(uint64_t handle, const cog_gfx_texture_region *region, cog_bytes data, bool mips,
                         const char *call) {
    cog_resource_state state;
    bool reloading;
    char why[cog_gfx_why_size] = "";
    // Copied before the lock, so no update waits on another's copy.
    void *copy = mips ? nullptr : memcpy(cog_alloc(data.size ? data.size : 1), data.ptr, data.size);
    cog_mutex_lock(&holding.lock);
    cog_gfx_object *texture = cog_resource_object(handle, &cog_gfx_texture_resource, call, &state, &reloading);
    bool waits = texture ? reloading || texture->decoding : state == COG_RESOURCE_PENDING;
    cog_gfx_write write = {};
    // A texture reloading is checked against what it was: its reload is expected to make it again alike. An image
    // still decoding has no shape to check against yet.
    bool fits = !texture || texture->decoding ||
                change_resolve(&texture->texture, region, data.size, mips, &write, why, sizeof why);
    bool taken = fits && (texture || waits);
    if (taken && !waits)
        queue_update(texture, &write, copy, data.size);
    else if (taken)
        hold(handle, region, copy, data.size, mips);
    cog_mutex_unlock(&holding.lock);
    if (!taken) cog_free(copy);
    if (!fits) cog_fail_at_call(call, "%s", why);
}

void cog_gfx_queue_update(uint64_t handle, const cog_gfx_texture_region *region, cog_bytes data, const char *call) {
    queue_change(handle, region, data, false, call);
}

void cog_gfx_queue_mips(uint64_t handle, const char *call) {
    queue_change(handle, nullptr, (cog_bytes){}, true, call);
}

// Puts object into res with put, and queues its upload, then the updates held for res.
static uint64_t put_with(uint64_t (*put)(cog_resource, const cog_resource_type *, void *, cog_resource_state,
                                         const char *),
                         cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call) {
    object->handle = res.id;
    cog_mutex_lock(&holding.lock);
    uint64_t handle = put(res, type, object, COG_RESOURCE_PENDING, call);
    // An image's upload is queued once it has decoded.
    if (handle && !object->decoding) on_main(upload_queued, object);
    queue_held(res.id);
    cog_mutex_unlock(&holding.lock);
    // Refused: the object's release is under way already, and no upload follows it.
    if (!handle) cog_gfx_object_drop(object);
    return handle;
}

uint64_t cog_gfx_put(cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call) {
    return put_with(cog_resource_put, res, type, object, call);
}

uint64_t cog_gfx_put_part(cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call) {
    return put_with(cog_resource_put_part, res, type, object, call);
}

// A decoded image's pixels, which the main thread gives its texture, since only the main thread lets a texture's data
// go.
typedef struct landed {
    cog_gfx_object *texture;
    uint8_t *pixels;
    size_t bytes;
} landed;

// Uploads an image texture with its pixels, then generates its mips, each as soon as the device can.
static void image_queued(void *data) {
    landed *l = pointer_at(data);
    cog_gfx_object *texture = l->texture;
    texture->data = l->pixels;
    texture->size = l->bytes;
    cog_free(l);
    cog_gfx_write *mips = cog_alloc(sizeof *mips);
    *mips = (cog_gfx_write){.texture = texture, .mips = true, .done = mips_made, .payload = texture};
    cog_gfx_object_hold(texture);
    run_or_wait((work){.upload = texture});
    run_or_wait((work){.write = mips});
}

void cog_gfx_image_decoded(cog_gfx_object *texture, cog_gfx_image image) {
    landed *l = cog_alloc(sizeof *l);
    *l = (landed){texture, image.pixels, (size_t)image.size.w * (size_t)image.size.h * 4};
    cog_mutex_lock(&holding.lock);
    texture->texture.size = image.size;
    texture->texture.mips = cog_gfx_full_chain((uint32_t)(image.size.w > image.size.h ? image.size.w : image.size.h));
    texture->decoding = false;
    on_main(image_queued, l);
    queue_held(texture->handle);
    cog_mutex_unlock(&holding.lock);
}

void cog_gfx_image_failed(cog_gfx_object *texture, const char *why) {
    // Failed first, so no update finds it decoded with no shape.
    cog_resource_failed(texture->handle, texture, "%s", why);
    cog_mutex_lock(&holding.lock);
    texture->decoding = false;
    drop_held(texture->handle);
    cog_mutex_unlock(&holding.lock);
    cog_gfx_object_drop(texture);
}

void cog_gfx_queue_write(const cog_gfx_write *write) {
    queue(write, true);
}

void cog_gfx_queue_write_taking(const cog_gfx_write *write) {
    queue(write, false);
}

static void release_queued(void *data) {
    cog_gfx_object *object = pointer_at(data);
    object->released = true;
    cog_gfx_unmake(object);
    // An upload still waiting for the device needs its data no more.
    free_data(object);
    cog_gfx_object_drop(object);
}

void cog_gfx_release(void *object) {
    on_main(release_queued, object);
}
