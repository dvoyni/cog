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
// it opens. A made object is listed for a device loss until its release, and a loss unmakes it and marks it lost.
//
// A texture's update into a handle holding no texture yet while its id loads, or whose id reloads and has not created
// into it yet, is held, under the held lock, until a create puts into that handle; the put takes the same lock, so an
// update either finds the texture, and its write queues after the upload, or is held and queued by the put after it.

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

// A device loss's release.
static void unmake(void *object) {
    cog_gfx_unmake(object);
}

// Makes object's GPU object, unless its handle let it go, listing it for a device loss, and gives up the upload's
// reference. The main thread's.
static void upload(cog_gfx_object *object) {
    if (!object->released) {
        char why[cog_gfx_why_size];
        if (cog_gfx_make(object, why)) {
            cog_gfx_made_add(&object->made, object->handle, object, unmake);
            cog_resource_ready(object->handle, object);
        } else {
            cog_resource_failed(object->handle, object, "%s", why);
        }
    }
    free_data(object);
    cog_gfx_object_drop(object);
}

// Writes into write's texture, if made, grown first to the layers it now has, tells done how it went, and frees the
// write. The main thread's.
static void run_write(cog_gfx_write *write) {
    char why[cog_gfx_why_size] = "its texture was not made";
    bool ok = write->texture->gpu && cog_gfx_grow_texture(write->texture, why) &&
              (!write->data || cog_gfx_write_texture(write, why));
    write->done(write->payload, ok, why);
    cog_gfx_object_drop(write->texture);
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

// An update held for its texture's create: the handle it was given, its region and its data, copied.
typedef struct held {
    uint64_t handle;
    cog_gfx_texture_region region;
    void *data;
    size_t bytes;
} held;

// The updates held, in the order they were given.
static struct {
    cog_mutex lock;
    held *items;
    uint32_t count, capacity;
} holding;

// An update has run: one into a texture made that the device refused is logged; one into a texture not made, which
// failed, does nothing.
static void updated(void *payload, bool ok, const char *why) {
    const cog_gfx_object *texture = payload;
    if (!ok && texture->gpu) cog_fail_later("cog_gfx_texture_update: texture 0x%016" PRIx64 ": %s", texture->handle, why);
}

// Queues write, holding its texture, with a copy of its data, or its data itself when not copy.
static void queue(const cog_gfx_write *write, bool copy) {
    cog_gfx_write *queued = cog_alloc(sizeof *queued);
    *queued = *write;
    if (write->data && copy) queued->data = memcpy(cog_alloc(write->bytes), write->data, write->bytes);
    cog_gfx_object_hold(write->texture);
    on_main(write_queued, queued);
}

// Queues the write of data, which it takes, into texture's region, resolved.
static void queue_update(cog_gfx_object *texture, cog_gfx_write *write, void *data, size_t bytes) {
    write->texture = texture;
    write->data = data;
    write->bytes = bytes;
    write->done = updated;
    write->payload = texture;
    queue(write, false);
}

// Queues the updates held for handle, which now holds what a create put, after its upload, or drops them where it
// holds no texture; logs those its texture refuses. Under the held lock.
static void queue_held(uint64_t handle) {
    if (!holding.count) return;
    cog_gfx_object *texture = cog_resource_object(handle, &cog_gfx_texture_resource, nullptr, nullptr, nullptr);
    uint32_t kept = 0;
    for (uint32_t i = 0; i < holding.count; i++) {
        held *h = &holding.items[i];
        if (h->handle != handle) {
            holding.items[kept++] = *h;
            continue;
        }
        cog_gfx_write write = {};
        char why[cog_gfx_why_size];
        if (texture && cog_gfx_write_resolve(&texture->texture, &h->region, h->bytes, &write, why, sizeof why)) {
            queue_update(texture, &write, h->data, h->bytes);
            continue;
        }
        if (texture) cog_fail_later("cog_gfx_texture_update: texture 0x%016" PRIx64 ": %s", handle, why);
        cog_free(h->data);
    }
    holding.count = kept;
}

// Drops the updates held for handles that will take none: no longer loading nor reloading, their ids unloaded or
// failed. Under the held lock.
static void drop_abandoned(void) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < holding.count; i++) {
        held *h = &holding.items[i];
        cog_resource_state state;
        bool reloading;
        void *object = cog_resource_object(h->handle, &cog_gfx_texture_resource, nullptr, &state, &reloading);
        if (object ? reloading : state == COG_RESOURCE_PENDING)
            holding.items[kept++] = *h;
        else
            cog_free(h->data);
    }
    holding.count = kept;
}

// Holds an update of data, which it takes, for handle; the abandoned ones are dropped only when the list is full.
// Under the held lock.
static void hold(uint64_t handle, const cog_gfx_texture_region *region, void *data, size_t bytes) {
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
    };
}

void cog_gfx_queue_update(uint64_t handle, const cog_gfx_texture_region *region, cog_bytes data, const char *call) {
    cog_resource_state state;
    bool reloading;
    char why[cog_gfx_why_size] = "";
    // Copied before the lock, so no update waits on another's copy.
    void *copy = memcpy(cog_alloc(data.size ? data.size : 1), data.ptr, data.size);
    cog_mutex_lock(&holding.lock);
    cog_gfx_object *texture = cog_resource_object(handle, &cog_gfx_texture_resource, call, &state, &reloading);
    cog_gfx_write write = {};
    // A texture reloading is checked against what it was: its reload is expected to make it again alike.
    bool fits = !texture || cog_gfx_write_resolve(&texture->texture, region, data.size, &write, why, sizeof why);
    bool taken = fits && (texture || state == COG_RESOURCE_PENDING);
    if (taken && texture && !reloading)
        queue_update(texture, &write, copy, data.size);
    else if (taken)
        hold(handle, region, copy, data.size);
    cog_mutex_unlock(&holding.lock);
    if (!taken) cog_free(copy);
    if (!fits) cog_fail_at_call(call, "%s", why);
}

// Puts object into res with put, and queues its upload, then the updates held for res.
static uint64_t put_with(uint64_t (*put)(cog_resource, const cog_resource_type *, void *, cog_resource_state,
                                         const char *),
                         cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call) {
    object->handle = res.id;
    cog_mutex_lock(&holding.lock);
    uint64_t handle = put(res, type, object, COG_RESOURCE_PENDING, call);
    if (handle) on_main(upload_queued, object);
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

void cog_gfx_queue_write(const cog_gfx_write *write) {
    queue(write, true);
}

static void release_queued(void *data) {
    cog_gfx_object *object = pointer_at(data);
    object->released = true;
    cog_gfx_made_remove(&object->made);
    cog_gfx_unmake(object);
    // An upload still waiting for the device needs its data no more.
    free_data(object);
    cog_gfx_object_drop(object);
}

void cog_gfx_release(void *object) {
    on_main(release_queued, object);
}
