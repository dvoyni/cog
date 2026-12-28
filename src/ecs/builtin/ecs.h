// ecs's private header: what the rest of ecs, the modules over it and ecs's tests read worlds, entities, components,
// tables, chunks, their versions and queries through (architecture.md, ECS).

#ifndef COG_ECS_H
#define COG_ECS_H

#include "cog.h"

// Chunks: each a block of ECS_CHUNK_SIZE bytes, its header first, then the entity ids' column and each component's,
// every column starting ECS_COLUMN_ALIGN bytes aligned. A row must fit in one chunk beside its id, which caps a
// component's size at ECS_COMPONENT_MAX_SIZE.
constexpr uint32_t ECS_CHUNK_SIZE = 16 * 1024;
constexpr uint32_t ECS_CHUNK_HEADER_SIZE = 64;
constexpr uint32_t ECS_COLUMN_ALIGN = 64;
constexpr uint32_t ECS_COMPONENT_MAX_SIZE = ECS_CHUNK_SIZE - ECS_CHUNK_HEADER_SIZE - ECS_COLUMN_ALIGN;

// Components (architecture.md, ECS, Components): ids from 1, in registration order. ecs_component_count gives the
// highest id registered; ecs_component_size an id's size, 0 for an id not registered.
uint32_t ecs_component_count(void);
uint32_t ecs_component_size(cog_component component);

// Whether a module derived a component that an alive entity has, as ecs_component_is_derived tells it with those not
// checked again: what a world's save asks for each it writes.
bool ecs_component_is_derived_unchecked(cog_world world, cog_entity entity, cog_component component);

bool ecs_component_get_desc(cog_component component, cog_component_desc *desc);

// A component's description where files hold it: false, silently, for one not described or with inspected fields alone.
static inline bool ecs_component_get_file_desc(cog_component component, cog_component_desc *desc) {
    return ecs_component_get_desc(component, desc) && (desc->field_count || !desc->inspected_count);
}

// The floats an item of a math type is, which a file has as an array of that many numbers; 0 for any other kind.
static inline uint32_t ecs_field_get_float_count(const cog_field *field) {
    bool is_math_type = field->kind >= COG_FIELD_KIND_VEC2 && field->kind <= COG_FIELD_KIND_INSETS;
    return is_math_type ? field->size / (uint32_t)sizeof(float) : 0;
}

// A resource written in place, made as it is read in no loader, for the entity it is read for.
typedef struct ecs_made_resource {
    uint64_t resource;
    cog_entity entity;
} ecs_made_resource;

// A world's save being read, or one component in no loader. Zeroed when begun; made is its reader's to free.
typedef struct ecs_save_reading {
    ecs_made_resource *made; // one inside another before it
    uint32_t made_count, made_capacity;
    cog_entity entity;       // the one being read
} ecs_save_reading;

// Destroys the resources made in place but for the first kept_count.
void ecs_save_drop_made(ecs_save_reading *save, uint32_t kept_count);

// cog_component_read_json, telling in *read_field which entity field it asks reading's read_entity for, where read_field
// is not NULL. With save not NULL it reads in no loader: a resource in place is made under a handle of its own, and in a
// world's save a spawn time, an age, comes out below 0, told from the drain that will bring it.
bool ecs_component_read_json(cog_component component, cog_json *in, void *value, cog_component_reading *reading,
                             const cog_field **read_field, ecs_save_reading *save);

// What the entities of one text, or one component, are written with, by entity_write_json.c: a prefab's file; a world's
// save, which has spawn times as ages, a resource by its id where it has one, and one in place whole or not at all; or
// what is shown to one who looks, which has what JSON lacks as text and warns of nothing.
typedef struct ecs_entity_writing {
    const char *call; // whom a warning names
    cog_json_writer *out;
    uint64_t (*get_number)(const void *payload, const cog_field *field, cog_entity entity); // in the text, of what field names; 0 for one not there
    const void *payload;
    bool is_save;
    float time; // the world's, in a save and in what is shown
    const cog_component_writing *shown; // cog_component_write_json's, which has none of the rest; NULL otherwise

    // The rest is of the entity being written, and entity_write_json.c's.
    uint64_t number;
    const char *name;             // NULL for none
    const char *component;        // the name of the one being written
    const cog_field **lost;       // inside a resource written in place in a save: where to tell a field that cannot be
} ecs_entity_writing;

// Writes a component's value as the object name, with each field of a table of its description. False, failing the
// call, where no object fits.
bool ecs_component_write_fields(const ecs_entity_writing *with, const char *name, const cog_field *fields,
                                uint32_t field_count, const void *value);

// Writes an entity of that number and name, NULL for none, and of its count components those that a file holds. values
// has each one's, any for a tag.
void ecs_entity_write_json(ecs_entity_writing *with, uint64_t number, const char *name,
                           const cog_component *components, const void *const *values, uint32_t count);

// The field described as the parent, and its component; NULL, and 0, while none is.
const cog_field *ecs_parent_field_get(cog_component *component);

// One item of a described component's, in whatever array or nested struct.
typedef struct ecs_field_item {
    const cog_field *field;
    uint32_t offset; // from the component's start
} ecs_field_item;

// The items listed for good as a component is described, so that no value's use walks its tables: its entities, the
// prefabs it names, its spawn times and its strings of the entity's own.
typedef enum ecs_listed_kind {
    ECS_LISTED_ENTITIES, ECS_LISTED_PREFABS, ECS_LISTED_SPAWN_TIMES, ECS_LISTED_OWN_STRINGS, ECS_LISTED_COUNT
} ecs_listed_kind;

// The component's items of kind, and how many there are: none for one not described.
const ecs_field_item *ecs_component_get_items(cog_component component, ecs_listed_kind kind, uint32_t *count);

// What every command and row asks of its components, by id, kept apart to be read inline: ECS_COMPONENT_* bits.
extern uint8_t *ecs_component_marks;
constexpr uint8_t ECS_COMPONENT_HAS_OWN_STRINGS = 1, ECS_COMPONENT_USED = 2;

static inline bool ecs_component_has_own_strings(cog_component component) {
    return __atomic_load_n(&ecs_component_marks[component], __ATOMIC_RELAXED) & ECS_COMPONENT_HAS_OWN_STRINGS;
}

// Notes that a command names component, registered, so its strings can no longer come to be the entity's own; whether
// they are. From any thread that records.
static inline bool ecs_component_use(cog_component component) {
    uint8_t marks = __atomic_load_n(&ecs_component_marks[component], __ATOMIC_RELAXED);
    if (!(marks & ECS_COMPONENT_USED))
        __atomic_store_n(&ecs_component_marks[component], marks | ECS_COMPONENT_USED, __ATOMIC_RELAXED);
    return marks & ECS_COMPONENT_HAS_OWN_STRINGS;
}

// Strings of the entity's own, which string.c copies and frees; a component without any is not touched. The first gives
// each of count values of component characters of its own in place of those it shares with what it was copied from; the
// second frees those of count values, leaving NULL; the last makes those of one value NULL.
void ecs_own_strings_copy(cog_component component, uint8_t *values, uint32_t count);
void ecs_own_strings_free(cog_component component, uint8_t *values, uint32_t count);
void ecs_own_strings_clear(cog_component component, uint8_t *value);

// Tables and chunks (architecture.md, ECS, Storage). A table holds every entity of exactly one set of components, its
// rows split into chunks. A chunk is a block of ECS_CHUNK_SIZE bytes, ECS_COLUMN_ALIGN bytes aligned: this header, then
// the entity ids' column at ECS_CHUNK_HEADER_SIZE, then each component's column at its table's offset. A table's
// capacity and offsets are the same in each of its chunks. Rows 0..count-1 of a chunk are live, and every chunk of a
// table but its last is full.
typedef struct ecs_table ecs_table;

// Where adding or removing one component leads from a table: NULL until first used.
typedef struct ecs_edge {
    cog_component component;
    ecs_table *add, *remove;
} ecs_edge;

// A chunk's header, published as cog_chunk_head: allocation is what was allocated, the block aligned within it. Its
// versions (architecture.md, ECS, Changes) live outside the block, grown as a pooled chunk joins a table of more
// components.
typedef cog_chunk_head ecs_chunk;

static_assert(sizeof(ecs_chunk) <= ECS_CHUNK_HEADER_SIZE, "a chunk's header fits before its ids");

typedef struct ecs_query ecs_query;

// A removal query watching a table: rows leaving the table go to its buffer's group.
typedef struct ecs_watcher {
    ecs_query *query;
    uint32_t group;
} ecs_watcher;

// A table begins with its published layout, which a record's table points at.
struct ecs_table {
    cog_table layout;
    ecs_chunk **chunks;
    uint32_t chunk_count, chunk_capacity;
    uint64_t hash;             // of components
    ecs_table *next_in_bucket; // in its world's hash
    ecs_edge *edges;           // in the order first used
    uint32_t edge_count, edge_capacity;
    ecs_watcher *watchers;     // the removal queries matching it, in no order
    uint32_t watcher_count, watcher_capacity;
    bool has_spawn_times;      // one of its components has a spawn time
    bool has_own_strings;      // one of its components has strings of the entity's own
};

static inline cog_entity *ecs_chunk_ids(ecs_chunk *chunk) {
    return (cog_entity *)((char *)chunk + ECS_CHUNK_HEADER_SIZE);
}

// The index of component in table's components, UINT32_MAX where the table lacks it.
static inline uint32_t ecs_column_of(const ecs_table *table, cog_component component) {
    return cog_table_find(&table->layout, component);
}

// Whether a row of these components fits a chunk beside its id.
bool ecs_row_fits(const cog_component *components, uint32_t count);

// The rows a chunk of these components holds, in this order, each column after the ids' ECS_COLUMN_ALIGN bytes
// aligned; 0 where one row does not fit. offsets gets each component's column's, 0 for a tag.
uint32_t ecs_chunk_layout(const cog_component *components, uint32_t count, uint32_t *offsets);

// A block of ECS_CHUNK_SIZE bytes, ECS_COLUMN_ALIGN bytes aligned, its header zeroed but for its allocation, and its
// release.
ecs_chunk *ecs_chunk_alloc(void);
void ecs_chunk_free(ecs_chunk *chunk);

typedef struct ecs_world ecs_world;

// The table of exactly these components, ascending, made on first use; one row must fit in its chunks.
ecs_table *ecs_table_get(ecs_world *world, const cog_component *components, uint32_t count);

// Places count reserved entities in rows appended to table, filling its last chunk and then new ones. values: each of
// the table's components' count values, in the table's order, back to back at the component's size. has_ages: their
// spawn times are told from world's time, below it by an age.
void ecs_table_append(ecs_world *world, ecs_table *table, uint32_t count, const cog_entity *entities,
                      const uint8_t *values, bool has_ages);

// The table's last chunk, or a new one where it is full or there is none, stamped for the rows about to arrive.
ecs_chunk *ecs_chunk_with_room(ecs_world *world, ecs_table *table);

// Gives world's time to the spawn times of count rows of chunk, a chunk of table, from row on, but for those of the
// components source has, the table the rows came from, NULL for none. With has_ages it is added to what is there.
void ecs_rows_fill_spawn_times(const ecs_world *world, const ecs_table *table, ecs_chunk *chunk, uint32_t row,
                               uint32_t count, const ecs_table *source, bool has_ages);

// Removes a row of table, filling it with the table's last row, whose entity's record follows it, so rows
// 0..count-1 of each chunk stay live. A last chunk emptied goes to world's pool. The removed entity's record is left
// as it is.
void ecs_table_remove(ecs_world *world, ecs_table *table, ecs_chunk *chunk, uint32_t row);

// The table of table's components with component added, or removed, through table's edges, made on first use.
// Adding one table has, or removing one it lacks, gives table; NULL where the row added to would not fit a chunk.
ecs_table *ecs_table_with(ecs_world *world, ecs_table *table, cog_component component);
ecs_table *ecs_table_without(ecs_world *world, ecs_table *table, cog_component component);

// The components of both lists, each ascending, once each and ascending, into merged, with room for both. Their number.
uint32_t ecs_components_merge(const cog_component *own, uint32_t own_count, const cog_component *added,
                              uint32_t added_count, cog_component *merged);

// The table of table's components and these, ascending: table itself where it has them all, NULL where a row of them all
// would not fit a chunk.
ecs_table *ecs_table_with_all(ecs_world *world, ecs_table *table, const cog_component *components, uint32_t count);

// The values an addition gives the rows it moves, for the components the table they leave lacks: its components,
// ascending, and value_count values of each, in their order, back to back at the component's size, the first row moved
// taking the ones at row and each next row the next; values NULL is zeroed.
typedef struct ecs_addition {
    const cog_component *components;
    uint32_t component_count, value_count;
    const uint8_t *values;
    uint32_t row;
    bool has_ages; // as ecs_table_append has it
} ecs_addition;

// Moves an alive entity's row to target, a memcpy per component both tables have, and fills the place it leaves with
// its old table's last row. addition gives the components target has and the table it left lacks; NULL where there are
// none.
void ecs_entity_move(ecs_world *world, cog_entity entity, ecs_table *target, const ecs_addition *addition);

// The number of table's rows where entities, count of them, begin with every one of them, in order; else 0.
uint32_t ecs_table_count_leading_rows(const ecs_table *table, const cog_entity *entities, uint32_t count);

// Moves every row of source to target, which has all its components and more, in order, a memcpy per column and chunk,
// and leaves source empty, its chunks in world's pool. No row loses a component, so no removal is buffered.
void ecs_table_move_rows(ecs_world *world, ecs_table *source, ecs_table *target, ecs_addition addition);

// Stamps every component of chunk, a chunk of table, with its world's version: a drain does so wherever it changes
// rows.
void ecs_chunk_stamp(ecs_world *world, ecs_table *table, ecs_chunk *chunk);

// Stamps chunk's column of table's component alone, with world's version, where table has it.
void ecs_chunk_stamp_component(ecs_world *world, ecs_table *table, ecs_chunk *chunk, cog_component component);

// The column of table's component in chunk, NULL where table lacks it or it is a tag.
void *ecs_chunk_column(ecs_table *table, ecs_chunk *chunk, cog_component component);

// Frees the own strings of count rows of chunk, a chunk of table, from its row first on, in the components target lacks,
// or in all of them where it is NULL. For a table with has_own_strings alone.
void ecs_table_free_own_strings(const ecs_table *table, ecs_chunk *chunk, uint32_t first, uint32_t count,
                                const ecs_table *target);

// Frees every table of world, its rows' own strings and its chunks, the pooled ones too.
void ecs_tables_destroy(ecs_world *world);

// Command buffers, which command.c defines; ecs_command_buffers_destroy frees world's and retires the handles taken.
typedef struct ecs_command_buffer ecs_command_buffer;

void ecs_command_buffers_destroy(ecs_world *world);

// A buffer taken from world's pool.
cog_command_buffer ecs_command_buffer_take(ecs_world *world);

// Takes a prefab's buffer for good and applies its commands, which puts its entities into its world, for the caller to
// read and free. names, in the thread's arena, gets the name each entity was given last by its index, NULL or empty
// for none, valid until the world is freed. NULL for {0}, silently, for a stale buffer and for a world's, which stays
// taken, failing call.
ecs_world *ecs_command_buffer_close(cog_command_buffer buffer, const char *call, const char *const **names);

// The id of every entity recorded into a prefab's buffer, by its index, {0} at 0, in the thread's arena; their number
// with that one. Those of one creation, and those of one copy, in the prefab's tree order, follow one another.
const cog_entity *ecs_command_buffer_list_entities(cog_command_buffer buffer, uint32_t *count);

// Records into a world's buffer a creation of count entities of table's components, table one of any world, for the
// caller to fill: gives the place of their values, laid out as ecs_table_append takes them, own strings among them now
// the command's, and in *entities that of their ids, reserved by ecs_entities_reserve, each to be given once. Both are
// there until the buffer's next command. Their spawn times are told from the time of the drain.
uint8_t *ecs_command_buffer_add_rows(cog_command_buffer buffer, const ecs_table *table, uint32_t count,
                                     cog_entity **entities);

// Prefabs, which prefab.c defines. ecs_prefab_hold gives what a handle holds, there until its ecs_prefab_release
// whatever becomes of the handle: NULL, silently, where there is none.
typedef struct ecs_prefab ecs_prefab;

ecs_prefab *ecs_prefab_hold(cog_prefab prefab);
void ecs_prefab_release(ecs_prefab *prefab);

// The position, in the prefab's tree order, of the entity that from asks copies of: the root's for {0}. False where it
// is not the prefab's.
bool ecs_prefab_find_copied_root(const ecs_prefab *prefab, cog_entity from, uint32_t *root_position);

// ecs_prefab_hold for a command that copies it: one not loaded starts loading, as prefab_get does, and a stale handle
// fails call.
ecs_prefab *ecs_prefab_hold_or_load(cog_prefab prefab, const char *call);

// command_buffer_instantiate_prefab, giving the prefab copied, which the command holds until it is applied or dropped;
// NULL where that gives false.
const ecs_prefab *ecs_command_buffer_copy_prefab(cog_command_buffer buffer, const cog_prefab_copies *copies);

// ecs_prefab_create for a loader that has lost some of the entities its file names. With drops_lost an entity whose
// parent is not there is dropped with all below it, and another entity field that names one not there is none, where
// prefab_create fails.
cog_prefab ecs_prefab_close(cog_resource res, cog_command_buffer buffer, cog_entity root, bool drops_lost);

// Drops from a prefab's own world each entity whose parent is not there, with all below it, and makes none every other
// entity field that names one not there.
void ecs_world_drop_lost(ecs_world *world);

// Prefabs, each once; zeroed when empty.
typedef struct ecs_prefab_list {
    cog_prefab *prefabs;
    uint32_t count, capacity;
} ecs_prefab_list;

// Adds prefab unless it is there.
void ecs_prefab_list_add(ecs_prefab_list *list, cog_prefab prefab);

// The prefabs that a prefab's described fields name, each once, itself among them where it does; there while it is held.
const ecs_prefab_list *ecs_prefab_get_named(const ecs_prefab *prefab);

// A handle's own state, failing call, unless it is NULL, for a stale one and for one of another type.
cog_resource_state ecs_prefab_get_own_state(cog_prefab prefab, const char *call);

// The entity's position in the prefab's tree order; UINT32_MAX where it is not one of its entities, as for {0}.
uint32_t ecs_prefab_get_position(const ecs_prefab *prefab, cog_entity entity);

// The number of entities a copy of the one at root_position has: it and all below it.
uint32_t ecs_prefab_get_entity_count(const ecs_prefab *prefab, uint32_t root_position);

// The name at index among those the prefab's entities have, and its entity's position; NULL past the last.
const char *ecs_prefab_get_name(const ecs_prefab *prefab, uint32_t index, uint32_t *position);

// The position of the first entity of that name below the one at position, itself left out; UINT32_MAX for none.
uint32_t ecs_prefab_find_below(const ecs_prefab *prefab, uint32_t position, const char *name);

// The components of the entity at position, ascending.
const cog_component *ecs_prefab_get_components(const ecs_prefab *prefab, uint32_t position, uint32_t *count);

// The value the entity at position has of component; NULL where it lacks it.
const void *ecs_prefab_get_value(const ecs_prefab *prefab, uint32_t position, cog_component component);

// Leads the entity fields of value, one of component's taken from the prefab, to a copy of the whole prefab, whose ids
// in tree order entities is.
void ecs_prefab_lead_entities(const ecs_prefab *prefab, cog_component component, void *value,
                              const cog_entity *entities);

// Whether a row of the components of the entity at root_position and these, ascending, fits a chunk.
bool ecs_prefab_root_fits(const ecs_prefab *prefab, uint32_t root_position, const cog_component *components,
                          uint32_t count);

// Fills copies' part_ids, zeroed, from entities, the ids of its copies as ecs_copies has them.
void ecs_prefab_fill_part_ids(const ecs_prefab *prefab, uint32_t root_position, const cog_entity *entities,
                              const cog_prefab_copies *copies);

// Copies as a command recorded them, each of the entity at root_position and all below it: the ids reserved, those of
// each copy's entities in tree order, one copy after another; and the components given to each copy's root, ascending,
// with count values of each, in their order, back to back at the component's size.
typedef struct ecs_copies {
    const ecs_prefab *prefab;
    uint32_t root_position;
    uint32_t count, component_count;
    const cog_entity *entities;
    const cog_component *components;
    const uint8_t *values;
} ecs_copies;

// Puts copies into world, alive.
void ecs_prefab_put_copies(ecs_world *world, const ecs_copies *copies);

// Queries, which query.c defines. ecs_queries_match matches a table just made against world's queries;
// ecs_queries_forget drops a table about to be freed from those that matched it; ecs_queries_destroy frees world's and
// makes their handles stale.
void ecs_queries_match(ecs_world *world, ecs_table *table);
void ecs_queries_forget(ecs_world *world, ecs_table *table);
void ecs_queries_destroy(ecs_world *world);

// Removal buffers (architecture.md, ECS, Changes). A query of a COG_TERM_REMOVED term watches every table it matches; a
// row leaving one and losing any of its REMOVED terms' components, by a destruction or a move, is copied first into the
// query's buffer, its id and its terms' values, an own string among them NULL. The buffer's chunks are laid out as the
// query's terms are: the ids' column at ECS_CHUNK_HEADER_SIZE, then each term's but excluded ones', its capacity
// fitting them all. Its rows are grouped by the optional terms they had, a group's offset of one they lacked being
// COG_NO_COLUMN, so each group's chunks are ordinary cog_chunks of its offsets. ecs_api->query_chunks hands out every
// group's rows, and its next call, or the first row buffered after, empties the groups, keeping their blocks.
typedef struct ecs_removal_group {
    uint32_t *offsets;  // as cog_chunk gives them: the ids' column's, then each term's
    ecs_chunk **chunks; // the first used hold rows, every one but the last used full; the rest are blocks kept
    uint32_t used, chunk_count;
} ecs_removal_group;

typedef struct ecs_removals {
    uint32_t capacity;       // rows per chunk
    uint32_t *term_offsets;  // each term's column in the layout, COG_NO_COLUMN for an excluded one, 0 for a tag
    ecs_removal_group *groups;
    uint32_t group_count;
    bool handed_out;         // its rows were handed out, to be emptied before any is buffered or handed out again
} ecs_removals;

// A query's removal buffer, for ecs's tests to read where ecs buffers it; NULL for 0, a stale query or one of no
// REMOVED term. Code over ecs walks it with ecs_api->query_chunks.
ecs_removals *ecs_query_removals(cog_query query);

// Buffers row of chunk, a chunk of table, for each removal query watching table whose REMOVED components target does
// not all have, before the row leaves; target is NULL for a destruction. Nothing is paid where none watches.
void ecs_removals_buffer(ecs_table *table, ecs_chunk *chunk, uint32_t row, const ecs_table *target);

// Stamps (architecture.md, ECS, Changes). A world's version goes up at each ecs_api->query_chunks,
// ecs_api->entity_write and drain; a stamp sets a chunk's column to the version of the call that made it, never
// lowering it, so a query whose version is a stamp's does not see it as a change. ecs_api->query_chunks and
// ecs_api->entity_write leave their stamps pending, and ecs_stamps_land, which query.c defines, lands them, skipping a
// handed-out chunk whose unchanged byte the game set. Every world call lands them first, through ecs_world_use, but for
// the command buffers' calls, which other threads make while the game may hold chunks; a stamp is only ever read by a
// world call, so none sees it unlanded.
typedef struct ecs_stamp {
    ecs_chunk *chunk;
    uint32_t column; // in its table's components
    uint64_t version;
} ecs_stamp;

void ecs_stamps_land(ecs_world *world);

// The paged index (architecture.md, ECS, Storage): an entity's index maps to its record, ECS_PAGE_RECORDS to a page,
// so finding it is one load and a compare. Index 0 is never given, so {0} is no entity. A record's generation is its
// entity's while the index is reserved or alive, and 0 while it is free, which no entity has. An entity is alive once
// placed in a table; reserved, it has none.
// A record is published as cog_record; while free, its row is the next free index, or 0 for none.
constexpr uint32_t ECS_PAGE_RECORDS = COG_WORLD_PAGE_RECORDS;

typedef cog_record ecs_record;

// The table a record's points at, NULL until placed.
static inline ecs_table *ecs_record_get_table(const ecs_record *record) {
    return (ecs_table *)record->table;
}

// A world. Its mutex guards taking, discarding and submitting command buffers, reserving ids and draining, which may
// run on several threads; nothing else in it is guarded.
struct ecs_world {
    // Published, first: the pages, each never moved, next_index and the version, the last a call took. Reserving,
    // under the mutex, publishes a grown directory and then next_index, both atomically, so a thread reading the index
    // beside it sees every page an index below next_index needs. A directory outgrown is kept until the world is
    // destroyed, since a reader may still hold it.
    cog_world_head head;
    uint32_t page_count, page_capacity;
    ecs_record ***retired_pages; // the directories outgrown
    uint32_t retired_count;
    uint32_t free;       // the first free index, or 0 for none

    ecs_table **tables; // in the order made
    uint32_t table_count, table_capacity;
    ecs_table **buckets; // tables by hash, chained; a power of two of them, or none
    uint32_t bucket_count;
    ecs_chunk **pooled; // emptied chunks, which new ones come from before any is allocated
    uint32_t pooled_count, pooled_capacity;

    cog_mutex mutex;
    ecs_command_buffer **buffers; // every buffer the world made, taken, queued or pooled
    uint32_t buffer_count;
    ecs_command_buffer *pool;                       // the buffers free to take
    ecs_command_buffer *queue_first, *queue_last;   // the buffers submitted, in order

    ecs_query **queries; // in no order
    uint32_t query_count, query_capacity;

    double time;             // what spawn times take

    bool records_prefab;     // a prefab's own, of no handle, which goes with its one buffer, closed or discarded

    bool has_ages;           // a save's, put together: an addition's spawn times are kept, told from the drain to come
    bool stamps_pending;     // a query's handed-out chunks or a write wait to be stamped
    ecs_stamp *writes;       // ecs_api->entity_write's pending stamps
    uint32_t write_count, write_capacity;
};

// A world of no handle, and its freeing, with everything it holds.
ecs_world *ecs_world_make(void);
void ecs_world_free(ecs_world *world);

// The world a handle holds: NULL for {0}, silently, and for a stale world, failing call.
ecs_world *ecs_world_get(cog_world world, const char *call);

// ecs_world_get for a world call, the pending stamps landed first.
ecs_world *ecs_world_use(cog_world world, const char *call);

// A new entity, reserved: a free index or a new one, under a generation no entity has had since the process started,
// so an id of another world, or a stale one, never matches a record.
cog_entity ecs_entity_reserve(ecs_world *world);

// Reserves count of them into entities, each made later than the one before, from any thread.
void ecs_entities_reserve(ecs_world *world, cog_entity *entities, uint32_t count);

// Places a reserved or alive entity at its row, which makes it alive.
void ecs_entity_place(ecs_world *world, cog_entity entity, ecs_table *table, ecs_chunk *chunk, uint32_t row);

// Frees a reserved or alive entity's index, so its id is stale at once.
void ecs_entity_free(ecs_world *world, cog_entity entity);

// The record of a reserved or alive entity; NULL for {0}, a stale id or another world's.
ecs_record *ecs_entity_record(ecs_world *world, cog_entity entity);

// ---- The api (api.c): the functions cog_ecs_builtin_register puts in ecs's api, each named ecs_ and its
// field (api.md, ecs).

cog_world ecs_world_create(void);
void ecs_world_destroy(cog_world world);
const cog_world *ecs_get_worlds(uint32_t *count);
void ecs_world_shrink(cog_world world);
const cog_world_head *ecs_world_head(cog_world world, const char *call);
uint64_t ecs_world_take_version(cog_world world);
bool ecs_entity_is_alive(cog_world world, cog_entity entity);
cog_component ecs_component_register(const char *name, uint32_t size);
bool ecs_component_info(cog_component component, const char **name, uint32_t *size);
cog_component ecs_component_find(const char *name);
cog_query ecs_query_create(cog_world world, const cog_term *terms, uint32_t count);
void ecs_query_destroy(cog_query query);
cog_chunk *ecs_query_chunks(cog_query query, uint32_t *count);
const void *ecs_entity_read(cog_world world, cog_entity entity, cog_component component);
void *ecs_entity_write(cog_world world, cog_entity entity, cog_component component);
cog_command_buffer ecs_world_get_command_buffer(cog_world world);
void ecs_command_buffer_discard(cog_command_buffer buffer);
void ecs_command_buffer_create_entities(cog_command_buffer buffer, uint32_t count, const cog_component *components,
                                        const void *const *values, uint32_t component_count, cog_entity *entities);
void ecs_command_buffer_destroy_entities(cog_command_buffer buffer, const cog_entity *entities, uint32_t count);
void ecs_command_buffer_add(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                            cog_component component, const void *values);
void ecs_command_buffer_remove(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                               cog_component component);
void ecs_command_buffer_set(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                            cog_component component, const void *values);
void ecs_command_buffer_set_or_add(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                                   cog_component component, const void *values);
void ecs_world_submit(cog_world world, cog_command_buffer buffer);
uint32_t ecs_world_drain_buffers(cog_world world);
uint32_t ecs_command_buffer_apply(cog_command_buffer buffer, const char *call);
void ecs_command_buffer_add_components(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                                       const cog_component *components, const void *const *values,
                                       uint32_t component_count);
bool ecs_component_describe(cog_component component, const cog_component_desc *desc);
bool ecs_component_get_desc(cog_component component, cog_component_desc *desc);
void ecs_derived_check_register(cog_component_is_derived_fn fn, void *payload);
bool ecs_component_is_derived(cog_world world, cog_entity entity, cog_component component);
cog_command_buffer ecs_prefab_get_command_buffer(void);
void ecs_command_buffer_set_entity_name(cog_command_buffer buffer, cog_entity entity, const char *name);
cog_prefab ecs_prefab_create(cog_resource res, cog_command_buffer buffer, cog_entity root);
void ecs_prefab_destroy(cog_prefab prefab);
cog_prefab ecs_prefab_get(const char *id);
cog_resource_state ecs_prefab_get_state(cog_prefab prefab, bool recursive);
cog_entity ecs_prefab_find(cog_prefab prefab, cog_entity below, const char *name);
const void *ecs_prefab_read(cog_prefab prefab, cog_entity entity, cog_component component);
bool ecs_command_buffer_instantiate_prefab(cog_command_buffer buffer, const cog_prefab_copies *copies);
void ecs_world_set_time(cog_world world, double seconds);
double ecs_world_get_time(cog_world world);
void ecs_string_set(char **string, const char *text);
void ecs_prefabs_load(const cog_prefab *prefabs, uint32_t count, bool recursive);
void ecs_prefabs_unload(const cog_prefab *prefabs, uint32_t count, bool recursive);

#endif
