// An ecs wrapper counting some of the calls made of ecs, for a test that composes it after the builtins in a child, as
// a game's plugin wraps an api (architecture.md, Plugins): it wraps the registered ecs and passes every call on, so it
// sees scene and ui reach ecs through the registry.

#pragma once

#include "test.h"

#include "cog.h"

// The calls the wrapper saw since the child composed it, counted atomically, since command buffers are recorded from
// any thread.
static struct test_ecs_calls {
    int64_t component_register, query_create, query_chunks, world_head, world_take_version, world_get_command_buffer,
        command_buffer_set_or_add, command_buffer_apply;
} test_ecs_calls;

static const cog_ecs_api *test_ecs_calls_wrapped;
static cog_ecs_api test_ecs_calls_api;

#define TEST_ECS_CALLS_COUNT(field) __atomic_add_fetch(&test_ecs_calls.field, 1, __ATOMIC_RELAXED)

static cog_component test_ecs_calls_component_register(const char *name, uint32_t size) {
    TEST_ECS_CALLS_COUNT(component_register);
    return test_ecs_calls_wrapped->component_register(name, size);
}

static cog_query test_ecs_calls_query_create(cog_world world, const cog_term *terms, uint32_t count) {
    TEST_ECS_CALLS_COUNT(query_create);
    return test_ecs_calls_wrapped->query_create(world, terms, count);
}

static cog_chunk *test_ecs_calls_query_chunks(cog_query query, uint32_t *count) {
    TEST_ECS_CALLS_COUNT(query_chunks);
    return test_ecs_calls_wrapped->query_chunks(query, count);
}

static const cog_world_head *test_ecs_calls_world_head(cog_world world, const char *call) {
    TEST_ECS_CALLS_COUNT(world_head);
    return test_ecs_calls_wrapped->world_head(world, call);
}

static uint64_t test_ecs_calls_world_take_version(cog_world world) {
    TEST_ECS_CALLS_COUNT(world_take_version);
    return test_ecs_calls_wrapped->world_take_version(world);
}

static cog_command_buffer test_ecs_calls_world_get_command_buffer(cog_world world) {
    TEST_ECS_CALLS_COUNT(world_get_command_buffer);
    return test_ecs_calls_wrapped->world_get_command_buffer(world);
}

static void test_ecs_calls_command_buffer_set_or_add(cog_command_buffer buffer, const cog_entity *entities,
                                                     uint32_t count, cog_component component, const void *values) {
    TEST_ECS_CALLS_COUNT(command_buffer_set_or_add);
    test_ecs_calls_wrapped->command_buffer_set_or_add(buffer, entities, count, component, values);
}

static uint32_t test_ecs_calls_command_buffer_apply(cog_command_buffer buffer, const char *call) {
    TEST_ECS_CALLS_COUNT(command_buffer_apply);
    return test_ecs_calls_wrapped->command_buffer_apply(buffer, call);
}

// The API constructor: current with those calls counted, at current's version.
static void *test_ecs_calls_ecs(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    test_ecs_calls_wrapped = (const cog_ecs_api *)current;
    test_ecs_calls_api = *test_ecs_calls_wrapped;
    test_ecs_calls_api.component_register = test_ecs_calls_component_register;
    test_ecs_calls_api.query_create = test_ecs_calls_query_create;
    test_ecs_calls_api.query_chunks = test_ecs_calls_query_chunks;
    test_ecs_calls_api.world_head = test_ecs_calls_world_head;
    test_ecs_calls_api.world_take_version = test_ecs_calls_world_take_version;
    test_ecs_calls_api.world_get_command_buffer = test_ecs_calls_world_get_command_buffer;
    test_ecs_calls_api.command_buffer_set_or_add = test_ecs_calls_command_buffer_set_or_add;
    test_ecs_calls_api.command_buffer_apply = test_ecs_calls_command_buffer_apply;
    return &test_ecs_calls_api;
}

// A child's composition: the builtins, then the counting ecs, and the apis filled.
static inline void test_compose_counting_ecs(void) {
    cog_plugin_register_builtins();
    cog_api_register(COG_ECS_API, test_ecs_calls_ecs, nullptr);
    test_get_apis();
}

// How many calls of field the wrapper has seen.
#define TEST_ECS_CALLS(field) __atomic_load_n(&test_ecs_calls.field, __ATOMIC_RELAXED)
