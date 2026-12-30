// The limit of memory images decode within (api.md, Textures; architecture.md, Graphics, Resources; base.h): how much
// those being decoded, or waiting for their upload, take, and those waiting for room, in order. An image without room
// is in no job, so none is called again to find out; giving room back, or a higher limit, starts a job for each that
// now fits, the first in line first, so a large one is never passed over for the small ones behind it.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"
#include "decoder/memory.h"

// What an image takes that no header tells of, as one of a game's own format, until it has decoded: 1024 by 1024 pixels.
constexpr uint64_t untold_bytes = 4 << 20;

// An image waiting for room: the background item to run once it has it, and where to say how much it took.
typedef struct waiting_image {
    uint64_t bytes, *claimed;
    cog_job_fn item;
    void *payload;
    struct waiting_image *next;
} waiting_image;

static struct {
    cog_mutex lock;
    uint64_t limit, used;
    waiting_image *first, *last;
} memory = {.limit = 128 << 20};

// Whether bytes more fit, as anything does where nothing is decoding. Under the lock.
static bool has_room(uint64_t bytes) {
    return !memory.used || (memory.used <= memory.limit && bytes <= memory.limit - memory.used);
}

// Takes the first waiting image out of the line, its room claimed: NULL where it has none, or none waits.
static waiting_image *take_next(void) {
    core_api->mutex_lock(&memory.lock);
    waiting_image *next = memory.first;
    if (next && has_room(next->bytes)) {
        memory.first = next->next;
        memory.used += next->bytes;
    } else {
        next = nullptr;
    }
    core_api->mutex_unlock(&memory.lock);
    return next;
}

// Starts every waiting image there is room for.
static void start_waiting(void) {
    for (waiting_image *next; (next = take_next());) {
        *next->claimed = next->bytes;
        core_api->job_release(core_api->job_run(next->item, next->payload, 1, COG_JOB_BACKGROUND));
        core_api->free(next);
    }
}

void cog_gfx_image_decode_later(uint64_t *claimed, cog_bytes file, cog_job_fn item, void *payload) {
    cog_decoder_image_header header;
    const bool is_told = cog_decoder_read_image_header(file, &header);
    waiting_image *image = core_api->alloc(sizeof *image);
    *image = (waiting_image){
        .bytes = is_told ? header.bytes : untold_bytes, .claimed = claimed, .item = item, .payload = payload};
    core_api->mutex_lock(&memory.lock);
    if (memory.first) memory.last->next = image;
    else memory.first = image;
    memory.last = image;
    core_api->mutex_unlock(&memory.lock);
    start_waiting();
}

void cog_gfx_image_correct_memory(uint64_t *claimed, uint64_t bytes) {
    core_api->mutex_lock(&memory.lock);
    memory.used += bytes - *claimed;
    core_api->mutex_unlock(&memory.lock);
    *claimed = bytes;
    start_waiting();
}

void cog_gfx_image_return_memory(uint64_t claimed) {
    if (claimed) cog_gfx_image_correct_memory(&claimed, 0);
}

void gfx_set_image_decode_memory(size_t bytes) {
    core_api->mutex_lock(&memory.lock);
    memory.limit = bytes;
    core_api->mutex_unlock(&memory.lock);
    start_waiting();
}
