// The small game in cog: an entity for each tile, person, puff and spark, the sparks with a material that adds, their
// order by their depth, and the HUD of ui's elements in a world and a scene of its own, as its docs have it. cog has no
// tilemap and no particles, so the game moves both kinds itself, by one query walk.

#include <cog.h>

#include "../game.h"

static constexpr float width = 1920, height = 1080;

static const cog_core_api *core_api;         // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition
static const cog_ui_api *ui_api;             // got right after the composition

// A puff's or a spark's entity's: whose it is and how it moves.
typedef struct emitted {
    particle at;
    int      owner;
    bool     is_spark;
} emitted;

static cog_gfx_sprite tiles[12], frames[4][4][8], images[2], bar, fill, slot, items[8];
static cog_gfx_font font;
static cog_material adding;
static cog_world world, hud_world;
static cog_scene scene, hud_scene;
static cog_ui ui;
static cog_component emitted_component;
static cog_query moving;
static cog_entity camera, fills[BARS];
static cog_gfx_text texts[LABELS];
static person *people;
static cog_entity *bodies, *particles; // a person's particles are PUFFS and then SPARKS in a row
static int count, shown;

// Added as linear light, this colour looks as the others' 255, 153, 51 does.
static const cog_color spark_color = {255, 235, 92, 0};

static cog_color with_alpha(cog_color color, float alpha) {
    color.a = (uint8_t)(255 * alpha);
    return color;
}

// What is drawn later is nearer: a person lower on the screen, and of one person the smoke, the body, then the sparks.
static cog_vec3 place(float x, float y, float feet, int part) {
    return (cog_vec3){x, -y, feet * 0.25f + (float)part * 0.001f};
}

static cog_transform particle_transform(const emitted *e) {
    float scale = e->is_spark ? 0.5f : 1 + e->at.age;
    cog_vec3 at = place(e->at.x, e->at.y, people[e->owner].y, e->is_spark ? 2 : 0);
    return (cog_transform){at, cog_quat_identity(), {scale, scale, 1}};
}

static cog_sprite particle_sprite(const emitted *e) {
    cog_color color = e->is_spark ? with_alpha(spark_color, 1 - e->at.age)
                                  : with_alpha((cog_color){204, 204, 217, 0}, 0.6f * (1 - e->at.age));
    return (cog_sprite){images[e->is_spark], {16, 16}, color};
}

static cog_sprite person_sprite(const person *p) {
    return (cog_sprite){frames[p->look][p->direction][(int)p->walked], {32, 32}, {255, 255, 255, 255}};
}

// Creates or destroys the last people until there are wanted.
static void resize(int wanted) {
    enum { EACH = PUFFS + SPARKS };
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    if (wanted < count) {
        ecs_api->command_buffer_destroy_entities(buffer, bodies + wanted, (uint32_t)(count - wanted));
        ecs_api->command_buffer_destroy_entities(
            buffer, particles + wanted * EACH, (uint32_t)((count - wanted) * EACH));
    }
    people = realloc(people, (size_t)wanted * sizeof *people);
    bodies = realloc(bodies, (size_t)wanted * sizeof *bodies);
    particles = realloc(particles, (size_t)wanted * EACH * sizeof *particles);
    for (int i = count; i < wanted; i++) {
        person *p = &people[i];
        *p = person_make(i);
        cog_transform at = {place(p->x, p->y, p->y, 1), cog_quat_identity(), {1, 1, 1}};
        cog_sprite sprite = person_sprite(p);
        ecs_api->command_buffer_create_entities(buffer, 1,
            (cog_component[]){scene_api->transform_component(), scene_api->sprite_component()},
            (const void *[]){&at, &sprite}, 2, &bodies[i]);
        cog_transform transforms[EACH];
        cog_sprite sprites[EACH];
        cog_material materials[SPARKS];
        emitted all[EACH];
        for (int n = 0; n < EACH; n++) {
            bool is_spark = n >= PUFFS;
            float age = is_spark ? (float)(n - PUFFS) / SPARKS : (float)n / PUFFS;
            all[n] = (emitted){is_spark ? spark_make(p, age) : puff_make(p, age), i, is_spark};
            transforms[n] = particle_transform(&all[n]);
            sprites[n] = particle_sprite(&all[n]);
            if (is_spark) materials[n - PUFFS] = adding;
        }
        const cog_component components[] = {
            scene_api->transform_component(), scene_api->sprite_component(), emitted_component,
            scene_api->material_component(),
        };
        ecs_api->command_buffer_create_entities(buffer, PUFFS, components, (const void *[]){transforms, sprites, all}, 3,
                                                &particles[i * EACH]);
        ecs_api->command_buffer_create_entities(buffer, SPARKS, components,
            (const void *[]){transforms + PUFFS, sprites + PUFFS, all + PUFFS, materials}, 4,
            &particles[i * EACH + PUFFS]);
    }
    ecs_api->world_submit(world, buffer);
    count = wanted;
}

static void move(void) {
    for (int i = 0; i < count; i++) {
        person *p = &people[i];
        person_step(p);
        cog_transform *at = ecs_api->entity_write(world, bodies[i], scene_api->transform_component());
        at->position = place(p->x, p->y, p->y, 1);
        cog_sprite *sprite = ecs_api->entity_write(world, bodies[i], scene_api->sprite_component());
        sprite->sprite = person_sprite(p).sprite;
    }
    uint32_t chunk_count;
    cog_chunk *chunks = ecs_api->query_chunks(moving, &chunk_count);
    for (cog_chunk *chunk = chunks; chunk < chunks + chunk_count; chunk++) {
        cog_transform *at = cog_chunk_column(chunk, 0);
        cog_sprite *sprites = cog_chunk_column(chunk, 1);
        emitted *all = cog_chunk_column(chunk, 2);
        for (uint32_t i = 0; i < chunk->count; i++) {
            particle_step(&all[i].at, &people[all[i].owner], all[i].is_spark);
            at[i] = particle_transform(&all[i]);
            sprites[i] = particle_sprite(&all[i]);
        }
    }
    cog_transform *view = ecs_api->entity_write(world, camera, scene_api->transform_component());
    view->position = (cog_vec3){camera_x(shown) + width / 2, -camera_y(shown) - height / 2, 0};
}

static void update_hud(void) {
    for (int i = 0; i < BARS; i++) {
        cog_ui_element *element = ecs_api->entity_write(hud_world, fills[i], ui_api->element_component());
        element->width = roundf(256 * bar_level(i, shown));
    }
    for (int i = 0; i < CHANGING_LABELS; i++) {
        char text[32];
        label_write(i, shown, count, text);
        gfx_api->text_update(texts[i], text, nullptr);
    }
}

static void update(void *) {
    ui_api->input(ui);
    int wanted = clock_frame(core_api->get_time());
    if (wanted == 0) platform_api->quit();
    shown++;
    if (wanted > 0) {
        resize(wanted);
        char text[32];
        label_write(6, shown, count, text);
        gfx_api->text_update(texts[6], text, nullptr);
    }
    ecs_api->world_drain_buffers(world);
    move();
    scene_api->update(scene);
    ecs_api->world_drain_buffers(hud_world);
    update_hud();
    ui_api->update(ui);
    scene_api->update(hud_scene);
}

static void load_atlas(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    gfx_api->atlas_create_image(res, file, nullptr);
}

static cog_gfx_sprite add_region(cog_gfx_atlas atlas, int x, int y, int w, int h) {
    cog_rect part = {(float)x, (float)y, (float)w, (float)h};
    return gfx_api->atlas_add_region(core_api->new_resource_id(), atlas, part, nullptr);
}

static void create_images(void) {
    cog_gfx_atlas atlas = gfx_api->atlas_get("tiles.png");
    for (int i = 0; i < 12; i++) tiles[i] = add_region(atlas, 0, i * TILE, TILE, TILE);
    for (int look = 0; look < 4; look++) {
        atlas = gfx_api->atlas_get((const char *[]){"people0.png", "people1.png", "people2.png", "people3.png"}[look]);
        for (int i = 0; i < 32; i++) frames[look][i / 8][i % 8] = add_region(atlas, i % 8 * 32, i / 8 * 32, 32, 32);
    }
    atlas = gfx_api->atlas_get("particles.png");
    for (int i = 0; i < 2; i++) images[i] = add_region(atlas, i * 16, 0, 16, 16);
    atlas = gfx_api->atlas_get("hud.png");
    bar = add_region(atlas, 0, 0, 256, 20);
    fill = add_region(atlas, 0, 24, 256, 20);
    slot = add_region(atlas, 0, 48, 48, 48);
    for (int i = 0; i < 8; i++) items[i] = add_region(atlas, i * 32, 96, 32, 32);
}

static void create_map(cog_command_buffer buffer) {
    static cog_transform transforms[2 * ROWS * COLUMNS];
    static cog_sprite sprites[2 * ROWS * COLUMNS];
    for (int i = 0; i < 2 * ROWS * COLUMNS; i++) {
        int layer = i / (ROWS * COLUMNS), row = i / COLUMNS % ROWS, column = i % COLUMNS;
        cog_vec3 at = {(float)(column * TILE + 16), (float)-(row * TILE + 16), (float)(layer - 2)};
        transforms[i] = (cog_transform){at, cog_quat_identity(), {1, 1, 1}};
        sprites[i] = (cog_sprite){tiles[(layer ? above : ground)[row][column]], {TILE, TILE}, {255, 255, 255, 255}};
    }
    ecs_api->command_buffer_create_entities(buffer, 2 * ROWS * COLUMNS,
        (cog_component[]){scene_api->transform_component(), scene_api->sprite_component()},
        (const void *[]){transforms, sprites}, 2, nullptr);
}

// An element of the HUD, its top left at x, y.
static cog_entity add_element(cog_command_buffer buffer, cog_entity parent, float x, float y, cog_ui_element element) {
    const cog_node node = {.parent = parent};
    element.flags |= COG_UI_LEFT | COG_UI_TOP;
    element.edges = (cog_insets){.left = x, .top = y};
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1,
        (cog_component[]){scene_api->node_component(), ui_api->element_component()},
        (const void *[]){&node, &element}, 2, &entity);
    return entity;
}

static void create_hud(void) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(hud_world);
    const cog_camera view = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = height, .keep_color = true};
    const cog_transform origin = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    const cog_node top = {};
    cog_entity over;
    ecs_api->command_buffer_create_entities(buffer, 1,
        (cog_component[]){scene_api->node_component(), scene_api->transform_component(), scene_api->camera_component()},
        (const void *[]){&top, &origin, &view}, 3, &over);
    cog_entity hud = add_element(buffer, over, 0, 0, (cog_ui_element){.flags = COG_UI_FILL});
    for (int i = 0; i < BARS; i++) {
        float y = (float)(16 + i * 28);
        const cog_color color = {bar_colors[i][0], bar_colors[i][1], bar_colors[i][2], 255};
        add_element(buffer, hud, 16, y, (cog_ui_element){.sprite = bar, .width = 256, .height = 20});
        fills[i] = add_element(buffer, hud, 16, y, (cog_ui_element){.sprite = fill, .color = color, .height = 20});
    }
    for (int i = 0; i < SLOTS; i++) {
        cog_entity box = add_element(
            buffer, hud, slot_x(i), slot_y(i), (cog_ui_element){.sprite = slot, .width = 48, .height = 48});
        add_element(buffer, box, 8, 8, (cog_ui_element){.sprite = items[i % 8], .width = 32, .height = 32});
    }
    for (int i = 0; i < LABELS; i++) {
        char text[32];
        label_write(i, 0, 0, text);
        texts[i] = gfx_api->text_create(core_api->new_resource_id(), font, text, &(cog_gfx_text_style){.size = 15});
        float x, y;
        label_place(i, &x, &y);
        add_element(buffer, hud, x, y,
            (cog_ui_element){.text = texts[i], .color = {238, 232, 213, 255}, .flags = COG_UI_AUTO_SIZE});
    }
    ecs_api->world_submit(hud_world, buffer);
}

int main(void) {
    cog_core_builtin_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_ui_builtin_register();
    cog_decoder_register_png();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    ui_api = cog_ui_api_get();

    platform_api->set_window_title("game");
    platform_api->set_window_size((cog_size){1920, 1080});
    gfx_api->set_vsync(false);
    platform_api->set_update_rate(100000, 1.0f / 100000); // one update for each frame drawn
    core_api->loader_register("*.png", COG_LOADER_READ_FILE, load_atlas, nullptr);
    font = gfx_api->font_get("font.ttf");
    create_images();
    map_make();

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    hud_world = ecs_api->world_create(); // made later, its scene draws over the other
    hud_scene = scene_api->create(hud_world);
    ui = ui_api->create(hud_scene);
    emitted_component = ecs_api->component_register("emitted", sizeof(emitted));
    adding = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_get("cog:shaders/sprite"),
        .blend = COG_GFX_BLEND_ADD,
        .no_depth_write = true,
    });
    const cog_term terms[] = {
        {scene_api->transform_component(), 0}, {scene_api->sprite_component(), 0}, {emitted_component, 0},
    };
    moving = ecs_api->query_create(world, terms, 3);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_camera view = {.projection = COG_CAMERA_ORTHOGRAPHIC, .height = height, .clear_color = {0, 0, 0, 255}};
    const cog_transform at = {{width / 2, -height / 2, 0}, cog_quat_identity(), {1, 1, 1}};
    ecs_api->command_buffer_create_entities(buffer, 1,
        (cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *[]){&at, &view}, 2, &camera);
    create_map(buffer);
    ecs_api->world_submit(world, buffer);
    create_hud();
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
