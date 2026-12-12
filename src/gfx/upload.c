// Buffers', textures' and samplers' uploads: an object put into its handle from any thread, its GPU object made on the
// main thread at step 2 of the next frame, or at once inside the render callback, and released there once its handle
// lets it go (architecture.md, Graphics, Resources and Threading; gfx.h).
//
// An object has two references: its handle's, which its type's destroy gives up through its release, and its upload's.
// Both the upload and the release run on the main thread, at once inside the render callback and otherwise in the
// order they were queued, so a release first, as when a refused or dropped create destroyed the object inside its put,
// leaves the upload nothing to make.
// The last to give up its reference frees the object. Uploads that find no device yet wait, in order, until it opens.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "cog.h"

#include <string.h>

// The uploads waiting for the device, in order: the main thread's.
static struct {
    cog_gfx_object **objects;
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

static void drop(cog_gfx_object *object) {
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
    drop(object);
}

static void upload_queued(void *data) {
    cog_gfx_object *object = *(cog_gfx_object **)data;
    if (cog_gfx_has_device()) {
        upload(object);
        return;
    }
    if (waiting.count == waiting.capacity) {
        waiting.capacity = waiting.capacity ? waiting.capacity * 2 : 16;
        waiting.objects = cog_realloc(waiting.objects, waiting.capacity * sizeof *waiting.objects);
    }
    waiting.objects[waiting.count++] = object;
}

void cog_gfx_upload_waiting(void) {
    for (uint32_t i = 0; i < waiting.count; i++) upload(waiting.objects[i]);
    cog_free(waiting.objects);
    waiting.objects = nullptr;
    waiting.count = waiting.capacity = 0;
}

// Runs fn with object on the main thread: at once inside the render callback, else at step 2 of the next frame, after
// the work queued before it.
static void on_main(void (*fn)(void *data), cog_gfx_object *object) {
    if (cog_gfx_rendering())
        fn(&object);
    else
        cog_loop_queue(fn, &object, sizeof object);
}

uint64_t cog_gfx_put(cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call) {
    object->handle = res.id;
    uint64_t handle = cog_resource_put(res, type, object, COG_RESOURCE_PENDING, call);
    if (!handle) {
        // Refused: the object's release is under way already, and no upload follows it.
        drop(object);
        return 0;
    }
    on_main(upload_queued, object);
    return handle;
}

static void release_queued(void *data) {
    cog_gfx_object *object = *(cog_gfx_object **)data;
    object->released = true;
    cog_gfx_unmake(object);
    // An upload still waiting for the device needs its data no more.
    free_data(object);
    drop(object);
}

void cog_gfx_release(void *object) {
    on_main(release_queued, object);
}
