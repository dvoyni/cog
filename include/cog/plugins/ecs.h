// cog/plugins/ecs.h: ecs's api: worlds, entities, components, queries and command buffers. Transcribed from
// docs/api.md, ecs; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_ECS_H
#define COG_PUBLIC_ECS_H

#include "../core.h"
#include "../json.h"
#include "../math.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_world          { uint64_t id; } cog_world;
typedef struct cog_entity         { uint32_t index, generation; } cog_entity;   // {0} = none
typedef uint32_t                  cog_component;   // dense, in registration order; 0 = none
typedef struct cog_query          { uint64_t id; } cog_query;
typedef struct cog_command_buffer { uint64_t id; } cog_command_buffer;
typedef struct cog_prefab         { uint64_t id; } cog_prefab;   // a resource's handle; {0} = none

// Queries: kept, made once. A term without flags requires its component.
#define COG_TERM_OPTIONAL (1u << 0)   // may lack it
#define COG_TERM_WITHOUT  (1u << 1)   // must lack it
#define COG_TERM_READONLY (1u << 2)   // its column is not stamped
#define COG_TERM_CHANGED  (1u << 3)   // only chunks where it changed since the query's previous walk
#define COG_TERM_REMOVED  (1u << 4)   // only rows that lost it, with their last values

typedef struct cog_term {
    cog_component component;
    uint32_t      flags;   // COG_TERM_*
} cog_term;

#define COG_NO_COLUMN UINT32_MAX   // a term's offset where the chunk's table lacks it, or excludes it

// A chunk of rows: the entity ids' column, then each term's, at offsets from base fixed per table. A term's stride is
// its component's size; a tag's column has size 0, at offset 0.
typedef struct cog_chunk {
    void           *base;        // the chunk's block
    uint32_t        count;       // rows 0..count-1, all live
    const uint32_t *offsets;     // from base: the ids' column, then each term's in order; COG_NO_COLUMN where it has none
    uint8_t         unchanged;   // set by the game before its next world call: the chunk is not stamped
} cog_chunk;

static inline void *cog_chunk_column(const cog_chunk *chunk, uint32_t term);   // the term's column; NULL for COG_NO_COLUMN
static inline cog_entity *cog_chunk_ids(const cog_chunk *chunk);   // its rows' entity ids

static inline bool cog_entity_equal(cog_entity a, cog_entity b);   // the same index and generation

// ecs's storage, published for the inline readers after the struct, which a plugin over a world runs per entity, where
// a call through the api would cost too much: a world's head, its records, its tables and their chunks. ecs alone
// writes them, but for a component's values, written as a query's are, and a chunk's versions, which cog_chunk_stamp
// and cog_record_stamp raise.
#define COG_WORLD_PAGE_RECORDS 1024u   // records per page of a world's index

typedef struct cog_table cog_table;

// What a chunk's block, a cog_chunk's base, begins with: its row count and its versions, one per component of its
// table, in the table's order, each the world's version at the last stamp of that column.
typedef struct cog_chunk_head {
    void     *allocation;         // ecs's own
    uint32_t  count;              // rows 0..count-1, all live
    uint32_t  version_capacity;   // ecs's own
    uint64_t *versions;
} cog_chunk_head;

// A table's layout, the same in each of its chunks: its components, ascending, each column's offset from a chunk's
// block and its component's size, and the rows a chunk holds.
struct cog_table {
    cog_component *components;        // ascending
    uint32_t      *offsets;           // each component's column, in components' order; 0 for a tag
    uint32_t      *sizes;             // each component's size, in components' order; 0 for a tag
    uint32_t       component_count;
    uint16_t      *columns;           // by component id, up to its last component's: its index in components plus 1, 0 for none
    uint32_t       capacity;          // rows per chunk
};

// An entity's record in its world's index: where its row is.
typedef struct cog_record {
    uint32_t        generation;   // its entity's while reserved or alive, 0 while free
    uint32_t        row;          // in its chunk
    cog_table      *table;        // NULL while reserved: a drain places it
    cog_chunk_head *chunk;
} cog_record;

// What a world begins with: its index, an entity's index to its record, COG_WORLD_PAGE_RECORDS a page; and its
// version, which each world call and ecs_api->world_take_version raise.
typedef struct cog_world_head {
    cog_record **pages;        // published atomically, as reserving ids grows them from any thread
    uint32_t     next_index;   // the first index never given, published atomically after pages
    uint64_t     version;      // the last version a call took
} cog_world_head;

// Copies of a prefab, for ecs_api->command_buffer_instantiate_prefab.
typedef struct cog_prefab_copies {
    cog_prefab           prefab;
    uint32_t             count;
    cog_entity           from;         // {0} = the whole prefab; else one of its entities, which is each copy's root, and all below it
    const cog_component *components;   // given to each copy's root, over the prefab's own
    const void *const   *values;       // values[i]: count values of components[i], packed at its size; NULL, or values NULL, = zeroed
    uint32_t             component_count;
    cog_entity          *roots;        // filled with count ids; NULL = not wanted
    const cog_entity    *parts;        // entities of the prefab, whose ids in each copy are wanted
    uint32_t             part_count;
    cog_entity          *part_ids;     // filled with count * part_count ids, copy by copy in the order of parts; NULL = not wanted
} cog_prefab_copies;

typedef enum cog_field_kind {
    COG_FIELD_KIND_FLOAT, COG_FIELD_KIND_DOUBLE, COG_FIELD_KIND_BOOL,
    COG_FIELD_KIND_INT8, COG_FIELD_KIND_INT16, COG_FIELD_KIND_INT32, COG_FIELD_KIND_INT64,
    COG_FIELD_KIND_UINT8, COG_FIELD_KIND_UINT16, COG_FIELD_KIND_UINT32, COG_FIELD_KIND_UINT64,
    COG_FIELD_KIND_VEC2, COG_FIELD_KIND_VEC3, COG_FIELD_KIND_VEC4, COG_FIELD_KIND_QUAT, COG_FIELD_KIND_MAT4,
    COG_FIELD_KIND_RECT, COG_FIELD_KIND_INSETS, COG_FIELD_KIND_COLOR,
    COG_FIELD_KIND_ENUM, COG_FIELD_KIND_BITS,
    COG_FIELD_KIND_ENTITY, COG_FIELD_KIND_RESOURCE, COG_FIELD_KIND_STRUCT,
    COG_FIELD_KIND_SPAWN_TIME,
    COG_FIELD_KIND_STRING_REF, COG_FIELD_KIND_STRING_COPY,
    COG_FIELD_KIND_PREFAB
} cog_field_kind;

// One field of a component, or of a struct inside one: a row of its table. The COG_FIELD_* macros below fill it.
typedef struct cog_field {
    const char             *name;
    uint32_t                offset;        // in the component, or in the struct whose table this is
    uint32_t                size;          // of one item
    uint32_t                count;         // 1, or how many items its array has
    uint8_t                 kind;          // a cog_field_kind
    bool                    is_parent;     // this entity is the parent of the one that has the component
    bool                    is_next_sibling;   // this entity is the next one below the same parent
    const char *const      *names;         // an enum's, of 0, 1 and on; bits', of the lowest and on. NULL where one has none
    uint32_t                name_count;
    const struct cog_field *fields;        // a nested struct's own table
    uint32_t                field_count;
    const struct cog_resource_form *form;  // how a file writes a resource in place; NULL = by its id alone
} cog_field;

// What a resource is made from, which a file writes as an object where the resource's id would stand: a text's font,
// string and style. A plugin or a game gives one for a resource of its own by COG_FIELD_RESOURCE_FORM. It all lasts
// until the process ends, as a component's description does.
//
// value is a struct of its giver's own, which fields describes; a field a file leaves out is zero. Its resources are
// loaded for the id being loaded, and may be pending still. Its strings are COG_FIELD_STRING_REF, valid during make
// alone, so make copies what it keeps, and, as read gives them, until the resource changes or goes.
typedef struct cog_resource_form {
    const char      *label;         // names its sub-ids: "text" for "turret.prefab.json#text/0"
    const cog_field *fields;
    uint32_t         field_count;
    uint32_t         size;          // of value
    void            *payload;
    // Creates the resource into res, a sub-id of the id being loaded, inside its loader: a reload calls it again for
    // the same sub-id. False where value makes none, saying why through core_api->fail_at_call, which fails the load at
    // the object's line. One that fails later fails the whole id, as any of its sub-ids does. A world's save read makes
    // one in no loader, into a handle of core_api->new_resource_id with no id, and false leaves the field none.
    COG_THREADSAFE bool (*make)(void *payload, cog_resource res, const void *value);
    // Fills value, zeroed, with what the resource is made from now; false where it cannot tell, as for one gone.
    COG_THREADSAFE bool (*read)(void *payload, uint64_t resource, void *value);
} cog_resource_form;

// What a component's bytes hold. ecs keeps the pointers and copies nothing they point at, so it all lasts until the
// process ends. {0} describes a tag, so that files hold it.
typedef struct cog_component_desc {
    const cog_field *fields;            // what files, saves and copies know of: every entity field the game fills among them
    uint32_t         field_count;
    const cog_field *inspected;         // what tools may read besides, and no file, save or copy knows of
    uint32_t         inspected_count;
    const void      *default_value;     // the whole component's, which a field no file gives takes, kept and not copied; NULL = zeros
} cog_component_desc;

// A row of a component's table, from its struct's type and the field, its name the field's: the field is of the C type
// the macro takes, or an array of it, whose items it counts, and another does not compile, where the compiler can tell.
#define COG_FIELD_FLOAT(type, field)  COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, float, COG_FIELD_KIND_FLOAT, false)
#define COG_FIELD_DOUBLE(type, field) COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, double, COG_FIELD_KIND_DOUBLE, false)
#define COG_FIELD_BOOL(type, field)   COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, bool, COG_FIELD_KIND_BOOL, false)
#define COG_FIELD_INT8(type, field)   COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, int8_t, COG_FIELD_KIND_INT8, false)
#define COG_FIELD_INT16(type, field)  COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, int16_t, COG_FIELD_KIND_INT16, false)
#define COG_FIELD_INT32(type, field)  COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, int32_t, COG_FIELD_KIND_INT32, false)
#define COG_FIELD_INT64(type, field)  COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, int64_t, COG_FIELD_KIND_INT64, false)
#define COG_FIELD_UINT8(type, field)  COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, uint8_t, COG_FIELD_KIND_UINT8, false)
#define COG_FIELD_UINT16(type, field) COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, uint16_t, COG_FIELD_KIND_UINT16, false)
#define COG_FIELD_UINT32(type, field) COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, uint32_t, COG_FIELD_KIND_UINT32, false)
#define COG_FIELD_UINT64(type, field) COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, uint64_t, COG_FIELD_KIND_UINT64, false)
#define COG_FIELD_VEC2(type, field)   COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, cog_vec2, COG_FIELD_KIND_VEC2, false)
#define COG_FIELD_VEC3(type, field)   COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, cog_vec3, COG_FIELD_KIND_VEC3, false)
#define COG_FIELD_VEC4(type, field)   COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, cog_vec4, COG_FIELD_KIND_VEC4, false)
#define COG_FIELD_QUAT(type, field)   COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, cog_quat, COG_FIELD_KIND_QUAT, false)
#define COG_FIELD_MAT4(type, field)   COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, cog_mat4, COG_FIELD_KIND_MAT4, false)
#define COG_FIELD_RECT(type, field)   COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, cog_rect, COG_FIELD_KIND_RECT, false)
#define COG_FIELD_INSETS(type, field) COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, cog_insets, COG_FIELD_KIND_INSETS, false)
#define COG_FIELD_COLOR(type, field)  COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, cog_color, COG_FIELD_KIND_COLOR, false)
#define COG_FIELD_ENTITY(type, field) COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, cog_entity, COG_FIELD_KIND_ENTITY, false)
// A cog_entity that is the parent of the one that has the component: one field of the whole process, in the main table
// by itself, in no array and no nested struct.
#define COG_FIELD_PARENT(type, field) COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, cog_entity, COG_FIELD_KIND_ENTITY, true)
// A cog_entity that is the next one below the same parent, by which a world's save keeps the order: one field of the
// whole process, in the inspected table of the component that has the parent, by itself, in no array and no nested
// struct.
#define COG_FIELD_NEXT_SIBLING(type, field) \
    COG_FIELD_MAKE_ROW(type, field, #field, COG_FIELD_CHECK_TYPE(type, field, cog_entity), sizeof(cog_entity), \
                       COG_FIELD_KIND_ENTITY, false, true, NULL, 0, NULL, 0, NULL)
// The handle of any resource but a prefab, whatever its type. C's compiler refuses the types of the other macros alone,
// not another struct; C++'s refuses all but another struct of one uint64_t, its id.
#define COG_FIELD_RESOURCE(type, field) \
    COG_FIELD_MAKE_ROW(type, field, #field, COG_FIELD_CHECK_RESOURCE(type, field), sizeof(uint64_t), \
                       COG_FIELD_KIND_RESOURCE, false, false, NULL, 0, NULL, 0, NULL)
// COG_FIELD_RESOURCE, but a file may write the resource in place, by a pointer to its cog_resource_form, as well as by
// its id.
#define COG_FIELD_RESOURCE_FORM(type, field, form) \
    COG_FIELD_MAKE_ROW(type, field, #field, COG_FIELD_CHECK_RESOURCE(type, field), sizeof(uint64_t), \
                       COG_FIELD_KIND_RESOURCE, false, false, NULL, 0, NULL, 0, form)
// A cog_prefab, naming another prefab whole: held, it loads nothing (ecs_api->prefabs_load).
#define COG_FIELD_PREFAB(type, field) COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, cog_prefab, COG_FIELD_KIND_PREFAB, false)
// An enum, or an integer of any width that holds one, the names of its values 0, 1 and on after the field, NULL where a
// value has none; and an integer of bits, or an enum of them, the names of its bits from the lowest. In C a table with
// names stands at file scope, since they last as long as what is around them.
#define COG_FIELD_ENUM(type, field, ...) COG_FIELD_MAKE_NAMED_ROW(type, field, #field, COG_FIELD_KIND_ENUM, __VA_ARGS__)
#define COG_FIELD_BITS(type, field, ...) COG_FIELD_MAKE_NAMED_ROW(type, field, #field, COG_FIELD_KIND_BITS, __VA_ARGS__)
// A const char *, shared by all that hold it: a literal, or what core_api->string_keep gives. ecs copies the pointer
// and frees nothing.
#define COG_FIELD_STRING_REF(type, field) \
    COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, const char *, COG_FIELD_KIND_STRING_REF, false)
// A char *, the entity's own: every command given a value copies its characters, NULL staying NULL, so a literal may be
// given and the caller keeps what it gave; each copy of a prefab has its own; and ecs frees them as the entity, the
// component or the world goes, or a command sets the component. In either table of the desc. In a living entity only
// ecs_api->string_set changes one: what its pointer points at is freed, so a literal, or another entity's, is never
// written there, alone or with the whole value.
#define COG_FIELD_STRING_COPY(type, field) \
    COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, char *, COG_FIELD_KIND_STRING_COPY, false)
// A nested struct: its type, and its own table, an array defined before, whose offsets are in that struct.
#define COG_FIELD_STRUCT(type, field, item, table) \
    COG_FIELD_MAKE_ROW(type, field, #field, COG_FIELD_CHECK_TYPE(type, field, item), sizeof(item), \
                       COG_FIELD_KIND_STRUCT, false, false, NULL, 0, table, COG_FIELD_COUNT_ROWS(table), NULL)
// A float ecs fills with the world's time, ecs_api->world_get_time's, as its component comes onto an entity, by a
// creation, an addition or a copy, whatever value was given, as the drain applies it; a set by command, or a write,
// keeps what it is given. A world's save has it as how many seconds ago it was; a prefab's file has none, and its loader
// passes one over. It stands in the main table, in an array or a nested struct too, and its component is described
// before a world's first entity with it.
#define COG_FIELD_SPAWN_TIME(type, field) COG_FIELD_MAKE_PLAIN_ROW(type, field, #field, float, COG_FIELD_KIND_SPAWN_TIME, false)

// What those are made of, for them alone. size is the item's, from a check that refuses the field; item_size the same
// with no check, so that a refusal is told once.
#define COG_FIELD_MAKE_ROW(type, field, name, size, item_size, kind, is_parent, is_next_sibling, names, name_count, \
                           fields, field_count, form) \
    { name, (uint32_t)offsetof(type, field), size, (uint32_t)(sizeof(((type *)0)->field) / (item_size)), kind, \
      is_parent, is_next_sibling, names, name_count, fields, field_count, form }
#define COG_FIELD_MAKE_PLAIN_ROW(type, field, name, item, kind, is_parent) \
    COG_FIELD_MAKE_ROW(type, field, name, COG_FIELD_CHECK_TYPE(type, field, item), sizeof(item), kind, is_parent, \
                       false, NULL, 0, NULL, 0, NULL)
#define COG_FIELD_MAKE_NAMED_ROW(type, field, name, kind, ...) \
    COG_FIELD_MAKE_ROW(type, field, name, COG_FIELD_CHECK_INTEGER(type, field), COG_FIELD_CHECK_INTEGER(type, field), \
                       kind, false, false, COG_FIELD_MAKE_NAMES(__VA_ARGS__), COG_FIELD_COUNT_NAMES(__VA_ARGS__), \
                       NULL, 0, NULL)
#ifndef __cplusplus
// The field's address tells its type: a pointer to the item, or to an array of any length of it.
#define COG_FIELD_MATCH(item, result) item *: (result), item (*)[]: (result)
#define COG_FIELD_CHECK_TYPE(type, field, item) \
    _Generic(&((type *)0)->field, COG_FIELD_MATCH(item, (uint32_t)sizeof(item)))
#if defined(_MSC_VER) && !defined(__clang__)
#define COG_FIELD_MATCH_ENUM , default: 4u   // to MSVC an enum is of no integer's type, but as large as an int
#else
#define COG_FIELD_MATCH_ENUM
#endif
#define COG_FIELD_CHECK_INTEGER(type, field) \
    _Generic(&((type *)0)->field, \
             COG_FIELD_MATCH(int8_t, 1u), COG_FIELD_MATCH(int16_t, 2u), COG_FIELD_MATCH(int32_t, 4u), \
             COG_FIELD_MATCH(int64_t, 8u), COG_FIELD_MATCH(uint8_t, 1u), COG_FIELD_MATCH(uint16_t, 2u), \
             COG_FIELD_MATCH(uint32_t, 4u), COG_FIELD_MATCH(uint64_t, 8u) COG_FIELD_MATCH_ENUM)
// C cannot ask a type for its members, so each kind's own type is refused by name, as no number.
typedef struct cog_field_is_no_resource { char unused; } cog_field_is_no_resource;
#define COG_FIELD_REFUSE(item) COG_FIELD_MATCH(item, *(cog_field_is_no_resource *)0)
#define COG_FIELD_CHECK_RESOURCE(type, field) \
    _Generic(&((type *)0)->field, \
             COG_FIELD_REFUSE(cog_entity), COG_FIELD_REFUSE(float), COG_FIELD_REFUSE(double), COG_FIELD_REFUSE(bool), \
             COG_FIELD_REFUSE(int8_t), COG_FIELD_REFUSE(int16_t), COG_FIELD_REFUSE(int32_t), \
             COG_FIELD_REFUSE(int64_t), COG_FIELD_REFUSE(uint8_t), COG_FIELD_REFUSE(uint16_t), \
             COG_FIELD_REFUSE(uint32_t), COG_FIELD_REFUSE(uint64_t), COG_FIELD_REFUSE(cog_vec2), \
             COG_FIELD_REFUSE(cog_vec3), COG_FIELD_REFUSE(cog_vec4), COG_FIELD_REFUSE(cog_quat), \
             COG_FIELD_REFUSE(cog_mat4), COG_FIELD_REFUSE(cog_rect), COG_FIELD_REFUSE(cog_insets), \
             COG_FIELD_REFUSE(cog_color), COG_FIELD_REFUSE(const char *), COG_FIELD_REFUSE(char *), \
             COG_FIELD_REFUSE(cog_prefab), default: 8u)
#define COG_FIELD_MAKE_NAMES(...) (const char *const[]){__VA_ARGS__}
#define COG_FIELD_COUNT_NAMES(...) (uint32_t)(sizeof((const char *const[]){__VA_ARGS__}) / sizeof(const char *))
#define COG_FIELD_COUNT_ROWS(table) \
    _Generic(&(table), COG_FIELD_MATCH(const cog_field, (uint32_t)(sizeof(table) / sizeof(cog_field))), \
             COG_FIELD_MATCH(cog_field, (uint32_t)(sizeof(table) / sizeof(cog_field))))
#else   // over the templates at this header's end
#define COG_FIELD_CHECK_TYPE(type, field, item) cog_field_check_type<decltype(((type *)0)->field), item>::size
#define COG_FIELD_CHECK_INTEGER(type, field) cog_field_check_integer<decltype(((type *)0)->field)>::size
#define COG_FIELD_CHECK_RESOURCE(type, field) cog_field_check_resource<decltype(((type *)0)->field)>::size
#define COG_FIELD_MAKE_NAMES(...) \
    []() -> const char *const * { static const char *const names[] = {__VA_ARGS__}; return names; }()
#define COG_FIELD_COUNT_NAMES(...) (uint32_t)sizeof(cog_field_count_names(__VA_ARGS__))
#define COG_FIELD_COUNT_ROWS(table) (uint32_t)sizeof(cog_field_count_rows(table))
#endif

// Whether its giver put component on entity itself, as ui a cog_sprite on an element, and not the game. Never called for
// an entity that lacks it. It reads the world and changes nothing.
typedef bool (*cog_component_is_derived_fn)(void *payload, cog_world world, cog_entity entity, cog_component component);

typedef struct cog_ecs_api {
    // Worlds
    cog_world (*world_create)(void);
    void (*world_destroy)(cog_world world);   // and everything it holds; its queries and command buffers go stale;
                                              // a scene over it, which it leaves, is destroyed first
    void (*world_shrink)(cog_world world);    // frees the pooled chunks and the empty tables, moving nothing live
    // The world's head, for the inline readers, its pending stamps landed, as at any world call: NULL for {0} silently,
    // and for a stale world, failing call, unless it is NULL. It stays where it is until the world is destroyed.
    const cog_world_head *(*world_head)(cog_world world, const char *call);
    // Takes the world's next version, for stamps of a plugin's own made with cog_chunk_stamp and cog_record_stamp
    // before its next call: every query walked before sees them as changes, and none walked after. 0 for a stale world.
    uint64_t (*world_take_version)(cog_world world);

    // Entities: an id of another world, or a stale one, is never alive, nor one a command buffer reserved until a drain
    // applies its creation
    bool (*entity_is_alive)(cog_world world, cog_entity entity);

    // Components, registered once per process, so any world may hold any of them; registering is not thread-safe.
    // name: unique, copied, for logs, tools and saves; size: bytes, 0 for a tag, at most what a chunk holds beside its
    // ids. Columns start 64 bytes aligned, so no alignment is given. 0 if the name is NULL, empty or taken, or one a
    // prefab's file uses, "entity", "name", "prefab", "part" and "of", or the size does not fit.
    cog_component (*component_register)(const char *name, uint32_t size);
    bool (*component_info)(cog_component component, const char **name, uint32_t *size);   // false for 0 or an id not registered; either pointer may be NULL

    // Queries
    cog_query (*query_create)(cog_world world, const cog_term *terms, uint32_t count);   // terms copied; 0 for a component not registered, or a REMOVED term's query whose terms but excluded ones do not fit a chunk's row
    void (*query_destroy)(cog_query query);
    // Every matching chunk that holds rows, in one call, in no promised order; stamps them in each term without
    // COG_TERM_READONLY. A query of a COG_TERM_REMOVED term hands out instead the rows that lost its component since its
    // previous call, or any of its components with several, from a buffer of its own, stamping nothing; one never
    // called grows without bound. The array and what it points to stay valid until the world's next drain or scene
    // update, this query's next call, or the query's or world's destruction.
    // A COG_FIELD_STRING_COPY in a removed row is NULL, whatever it was: its characters went with the component, or are
    // still the living entity's.
    cog_chunk *(*query_chunks)(cog_query query, uint32_t *count);

    // One entity's component: a pointer into its chunk, valid as a query's, or NULL for a stale entity or one without it
    const void *(*entity_read)(cog_world world, cog_entity entity, cog_component component);
    void *(*entity_write)(cog_world world, cog_entity entity, cog_component component);   // stamps as a term would

    // Command buffers: every structural change, recorded by one thread at a time and applied by a drain, in submission
    // order, each in its recording order. Every command takes arrays; a command on an entity no longer alive is dropped.
    COG_THREADSAFE cog_command_buffer (*world_get_command_buffer)(cog_world world);   // from the world's pool
    COG_THREADSAFE void (*command_buffer_discard)(cog_command_buffer buffer);   // unapplied; its reserved ids come free
    // count entities, each with every component given. values[i]: count values of components[i], packed at its size;
    // NULL, or values NULL, = zeroed. entities: given count real ids at once, alive once drained; may be NULL. Refused,
    // entities {0}, for a component not registered or given twice, or a row of them more than a chunk holds beside its
    // id.
    void (*command_buffer_create_entities)(cog_command_buffer buffer, uint32_t count, const cog_component *components,
                                           const void *const *values, uint32_t component_count, cog_entity *entities);
    void (*command_buffer_destroy_entities)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count);   // rows only; a node's children become roots
    // values: count values packed at the component's size; NULL = zeroed. Each touches only what it names: adding a
    // component an entity has, or removing or setting one it lacks, does nothing; set_or_add sets it where the entity
    // has it and adds it where it lacks it. An addition making a row more than a chunk holds beside its id is left
    // undone, failing the drain.
    void (*command_buffer_add)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component, const void *values);
    void (*command_buffer_remove)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component);
    void (*command_buffer_set)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component, const void *values);
    void (*command_buffer_set_or_add)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count, cog_component component, const void *values);
    COG_THREADSAFE void (*world_submit)(cog_world world, cog_command_buffer buffer);   // queues it for the next drain
    uint32_t (*world_drain_buffers)(cog_world world);   // applies every queued buffer; the number of commands dropped, one per entity
    // Applies a taken buffer's commands at once, as a drain would apply it alone, leaving the world's queue as it is,
    // and empties it, still taken: for a plugin whose calls on entities act at once, applying its own buffer as it
    // records. The number of commands dropped; 0 for a stale buffer, failing call, unless it is NULL.
    uint32_t (*command_buffer_apply)(cog_command_buffer buffer, const char *call);
    // command_buffer_add of several components at once, moving each entity's row once: values[i]: count values of
    // components[i], packed at its size; NULL, or values NULL, = zeroed. One an entity has keeps its value. An addition
    // making a row more than a chunk holds beside its id is left undone whole, none of its components added, failing the
    // drain. Refused for a component not registered or given twice, or a row of them more than a chunk holds.
    void (*command_buffer_add_components)(cog_command_buffer buffer, const cog_entity *entities, uint32_t count,
                                          const cog_component *components, const void *const *values, uint32_t component_count);

    // Components described, once per process each, on the thread that registers: the tables and the default value are
    // kept, not copied. False, the last error saying why and nothing described, for a component not registered or
    // described already, a row outside the component, two rows of one name in one table or across both, a parent where
    // another component has one or a row that cannot be it, and a COG_FIELD_STRING_COPY in one a command has named, whose
    // strings ecs did not copy.
    bool (*component_describe)(cog_component component, const cog_component_desc *desc);
    // A component's description as given, but for default_value, which is the whole component's always, zeros where none
    // was given and NULL for a tag; false for one not described, desc left as it is.
    bool (*component_get_desc)(cog_component component, cog_component_desc *desc);
    // The component registered under that name, for a file that names components; 0 for none, silently, and for NULL.
    cog_component (*component_find)(const char *name);

    // Prefabs: entities with their components' values, kept outside any world under one root, which never change once
    // made (architecture.md, Prefabs).
    // A buffer of no world, for prefab_create, or command_buffer_discard: every command records into it as into a
    // world's. world_submit and command_buffer_apply refuse it.
    COG_THREADSAFE cog_command_buffer (*prefab_get_command_buffer)(void);
    // Names an entity of a prefab for prefab_find: copied, the last one given standing, NULL or "" for none. Names may
    // repeat, and a copy carries them into another prefab alone. On a world's buffer it does nothing, silently, so one
    // function records for both.
    void (*command_buffer_set_entity_name)(cog_command_buffer buffer, cog_entity entity, const char *name);
    // Closes a prefab's buffer into a prefab, and takes it whether that fails or not; a world's is refused, and stays the
    // caller's. res: the loader's id's handle, or one from core_api->new_resource_id, then freed by prefab_destroy. The
    // ids given while recording stay good for prefab_find and prefab_read, and are no living entity's. Commands on an
    // entity not of the buffer are dropped, as a drain drops them. {0}, logged with the entity's number, from 1 in the
    // order recorded, and its name, where root is not one of its entities, one is neither the root nor below it by the
    // field described with COG_FIELD_PARENT, parents go round, or a described entity field names an entity that is not
    // the prefab's, a living one included: a target in the world is set on the copy. A loader's id then fails.
    COG_THREADSAFE cog_prefab (*prefab_create)(cog_resource res, cog_command_buffer buffer, cog_entity root);
    COG_THREADSAFE void (*prefab_destroy)(cog_prefab prefab);   // an unmanaged one; an id's is refused
    COG_THREADSAFE cog_prefab (*prefab_get)(const char *id);   // loading the id on first use
    // READY though its meshes are not. recursive: of every prefab it names in a described field too, and those they name:
    // PENDING while any is, then READY, or FAILED where any failed or is not loaded, as those it names are not until
    // prefabs_load is given true.
    COG_THREADSAFE cog_resource_state (*prefab_get_state)(cog_prefab prefab, bool recursive);
    // The first entity of that name in tree order, a parent before its children and siblings in the order recorded:
    // below {0} in the whole prefab, its root included, else among those below that entity, itself left out. {0} for
    // none, and where the prefab is not there or below is not its. One loaded again has new ids, so find them again.
    COG_THREADSAFE cog_entity (*prefab_find)(cog_prefab prefab, cog_entity below, const char *name);
    // An entity's value of a component, {0} standing for the root: never written, and valid until the prefab is
    // unloaded or destroyed. NULL where the entity lacks it or is not the prefab's, and where the prefab is not there;
    // for a tag it has, a pointer with nothing to read at it.
    COG_THREADSAFE const void *(*prefab_read)(cog_prefab prefab, cog_entity entity, cog_component component);
    // Copies of a prefab, or of an entity of it and all below it, with every value, siblings in the order recorded:
    // their roots' ids and those of the parts named at once, alive once drained, and tied to the prefab no longer. A
    // component given replaces the root's whole value, and one the root lacks is added; with no parent given, a copy's
    // root has none, a part's too. A described entity field that names an entity copied names the copy's own, and
    // becomes {0} where that one is left out; one not described keeps the prefab's id, which names nothing alive. from
    // {0} is the whole prefab, so check what prefab_find gave before it goes there; a part {0}, another prefab's or
    // outside what is copied gets {0}. In another prefab's buffer the copies' entities are that prefab's, their names
    // with them, for commands to change as any it recorded, and in a world's they have no names. The command holds the
    // prefab, which may be unloaded or destroyed before the drain, or before the other prefab is closed.
    // False, with nothing recorded and roots and part_ids {0}: silently where the prefab failed, or is not loaded, which
    // starts loading it as prefab_get does, so a later call works; failing the call for a stale prefab or buffer, a from
    // that is not the prefab's, parts NULL for a part_count, a component not registered or given twice, or a root's row
    // more than a chunk holds.
    bool (*command_buffer_instantiate_prefab)(cog_command_buffer buffer, const cog_prefab_copies *copies);

    // A world's time, in seconds, which a COG_FIELD_SPAWN_TIME field takes: 0 until set, and nothing in ecs moves it.
    // scene sets it to its clock as it is made and at each scene_api->update, over what a game gave it; a game without
    // scene sets it before its drain.
    void (*world_set_time)(cog_world world, double seconds);
    double (*world_get_time)(cog_world world);   // 0 for {0} silently, and for a stale world

    // Sets a component's COG_FIELD_STRING_COPY field, ecs_api->string_set(&player->name, "Bob"), through a pointer
    // entity_write or a query gave, or an element of an array of them: copies text, which may be part of what is there,
    // and frees what was there. NULL for none. For a living entity's alone: one set in a value of the caller's own is
    // the caller's to set to NULL again, since a command given that value copies it.
    void (*string_set)(char **string, const char *text);

    // Loads prefabs by their handles, as a component holds them, each held as core_api->resources_load holds an id
    // and let go of by prefabs_unload with the same recursive. One made in code, not by an id, is there already. {0} is
    // passed over. recursive: also every prefab each names in a described field, as it arrives, and those they name, each
    // once, so prefabs may name each other or themselves; ask prefab_get_state with true for when all are there, since
    // core_api->on_resource_progress may say all is loaded between one's arrival and the loading of those it names.
    // Never called in a loader, where what it loads becomes the loading id's dependency.
    void (*prefabs_load)(const cog_prefab *prefabs, uint32_t count, bool recursive);
    // Lets go of what one prefabs_load with the same recursive reached, though it is still arriving, a prefab of it
    // failed, or the one given, made in code, was destroyed since; what anything else holds stays. recursive for one not
    // so loaded fails the call.
    void (*prefabs_unload)(const cog_prefab *prefabs, uint32_t count, bool recursive);

    // Adds a function that component_is_derived asks, for a plugin that puts components a game sets too on entities:
    // once, as the plugin is registered, and for good. A NULL one fails the call.
    void (*derived_check_register)(cog_component_is_derived_fn fn, void *payload);
    // Whether a module, and not the game, put the component on the entity: true where any function registered says so, by
    // its module's last update. False where the entity is stale or lacks it.
    bool (*component_is_derived)(cog_world world, cog_entity entity, cog_component component);

    // Every world there is, in the order made; valid until the next ecs_api->world_create or ecs_api->world_destroy.
    const cog_world *(*get_worlds)(uint32_t *count);
} cog_ecs_api;

#define COG_ECS_API         "cog.ecs"
#define COG_ECS_API_VERSION COG_VERSION_NUM(1, 1, 0)

static inline const cog_ecs_api *cog_ecs_api_get(void);   // the registered ecs at this header's version, or NULL

// Registers ecs's plugin, which cog_plugin_register_builtins does after audio's: cog's ecs, under COG_ECS_API, in the
// place of whatever is there. Requires core.
COG_API void cog_ecs_builtin_register(void);

// ecs's inline readers of its storage, outside the struct, since they run per entity. A record's table and chunk, and
// a table's columns, are as the world's last call left them: a drain moves rows.
static inline const cog_record *cog_world_record(const cog_world_head *world, cog_entity entity);   // a reserved or alive entity's; NULL for {0}, a stale id or another world's; Zig cannot call it, since it uses the compiler's atomics
static inline uint64_t cog_world_version(const cog_world_head *world);   // the last version a call took
static inline uint32_t cog_table_find(const cog_table *table, cog_component component);   // its index in the table's components; UINT32_MAX where it lacks it
static inline uint32_t cog_table_size(const cog_table *table, cog_component component);   // its size; 0 where the table lacks it, and for a tag
static inline void *cog_table_column(const cog_table *table, const cog_chunk_head *chunk, cog_component component);   // its column in a chunk of the table, the chunk's block for a tag; NULL where the table lacks it
static inline void *cog_record_value(const cog_record *record, cog_component component);   // the entity's value, its chunk's block for a tag; NULL for a NULL record, an entity not placed and one without it
// Changes: a chunk's version of a component, the last stamp of its column, 0 where its table lacks it; and stamping
// it at version, from ecs_api->world_take_version, never lowering it, as a write through a query's chunk does at the
// next world call.
static inline uint64_t cog_chunk_version(const cog_table *table, const cog_chunk_head *chunk, cog_component component);
static inline uint64_t cog_record_version(const cog_record *record, cog_component component);   // its row's chunk's; 0 for a NULL record or one not placed
static inline void cog_chunk_stamp(const cog_table *table, cog_chunk_head *chunk, cog_component component, uint64_t version);
static inline void cog_record_stamp(const cog_record *record, cog_component component, uint64_t version);   // nothing for a NULL record or one not placed

static inline void *cog_chunk_column(const cog_chunk *chunk, uint32_t term) {
    uint32_t offset = chunk->offsets[term + 1];
    return offset == COG_NO_COLUMN ? NULL : (void *)((char *)chunk->base + offset);
}

static inline const cog_ecs_api *cog_ecs_api_get(void) {
    return (const cog_ecs_api *)cog_api_get(COG_ECS_API, COG_ECS_API_VERSION);
}

static inline cog_entity *cog_chunk_ids(const cog_chunk *chunk) {
    return (cog_entity *)((char *)chunk->base + chunk->offsets[0]);
}

static inline bool cog_entity_equal(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

static inline const cog_record *cog_world_record(const cog_world_head *world, cog_entity entity) {
    if (entity.index == 0 || entity.generation == 0) return NULL;
#if defined(_MSC_VER) && !defined(__clang__)
    uint32_t next_index = (uint32_t)_InterlockedOr((volatile long *)&world->next_index, 0);
    cog_record *const *pages = (cog_record *const *)_InterlockedCompareExchangePointer((void *volatile *)&world->pages, NULL, NULL);
#else
    uint32_t next_index = __atomic_load_n(&world->next_index, __ATOMIC_ACQUIRE);
    cog_record *const *pages = __atomic_load_n(&world->pages, __ATOMIC_ACQUIRE);
#endif
    if (entity.index >= next_index) return NULL;
    const cog_record *record = &pages[entity.index / COG_WORLD_PAGE_RECORDS][entity.index % COG_WORLD_PAGE_RECORDS];
    return record->generation == entity.generation ? record : NULL;
}

static inline uint64_t cog_world_version(const cog_world_head *world) {
    return world->version;
}

static inline uint32_t cog_table_find(const cog_table *table, cog_component component) {
    bool within = table->component_count && component <= table->components[table->component_count - 1];
    return within && table->columns[component] ? table->columns[component] - 1u : UINT32_MAX;
}

static inline uint32_t cog_table_size(const cog_table *table, cog_component component) {
    uint32_t column = cog_table_find(table, component);
    return column == UINT32_MAX ? 0 : table->sizes[column];
}

static inline void *cog_table_column(const cog_table *table, const cog_chunk_head *chunk, cog_component component) {
    uint32_t column = cog_table_find(table, component);
    return column == UINT32_MAX ? NULL : (char *)chunk + table->offsets[column];
}

static inline void *cog_record_value(const cog_record *record, cog_component component) {
    if (!record || !record->table) return NULL;
    uint32_t column = cog_table_find(record->table, component);
    if (column == UINT32_MAX) return NULL;
    return (char *)record->chunk + record->table->offsets[column] + (size_t)record->row * record->table->sizes[column];
}

static inline uint64_t cog_chunk_version(const cog_table *table, const cog_chunk_head *chunk, cog_component component) {
    uint32_t column = cog_table_find(table, component);
    return column == UINT32_MAX ? 0 : chunk->versions[column];
}

static inline uint64_t cog_record_version(const cog_record *record, cog_component component) {
    return record && record->table ? cog_chunk_version(record->table, record->chunk, component) : 0;
}

static inline void cog_chunk_stamp(const cog_table *table, cog_chunk_head *chunk, cog_component component, uint64_t version) {
    uint32_t column = cog_table_find(table, component);
    if (column != UINT32_MAX && chunk->versions[column] < version) chunk->versions[column] = version;
}

static inline void cog_record_stamp(const cog_record *record, cog_component component, uint64_t version) {
    if (record && record->table) cog_chunk_stamp(record->table, record->chunk, component, version);
}

// A prefab's file, "*.prefab.json": plain exports, which a static or web game carries only where it calls them.
// Registers the loader of "*.prefab.json" with core, which cog_plugin_register_builtins does after ecs's plugin, for
// ecs_api->prefab_get and the rest that load an id: an array of entities, each an object from its described components'
// names to their fields, with its number, "entity", from 1 and unique in the file, by which the others' entity fields
// name it, and its "name" for prefab_find where it has one. "prefab", an id, makes one a copy of that prefab, which the
// load waits for, and "part", a name, with "of", a number, names one inside a copy, below the entity of that number;
// the fields written beside either change what the copy has, and null for a component removes it. What a changed game
// or model no longer fits is warned of, with its line, and skipped: a component or a field not known, a value of the
// wrong kind, a prefab inside that failed to load, a part it lacks; an entity whose parent is not there is dropped with
// all below it. A spawn time, which a save has, is passed over silently. A game registers and describes its components
// before it loads such a file. Requires core, registered before it, fs and ecs. See architecture.md, A prefab's file.
COG_API void cog_prefab_loader_register(void);

// The JSON of a prefab's file, "*.prefab.json", which loaded makes the same prefab: every entity, numbered in its
// order, with every field of its described components, a default's too, but spawn times. So a tool records a prefab by
// commands and writes its file; ecs writes none. The string is terminated and the caller's, freed with
// core_api->free; NULL, failing the call, for a prefab not made: {0}, destroyed, failed or not loaded yet, which starts
// no load.
//
// A component not described, or with inspected fields alone, is left out, with no warning. What was a copy of another
// prefab comes out as ordinary entities. A resource whose field has a cog_resource_form is written in place, any other
// by its id, and one with neither, as a mesh made in code, as null. NaN is written as 0 and an infinity as the largest
// number of its type. Each of these last three logs a warning naming the entity and the field.
COG_API COG_THREADSAFE char *cog_prefab_serialize(cog_prefab prefab);

// How a file's components are read: one for all of them, zeroed but for payload, read_entity, warn and either res, in a
// loader, or keep_made, in none.
typedef struct cog_component_reading {
    cog_resource res;       // the id being loaded, whose loader calls: a resource named becomes its dependency, and one made in place its sub-id
    void        *payload;
    cog_entity (*read_entity)(void *payload, cog_json *in);              // reads an entity field's value, as its file writes one; never called for a null, which is {0}. A problem it leaves in in is a wrong value's
    void       (*warn)(void *payload, cog_json *in, const char *text);   // of what was skipped: cog_json_get_line(in) is its line, and text names the component
    uint32_t     made;      // how many resources were made in place so far; cog's
    // Given where no id is being loaded, res then unused, and NULL in a loader: a resource written in place is made under
    // a handle of its own, core_api->new_resource_id's, told here before the reading returns and the caller's to destroy,
    // one that cannot be made is warned of and none, and one named by its id is held as by its get.
    void       (*keep_made)(void *payload, cog_resource made);
} cog_component_reading;

// Reads one component from a loader's own JSON, by its description, as a prefab's file writes it: the object due, over
// value, whose fields it does not name stay as they are. So value begins as the component's default, which
// component_get_desc gives, or as a copy's. A field given twice takes the last. False, with the object skipped and no
// warning, for a component not registered, not described or with inspected fields alone, and, failing the call, for a
// reading without its functions.
//
// What a field cannot take is passed over whole and warned of, no problem of in, and what is beside it is read: a value
// of the wrong kind, a number out of its range, a vector of another count or a name an enum lacks leaves what value
// has, one item of an array that item alone, and one of a list of bits is left out. An object that is none leaves all
// of value. A spawn time, which a save has, is passed over with no warning. What is no JSON is a problem of in, as is a
// resource written in place where the field takes none, with no id being loaded, or that cannot be made: true, value
// then partly read, and cog_json_close tells.
//
// A resource named by its id is loaded, a prefab named is not, and neither needs to be there; one written in place is
// made under the id being loaded, "<id>#<label>/0" and on. A COG_FIELD_STRING_REF is core_api->string_keep's. A
// COG_FIELD_STRING_COPY read is the calling thread's arena's, so nobody frees it: record value with a command, which
// copies it, before the arena is reset or the job item returns. The pointer it replaces is not freed.
//
// With keep_made given no resource is a problem of in: one in place that the field takes none of, or that cannot be
// made, is warned of, as is the number that cog_component_write_json writes for one with no id, a value of the wrong
// kind.
COG_API COG_THREADSAFE bool cog_component_read_json(cog_component component, cog_json *in, void *value, cog_component_reading *reading);

// How a component is written: one for all of them, zeroed but for what is used.
typedef struct cog_component_writing {
    void  *payload;
    void (*write_entity)(void *payload, cog_json_writer *out, const char *name, cog_entity entity);   // writes one value, an entity field's, name as the cog_json_write_ functions take it; never called for {0}, which is null
    double time;           // the world's, ecs_api->world_get_time's, which a spawn time is written as seconds before
    bool   is_inspected;   // the inspected fields, in the place of the main table's
} cog_component_writing;

// Writes a component's value as one object, by its description, into JSON being written: name as the cog_json_write_
// functions take it, value as entity_read or prefab_read gives it, any for a tag, which is {}. For one who looks, as an
// agent's tool: a resource whose field has a form is written in place even where it has an id, one with no id as its
// number, "0x0000000100000005", NaN and the infinities as "NaN", "Infinity" and "-Infinity", and nothing is warned of.
// Read over the component's default by cog_component_read_json it gives the same value, but for those numbers and spawn
// times, which that does not take. False, with nothing written, for a component not registered, not described or with
// no field in the table asked for, and, failing the call, for a writing without write_entity, for a value of NULL but a
// tag's, and where no object fits in out.
COG_API COG_THREADSAFE bool cog_component_write_json(cog_component component, cog_json_writer *out, const char *name,
                                                     const void *value, const cog_component_writing *writing);

// A world's save: a plain export, which a static or web game carries only where it calls it. See architecture.md, A
// world's save.
// What cog_world_write_json writes. Zeroed it is the whole world.
typedef struct cog_world_writing {
    const cog_entity *entities;       // each with all below it; NULL = the whole world
    uint32_t          entity_count;   // 0 with entities given = none, written as []
    cog_component     unsaved;        // an entity with it, and all below it, is left out, one listed too; 0 = none
} cog_world_writing;

// Writes a world's entities as one value, an array in the form of a prefab's file with any number of roots, into JSON
// being written: name as the cog_json_write_ functions take it. writing NULL = the whole world. It goes into a file the
// game writes, beside data of its own; one entity with all below it, in a file "*.prefab.json" by itself, loads as a
// prefab.
//
// Every described component with every field of its main table, but for those component_is_derived tells; a spawn time
// as how many seconds ago it was; an entity not written as null, with no warning; a resource by its id, one without in
// place where its field has a form, and as null with a warning where neither can be, such as a text whose font has no
// id, which a loader gives it. NaN and an infinity are written, and warned of, as cog_prefab_serialize has them.
//
// Roots come as listed, one listed twice or below another once and a dead one not at all, and children in their tree's
// order. For the whole world the roots come in the tree's order too, then what stands in no tree, in the order it was
// made. Of parents that go round, one is written as a root.
//
// Commands not drained are not in it, and what scene and ui give and link is as their last updates left it, so call it
// once the game's drains, ui_api->update and scene_api->update are done. Nothing is written for {0}, silently, nor for a
// stale world, failing the call. As any call on a world, beside no other on the same one.
COG_API void cog_world_write_json(cog_json_writer *out, const char *name, cog_world world, const cog_world_writing *writing);

// What cog_world_read_json recorded.
typedef struct cog_world_recording {
    cog_command_buffer buffer;       // the caller's to submit or discard; {0} but where state is READY
    cog_resource_state state;        // READY: recorded. PENDING: it copies in a prefab not loaded yet, which now loads, so the same call works later. FAILED: refused
    const cog_entity  *roots;        // the ids of those with no parent, in the file's order, in the thread's arena
    uint32_t           root_count;
} cog_world_recording;

// Reads the value due, what cog_world_write_json wrote or the array of a prefab's file, with any number of roots, into
// a buffer taken from world, for the caller to submit: new entities, beside what the world holds, which stays as it is
// until the buffer is drained. Siblings keep the array's order. An empty array gives an empty buffer.
//
// Refused whole, nothing of it kept but what it had begun to load by then, where the text is no JSON, is cut off or is
// no such array, numbers two entities alike, has parents that go round, or for anything else that fails a prefab's file
// but its number of roots: the last error names the line, and in has the same problem, so cog_json_close is false too. A
// stale world, and {0} with no error, is a problem of in as well. While state is PENDING in has none, and reads on past
// the value, so check state.
//
// What a changed game no longer fits is warned of with its line and skipped, as in a prefab's file; an entity whose
// parent is not there is dropped with all below it, and fields naming any of them are none. A resource named is loaded
// and held as by its get, once however many name it, and stays until the game unloads it. One written in place, as a
// text the game made, is made under a handle of its own, the game's to destroy, or, where it cannot be made, warned of
// and none. A spawn time is the world's time as the buffer is drained, less the age written.
//
// Not in a loader, which makes a prefab. A buffer discarded leaves what was loaded and made in place as it is.
COG_API COG_THREADSAFE cog_world_recording cog_world_read_json(cog_world world, cog_json *in);

// Registers ecs's tools for an agent, which look into the game's worlds and change them: ecs_worlds, ecs_entities,
// ecs_entity, ecs_change, ecs_create and ecs_destroy (see MCP in architecture.md). Called before cog_run, after
// cog_mcp_builtin_register, without which it ends the process with a fatal log. cog_plugin_register_builtin_mcp_tools
// calls it where ecs is registered. A game that calls neither links none of it. Requires ecs and mcp.
COG_API void cog_ecs_mcp_register(void);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
// What the COG_FIELD_* macros check a field with in C++, and count by, needing nothing of C++'s own library.
template <typename Field> struct cog_field_item { typedef Field type; };
template <typename Item, size_t Count> struct cog_field_item<Item[Count]> { typedef Item type; };

template <typename Item, typename Other> struct cog_field_is_same { static constexpr bool value = false; };
template <typename Item> struct cog_field_is_same<Item, Item> { static constexpr bool value = true; };

// What converts to an integer, an enum class too, but the numbers that hold none.
template <typename Item, typename Integer = long long> struct cog_field_is_integer { static constexpr bool value = false; };
template <typename Item> struct cog_field_is_integer<Item, decltype(static_cast<long long>(Item()))> {
    static constexpr bool value = !cog_field_is_same<Item, bool>::value && !cog_field_is_same<Item, float>::value &&
                                  !cog_field_is_same<Item, double>::value;
};

template <typename Item, typename Id = uint64_t> struct cog_field_is_resource { static constexpr bool value = false; };
template <typename Item> struct cog_field_is_resource<Item, decltype(Item::id)> {
    static constexpr bool value = sizeof(Item) == sizeof(uint64_t) && !cog_field_is_same<Item, cog_prefab>::value;
};

template <typename Field, typename Item> struct cog_field_check_type {
    static_assert(cog_field_is_same<typename cog_field_item<Field>::type, Item>::value,
                  "the field is not of the type its COG_FIELD_ macro takes, nor an array of it");
    static constexpr uint32_t size = sizeof(Item);
};
template <typename Field> struct cog_field_check_integer {
    static_assert(cog_field_is_integer<typename cog_field_item<Field>::type>::value,
                  "the field is no enum or integer, nor an array of them");
    static constexpr uint32_t size = sizeof(typename cog_field_item<Field>::type);
};
template <typename Field> struct cog_field_check_resource {
    static_assert(cog_field_is_resource<typename cog_field_item<Field>::type>::value,
                  "the field is no resource's handle, nor an array of them");
    static constexpr uint32_t size = sizeof(uint64_t);
};

template <typename... Names> char (&cog_field_count_names(Names...))[sizeof...(Names)];
template <size_t Count> char (&cog_field_count_rows(const cog_field (&table)[Count]))[Count];
#endif

#endif // COG_PUBLIC_ECS_H
