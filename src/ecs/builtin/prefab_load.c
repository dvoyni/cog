// Prefabs loaded ahead (architecture.md, ECS, Prefabs): several by their handles, and, with recursive, all they name.
//
// A recursive load is kept as a record, one for each prefab given, until it is unloaded: the prefabs it has reached,
// each once, holding one of core's references for each. So its unload lets go of exactly those, whatever became of them
// since. A background job item of the record's own, no loader's work, follows what they name as they arrive, looking
// at what is still to follow each round, as core's waits look, and ends once all has arrived or failed: a loader's own
// loads would be its id's dependencies, which may not form a cycle.
//
// The lock is never held through a call of core's that loads or unloads, since it may log or destroy, and the game's
// code may call back in. So an unload while the item runs takes what the record has, and leaves the record to the item,
// which lets go by itself of what it was loading at that moment.

#include "ecs/builtin/ecs.h"
#include "core/api.h"

#include <inttypes.h>

static const char load_call[] = "ecs_api->prefabs_load";
static const char unload_call[] = "ecs_api->prefabs_unload";

typedef struct recursive_load {
    cog_prefab root;
    uint32_t load_count;     // the calls that loaded root and are not unloaded yet; 0 once let go of
    ecs_prefab_list reached; // root among them; empty once let go of
    uint32_t followed_count; // the first of reached, whose own named prefabs are in it too, or that failed
    bool is_following;       // the item may still use the record, which frees it once let go of
    struct recursive_load *next;
} recursive_load;

static struct {
    cog_mutex lock;
    recursive_load *first; // those not let go of, one for each root
} loads;

// Whether prefab is in list at first or later.
static bool has_prefab(const ecs_prefab_list *list, uint32_t first, cog_prefab prefab) {
    for (uint32_t i = first; i < list->count; i++)
        if (list->prefabs[i].id == prefab.id) return true;
    return false;
}

// Takes or lets go of one of core's references to a prefab of an id. One made in code has none.
static void hold_id(cog_prefab prefab) {
    const char *id = core_api->resource_id_of(prefab.id);
    if (id) core_api->resources_load(&id, 1);
}

static void release_id(cog_prefab prefab) {
    const char *id = core_api->resource_id_of(prefab.id);
    if (id) core_api->resources_unload(&id, 1);
}

// Where the record of root is linked, or where the last ends. Under the lock.
static recursive_load **find_load(cog_prefab root) {
    recursive_load **at = &loads.first;
    while (*at && (*at)->root.id != root.id) at = &(*at)->next;
    return at;
}

// ---- following

// The prefab at an index of what load has reached; {0} past the last, and once it is let go of.
static cog_prefab get_reached(const recursive_load *load, uint32_t index) {
    core_api->mutex_lock(&loads.lock);
    cog_prefab prefab = index < load->reached.count ? load->reached.prefabs[index] : (cog_prefab){};
    core_api->mutex_unlock(&loads.lock);
    return prefab;
}

// Loads a prefab that one load reached names, unless load reached it already.
static void reach(recursive_load *load, cog_prefab named) {
    core_api->mutex_lock(&loads.lock);
    bool is_over = !load->load_count || has_prefab(&load->reached, 0, named);
    core_api->mutex_unlock(&loads.lock);
    if (is_over) return;
    hold_id(named);
    core_api->mutex_lock(&loads.lock);
    bool is_let_go = !load->load_count;
    if (!is_let_go) ecs_prefab_list_add(&load->reached, named);
    core_api->mutex_unlock(&loads.lock);
    if (is_let_go) release_id(named);
}

// Counts the prefab at an index of what load has reached as followed.
static void count_followed(recursive_load *load, uint32_t index) {
    core_api->mutex_lock(&loads.lock);
    if (load->load_count) {
        cog_prefab *prefabs = load->reached.prefabs, followed = prefabs[index];
        prefabs[index] = prefabs[load->followed_count];
        prefabs[load->followed_count++] = followed;
    }
    core_api->mutex_unlock(&loads.lock);
}

// The job item of a recursive load: loads what each prefab that has arrived names. Returns false while one it reached
// is pending, unless it is let go of, which frees it here.
static bool follow_load(void *payload, uint32_t) {
    recursive_load *load = payload;
    // Those loaded here come last, and are looked at in the same round.
    uint32_t index = load->followed_count;
    for (cog_prefab next; (next = get_reached(load, index)).id; index++) {
        if (ecs_prefab_get_own_state(next, load_call) == COG_RESOURCE_PENDING) continue;
        ecs_prefab *held = ecs_prefab_hold(next);
        if (held) {
            const ecs_prefab_list *named = ecs_prefab_get_named(held);
            for (uint32_t i = 0; i < named->count; i++) reach(load, named->prefabs[i]);
            ecs_prefab_release(held);
        }
        count_followed(load, index);
    }
    core_api->mutex_lock(&loads.lock);
    bool is_let_go = !load->load_count, is_over = is_let_go || load->followed_count == load->reached.count;
    if (is_over) load->is_following = false;
    core_api->mutex_unlock(&loads.lock);
    if (is_let_go) core_api->free(load);
    return is_over;
}

// ---- loading and unloading

static void load_recursively(cog_prefab root) {
    core_api->mutex_lock(&loads.lock);
    recursive_load *load = *find_load(root);
    if (load) load->load_count++;
    core_api->mutex_unlock(&loads.lock);
    if (load) return;
    hold_id(root);
    load = core_api->alloc_zero(sizeof *load);
    load->root = root;
    load->load_count = 1;
    load->is_following = true;
    ecs_prefab_list_add(&load->reached, root);
    core_api->mutex_lock(&loads.lock);
    load->next = loads.first;
    loads.first = load;
    core_api->mutex_unlock(&loads.lock);
    // What is there already is followed at once.
    if (!follow_load(load, 0)) core_api->job_release(core_api->job_run(follow_load, load, 1, COG_JOB_BACKGROUND));
}

static void unload_recursively(cog_prefab root) {
    core_api->mutex_lock(&loads.lock);
    recursive_load **at = find_load(root), *load = *at;
    bool is_last = load && --load->load_count == 0, is_following = false;
    ecs_prefab_list reached = {};
    if (is_last) {
        *at = load->next;
        reached = load->reached;
        load->reached = (ecs_prefab_list){};
        is_following = load->is_following;
    }
    core_api->mutex_unlock(&loads.lock);
    if (!load) {
        const char *id = core_api->resource_id_of(root.id);
        if (id) core_api->fail_at_call(unload_call, "\"%s\" is not loaded with those it names", id);
        else core_api->fail_at_call(unload_call, "prefab 0x%016" PRIx64 " is not loaded with those it names", root.id);
    }
    for (uint32_t i = 0; i < reached.count; i++) release_id(reached.prefabs[i]);
    core_api->free(reached.prefabs);
    if (is_last && !is_following) core_api->free(load);
}

// Without those it names; a stale handle fails the call.
static void load_alone(cog_prefab prefab) {
    ecs_prefab_get_own_state(prefab, load_call);
    hold_id(prefab);
}

static void unload_alone(cog_prefab prefab) {
    ecs_prefab_get_own_state(prefab, unload_call);
    release_id(prefab);
}

// Calls one with each of prefabs but {0}, failing call for NULL ones.
static void call_with_each(const cog_prefab *prefabs, uint32_t count, const char *call, void (*one)(cog_prefab)) {
    if (!prefabs && count) {
        core_api->fail_at_call(call, "prefabs is NULL for %" PRIu32 " prefabs", count);
        return;
    }
    for (uint32_t i = 0; i < count; i++)
        if (prefabs[i].id) one(prefabs[i]);
}

void ecs_prefabs_load(const cog_prefab *prefabs, uint32_t count, bool recursive) {
    call_with_each(prefabs, count, load_call, recursive ? load_recursively : load_alone);
}

void ecs_prefabs_unload(const cog_prefab *prefabs, uint32_t count, bool recursive) {
    call_with_each(prefabs, count, unload_call, recursive ? unload_recursively : unload_alone);
}

// ---- asking

// Whether a load has yet to load what prefab names.
static bool is_to_be_followed(cog_prefab prefab) {
    core_api->mutex_lock(&loads.lock);
    const recursive_load *load = loads.first;
    while (load && !has_prefab(&load->reached, load->followed_count, prefab)) load = load->next;
    core_api->mutex_unlock(&loads.lock);
    return load;
}

// Whether root was loaded with all it names, and not all of that has arrived or failed yet.
static bool is_arriving(cog_prefab root) {
    core_api->mutex_lock(&loads.lock);
    const recursive_load *load = *find_load(root);
    bool arriving = load && load->followed_count < load->reached.count;
    core_api->mutex_unlock(&loads.lock);
    return arriving;
}

// The state of root and of all it names, and those name.
static cog_resource_state get_reached_state(cog_prefab root) {
    if (is_arriving(root)) return COG_RESOURCE_PENDING;
    ecs_prefab_list reached = {};
    ecs_prefab_list_add(&reached, root);
    bool is_pending = false, has_failed = false, is_followed = true;
    for (uint32_t i = 0; i < reached.count && !is_pending; i++) {
        cog_prefab prefab = reached.prefabs[i];
        cog_resource_state state = ecs_prefab_get_own_state(prefab, nullptr);
        is_pending = state == COG_RESOURCE_PENDING;
        has_failed |= state == COG_RESOURCE_FAILED;
        // Asked before the states of those it names, which are loaded once it is followed.
        if (is_to_be_followed(prefab)) is_followed = false;
        ecs_prefab *held = ecs_prefab_hold(prefab);
        if (!held) continue;
        const ecs_prefab_list *named = ecs_prefab_get_named(held);
        for (uint32_t at = 0; at < named->count; at++) ecs_prefab_list_add(&reached, named->prefabs[at]);
        ecs_prefab_release(held);
    }
    core_api->free(reached.prefabs);
    // One not loaded reads as failed, and another load may be about to load it.
    if (is_pending || (has_failed && !is_followed)) return COG_RESOURCE_PENDING;
    return has_failed ? COG_RESOURCE_FAILED : COG_RESOURCE_READY;
}

cog_resource_state ecs_prefab_get_state(cog_prefab prefab, bool recursive) {
    cog_resource_state own = ecs_prefab_get_own_state(prefab, "ecs_api->prefab_get_state");
    return recursive ? get_reached_state(prefab) : own;
}
