// The loader of prefabs' files, "*.prefab.json" (architecture.md, ECS, A prefab's file), in an object file of its own,
// which cog_prefab_loader_register alone brings in. It keeps the core registered as it registers itself.
//
// A file is walked twice: for its entities' numbers, since a field may name one further on, and for what is a copy or a
// part of one, which checks that it is JSON to its end; then for their names and components, recorded as any prefab's
// are. What is wrong with the file as a whole is found between the two and after them, so a third walk, to the entity
// that is wrong, gives its line.
//
// What a changed game or model breaks is warned of and skipped, all in the last walk, so in the file's order. An entity
// that a field names and is not there is led to LOST_ENTITY, and closing the prefab drops those below it and makes
// the other fields none.
//
// A file that copies others in waits for them after the first walk, and is read again once they are there: the wait
// may be dropped with no call, so nothing is kept for it. Each copy is a command of its own, and what its entries give
// is recorded after it. A value taken from the prefab inside, to be changed in part, holds that one's ids, which are
// led to the copy's before the file's fields go over it.

#include "ecs/builtin/ecs.h"
#include "core/api.h"
#include "platform/api.h"
#include "cog/json.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// An entity's parent by its place: none, one that the file does not number, above a part in its copy, or one that is
// not there.
constexpr uint32_t NO_PARENT = UINT32_MAX, UNNUMBERED_PARENT = UINT32_MAX - 1, LOST_PARENT = UINT32_MAX - 2;

// The position of a part that is not there, as ecs_prefab_find_below gives it, and of one while those it is below are
// found.
constexpr uint32_t LOST = UINT32_MAX, FINDING = UINT32_MAX - 1;

// What a number that names no entity, or a part that is not there, is read as: an id that no buffer reserves.
static const cog_entity LOST_ENTITY = {UINT32_MAX, UINT32_MAX};

typedef struct file_entity {
    uint64_t number;
    const char *prefab;       // the id of the one it is a copy of; NULL for none
    const char *part;         // its name in the copy it is a part of; NULL for none
    uint64_t of;              // the number of the entity that part is below
    cog_entity entity;        // recorded in the file's buffer
    const ecs_prefab *copied; // of a copy and of a part, once found; NULL for any other entity
    uint32_t copy_index;      // its copy's root's, which its others' follow in tree order
    uint32_t position;        // in copied, or one of the two above
    uint32_t parent;          // a place, or one of the three parents above
} file_entity;

// A file being loaded. Its entities are told by their place in its array.
typedef struct prefab_file {
    const char *id;
    cog_bytes bytes;
    file_entity *entities;
    uint32_t count, capacity;
    uint32_t *places;        // a hash table by number: an entity's place in the array plus 1, 0 for none
    uint32_t place_mask;     // their number less 1, a power of two's
    cog_command_buffer buffer;
    const cog_entity *recorded; // every entity in buffer by its index, a copy's that the file does not number too
    uint32_t *recorded_places;  // by the same index, its place plus 1, 0 for one not numbered
    bool has_lost;              // something names an entity that is not there
    uint32_t warned_line;       // of the last warning, which the next one's is counted on from
    const char *warned_at;
    const char *component;      // the name of the one being read
    const cog_field *entity_field; // and its field that read_entity is asked for
    uint64_t number;            // of the entity being read
    cog_component_reading reading;
} prefab_file;

// Gives the reading in, at the entity at index, for cog_json_fail to name its line.
static void open_at_entity(const prefab_file *file, uint32_t index, cog_json *in) {
    *in = cog_json_open(file->bytes);
    cog_json_begin_array(in);
    for (uint32_t i = 0; cog_json_take_item(in) && i < index; i++) cog_json_skip(in);
}

// The string due, in the thread's arena.
static const char *read_text(cog_json *in) {
    cog_json_string string = cog_json_read_string(in);
    char *text = core_api->arena_alloc(core_api->get_thread_arena(), string.size + 1, 1);
    cog_json_copy_string(in, string, text, string.size + 1);
    return text;
}

// Warns of what in, the last walk or a copy of it, reached last. Those walks go on from one warning to the next, so
// the lines are counted once.
[[gnu::format(printf, 3, 4)]] static void warn(prefab_file *file, const cog_json *in, const char *fmt, ...) {
    char text[COG_JSON_PROBLEM_SIZE];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    for (; file->warned_at < in->latest; file->warned_at++) file->warned_line += *file->warned_at == '\n';
    core_api->log(COG_LOG_WARN, "%s: line %" PRIu32 ": %s", file->id, file->warned_line, text);
}

static void warn_of_component(void *payload, cog_json *in, const char *text) {
    warn(payload, in, "%s", text);
}

// ---- numbers, and what is a copy

// Where number is among the places, or the free one it would take.
static uint32_t *find_place(const prefab_file *file, uint64_t number) {
    uint32_t at = (uint32_t)(number * 0x9e3779b97f4a7c15u >> 32);
    for (;; at++) {
        uint32_t *place = &file->places[at & file->place_mask];
        if (!*place || file->entities[*place - 1].number == number) return place;
    }
}

static void add_entity(prefab_file *file, file_entity entity) {
    if (file->count == file->capacity) {
        file->capacity = file->capacity ? file->capacity * 2 : 64;
        file->entities = core_api->realloc(file->entities, file->capacity * sizeof *file->entities);
    }
    file->entities[file->count++] = entity;
}

static uint64_t read_number(cog_json *in) {
    uint64_t number = cog_json_read_uint64(in);
    if (!number) cog_json_fail(in, "an entity's number is a whole one from 1");
    return number;
}

// Takes the number of the entity that begins, and what it is a copy or a part of.
static void read_identity(prefab_file *file, cog_json *in) {
    file_entity entity = {.parent = NO_PARENT};
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "entity")) entity.number = read_number(in);
        else if (cog_json_is_equal(name, "prefab")) entity.prefab = read_text(in);
        else if (cog_json_is_equal(name, "part")) entity.part = read_text(in);
        else if (cog_json_is_equal(name, "of")) entity.of = read_number(in);
        else cog_json_skip(in);
    }
    if (!entity.number) cog_json_fail(in, "an entity has no number, \"entity\"");
    if (!entity.part != !entity.of) cog_json_fail(in, "\"part\" and \"of\" go together");
    if (entity.part && entity.prefab) cog_json_fail(in, "an entity is a copy, \"prefab\", or a \"part\" of one");
    add_entity(file, entity);
}

// Takes every entity's number, and finds each one's place.
static void read_identities(prefab_file *file, cog_json *in) {
    cog_json_begin_array(in);
    while (cog_json_take_item(in)) read_identity(file, in);
    if (!cog_json_close(in)) return;
    if (!file->count) cog_json_fail(in, "it has no entity");
    uint32_t place_count = 2;
    while (place_count < 2 * file->count) place_count *= 2;
    file->places = core_api->arena_alloc_zero(core_api->get_thread_arena(), place_count * sizeof *file->places,
                                              alignof(uint32_t));
    file->place_mask = place_count - 1;
    for (uint32_t i = 0; i < file->count; i++) {
        uint32_t *place = find_place(file, file->entities[i].number);
        if (*place) {
            open_at_entity(file, i, in);
            cog_json_fail(in, "a second entity is numbered %" PRIu64, file->entities[i].number);
            return;
        }
        *place = i + 1;
    }
}

// ---- copies

// Records every entity, in the array's order, which siblings keep: the file's own, bare for now, for the ids that
// fields name, and the copies. A copy whose prefab failed to load is recorded as one of the file's own.
static void record_entities(prefab_file *file) {
    cog_entity *made = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), cog_entity, file->count);
    for (uint32_t i = 0; i < file->count;) {
        file_entity *first = &file->entities[i];
        uint32_t run = 1; // of the file's own, recorded together
        if (first->prefab) {
            first->copied = ecs_command_buffer_copy_prefab(file->buffer, &(cog_prefab_copies){
                .prefab = {core_api->resource_id(first->prefab).id}, .count = 1, .roots = &first->entity});
            if (!first->copied)
                ecs_command_buffer_create_entities(file->buffer, 1, nullptr, nullptr, 0, &first->entity);
            first->copy_index = first->entity.index;
        } else if (!first->part) {
            while (i + run < file->count && !first[run].prefab && !first[run].part) run++;
            ecs_command_buffer_create_entities(file->buffer, run, nullptr, nullptr, 0, made);
            for (uint32_t at = 0; at < run; at++) first[at].entity = made[at];
        }
        i += run;
    }
    uint32_t recorded_count;
    file->recorded = ecs_command_buffer_list_entities(file->buffer, &recorded_count);
    file->recorded_places = core_api->arena_alloc_zero(
        core_api->get_thread_arena(), recorded_count * sizeof *file->recorded_places, alignof(uint32_t));
}

// Finds the part at index, and before it each part it is below. climbed has room for every entity.
static void find_part(prefab_file *file, cog_json *in, uint32_t index, uint32_t *climbed) {
    uint32_t depth = 0, at = index;
    for (; file->entities[at].part && !file->entities[at].copied && file->entities[at].position != LOST; depth++) {
        file_entity *part = &file->entities[at];
        uint32_t place = *find_place(file, part->of);
        if (part->position == FINDING || !place) {
            open_at_entity(file, at, in);
            if (place) cog_json_fail(in, "entity %" PRIu64 " is a part of itself: their \"of\" go round", part->number);
            else cog_json_fail(in, "no entity is numbered %" PRIu64, part->of);
            return;
        }
        part->position = FINDING;
        climbed[depth] = at;
        at = place - 1;
    }
    for (; depth > 0; depth--) {
        const file_entity *above = &file->entities[at];
        at = climbed[depth - 1];
        file_entity *part = &file->entities[at];
        if (!above->prefab && !above->part) {
            open_at_entity(file, at, in);
            cog_json_fail(in, "entity %" PRIu64 " is no copy of a prefab, nor a part of one", part->of);
            return;
        }
        part->position = above->copied ? ecs_prefab_find_below(above->copied, above->position, part->part) : LOST;
        if (part->position == LOST) {
            part->entity = LOST_ENTITY;
            file->has_lost = true;
            continue;
        }
        part->copied = above->copied;
        part->copy_index = above->copy_index;
        part->entity = file->recorded[part->copy_index + part->position];
    }
}

// Finds every part, and each recorded entity's place.
static void find_parts(prefab_file *file, cog_json *in) {
    uint32_t *climbed = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), uint32_t, file->count);
    for (uint32_t i = 0; i < file->count; i++) {
        find_part(file, in, i, climbed);
        if (in->problem[0]) return;
        if (file->entities[i].position == LOST) continue;
        uint32_t *place = &file->recorded_places[file->entities[i].entity.index];
        if (*place) {
            open_at_entity(file, i, in);
            cog_json_fail(in, "entities %" PRIu64 " and %" PRIu64 " are the same part",
                          file->entities[*place - 1].number, file->entities[i].number);
            return;
        }
        *place = i + 1;
    }
}

// ---- entities

static cog_entity read_entity(void *payload, cog_json *in) {
    prefab_file *file = payload;
    const char *start = in->file;
    in->file = in->at; // a problem's line, which nobody reads, is counted from here
    uint64_t number = cog_json_read_uint64(in);
    in->file = start;
    if (in->problem[0]) return (cog_entity){};
    uint32_t place = *find_place(file, number);
    if (place) return file->entities[place - 1].entity;
    if (file->entity_field->is_parent)
        warn(file, in, "%s's \"%s\": no entity is numbered %" PRIu64 ", so entity %" PRIu64
             " is dropped with all below it", file->component, file->entity_field->name, number, file->number);
    else
        warn(file, in, "%s's \"%s\": no entity is numbered %" PRIu64, file->component, file->entity_field->name,
             number);
    file->has_lost = true;
    return LOST_ENTITY;
}

// The component a file names, and its description; 0, warned of, for one that no file holds.
static cog_component find_component(prefab_file *file, cog_json *in, cog_json_string name, cog_component_desc *desc) {
    cog_component component = ecs_component_count();
    const char *registered = nullptr;
    for (; component; component--)
        if (ecs_component_info(component, &registered, nullptr) && cog_json_is_equal(name, registered)) break;
    if (component && ecs_component_get_file_desc(component, desc)) {
        file->component = registered;
        return component;
    }
    warn(file, in, component ? "component \"%.*s\" is not described" : "no component is named \"%.*s\"",
         name.size < 64 ? (int)name.size : 64, name.ptr);
    return 0;
}

// The components of one entity as they are read, with room for every one registered.
typedef struct entity_components {
    cog_component *components;
    void **values; // NULL for one to be removed
    uint32_t count;
} entity_components;

// Gives value what component is read over: what the entity has of it in the prefab it is copied from, or its default.
static void begin_value(const prefab_file *file, const file_entity *entity, cog_component component,
                        const cog_component_desc *desc, bool is_inherited, void *value) {
    uint32_t size = ecs_component_size(component);
    const void *inner = is_inherited && entity->copied
                            ? ecs_prefab_get_value(entity->copied, entity->position, component) : nullptr;
    if (size) memcpy(value, inner ? inner : desc->default_value, size);
    if (inner) ecs_prefab_lead_entities(entity->copied, component, value, file->recorded + entity->copy_index);
}

// Reads the component due over what it was given before, or else over what begin_value gives; null removes it.
static void read_component(prefab_file *file, cog_json *in, cog_json_string name, const file_entity *entity,
                           entity_components *read) {
    cog_component_desc desc;
    cog_component component = find_component(file, in, name, &desc);
    if (!component) {
        cog_json_skip(in);
        return;
    }
    uint32_t at = 0;
    while (at < read->count && read->components[at] != component) at++;
    bool is_first = at == read->count;
    if (is_first) {
        read->components[read->count++] = component;
        read->values[at] = nullptr;
    }
    if (cog_json_get_type(in) == COG_JSON_NULL) {
        cog_json_read_null(in);
        read->values[at] = nullptr;
        return;
    }
    if (!read->values[at]) {
        uint32_t size = ecs_component_size(component);
        read->values[at] = core_api->arena_alloc(core_api->get_thread_arena(), size ? size : 1, alignof(max_align_t));
        begin_value(file, entity, component, &desc, is_first, read->values[at]);
    }
    ecs_component_read_json(component, in, read->values[at], &file->reading, &file->entity_field);
}

// Drops the components to be removed.
static void drop_removed(entity_components *read) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < read->count; i++) {
        if (!read->values[i]) continue;
        read->components[kept] = read->components[i];
        read->values[kept++] = read->values[i];
    }
    read->count = kept;
}

// The parent an entity has with what it was given.
static uint32_t find_parent(const prefab_file *file, const file_entity *entity, const entity_components *read) {
    cog_component component;
    const cog_field *field = ecs_parent_field_get(&component);
    for (uint32_t i = 0; field && i < read->count; i++) {
        if (read->components[i] != component) continue;
        cog_entity parent = {};
        if (read->values[i]) memcpy(&parent, (const uint8_t *)read->values[i] + field->offset, sizeof parent);
        if (!parent.index) return NO_PARENT;
        if (cog_entity_equal(parent, LOST_ENTITY)) return LOST_PARENT;
        uint32_t place = file->recorded_places[parent.index];
        return place ? place - 1 : UNNUMBERED_PARENT;
    }
    return entity->part ? UNNUMBERED_PARENT : NO_PARENT;
}

// Whether what an entity of a copy has in the end fits a row.
static bool copied_row_fits(const file_entity *entity, const entity_components *read) {
    cog_arena *arena = core_api->get_thread_arena();
    uint32_t inner_count, count = 0;
    const cog_component *inner = ecs_prefab_get_components(entity->copied, entity->position, &inner_count);
    cog_component *all = COG_ARENA_ALLOC_ARRAY(arena, cog_component, inner_count + read->count);
    for (uint32_t i = 0; i < inner_count; i++) {
        uint32_t at = 0;
        while (at < read->count && read->components[at] != inner[i]) at++;
        if (at == read->count) all[count++] = inner[i];
    }
    for (uint32_t i = 0; i < read->count; i++)
        if (read->values[i]) all[count++] = read->components[i];
    return ecs_row_fits(all, count);
}

// Records what an entity of a copy is given, the removals first, to make room for the rest.
static void record_changes(const prefab_file *file, const file_entity *entity, const entity_components *read) {
    for (uint32_t i = 0; i < read->count; i++)
        if (!read->values[i]) ecs_command_buffer_remove(file->buffer, &entity->entity, 1, read->components[i]);
    for (uint32_t i = 0; i < read->count; i++)
        if (read->values[i])
            ecs_command_buffer_set_or_add(file->buffer, &entity->entity, 1, read->components[i], read->values[i]);
}

// Passes over the entity due, a part that is not there, warning of it unless what it is a part of is not there either.
static void skip_lost_part(prefab_file *file, cog_json *in, const file_entity *part) {
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "part") && file->entities[*find_place(file, part->of) - 1].copied)
            warn(file, in, "no part \"%.128s\" is below entity %" PRIu64 ", so entity %" PRIu64
                 " is dropped with all below it", part->part, part->of, part->number);
        cog_json_skip(in);
    }
}

// Records what the entity due is given.
static void read_file_entity(prefab_file *file, cog_json *in, uint32_t index, entity_components *read) {
    file_entity *entity = &file->entities[index];
    if (entity->position == LOST) {
        entity->parent = LOST_PARENT;
        skip_lost_part(file, in, entity);
        return;
    }
    cog_json_string name;
    read->count = 0;
    file->number = entity->number;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (cog_json_is_equal(name, "prefab") && !entity->copied)
            warn(file, in, "\"%.128s\" failed to load, or is no prefab: entity %" PRIu64 " has what the file gives it "
                 "alone", entity->prefab, entity->number);
        if (cog_json_is_equal(name, "name"))
            ecs_command_buffer_set_entity_name(file->buffer, entity->entity, read_text(in));
        else if (cog_json_is_equal(name, "entity") || cog_json_is_equal(name, "prefab") ||
                 cog_json_is_equal(name, "part") || cog_json_is_equal(name, "of"))
            cog_json_skip(in);
        else read_component(file, in, name, entity, read);
    }
    if (in->problem[0]) return;
    entity->parent = find_parent(file, entity, read);
    if (!entity->copied) drop_removed(read);
    if (!(entity->copied ? copied_row_fits(entity, read) : ecs_row_fits(read->components, read->count))) {
        open_at_entity(file, index, in);
        cog_json_fail(in, "entity %" PRIu64 "'s components are more than a chunk holds", entity->number);
        return;
    }
    if (entity->copied)
        record_changes(file, entity, read);
    else
        ecs_command_buffer_add_components(file->buffer, &entity->entity, 1, read->components,
                                          (const void *const *)read->values, read->count);
}

static void read_entities(prefab_file *file, cog_json *in) {
    cog_arena *arena = core_api->get_thread_arena();
    uint32_t component_count = ecs_component_count();
    entity_components read = {.components = COG_ARENA_ALLOC_ARRAY(arena, cog_component, component_count),
                              .values = COG_ARENA_ALLOC_ARRAY(arena, void *, component_count)};
    *in = cog_json_open(file->bytes);
    cog_json_begin_array(in);
    for (uint32_t i = 0; cog_json_take_item(in); i++) {
        size_t mark = core_api->arena_mark(arena);
        read_file_entity(file, in, i, &read);
        core_api->arena_reset_to(arena, mark);
    }
}

// The one entity with no parent; fails in where the parents that the file gives go round or another has none either. A
// round through what it does not number is left for ecs_prefab_create to find.
static cog_entity find_root(const prefab_file *file, cog_json *in) {
    // By place, the entity whose climb first passed it, plus 1.
    uint32_t *climbed = core_api->arena_alloc_zero(core_api->get_thread_arena(), file->count * sizeof *climbed,
                                                   alignof(uint32_t));
    const file_entity *root = nullptr;
    for (uint32_t i = 0; i < file->count; i++) {
        const file_entity *entity = &file->entities[i];
        uint32_t at = i;
        for (; at < file->count && !climbed[at]; at = file->entities[at].parent) climbed[at] = i + 1;
        if (at < file->count && climbed[at] == i + 1) {
            open_at_entity(file, at, in);
            cog_json_fail(in, "entity %" PRIu64 " is below itself: its parents go round", file->entities[at].number);
            return (cog_entity){};
        }
        if (entity->parent != NO_PARENT) continue;
        if (root) {
            open_at_entity(file, i, in);
            cog_json_fail(in, "entity %" PRIu64 " has no parent, as entity %" PRIu64 " has none: a prefab has one root",
                          entity->number, root->number);
            return (cog_entity){};
        }
        root = entity;
    }
    if (root) return root->entity;
    open_at_entity(file, 0, in);
    cog_json_fail(in, "every entity has a parent: a prefab has one root");
    return (cog_entity){};
}

// ---- loading

static void read_file_again(void *payload, cog_resource res, const bool *failed, uint32_t count);

// Waits for the prefabs that file copies in, to load it again then; false where it copies none.
static bool wait_for_prefabs(const prefab_file *file, cog_resource res) {
    const char **ids = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), const char *, file->count);
    uint32_t count = 0;
    for (uint32_t i = 0; i < file->count; i++)
        if (file->entities[i].prefab) ids[count++] = file->entities[i].prefab;
    if (count) core_api->resources_wait(res, ids, count, read_file_again, nullptr);
    return count > 0;
}

// Makes the prefab of a file whose entities are numbered, or fails its id for what is wrong in it.
static void create_prefab(prefab_file *file, cog_json *in, cog_resource res) {
    cog_entity root = {};
    if (!in->problem[0]) {
        file->buffer = ecs_prefab_get_command_buffer();
        record_entities(file);
        find_parts(file, in);
    }
    if (!in->problem[0]) read_entities(file, in);
    if (!in->problem[0]) root = find_root(file, in);
    if (!in->problem[0]) {
        ecs_prefab_close(res, file->buffer, root, file->has_lost);
        return;
    }
    ecs_command_buffer_discard(file->buffer);
    core_api->resource_fail(res, "%s", in->problem);
}

// Loads the file, or, unless the prefabs it copies in were waited for, starts waiting for them.
static void load_file(cog_resource res, const char *id, cog_bytes bytes, bool has_waited) {
    prefab_file file = {.id = id, .bytes = bytes, .warned_line = 1, .warned_at = bytes.ptr};
    file.reading = (cog_component_reading){
        .res = res, .payload = &file, .read_entity = read_entity, .warn = warn_of_component};
    cog_json in = cog_json_open(bytes);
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
