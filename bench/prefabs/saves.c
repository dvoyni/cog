// A world's save, timed (architecture.md, A world's save): cog_world_write_json, cog_world_read_json and the drain of
// what it records, for worlds of 1000 and 10 000 entities as a game has them. In tens: a unit on the ground, with a
// sprite and a component of the game's that names its target and its bullet, seven parts below it with sprites, a point
// with nothing to draw, and a label whose text the game made, so that it is written in place and made again by the
// reading.
//
// Each round writes the world, reads the text into a new one and drains it there. Prints a row for each count, the least
// and the median of the rounds in milliseconds.

#include "bench.h"

#include <stdio.h>
#include <stdlib.h>

enum { SAVE_ROUNDS = 40, UNIT_ENTITIES = 10 };

typedef enum order { ORDER_WAIT, ORDER_FOLLOW, ORDER_ATTACK } order;

// The game's component.
typedef struct unit {
    cog_entity target;   // another unit
    cog_prefab bullet;
    order order;
    float range, health, reload;
    float spawned;
} unit;

static const cog_field unit_fields[] = {
    COG_FIELD_ENTITY(unit, target), COG_FIELD_PREFAB(unit, bullet), COG_FIELD_ENUM(unit, order, "wait", "follow", "attack"),
    COG_FIELD_FLOAT(unit, range),   COG_FIELD_FLOAT(unit, health),  COG_FIELD_FLOAT(unit, reload),
    COG_FIELD_SPAWN_TIME(unit, spawned),
};

static cog_component unit_component;

// A place as play leaves one, with no round number in it.
static cog_transform make_transform(uint32_t number) {
    float angle = (float)(number % 628) / 100;
    return (cog_transform){{(float)number * 0.37f, (float)(number % 97) * 1.13f, 0},
                           cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, angle), {1, 1, 1}};
}

static cog_entity record_entity(cog_command_buffer buffer, uint32_t number, cog_entity parent, cog_component component,
                                const void *value, cog_component other, const void *other_value) {
    const cog_transform transform = make_transform(number);
    const cog_node node = {.parent = parent};
    const cog_component components[] = {scene_api->transform_component(), scene_api->node_component(), component, other};
    const void *const values[] = {&transform, &node, value, other_value};
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, 2 + (component != 0) + (other != 0), &entity);
    return entity;
}

static void record_unit(cog_command_buffer buffer, uint32_t number, cog_entity *previous) {
    const cog_sprite sprite = {gfx_api->sprite_get("cog:sprites/white"), {24, 16}, {91, 120, 176, 255}};
    const unit value = {.target = *previous, .bullet = {core_api->resource_id("bullet.prefab.json").id},
                        .order = ORDER_ATTACK, .range = 120, .health = 71.3f, .reload = (float)(number % 60) / 60};
    cog_entity root = record_entity(buffer, number, (cog_entity){0}, scene_api->sprite_component(), &sprite,
                                    unit_component, &value);
    for (uint32_t part = 1; part < 8; part++)
        record_entity(buffer, number + part, root, scene_api->sprite_component(), &sprite, 0, NULL);
    record_entity(buffer, number + 8, root, 0, NULL, 0, NULL);
    char name[32];
    snprintf(name, sizeof name, "Unit %u", number / UNIT_ENTITIES);
    const cog_text label = {
        .text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), name,
                                     &(cog_gfx_text_style){.size = 12}),
        .color = {255, 255, 255, 255}};
    record_entity(buffer, number + 9, root, scene_api->text_component(), &label, 0, NULL);
    *previous = root;
}

// A world of count entities, drained.
static cog_world make_world(uint32_t count) {
    cog_world world = ecs_api->world_create();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_entity previous = {0};
    for (uint32_t number = 0; number < count; number += UNIT_ENTITIES) record_unit(buffer, number, &previous);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    return world;
}

// Destroys a world with the texts made for it; how many entities it had.
static uint32_t destroy_world(cog_world world) {
    uint32_t chunk_count, entity_count = 0;
    cog_query labels = ecs_api->query_create(world, &(cog_term){scene_api->text_component(), COG_TERM_READONLY}, 1);
    const cog_chunk *chunks = ecs_api->query_chunks(labels, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_text *rows = cog_chunk_column(&chunks[i], 0);
        for (uint32_t row = 0; row < chunks[i].count; row++) gfx_api->text_destroy(rows[row].text);
    }
    cog_query nodes = ecs_api->query_create(world, &(cog_term){scene_api->node_component(), COG_TERM_READONLY}, 1);
    chunks = ecs_api->query_chunks(nodes, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) entity_count += chunks[i].count;
    ecs_api->world_destroy(world);
    return entity_count;
}

enum { TIMED_WRITE, TIMED_READ, TIMED_LOAD_DRAIN, TIMED_SAVE_COUNT };

static bool time_world(uint32_t count) {
    static double times[TIMED_SAVE_COUNT][SAVE_ROUNDS];   // in ms
    cog_world world = make_world(count);
    cog_scene scene = scene_api->create(world);
    scene_api->update(scene);   // which links the siblings
    size_t size = 0;
    for (int round = 0; round < SAVE_ROUNDS; round++) {
        cog_json_writer out = {0};
        double start = core_api->get_time();
        cog_world_write_json(&out, NULL, world, NULL);
        times[TIMED_WRITE][round] = (core_api->get_time() - start) * 1e3;
        size = out.size;

        cog_world loaded_world = ecs_api->world_create();
        cog_json in = cog_json_open((cog_bytes){out.ptr, out.size});
        start = core_api->get_time();
        cog_world_recording loaded = cog_world_read_json(loaded_world, &in);
        double read = core_api->get_time();
        ecs_api->world_submit(loaded_world, loaded.buffer);
        ecs_api->world_drain_buffers(loaded_world);
        times[TIMED_LOAD_DRAIN][round] = (core_api->get_time() - read) * 1e3;
        times[TIMED_READ][round] = (read - start) * 1e3;
        core_api->free(out.ptr);
        uint32_t loaded_count = destroy_world(loaded_world);
        platform_api->test_step();   // which frees what the texts had
        if (loaded_count == count) continue;
        printf("a save of %u entities loaded %u\n", count, loaded_count);
        return false;
    }
    scene_api->destroy(scene);
    destroy_world(world);
    printf("%8u %8.2f", count, (double)size / 1e6);
    for (int at = 0; at < TIMED_SAVE_COUNT; at++) print_times(times[at], SAVE_ROUNDS);
    printf("\n");
    fflush(stdout);
    return true;
}

bool time_saves(void) {
    unit_component = ecs_api->component_register("bench.unit", sizeof(unit));
    ecs_api->component_describe(unit_component, &(cog_component_desc){
        .fields = unit_fields, .field_count = sizeof unit_fields / sizeof *unit_fields});
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    while (gfx_api->font_get_state(font) == COG_RESOURCE_PENDING) platform_api->test_step();

    printf("\na world's save, least and median ms\n%8s %8s  %-15s  %-15s  %s\n", "entities", "MB", "write", "read",
           "drain");
    return time_world(1000) && time_world(10000);
}
