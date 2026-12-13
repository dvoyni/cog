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

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"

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

// Puts object into res with put, and queues its upload.
static uint64_t put_with(uint64_t (*put)(cog_resource, const cog_resource_type *, void *, cog_resource_state,
                                         const char *),
                         cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call) {
    object->handle = res.id;
    uint64_t handle = put(res, type, object, COG_RESOURCE_PENDING, call);
    if (!handle) {
        // Refused: the object's release is under way already, and no upload follows it.
        cog_gfx_object_drop(object);
        return 0;
    }
    on_main(upload_queued, object);
    return handle;
}

uint64_t cog_gfx_put(cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call) {
    return put_with(cog_resource_put, res, type, object, call);
}

uint64_t cog_gfx_put_part(cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call) {
    return put_with(cog_resource_put_part, res, type, object, call);
}

void cog_gfx_queue_write(const cog_gfx_write *write) {
    cog_gfx_write *queued = cog_alloc(sizeof *queued);
    *queued = *write;
    if (write->data) queued->data = memcpy(cog_alloc(write->bytes), write->data, write->bytes);
    cog_gfx_object_hold(write->texture);
    on_main(write_queued, queued);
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
