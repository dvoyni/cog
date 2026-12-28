// A component described with every COG_FIELD_* macro, for c11.c and cxx.cpp, which each check the table as
// their language makes it: the struct has no padding, so its rows lie end to end.

#ifndef COG_TESTS_HEADERS_FIELDS_H
#define COG_TESTS_HEADERS_FIELDS_H

#include "cog.h"

#include <stdio.h>
#include <string.h>

typedef enum fields_aim { FIELDS_NEAREST, FIELDS_WEAKEST } fields_aim;

typedef struct fields_barrel {
    float   length;
    int32_t shots[2];
} fields_barrel;

typedef struct fields_turret {
    double        a_double;
    int64_t       an_int64;
    uint64_t      a_uint64;
    cog_mesh      mesh;
    cog_sound     sounds[2];
    cog_prefab    prefabs[2];
    cog_vec2      vec2s[2];
    cog_vec3      vec3;
    cog_vec4      vec4;
    cog_quat      quat;
    cog_mat4      mat4;
    cog_rect      rect;
    cog_insets    insets;
    float         a_float;
    float         spawned[2];
    int32_t       an_int32;
    uint32_t      a_uint32;
    fields_aim    aims[2];
    cog_entity    parent;
    cog_entity    next;
    cog_entity    targets[2];
    uint32_t      bits;
    fields_barrel barrels[2];
    cog_color     color;
    int16_t       an_int16;
    uint16_t      a_uint16;
    int8_t        an_int8;
    uint8_t       a_uint8;
    uint8_t       small_aim;
    bool          a_bool;
} fields_turret;

static const cog_field fields_barrel_rows[] = {
    COG_FIELD_FLOAT(fields_barrel, length),
    COG_FIELD_INT32(fields_barrel, shots),
};

static const cog_resource_form fields_form = {"sound", fields_barrel_rows, 2, sizeof(fields_barrel), NULL, NULL, NULL};

static const cog_field fields_turret_rows[] = {
    COG_FIELD_DOUBLE(fields_turret, a_double),
    COG_FIELD_INT64(fields_turret, an_int64),
    COG_FIELD_UINT64(fields_turret, a_uint64),
    COG_FIELD_RESOURCE(fields_turret, mesh),
    COG_FIELD_RESOURCE_FORM(fields_turret, sounds, &fields_form),
    COG_FIELD_PREFAB(fields_turret, prefabs),
    COG_FIELD_VEC2(fields_turret, vec2s),
    COG_FIELD_VEC3(fields_turret, vec3),
    COG_FIELD_VEC4(fields_turret, vec4),
    COG_FIELD_QUAT(fields_turret, quat),
    COG_FIELD_MAT4(fields_turret, mat4),
    COG_FIELD_RECT(fields_turret, rect),
    COG_FIELD_INSETS(fields_turret, insets),
    COG_FIELD_FLOAT(fields_turret, a_float),
    COG_FIELD_SPAWN_TIME(fields_turret, spawned),
    COG_FIELD_INT32(fields_turret, an_int32),
    COG_FIELD_UINT32(fields_turret, a_uint32),
    COG_FIELD_ENUM(fields_turret, aims, "nearest", "weakest"),
    COG_FIELD_PARENT(fields_turret, parent),
    COG_FIELD_NEXT_SIBLING(fields_turret, next),
    COG_FIELD_ENTITY(fields_turret, targets),
    COG_FIELD_BITS(fields_turret, bits, "left", NULL, "top"),
    COG_FIELD_STRUCT(fields_turret, barrels, fields_barrel, fields_barrel_rows),
    COG_FIELD_COLOR(fields_turret, color),
    COG_FIELD_INT16(fields_turret, an_int16),
    COG_FIELD_UINT16(fields_turret, a_uint16),
    COG_FIELD_INT8(fields_turret, an_int8),
    COG_FIELD_UINT8(fields_turret, a_uint8),
    COG_FIELD_ENUM(fields_turret, small_aim, "nearest", "weakest"),
    COG_FIELD_BOOL(fields_turret, a_bool),
};

// Whether the table is right, printing the first row that is not.
static inline bool has_right_rows(void) {
    uint32_t end = 0, count = sizeof fields_turret_rows / sizeof *fields_turret_rows;
    for (uint32_t i = 0; i < count; i++) {
        const cog_field *row = &fields_turret_rows[i];
        bool right = row->offset == end && row->is_parent == (strcmp(row->name, "parent") == 0);
        right &= row->is_next_sibling == (strcmp(row->name, "next") == 0);
        end += row->size * row->count;
        if (row->kind == COG_FIELD_KIND_ENUM) right &= row->name_count == 2 && strcmp(row->names[1], "weakest") == 0;
        if (row->kind == COG_FIELD_KIND_BITS) right &= row->name_count == 3 && !row->names[1];
        if (row->kind == COG_FIELD_KIND_STRUCT) right &= row->fields == fields_barrel_rows && row->field_count == 2;
        right &= row->form == (strcmp(row->name, "sounds") == 0 ? &fields_form : NULL);
        if (right) continue;
        printf("%s's row is wrong: %u of %u bytes at %u\n", row->name, row->count, row->size, row->offset);
        return false;
    }
    if (end != sizeof(fields_turret)) printf("the rows end at %u\n", end);
    return end == sizeof(fields_turret);
}

#endif
