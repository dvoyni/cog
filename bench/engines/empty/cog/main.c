// The empty game in cog: one sprite, read from sprite.png, in the middle of the window. It registers the plugins and the
// decoder it uses and no others, which is what keeps the rest out of its program.

#include <cog.h>

static const cog_gfx_api *gfx_api;     // got right after the composition
static const cog_ecs_api *ecs_api;     // got right after the composition
static const cog_scene_api *scene_api; // got right after the composition

static cog_gfx_atlas atlas;
static cog_world world;
static cog_scene scene;

static void load_png(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    gfx_api->atlas_insert_image(res, atlas, file, nullptr);
}

static void update(void *) {
    ecs_api->world_drain_buffers(world);
    scene_api->update(scene);
}

int main(void) {
    cog_core_builtin_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_decoder_register_png();
    const cog_core_api *core_api = cog_core_api_get();
    const cog_platform_api *platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();

    platform_api->set_window_title("empty");
    platform_api->set_window_size((cog_size){1920, 1080});
    atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB});
    core_api->loader_register("*.png", COG_LOADER_READ_FILE, load_png, nullptr);

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 1080};
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->camera_component()},
                                            (const void *[]){&camera}, 1, nullptr);
    cog_transform at = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};
    cog_sprite sprite = {gfx_api->sprite_get("sprite.png"), {64, 64}, {255, 255, 255, 255}};
    ecs_api->command_buffer_create_entities(buffer, 1,
                                            (cog_component[]){scene_api->transform_component(), scene_api->sprite_component()},
                                            (const void *[]){&at, &sprite}, 2, nullptr);
    ecs_api->world_submit(world, buffer);
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
