// A motion got by an id that its file does not have (architecture.md, Models, Skeletons, skins and clips): an error
// that lists the motions the file has.
//
// A get loads the file, so what it has is known only later. An id got before is kept until its file has loaded, looked
// at once a frame, on the main thread. The motions made under ids are in a list, for the error to name them.

#include "platform/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
    cog_mutex lock;
    skeletal_anim_listed_motion *listed; // the first
    cog_motion *asked;                   // got while their files load, each once
    uint32_t asked_count, asked_capacity;
} motions;

void skeletal_anim_list_motion(skeletal_anim_listed_motion *listed, uint64_t handle) {
    listed->id = core_api->resource_id_of(handle);
    if (!listed->id) return;
    core_api->mutex_lock(&motions.lock);
    listed->next = motions.listed;
    if (listed->next) listed->next->at = &listed->next;
    listed->at = &motions.listed;
    motions.listed = listed;
    core_api->mutex_unlock(&motions.lock);
}

void skeletal_anim_unlist_motion(skeletal_anim_listed_motion *listed) {
    if (!listed->id) return;
    core_api->mutex_lock(&motions.lock);
    *listed->at = listed->next;
    if (listed->next) listed->next->at = listed->at;
    core_api->mutex_unlock(&motions.lock);
}

static int compare_ids(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

// Lists the ids of the motions that the file whose id is size long at file has, in order, into the thread's arena.
static const char **list_ids(const char *file, size_t size, uint32_t *count) {
    core_api->mutex_lock(&motions.lock);
    uint32_t most = 0;
    for (const skeletal_anim_listed_motion *at = motions.listed; at; at = at->next) most++;
    const char **ids = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), const char *, most);
    *count = 0;
    for (const skeletal_anim_listed_motion *at = motions.listed; at; at = at->next)
        if (strncmp(at->id, file, size) == 0 && at->id[size] == '#') ids[(*count)++] = at->id;
    core_api->mutex_unlock(&motions.lock);
    if (*count) qsort(ids, *count, sizeof *ids, compare_ids);
    return ids;
}

const char *skeletal_anim_find_missing(cog_motion motion) {
    constexpr size_t size = 900; // a line of the log holds it, and what is before it
    const char *id = core_api->resource_id_of(motion.id);
    if (!id || skeletal_anim_get_motion_state(motion) != COG_RESOURCE_FAILED ||
        core_api->get_resource_state(id) != COG_RESOURCE_READY)
        return nullptr;
    const int file_size = (int)strcspn(id, "#");
    uint32_t count;
    const char **ids = list_ids(id, (size_t)file_size, &count);
    char *text = core_api->arena_alloc(core_api->get_thread_arena(), size, 1);
    size_t used = (size_t)snprintf(text, size, "\"%s\" holds no motion: \"%.*s\" has %s", id, file_size, id,
                                   count ? "" : "none");
    for (uint32_t i = 0; i < count && used < size; i++) {
        constexpr size_t rest_size = sizeof " and 4294967295 more";
        const char *label = ids[i] + file_size;
        if (used + strlen(label) + sizeof ", " + rest_size > size) {
            snprintf(text + used, size - used, " and %" PRIu32 " more", count - i);
            break;
        }
        used += (size_t)snprintf(text + used, size - used, "%s%s", i ? ", " : "", label);
    }
    return text;
}

// Says of each motion asked for whose file has loaded without it that it is missing, and looks at the next frame at
// those whose files still load.
static void check_asked(void *) {
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    core_api->mutex_lock(&motions.lock);
    for (uint32_t i = 0; i < motions.asked_count;) {
        const cog_motion motion = motions.asked[i];
        core_api->mutex_unlock(&motions.lock);
        const bool is_loading = skeletal_anim_get_motion_state(motion) == COG_RESOURCE_PENDING;
        const char *missing = is_loading ? nullptr : skeletal_anim_find_missing(motion);
        if (missing) core_api->fail_later("%s", missing);
        core_api->mutex_lock(&motions.lock);
        // Any thread adds to the end alone, and this one alone takes off.
        if (is_loading) i++;
        else motions.asked[i] = motions.asked[--motions.asked_count];
    }
    const bool is_done = !motions.asked_count;
    if (is_done) {
        core_api->free(motions.asked);
        motions.asked = nullptr;
        motions.asked_capacity = 0;
    }
    core_api->mutex_unlock(&motions.lock);
    core_api->arena_reset_to(arena, mark);
    if (!is_done) platform_api->loop_queue(check_asked, nullptr, 0);
}

void skeletal_anim_ask_for_motion(cog_motion motion) {
    core_api->mutex_lock(&motions.lock);
    uint32_t i = 0;
    while (i < motions.asked_count && motions.asked[i].id != motion.id) i++;
    const bool is_new = i == motions.asked_count;
    if (is_new) {
        if (i == motions.asked_capacity) {
            motions.asked_capacity = i ? 2 * i : 8;
            motions.asked = core_api->realloc(motions.asked, motions.asked_capacity * sizeof *motions.asked);
        }
        motions.asked[motions.asked_count++] = motion;
    }
    core_api->mutex_unlock(&motions.lock);
    if (is_new && !i) platform_api->loop_queue(check_asked, nullptr, 0);
}
