// Buffers', textures' and samplers' uploads, and writes into textures and buffers: an object put into its handle from
// any thread, its GPU object made on the main thread at step 2 of the next frame, or at once inside the render
// callback, and released at step 2 of the frame after its handle lets it go, so never while a frame's commands that may
// use it are encoded; a write runs on the main thread too, after the uploads queued before it
// (architecture.md, Graphics, Resources and Threading; base.h).
//
// An object has two references: its handle's, which its type's destroy gives up through its release, and its upload's,
// and one more for each cog_gfx_object_hold, as each write queued into it holds. Uploads, writes and releases run on
// the main thread, uploads and writes at once inside the render callback, and otherwise in the order they were
// queued, releases always at step 2. What a background job's item queues is deferred: it runs on the main thread in
// order too, but within the background budget, the rest waiting for the next frame, and what is queued after it into
// the same object, or the same sprite, is deferred behind it, so it lands in order. A destroy marks the object
// released at once, from any thread, so an upload that has not run yet, as when a refused or dropped create destroyed
// the object inside its put or the game destroyed it before the next frame, makes nothing. The last to give up its
// reference frees the object. Uploads and writes that find no device yet wait, in order, until it opens. A made
// object is listed for a device loss until its release, and a loss unmakes it and marks it lost, or makes a kept one
// again, empty, its layers written before the loss no longer waiting for their mips.
//
// A texture's or a buffer's update into a handle holding none yet while its id loads, or whose id reloads and has not
// created into it yet, is held, under the held lock, until a create puts into that handle; the put takes the same lock,
// so an update either finds its object, and its write queues after the upload, or is held and queued by the put with
// it, as one piece of the main thread's work, so the step that makes the object READY runs it too. An image texture's
// updates are held the same way while its files decode, and queued with the last of them, after it and its mips. A
// generation of mips is queued and held as an update is. The layers layer_mips writes land on have their mips generated
// once a frame, however many writes land on each.

#include "gfx/builtin/base/base.h"
#include "platform/api.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

cog_gfx_device_hooks cog_gfx_hooks;

// An upload or a write.
typedef struct work {
    cog_gfx_object *upload; // NULL for a write
    cog_gfx_write *write;
} work;

// Uploads and writes, in order.
typedef struct works {
    work *items;
    uint32_t count, capacity;
} works;

static void works_add(works *list, work w) {
    if (list->count == list->capacity) {
        list->capacity = list->capacity ? list->capacity * 2 : 16;
        list->items = core_api->realloc(list->items, list->capacity * sizeof *list->items);
    }
    list->items[list->count++] = w;
}

// The uploads and writes waiting for the device: the main thread's.
static works waiting;

cog_gfx_object *cog_gfx_object_new(cog_gfx_kind kind, const void *data, size_t size) {
    cog_gfx_object *object = core_api->alloc(sizeof *object);
    *object = (cog_gfx_object){.kind = kind, .size = size, .refs = 2};
    if (data) object->data = memcpy(core_api->alloc(size), data, size);
    return object;
}

static void free_data(cog_gfx_object *object) {
    core_api->free((void *)object->data);
    object->data = nullptr;
}

void cog_gfx_object_hold(cog_gfx_object *object) {
    __atomic_add_fetch(&object->refs, 1, __ATOMIC_ACQ_REL);
}

void cog_gfx_object_drop(cog_gfx_object *object) {
    if (__atomic_sub_fetch(&object->refs, 1, __ATOMIC_ACQ_REL)) return;
    free_data(object);
    core_api->free(object->refusal);
    core_api->free(object);
}

// Keeps why object was not made, for the writes into it, which fail for the same reason.
static void keep_refusal(cog_gfx_object *object, const char *why) {
    const size_t size = strlen(why) + 1;
    core_api->free(object->refusal);
    object->refusal = memcpy(core_api->alloc(size), why, size);
}

// A released object's release, and a device loss's, which loses it: a texture following the screen follows it no
// more.
static bool unmake(void *data) {
    cog_gfx_object *object = data;
    if (cog_gfx_screen_sized(object)) cog_gfx_unfollow_screen(object);
    cog_gfx_hooks.unmake(object);
    return true;
}

// A device loss's release of an image texture it does not keep: one still decoding, some of its layers gone with the
// device, takes no more of them, nor holds updates.
static bool lose(void *data);
static bool remake(void *data);

// Makes object's GPU object, its data written, listing it for a device loss: false, failing it, with why. The main
// thread's.
static bool make(cog_gfx_object *object) {
    char why[cog_gfx_why_size];
    bool made = cog_gfx_screen_sized(object) ? cog_gfx_make_screen_sized(object, why) : cog_gfx_hooks.make(object, why);
    if (made) {
        cog_gfx_made_add(&object->made, object->handle, object, object->kept ? remake : object->from_files ? lose : unmake);
    } else {
        keep_refusal(object, why);
        core_api->resource_failed(object->handle, object, "%s", why);
    }
    return made;
}

// Makes object's GPU object, unless its handle let it go, READY but for an image texture, whose layers are still to be
// written, and gives up the upload's reference. The main thread's.
static void upload(cog_gfx_object *object) {
    if (!__atomic_load_n(&object->released, __ATOMIC_ACQUIRE) && make(object) && !object->from_files)
        core_api->resource_ready(object->handle, object);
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
            written_mips.items = core_api->realloc(written_mips.items, written_mips.capacity * sizeof *written_mips.items);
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

// A kept texture's device loss's release: made again on the new device, empty, its layers written on the old one no
// longer waiting for their mips, and kept.
static bool remake(void *data) {
    cog_gfx_object *object = data;
    cog_gfx_hooks.unmake(object);
    for (uint32_t i = 0; i < written_mips.count; i++) {
        if (written_mips.items[i].texture != object) continue;
        cog_gfx_object_drop(object);
        written_mips.items[i] = written_mips.items[--written_mips.count];
        break;
    }
    make(object);
    return false;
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
            if (cog_gfx_hooks.generate_mips(w->texture, layer, end - layer, why))
                for (uint32_t counted = layer; counted < end; counted++) cog_gfx_layer_mips_generated[counted]++;
            else
                core_api->fail_later("texture 0x%016" PRIx64 ": the mips of layers %" PRIu32 " to %" PRIu32 ": %s",
                               w->texture->handle, layer, end - 1, why);
            layer = end;
        }
        cog_gfx_object_drop(w->texture);
    }
    written_mips.count = 0;
}

// The bytes of browsers' images copied in since run_deferred last took them: the main thread's.
static uint64_t browser_bytes_copied;

// Writes into write's object, if made, a texture grown first to the layers it now has, and tells done how it went. One
// of a part gone since writes nothing. The main thread's.
static void write_into(const cog_gfx_write *write) {
    cog_gfx_object *object = write->object;
    char why[cog_gfx_why_size] = "it was not made";
    bool ok = false;
    if (!object->gpu || (write->part && __atomic_load_n(&write->part->gone, __ATOMIC_ACQUIRE))) {
        if (object->refusal) snprintf(why, sizeof why, "%s", object->refusal);
    } else if (object->kind == COG_GFX_KIND_BUFFER) {
        ok = cog_gfx_hooks.write_buffer(write, why);
    } else {
        const bool has_data = write->data || write->bitmap.image;
        const uint32_t layers = has_data ? 1 : cog_gfx_mip_layers(&object->texture, 0);
        ok = cog_gfx_hooks.grow_texture(object, why) && (!has_data || cog_gfx_hooks.write_texture(write, why)) &&
             (!write->mips || cog_gfx_hooks.generate_mips(object, write->layer, layers, why));
    }
    if (ok && write->bitmap.image) browser_bytes_copied += write->bitmap.image->data_size;
    if (ok && write->layer_mips) note_written(object, write->layer);
    write->done(write->payload, ok, why);
}

// Runs a queued write and frees it. The main thread's.
static void run_write(cog_gfx_write *write) {
    write_into(write);
    cog_gfx_object_drop(write->object);
    core_api->free((void *)write->data);
    cog_gfx_image_free(write->bitmap.image);
    cog_gfx_image_return_memory(write->claimed);
    core_api->free(write);
}

static void run(work w) {
    if (w.upload)
        upload(w.upload);
    else
        run_write(w.write);
}

static void run_or_wait(work w) {
    if (cog_gfx_hooks.has_device()) {
        run(w);
        return;
    }
    works_add(&waiting, w);
}

// Runs list's work in order, each as soon as the device can, and frees the list. The main thread's.
static void run_all_or_wait(works *list) {
    for (uint32_t i = 0; i < list->count; i++) run_or_wait(list->items[i]);
    core_api->free(list->items);
    *list = (works){};
}

static void upload_queued(void *object) {
    run_or_wait((work){.upload = object});
}

static void write_queued(void *write) {
    run_or_wait((work){.write = write});
}

void cog_gfx_upload_waiting(void) {
    for (uint32_t i = 0; i < waiting.count; i++) run(waiting.items[i]);
    core_api->free(waiting.items);
    waiting = (works){};
}

// Work queued for the main thread: fn, called with what it takes.
typedef struct queued {
    void (*fn)(void *taken);
    void *taken;
    uint32_t *deferred_count; // for work done within the background budget, the count it is in until it runs; else NULL
} queued;

// The deferred work that has reached the main thread, in order: the main thread's.
static struct {
    queued *items;
    uint32_t first, count, capacity; // those before first have run
    bool is_next_queued;             // run_next_deferred waits in the main thread's queue
} deferred_work;

static void add_deferred(queued q) {
    if (deferred_work.count == deferred_work.capacity && deferred_work.first) {
        deferred_work.count -= deferred_work.first;
        memmove(deferred_work.items, deferred_work.items + deferred_work.first,
                deferred_work.count * sizeof *deferred_work.items);
        deferred_work.first = 0;
    }
    if (deferred_work.count == deferred_work.capacity) {
        deferred_work.capacity = deferred_work.capacity ? deferred_work.capacity * 2 : 16;
        deferred_work.items =
            core_api->realloc(deferred_work.items, deferred_work.capacity * sizeof *deferred_work.items);
    }
    deferred_work.items[deferred_work.count++] = q;
}

static void run_next_deferred(void *);

// What a browser's GPU process takes to copy an image in, its texture and mips included, in seconds a byte: about 0.65 ms
// a megabyte in Chromium, some three times what the call that asks for it takes here. The page's next frame waits for it.
constexpr double browser_copy_seconds = 0.65e-9;

// What the budget pays for work that took seconds here: those, or the GPU process's beside them where it takes longer. A
// clock that stands still, as under cog_test_run, pays nothing.
static double count_spent(double seconds) {
    const double copying = (double)browser_bytes_copied * browser_copy_seconds;
    browser_bytes_copied = 0;
    return seconds > 0 && copying > seconds ? copying : seconds;
}

// Runs the deferred work in order while the frame's background budget lasts, and queues the rest's next try, which the
// main thread makes before what is queued after it: at the end of this frame's updates, or as the next begins. None
// runs before there is a device.
static void run_deferred(void) {
    if (cog_gfx_hooks.has_device() && core_api->spend_background_time(0)) {
        double began = platform_api->clock();
        browser_bytes_copied = 0;
        for (bool left = true; left && deferred_work.first < deferred_work.count;) {
            queued q = deferred_work.items[deferred_work.first++];
            __atomic_sub_fetch(q.deferred_count, 1, __ATOMIC_ACQ_REL);
            q.fn(q.taken);
            double now = platform_api->clock();
            left = core_api->spend_background_time(count_spent(now - began));
            began = now;
        }
    }
    if (deferred_work.first == deferred_work.count) {
        deferred_work.first = deferred_work.count = 0;
    } else if (!deferred_work.is_next_queued) {
        deferred_work.is_next_queued = true;
        platform_api->loop_queue(run_next_deferred, nullptr, 0);
    }
}

static void run_next_deferred(void *) {
    deferred_work.is_next_queued = false;
    run_deferred();
}

static void run_queued(void *data) {
    const queued *q = data;
    if (!q->deferred_count) {
        q->fn(q->taken);
        return;
    }
    add_deferred(*q);
    run_deferred();
}

static bool is_any_deferred(const uint32_t *count) {
    return __atomic_load_n(count, __ATOMIC_ACQUIRE);
}

// Whether work of object's, or of part's where given, asked for here is deferred.
static bool is_deferred(const cog_gfx_object *object, const cog_gfx_part *part) {
    return core_api->job_is_in_background() || is_any_deferred(&object->deferred_count) ||
           (part && is_any_deferred(&part->deferred_count));
}

// Runs fn with taken, work of object's, or of part's where given, on the main thread: at once inside the render
// callback, else at step 2 of the next frame, after the work queued before it. Deferred, from a background job's item
// or behind what is deferred into the same object or part, it is queued even inside the render callback, where what
// it follows may still be on its way.
static void on_main(void (*fn)(void *taken), void *taken, cog_gfx_object *object, cog_gfx_part *part) {
    queued q = {.fn = fn, .taken = taken};
    if (is_deferred(object, part)) {
        q.deferred_count = part ? &part->deferred_count : &object->deferred_count;
        __atomic_add_fetch(q.deferred_count, 1, __ATOMIC_ACQ_REL);
    } else if (cog_gfx_rendering()) {
        fn(taken);
        return;
    }
    platform_api->loop_queue(run_queued, &q, sizeof q);
}

// An update of a texture's region or a buffer's bytes at an offset, or a generation of a texture's mips.
typedef struct update {
    cog_gfx_kind kind; // TEXTURE or BUFFER
    cog_gfx_texture_region region;
    uint64_t offset;
    bool mips;
} update;

// An update held for its object's create: the handle it was given, where it writes and its data, copied; or a
// generation of mips.
typedef struct held {
    uint64_t handle;
    update to;
    void *data;
    size_t bytes;
} held;

// The updates held, in the order they were given.
static struct {
    cog_mutex lock;
    held *items;
    uint32_t count, capacity;
} holding;

static void end_decoding(cog_gfx_object *texture) {
    __atomic_store_n(&texture->decoding, false, __ATOMIC_RELEASE);
}

static bool lose(void *data) {
    core_api->mutex_lock(&holding.lock);
    end_decoding(data);
    core_api->mutex_unlock(&holding.lock);
    return unmake(data);
}

// The resource type of an update's kind, a buffer or a texture.
static const cog_resource_type *type_of(cog_gfx_kind kind) {
    return kind == COG_GFX_KIND_BUFFER ? &cog_gfx_buffer_resource : &cog_gfx_texture_resource;
}

// Logs an update refused once its object landed, or by the device, as its call: cog_gfx_<type>_update, or
// gfx_api->texture_generate_mips for a generation of mips.
static void fail_later(const cog_gfx_object *object, bool mips, const char *why) {
    const char *name = type_of(object->kind)->name;
    if (mips)
        core_api->fail_later("gfx_api->texture_generate_mips: texture 0x%016" PRIx64 ": %s", object->handle, why);
    else
        core_api->fail_later("cog_gfx_%s_update: %s 0x%016" PRIx64 ": %s", name, name, object->handle, why);
}

// An update or a generation of mips has run: one into an object made that the device refused is logged; one into an
// object not made, which failed, does nothing.
static void updated(const cog_gfx_object *object, bool mips, bool ok, const char *why) {
    if (!ok && object->gpu) fail_later(object, mips, why);
}

static void data_written(void *payload, bool ok, const char *why) {
    updated(payload, false, ok, why);
}

static void mips_made(void *payload, bool ok, const char *why) {
    updated(payload, true, ok, why);
}

void *cog_gfx_copy_bytes(cog_bytes data) {
    return memcpy(core_api->alloc(data.size ? data.size : 1), data.ptr, data.size);
}

// write, holding its object, with a copy of its data, or its data itself when not copy, to be queued.
static cog_gfx_write *queued_write(const cog_gfx_write *write, bool copy) {
    cog_gfx_write *queued = core_api->alloc(sizeof *queued);
    *queued = *write;
    if (write->data && copy) queued->data = cog_gfx_copy_bytes((cog_bytes){write->data, write->bytes});
    cog_gfx_object_hold(write->object);
    return queued;
}

// Has write run on the main thread, as on_main tells, with a copy of its data, or its data itself when not copy. One to
// copy that runs at once is written from where its data is, which the device alone then copies: a scene's, of all that
// moved.
static void queue(const cog_gfx_write *write, bool copy) {
    if (copy && cog_gfx_rendering() && !is_deferred(write->object, write->part) && cog_gfx_hooks.has_device()) {
        cog_gfx_object_hold(write->object);
        write_into(write);
        cog_gfx_object_drop(write->object);
        return;
    }
    on_main(write_queued, queued_write(write, copy), write->object, write->part);
}

// Resolves to, of bytes, into object's write: false, with why, where it does not fit. A buffer's must end inside it; a
// generation of mips needs a texture whose mips can be generated, as cog_gfx_mips_generated tells.
static bool resolve(const cog_gfx_object *object, const update *to, size_t bytes, cog_gfx_write *write, char *why) {
    if (to->mips) {
        write->mips = true;
        return cog_gfx_mips_generated(&object->texture, why, cog_gfx_why_size);
    }
    if (to->kind == COG_GFX_KIND_TEXTURE)
        return cog_gfx_write_resolve(&object->texture, &to->region, bytes, write, why, cog_gfx_why_size);
    if (to->offset > object->size || bytes > object->size - to->offset) {
        snprintf(why, cog_gfx_why_size, "%zu bytes at %" PRIu64 " end past the %zu of buffer 0x%016" PRIx64, bytes,
                 to->offset, object->size, object->handle);
        return false;
    }
    write->offset = to->offset;
    return true;
}

// Makes write, resolved, an update's: into object, of data, or of mips.
static void fill_write(cog_gfx_object *object, cog_gfx_write *write, const void *data, size_t bytes) {
    write->object = object;
    write->data = data;
    write->bytes = bytes;
    write->done = write->mips ? mips_made : data_written;
    write->payload = object;
}

// write, resolved, of data, which it takes, or of mips, into object, to be queued.
static cog_gfx_write *update_write(cog_gfx_object *object, cog_gfx_write *write, void *data, size_t bytes) {
    fill_write(object, write, data, bytes);
    return queued_write(write, false);
}

// Adds the updates held for handle, which now holds what a create put, to into, to run after its upload, or drops
// them where it holds none of their kind; logs those its object refuses. An image texture still decoding keeps them.
// Under the held lock.
static void take_held(uint64_t handle, works *into) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < holding.count; i++) {
        held *h = &holding.items[i];
        cog_gfx_object *object = h->handle != handle
                                     ? nullptr
                                     : core_api->resource_object(handle, type_of(h->to.kind), nullptr, nullptr, nullptr);
        if (h->handle != handle || (object && object->decoding)) {
            holding.items[kept++] = *h;
            continue;
        }
        cog_gfx_write write = {};
        char why[cog_gfx_why_size];
        if (object && resolve(object, &h->to, h->bytes, &write, why)) {
            works_add(into, (work){.write = update_write(object, &write, h->data, h->bytes)});
            continue;
        }
        if (object) fail_later(object, h->to.mips, why);
        core_api->free(h->data);
    }
    holding.count = kept;
}

// Drops the updates held for handle. Under the held lock.
static void drop_held(uint64_t handle) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < holding.count; i++) {
        if (holding.items[i].handle == handle)
            core_api->free(holding.items[i].data);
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
        cog_gfx_object *object = core_api->resource_object(h->handle, type_of(h->to.kind), nullptr, &state, &reloading);
        if (object ? reloading || object->decoding : state == COG_RESOURCE_PENDING)
            holding.items[kept++] = *h;
        else
            core_api->free(h->data);
    }
    holding.count = kept;
}

// Holds an update of data, which it takes, or a generation of mips, for handle; the abandoned ones are dropped only
// when the list is full. Under the held lock.
static void hold(uint64_t handle, const update *to, void *data, size_t bytes) {
    if (holding.count == holding.capacity) drop_abandoned();
    if (holding.count == holding.capacity) {
        holding.capacity = holding.capacity ? holding.capacity * 2 : 16;
        holding.items = core_api->realloc(holding.items, holding.capacity * sizeof *holding.items);
    }
    holding.items[holding.count++] = (held){
        .handle = handle,
        .to = *to,
        .data = data,
        .bytes = bytes,
    };
}

// Queues or holds the update to of handle, as cog_gfx_queue_update does, or the generation of mips. Its data is copied,
// but by the device alone where the write runs at once.
static void queue_or_hold(uint64_t handle, const update *to, cog_bytes data, const char *call) {
    cog_resource_state state;
    bool reloading;
    char why[cog_gfx_why_size] = "";
    // Copied before the lock, so no update waits on another's copy, but in the render callback, where few are held.
    void *copy = to->mips || cog_gfx_rendering() ? nullptr : cog_gfx_copy_bytes(data);
    core_api->mutex_lock(&holding.lock);
    cog_gfx_object *object = core_api->resource_object(handle, type_of(to->kind), call, &state, &reloading);
    bool waits = object ? reloading || object->decoding : state == COG_RESOURCE_PENDING;
    cog_gfx_write write = {};
    // An object reloading is checked against what it was: its reload is expected to make it again alike. An image
    // still decoding has no shape to check against yet.
    bool fits = !object || object->decoding || resolve(object, to, data.size, &write, why);
    bool taken = fits && (object || waits);
    bool now = taken && !waits;
    // Held by the write from here, so it outlives the lock, which a write inside the render callback would hold
    // through the device's copy.
    if (now)
        cog_gfx_object_hold(object);
    else if (taken)
        hold(handle, to, copy || to->mips ? copy : cog_gfx_copy_bytes(data), data.size);
    core_api->mutex_unlock(&holding.lock);
    if (now) {
        // Its upload was queued under the lock before the object could be found, so the write follows it.
        fill_write(object, &write, copy ? copy : data.ptr, data.size);
        queue(&write, !copy);
        cog_gfx_object_drop(object);
    }
    if (!taken) core_api->free(copy);
    if (!fits) core_api->fail_at_call(call, "%s", why);
}

void cog_gfx_queue_update(uint64_t handle, const cog_gfx_texture_region *region, cog_bytes data, const char *call) {
    update to = {.kind = COG_GFX_KIND_TEXTURE, .region = region ? *region : (cog_gfx_texture_region){}};
    queue_or_hold(handle, &to, data, call);
}

void cog_gfx_queue_mips(uint64_t handle, const char *call) {
    queue_or_hold(handle, &(update){.kind = COG_GFX_KIND_TEXTURE, .mips = true}, (cog_bytes){}, call);
}

void cog_gfx_queue_buffer_update(uint64_t handle, uint64_t offset, cog_bytes data, const char *call) {
    queue_or_hold(handle, &(update){.kind = COG_GFX_KIND_BUFFER, .offset = offset}, data, call);
}

// An object's upload, if any, and the writes of the updates held for its handle, which follow it.
typedef struct put_work {
    cog_gfx_object *upload;
    works held;
} put_work;

static void put_queued(void *queued) {
    put_work *p = queued;
    if (p->upload) run_or_wait((work){.upload = p->upload});
    run_all_or_wait(&p->held);
    core_api->free(p);
}

// Puts object into res with put, and queues its upload, then the updates held for res, as one piece of the main
// thread's work: queued apart, from a loader's thread, a step could run the upload alone.
static uint64_t put_with(uint64_t (*put)(cog_resource, const cog_resource_type *, void *, cog_resource_state,
                                         const char *),
                         cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call) {
    object->handle = res.id;
    core_api->mutex_lock(&holding.lock);
    uint64_t handle = put(res, type, object, COG_RESOURCE_PENDING, call);
    // An image's upload is queued once it has decoded.
    cog_gfx_object *upload = handle && !object->decoding ? object : nullptr;
    works held = {};
    take_held(res.id, &held);
    if (held.count) {
        put_work *p = core_api->alloc(sizeof *p);
        *p = (put_work){upload, held};
        // Counted in what the updates go into, which is not object where the put kept another.
        on_main(put_queued, p, held.items[0].write->object, nullptr);
    } else if (upload) {
        on_main(upload_queued, upload, object, nullptr);
    }
    core_api->mutex_unlock(&holding.lock);
    // Refused: the object's release is under way already, and no upload follows it.
    if (!handle) cog_gfx_object_drop(object);
    return handle;
}

uint64_t cog_gfx_put(cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call) {
    return put_with(core_api->resource_put, res, type, object, call);
}

uint64_t cog_gfx_put_part(cog_resource res, const cog_resource_type *type, cog_gfx_object *object, const char *call) {
    return put_with(core_api->resource_put_part, res, type, object, call);
}

// A decoded image, which the main thread gives its texture, since only the main thread lets a texture's data go.
typedef struct landed {
    cog_gfx_image_landing landing;
    bool is_first, is_last; // of its texture's; neither where it is written over, uploaded before
    works held; // the last's: the writes of its texture's updates held while its files decoded
} landed;

// An image texture's image has been written, and its layer's mips made: logged where the device refused it.
static void image_written(void *payload, bool ok, const char *why) {
    const cog_gfx_object *texture = payload;
    if (!ok && texture->gpu)
        core_api->fail_later("texture 0x%016" PRIx64 ": its image was not written: %s", texture->handle, why);
}

// The last of an image texture's images has been written, which makes the texture READY.
static void last_image_written(void *payload, bool ok, const char *why) {
    const cog_gfx_object *texture = payload;
    image_written(payload, ok, why);
    if (texture->gpu) core_api->resource_ready(texture->handle, texture);
}

// Queues write into texture, holding it, to run as soon as the device can.
static void run_held_or_wait(cog_gfx_object *texture, cog_gfx_write write) {
    write.object = texture;
    run_or_wait((work){.write = queued_write(&write, false)});
}

// Uploads the first image's texture, and writes an image's pixels, its blocks, every mip's, or the browser's image into
// its layer, then generates the layer's mips, if it has more than one and did not come with them, the last's making the
// texture READY, then tells its owner, if any, with a write of nothing, then runs its held updates' writes, each as soon
// as the device can.
static void image_queued(void *queued) {
    landed *l = queued;
    cog_gfx_image_landing *landing = &l->landing;
    cog_gfx_object *texture = landing->texture;
    cog_size size = landing->image->size;
    size_t bytes = landing->image->data_size;
    uint8_t *data = cog_gfx_image_take_data(&landing->image);
    // Where none can be generated, the image came with every one.
    const bool generated = cog_gfx_mips_generated(&texture->texture, nullptr, 0);
    if (l->is_first) {
        // The image's own reference, while its writes queue: the upload gives up the last where the texture was
        // destroyed while it decoded.
        cog_gfx_object_hold(texture);
        run_or_wait((work){.upload = texture});
    }
    // The image is left where it had no data: the browser's.
    run_held_or_wait(texture, (cog_gfx_write){.layer = landing->layer,
                                              .size = size,
                                              .data = data,
                                              .bytes = data ? bytes : 0,
                                              .data_mips = generated ? 1 : texture->texture.mips,
                                              .bitmap = {.image = landing->image},
                                              .claimed = landing->claimed,
                                              .mips = generated,
                                              .done = l->is_last ? last_image_written : image_written,
                                              .payload = texture});
    if (landing->owner.done)
        run_held_or_wait(texture, (cog_gfx_write){.done = landing->owner.done, .payload = landing->owner.payload});
    cog_gfx_object_drop(texture);
    run_all_or_wait(&l->held);
    core_api->free(l);
}

bool cog_gfx_image_decoded(const cog_gfx_image_landing *landing, cog_gfx_format format, uint32_t mips,
                           char why[cog_gfx_why_size]) {
    cog_gfx_object *texture = landing->texture;
    cog_gfx_texture_shape *shape = &texture->texture;
    core_api->mutex_lock(&holding.lock);
    const bool is_first = texture->images_left == shape->layers;
    bool taken = texture->decoding && cog_gfx_image_is_fit(shape->type, landing->image->size, landing->layer, why);
    if (taken && is_first) {
        shape->size = landing->image->size;
        __atomic_store_n(&shape->format, format, __ATOMIC_RELAXED);
        __atomic_store_n(&texture->format_pending, false, __ATOMIC_RELEASE);
        shape->mips = mips;
        texture->first_image = landing->layer;
    } else if (taken) {
        const cog_gfx_texture_shape image = {.size = landing->image->size, .format = format, .mips = mips};
        taken = cog_gfx_image_is_alike(&image, landing->layer, shape, texture->first_image, why);
    }
    if (taken) {
        landed *l = core_api->alloc(sizeof *l);
        *l = (landed){.landing = *landing, .is_first = is_first, .is_last = !--texture->images_left};
        if (l->is_last) {
            end_decoding(texture);
            // Taken before the image's reference goes to the main thread, which may let it go, and run with it.
            take_held(texture->handle, &l->held);
        }
        on_main(image_queued, l, texture, nullptr);
    }
    core_api->mutex_unlock(&holding.lock);
    return taken;
}

void cog_gfx_image_decoded_again(const cog_gfx_image_landing *landing) {
    landed *l = core_api->alloc(sizeof *l);
    *l = (landed){.landing = *landing};
    on_main(image_queued, l, landing->texture, nullptr);
}

void cog_gfx_image_failed(cog_gfx_object *texture, const char *why) {
    // Failed first, so no update finds it decoded with no shape.
    core_api->resource_failed(texture->handle, texture, "%s", why);
    core_api->mutex_lock(&holding.lock);
    // Once alone: by a later image's failure, or after a loss, the handle may hold another's updates.
    if (texture->decoding) drop_held(texture->handle);
    end_decoding(texture);
    core_api->mutex_unlock(&holding.lock);
    cog_gfx_object_drop(texture);
}

void cog_gfx_queue_write(const cog_gfx_write *write) {
    queue(write, true);
}

void cog_gfx_queue_write_taking(const cog_gfx_write *write) {
    queue(write, false);
}

static void release_queued(void *data) {
    cog_gfx_object *object = *(cog_gfx_object **)data;
    cog_gfx_made_remove(&object->made);
    unmake(object);
    // An upload still waiting, for the device or the background budget, needs its data no more.
    free_data(object);
    cog_gfx_object_drop(object);
}

// Marked released at once, so an upload still queued makes nothing; released at step 2 even from the render callback,
// once the frame's commands, which may use it, are submitted.
void cog_gfx_release(void *object) {
    __atomic_store_n(&((cog_gfx_object *)object)->released, true, __ATOMIC_RELEASE);
    platform_api->loop_queue(release_queued, &object, sizeof object);
}
