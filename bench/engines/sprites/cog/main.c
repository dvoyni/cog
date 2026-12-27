// Sprites in cog: an entity for each, with cog's transform and sprite and the game's motion, moved by one query walk.

#include <cog.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../../clock.h"

static constexpr float width = 1920, height = 1080, tau = 6.2831853f, step = 1.0f / 60;

typedef struct motion {
    float vx, vy, angle, spin;
} motion;

static const cog_core_api *core_api;         // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition

static cog_gfx_atlas atlas;
static cog_gfx_sprite images[16];
static cog_world world;
static cog_scene scene;
static cog_component motion_component;
static cog_query moving;
static cog_entity *entities;
static int count;

static cog_quat rotation(float angle) { return cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, angle); }

// Creates or destroys the last entities until there are wanted.
static void resize(int wanted) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    if (wanted < count) ecs_api->command_buffer_destroy_entities(buffer, entities + wanted, (uint32_t)(count - wanted));
    if (wanted > count) {
        uint32_t added = (uint32_t)(wanted - count);
        entities = realloc(entities, (size_t)wanted * sizeof *entities);
        cog_transform *transforms = malloc(added * sizeof *transforms);
        cog_sprite *sprites = malloc(added * sizeof *sprites);
        motion *motions = malloc(added * sizeof *motions);
        for (uint32_t i = 0; i < added; i++) {
            float x = random_next() * width - width / 2, y = random_next() * height - height / 2;
            motion m = {.vx = random_next() * 400 - 200, .vy = random_next() * 400 - 200};
            m.angle = random_next() * tau;
            m.spin = random_next() * 6 - 3;
            float scale = 0.5f + random_next();
            cog_color tint = {.a = 255};
            tint.r = (uint8_t)(102 + 153 * random_next());
            tint.g = (uint8_t)(102 + 153 * random_next());
            tint.b = (uint8_t)(102 + 153 * random_next());
            transforms[i] = (cog_transform){{x, y, 0}, rotation(m.angle), {scale, scale, 1}};
            sprites[i] = (cog_sprite){images[((uint32_t)count + i) % 16], {16, 16}, tint};
            motions[i] = m;
        }
        ecs_api->command_buffer_create_entities(buffer, added,
            (cog_component[]){scene_api->transform_component(), scene_api->sprite_component(), motion_component},
            (const void *[]){transforms, sprites, motions}, 3, entities + count);
        free(transforms);
        free(sprites);
        free(motions);
    }
    ecs_api->world_submit(world, buffer);
    count = wanted;
}

static void move(void) {
    uint32_t chunk_count;
    cog_chunk *chunks = ecs_api->query_chunks(moving, &chunk_count);
    for (cog_chunk *chunk = chunks; chunk < chunks + chunk_count; chunk++) {
        cog_transform *at = cog_chunk_column(chunk, 0);
        motion *m = cog_chunk_column(chunk, 1);
        for (uint32_t i = 0; i < chunk->count; i++) {
            at[i].position.x += m[i].vx * step;
            at[i].position.y += m[i].vy * step;
            if ((at[i].position.x < -width / 2 && m[i].vx < 0) || (at[i].position.x > width / 2 && m[i].vx > 0)) m[i].vx = -m[i].vx;
            if ((at[i].position.y < -height / 2 && m[i].vy < 0) || (at[i].position.y > height / 2 && m[i].vy > 0)) m[i].vy = -m[i].vy;
            m[i].angle += m[i].spin * step;
            at[i].rotation = rotation(m[i].angle);
        }
    }
}

static void update(void *) {
    int wanted = clock_frame(core_api->get_time());
    if (wanted == 0) platform_api->quit();
    if (wanted > 0) resize(wanted);
    ecs_api->world_drain_buffers(world);
    move();
    scene_api->update(scene);
}

static void load_atlas(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    gfx_api->atlas_create_image(res, file, nullptr);
}

int main(void) {
    cog_core_builtin_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_decoder_register_png();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();

    platform_api->set_window_title("sprites");
    platform_api->set_window_size((cog_size){1920, 1080});
    gfx_api->set_vsync(false);
    platform_api->set_update_rate(100000, 1.0f / 100000); // one update for each frame drawn
    core_api->loader_register("sprites.png", COG_LOADER_READ_FILE, load_atlas, nullptr);
    atlas = gfx_api->atlas_get("sprites.png");
    for (int i = 0; i < 16; i++)
        images[i] = gfx_api->atlas_add_region(core_api->new_resource_id(), atlas,
                                              (cog_rect){(float)(i % 4 * 256), (float)(i / 4 * 256), 16, 16}, nullptr);

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    motion_component = ecs_api->component_register("motion", sizeof(motion));
    moving = ecs_api->query_create(world, (cog_term[]){{scene_api->transform_component(), 0}, {motion_component, 0}}, 2);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = height, .clear_color = {0, 0, 0, 255}};
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->camera_component()},
                                            (const void *[]){&camera}, 1, nullptr);
    ecs_api->world_submit(world, buffer);
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
