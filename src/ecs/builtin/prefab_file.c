// The loader of prefabs' files, "*.prefab.json" (architecture.md, ECS, A prefab's file), in an object file of its own,
// which cog_prefab_loader_register alone brings in. It keeps the core registered as it registers itself. Its entities
// are read by entity_read_json.c.
//
// A file that copies others in waits for them after the first walk, and is read again once they are there: the wait
// may be dropped with no call, so nothing is kept for it.

#include "ecs/builtin/entity_read_json.h"
#include "core/api.h"
#include "platform/api.h"

static void read_file_again(void *payload, cog_resource res, const bool *failed, uint32_t count);

// Waits for the prefabs that file copies in, to load it again then; false where it copies none.
static bool wait_for_prefabs(const ecs_entities_reading *file, cog_resource res) {
    const char **ids = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), const char *, file->count);
    uint32_t count = 0;
    for (uint32_t i = 0; i < file->count; i++)
        if (file->entities[i].prefab) ids[count++] = file->entities[i].prefab;
    if (count) core_api->resources_wait(res, ids, count, read_file_again, nullptr);
    return count > 0;
}

// Takes every entity's number, and finds each one's place.
static void read_identities(ecs_entities_reading *file, cog_json *in) {
    ecs_entities_read_identities(file, in);
    if (!cog_json_close(in)) return;
    if (!file->count) cog_json_fail(in, "it has no entity");
    ecs_entities_find_places(file, in);
}

// Makes the prefab of a file whose entities are numbered, or fails its id for what is wrong in it.
static void create_prefab(ecs_entities_reading *file, cog_json *in, cog_resource res) {
    cog_entity root = {};
    if (!in->problem[0]) {
        file->buffer = ecs_prefab_get_command_buffer();
        root = ecs_entities_record(file, in);
    }
    if (!in->problem[0]) {
        ecs_prefab_close(res, file->buffer, root, file->has_lost);
        return;
    }
    ecs_command_buffer_discard(file->buffer);
    core_api->resource_fail(res, "%s", in->problem);
}

// Loads the file, or, unless the prefabs it copies in were waited for, starts waiting for them.
static void load_file(cog_resource res, const char *id, cog_bytes bytes, bool has_waited) {
    cog_json in = cog_json_open(bytes);
    ecs_entities_reading file;
    ecs_entities_begin(&file, id, &in, res, nullptr);
    read_identities(&file, &in);
    if (in.problem[0] || has_waited || !wait_for_prefabs(&file, res)) create_prefab(&file, &in, res);
    core_api->free(file.entities);
}

static void load_again(void *, cog_resource res, cog_file_state state, cog_bytes bytes) {
    if (state == COG_FILE_READY) load_file(res, core_api->resource_id_of(res.id), bytes, true);
    else core_api->resource_fail(res, "its file could not be read again");
}

static void read_file_again(void *, cog_resource res, const bool *, uint32_t) {
    fs_api->resource_read(res, core_api->resource_id_of(res.id), load_again, nullptr);
}

static void load_prefab_file(void *, cog_resource res, const char *id, cog_bytes bytes, cog_bytes, bool) {
    load_file(res, id, bytes, false);
}

void cog_prefab_loader_register(void) {
    core_api->loader_register("*.prefab.json", COG_LOADER_READ_FILE, load_prefab_file, nullptr);
}
