// The reader of entities written as JSON (entity_read_json.c), which the loader of prefabs' files and the reader of a
// world's save share: its private header, for those two alone.

#ifndef COG_ECS_ENTITY_READ_JSON_H
#define COG_ECS_ENTITY_READ_JSON_H

#include "ecs/builtin/ecs.h"
#include "cog/json.h"

// An entity's parent by its place: none, one that the file does not number, above a part in its copy, or one that is
// not there.
constexpr uint32_t ECS_NO_PARENT = UINT32_MAX, ECS_UNNUMBERED_PARENT = UINT32_MAX - 1, ECS_LOST_PARENT = UINT32_MAX - 2;

typedef struct ecs_file_entity {
    uint64_t number;
    const char *prefab;       // the id of the one it is a copy of; NULL for none
    const char *part;         // its name in the copy it is a part of; NULL for none
    uint64_t of;              // the number of the entity that part is below
    cog_entity entity;        // recorded in the file's buffer
    const ecs_prefab *copied; // of a copy and of a part, once found; NULL for any other entity
    uint32_t copy_index;      // its copy's root's, which its others' follow in tree order
    uint32_t position;        // in copied, or one of the two above
    uint32_t parent;          // a place, or one of the three parents above
} ecs_file_entity;

// An array of entities being read, recorded into a prefab's buffer. They are told by their place in the array.
typedef struct ecs_entities_reading {
    const char *id;          // whom a warning names: the file's id, or the call
    cog_json start;          // the reading where the array is due
    ecs_save_reading *save;  // NULL in a prefab's file
    ecs_file_entity *entities;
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
} ecs_entities_reading;

// Begins one of the array that is due in start; res is the id being loaded, {0} in a save. file stays where it is.
void ecs_entities_begin(ecs_entities_reading *file, const char *id, const cog_json *start, cog_resource res,
                        ecs_save_reading *save);

// Gives the reading in, at the entity at index, for cog_json_fail to name its line.
void ecs_entities_open_at(const ecs_entities_reading *file, uint32_t index, cog_json *in);

// The steps, in order, each failing in for what is wrong, after which none follows. The first walks the array due in
// in, for every entity's number and what it is a copy or a part of, which checks that it is JSON to its end; entities
// is then the caller's to free, once the last step is done. The second finds each number's place.
void ecs_entities_read_identities(ecs_entities_reading *file, cog_json *in);
void ecs_entities_find_places(ecs_entities_reading *file, cog_json *in);

// Records them into file's buffer, one of a prefab's, in then past the array, and gives the first with no parent. Fails
// in for parents that go round, but not where they do through an entity the file does not number, and, but in a save,
// for any number of entities with no parent but one. Those that are lost, has_lost telling of them, are recorded too,
// for the closing to drop.
cog_entity ecs_entities_record(ecs_entities_reading *file, cog_json *in);

#endif
