// Text in cog: a text of gfx's for each paragraph, shown by an entity with cog_text under the page's.

#include <cog.h>

#include "../paragraph.h"

static constexpr float width = 1920, height = 1080;

static const cog_core_api *core_api;         // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition

static cog_gfx_font font;
static cog_world world;
static cog_scene scene;
static cog_entity page;
static paragraph *paragraphs;
static cog_gfx_text *texts;
static cog_entity *entities;
static int count, shown;
static bool is_still;

// Creates or destroys the last paragraphs until there are wanted.
static void resize(int wanted) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    for (int i = wanted; i < count; i++) {
        ecs_api->command_buffer_destroy_entities(buffer, &entities[i], 1);
        gfx_api->text_destroy(texts[i]);
    }
    paragraphs = realloc(paragraphs, (size_t)wanted * sizeof *paragraphs);
    texts = realloc(texts, (size_t)wanted * sizeof *texts);
    entities = realloc(entities, (size_t)wanted * sizeof *entities);
    // The lines of every engine are 19 pixels apart; the font's own are 1.32 ems.
    const cog_gfx_text_style style = {.size = 15, .max_width = 472, .line_height = 19 / (15 * 1.32f), .pivot = {-0.5f, 0.5f}};
    for (int i = count; i < wanted; i++) {
        paragraph *p = &paragraphs[i];
        *p = paragraph_make(i);
        texts[i] = gfx_api->text_create(core_api->new_resource_id(), font, p->text, &style);
        cog_transform at = {{p->x, -p->y, 0}, cog_quat_identity(), {1, 1, 1}};
        cog_text text = {.text = texts[i], .color = {p->r, p->g, p->b, 255}};
        cog_node node = {.parent = page};
        ecs_api->command_buffer_create_entities(buffer, 1,
            (cog_component[]){scene_api->transform_component(), scene_api->text_component(), scene_api->node_component()},
            (const void *[]){&at, &text, &node}, 3, &entities[i]);
    }
    ecs_api->world_submit(world, buffer);
    count = wanted;
}

static void update(void *) {
    int wanted = clock_frame(core_api->get_time());
    if (wanted == 0) platform_api->quit();
    if (wanted > 0) {
        resize(wanted / LENGTH);
        is_still = wanted % LENGTH;
        shown = 0;
    }
    ecs_api->world_drain_buffers(world);
    shown++;
    if (is_still) {
        cog_transform *at = ecs_api->entity_write(world, page, scene_api->transform_component());
        at->position.y = height / 2 + page_offset(shown);
    } else {
        for (int i = 0; i < count; i++) {
            paragraph_count(&paragraphs[i], shown);
            gfx_api->text_update(texts[i], paragraphs[i].text, nullptr);
        }
    }
    scene_api->update(scene);
}

int main(void) {
    cog_core_builtin_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();

    platform_api->set_window_title("text");
    platform_api->set_window_size((cog_size){1920, 1080});
    gfx_api->set_vsync(false);
    platform_api->set_update_rate(100000, 1.0f / 100000); // one update for each frame drawn
    font = gfx_api->font_get("font.ttf");

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = height, .clear_color = {0, 0, 0, 255}};
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->camera_component()},
                                            (const void *[]){&camera}, 1, nullptr);
    cog_transform at = {{-width / 2, height / 2, 0}, cog_quat_identity(), {1, 1, 1}};
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->transform_component(), scene_api->node_component()},
                                            (const void *[]){&at, nullptr}, 2, &page);
    ecs_api->world_submit(world, buffer);
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
