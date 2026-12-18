// The proof on the world: the sprites are entities carrying cog_transform, cog_sprite and the game's velocity, moved by
// one query walk, a wave spawned and the oldest destroyed through one command buffer, then one drain and one
// cog_scene_update, whatever their number.

#include "bench.h"

#include <math.h>
#include <stdlib.h>

const char side[] = "C, world";

static cog_world world;
static cog_scene scene;
static cog_query walkers;
static cog_component velocity_component;   // a cog_vec2, world units a second
static uint32_t wave_size, updates;
static cog_entity *waves;   // WAVES waves of wave_size entities, the newest replacing the oldest
static cog_transform *transforms;
static cog_sprite *sprites;
static cog_vec2 *velocities;

void scenario_start(uint32_t size) {
    wave_size = size;
    updates = 0;
    waves = calloc((size_t)WAVES * size, sizeof *waves);
    transforms = malloc(size * sizeof *transforms);
    sprites = malloc(size * sizeof *sprites);
    velocities = malloc(size * sizeof *velocities);
    world = cog_world_create();
    scene = cog_scene_create(world);
    if (!velocity_component) velocity_component = cog_component_register("velocity", sizeof(cog_vec2));
    walkers = cog_query_create(world, (cog_term[]){{cog_transform_component(), 0}, {velocity_component, 0}}, 2);
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    cog_camera view = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = VIEW_HEIGHT};
    cog_command_buffer_create_entities(buffer, 1, (cog_component[]){cog_camera_component()}, (const void *[]){&view}, 1,
                                       NULL);
    cog_world_submit(world, buffer);
    cog_world_drain_buffers(world);
}

void scenario_end(void) {
    cog_scene_destroy(scene);
    cog_world_destroy(world);
    free(waves);
    free(transforms);
    free(sprites);
    free(velocities);
}

// Records the next wave, bursting out from one point, and the oldest one's destruction once WAVES are out.
static void record_wave(cog_command_buffer buffer) {
    float x = random_between(-SIDE, SIDE), y = random_between(-TOP, TOP);
    for (uint32_t i = 0; i < wave_size; i++) {
        float angle = random_between(0, 6.2831853f), speed = random_between(10, 40);
        velocities[i] = (cog_vec2){speed * cosf(angle), speed * sinf(angle)};
        transforms[i] = (cog_transform){{x, y, 0}, {0, 0, 0, 1}, {1, 1, 1}};
        sprites[i] = (cog_sprite){spark, {0, 0}, {(uint8_t)(i * 37), (uint8_t)(i * 91), 200, 255}};
    }
    uint32_t wave = updates / WAVE_UPDATES;
    cog_entity *slot = waves + (size_t)(wave % WAVES) * wave_size;
    if (wave >= WAVES) CALL(cog_command_buffer_destroy_entities(buffer, slot, wave_size));
    const cog_component components[] = {cog_transform_component(), cog_sprite_component(), velocity_component};
    const void *const values[] = {transforms, sprites, velocities};
    CALL(cog_command_buffer_create_entities(buffer, wave_size, components, values, 3, slot));
}

void scenario_update(void *payload) {
    (void)payload;
    const float step = 1.0f / RATE;
    uint32_t chunk_count;
    cog_chunk *chunks = CALL(cog_query_chunks(walkers, &chunk_count));
    for (cog_chunk *chunk = chunks; chunk < chunks + chunk_count; chunk++) {
        cog_transform *at = cog_chunk_column(chunk, 0);
        cog_vec2 *velocity = cog_chunk_column(chunk, 1);
        for (uint32_t row = 0; row < chunk->count; row++) {
            at[row].position.x += velocity[row].x * step;
            at[row].position.y += velocity[row].y * step;
            if ((at[row].position.x < -SIDE && velocity[row].x < 0) || (at[row].position.x > SIDE && velocity[row].x > 0)) {
                velocity[row].x = -velocity[row].x;
                at[row].scale.x = velocity[row].x < 0 ? -1 : 1;
            }
            if ((at[row].position.y < -TOP && velocity[row].y < 0) || (at[row].position.y > TOP && velocity[row].y > 0))
                velocity[row].y = -velocity[row].y;
        }
    }
    if (updates % WAVE_UPDATES == 0) {
        cog_command_buffer buffer = CALL(cog_world_get_command_buffer(world));
        record_wave(buffer);
        CALL(cog_world_submit(world, buffer));
    }
    CALL(cog_world_drain_buffers(world));
    CALL(cog_scene_update(scene));
    updates++;
}
