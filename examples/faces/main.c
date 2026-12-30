// The faces example: a head in a knitted hat that talks, from a glTF file of cog's own that art.py beside this file
// writes, and a flag made in code. Both change their shape by morph targets. What to look for:
//
// - The head talks with no sound, its lips, cheeks and brows moving, while its neck nods and its eyes blink. Talk
//   hushes it, and the head goes on nodding. Again, and it talks from the start.
// - The sliders show what the face does, their thumbs moving by themselves.
// - A slider drawn is yours: its thumb turns yellow and stays, and the face keeps that much of it while the rest talks
//   on. Smile lifts the cheeks, JawOpen opens the mouth, the lower teeth and the tongue going down with the jaw, and
//   Blink shuts the eyes.
// - Size, from a thin head to a round one: the hat fits at every size, and so do the brows and the teeth.
// - Let go, beside a slider: the face takes it back, with no jump.
// - The flag waves at the right, both its sides lit, and nothing tears off its pole.
// - No error in the log.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>

static const cog_core_api *core_api;             // got right after the composition
static const cog_platform_api *platform_api;     // got right after the composition
static const cog_fs_api *fs_api;                 // got right after the composition
static const cog_gfx_api *gfx_api;               // got right after the composition
static const cog_ecs_api *ecs_api;               // got right after the composition
static const cog_scene_api *scene_api;           // got right after the composition
static const cog_ui_api *ui_api;                 // got right after the composition
static const cog_mesh_anim_api *mesh_anim_api;   // got right after the composition

static constexpr cog_color WHITE = {255, 255, 255, 255}, YELLOW = {255, 214, 90, 255}, PALE = {168, 182, 206, 255},
                           PANEL = {24, 30, 44, 220}, TRACK = {70, 82, 108, 255}, BUTTON = {60, 104, 168, 255},
                           BUTTON_OFF = {44, 54, 76, 255};

// The layer the camera of the face draws, and that of the controls'.
enum { WORLD_LAYER = 1, CONTROLS_LAYER = 2 };

static cog_world world;
static cog_scene scene;
static cog_ui ui;

static cog_transform make_transform(cog_vec3 position, cog_quat rotation) {
    return (cog_transform){position, rotation, {1, 1, 1}};
}

// ---- the face: a nod of the neck, and over it a clip that moves morph targets alone

static cog_prefab face_prefab;
static cog_motion nod_motion, talk_motion;
static cog_entity face;   // {0} until its file is there
static bool is_talking;

static void switch_talk(void) {
    is_talking = !is_talking;
    if (is_talking) mesh_anim_api->motion_play(scene, face, COG_BODY_PART_MORPHS, talk_motion, COG_MOTION_LOOP, 0.2f);
    else mesh_anim_api->motion_stop(scene, face, COG_BODY_PART_MORPHS, 0.2f);
}

static void show_face(void) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_transform transform = make_transform((cog_vec3){0}, cog_quat_from_euler(0, 0.06f, 0));
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = face_prefab, .count = 1, .components = (const cog_component[]){scene_api->transform_component()},
        .values = (const void *const[]){&transform}, .component_count = 1, .roots = &face});
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    mesh_anim_api->motion_play(scene, face, nullptr, nod_motion, COG_MOTION_LOOP, 0);
    switch_talk();
    core_api->log(COG_LOG_INFO, "the face is shown");
}

// ---- the sliders: each a morph target's weight, the motions' until it is drawn, and theirs again once it is let go

static constexpr float LET_GO_UPDATES = 18;   // at the 60 a second that cog makes

static struct slider {
    const char *target;
    float lowest, highest;   // the weights at its ends
    float held;              // the weight it was drawn to
    float hold;              // how much of the shown weight is held, 0 to 1: the rest is the motions'
    bool is_let_go;          // hold is on its way to 0
    cog_entity track, thumb, let_go_button;
} sliders[] = {
    {.target = "Smile", .highest = 1}, {.target = "JawOpen", .highest = 1}, {.target = "Blink", .highest = 1},
    {.target = "Size", .lowest = -1, .highest = 1},
};
enum { SLIDER_COUNT = sizeof sliders / sizeof *sliders };

// Set once, on the character, for all its meshes: over what its motions do, until it is let go.
static void hold_weight(struct slider *slider, float weight) {
    slider->held = weight;
    slider->hold = 1;
    slider->is_let_go = false;
    mesh_anim_api->morph_set_weight(scene, face, slider->target, weight);
}

// Lets go with no jump: the weight goes over to what the motions give, which shows once nothing is set.
static void let_go(struct slider *slider) {
    slider->hold -= 1 / LET_GO_UPDATES;
    mesh_anim_api->morph_clear_weight(scene, face, slider->target);
    float played;
    if (slider->hold <= 0 || !mesh_anim_api->morph_get_weight(scene, face, slider->target, &played)) {
        slider->hold = 0;
        slider->is_let_go = false;
        return;
    }
    const float share = slider->hold * slider->hold * (3 - 2 * slider->hold);
    mesh_anim_api->morph_set_weight(scene, face, slider->target, cog_lerp(played, slider->held, share));
}

// ---- the flag: a mesh with targets made in code, on a shader of the example's own

// A wave that runs along the cloth is two that stand, one a quarter behind the other, each a target. Added up by a
// cosine and a sine of the time as their weights, they run.
static const struct { const char *targets[2]; float length, height, slant, speed; } waves[] = {
    {{"Wave", "WaveQuarter"}, 0.80f, 0.120f, 0.35f, 5},
    {{"Ripple", "RippleQuarter"}, 0.37f, 0.024f, -0.5f, 9},
};
static constexpr float PI = 3.14159265f;
enum { WAVE_COUNT = sizeof waves / sizeof *waves, COLUMNS = 40, ROWS = 24, POINT_COUNT = (COLUMNS + 1) * (ROWS + 1) };

static constexpr float FLAG_WIDTH = 0.96f, FLAG_HEIGHT = 0.62f;
static cog_entity flag;

static cog_mesh make_flag_mesh(void) {
    static struct { cog_vec3 position, normal; } vertices[POINT_COUNT];
    static cog_vec3 moves[WAVE_COUNT][2][POINT_COUNT], turns[WAVE_COUNT][2][POINT_COUNT];
    static uint32_t indices[COLUMNS * ROWS * 6];
    for (int i = 0; i < POINT_COUNT; i++) {
        const float share = (float)(i % (COLUMNS + 1)) / COLUMNS;   // of the way from the pole
        const float x = share * FLAG_WIDTH, y = ((float)(i / (COLUMNS + 1)) / ROWS - 0.5f) * FLAG_HEIGHT;
        vertices[i].position = (cog_vec3){x, y, 0};
        vertices[i].normal = (cog_vec3){0, 0, 1};
        for (int wave = 0; wave < WAVE_COUNT; wave++) {
            // Still at the pole, and the higher the farther from it.
            const float height = waves[wave].height * share * sqrtf(share);
            const float steepness = 1.5f * waves[wave].height * sqrtf(share) / FLAG_WIDTH;   // how fast height grows
            const float along = 2 * PI / waves[wave].length, at = along * (x + waves[wave].slant * y);
            for (int quarter = 0; quarter < 2; quarter++) {
                const float up = quarter ? -cosf(at) : sinf(at), slope = quarter ? sinf(at) : cosf(at);
                moves[wave][quarter][i] = (cog_vec3){0, 0.25f * height * slope, height * up};
                // The normal of a surface as high as z is -dz/dx, -dz/dy, 1, so that of a sum is the sum's.
                turns[wave][quarter][i] = (cog_vec3){-(steepness * up + height * along * slope),
                                                     -height * along * waves[wave].slant * slope, 0};
            }
        }
    }
    for (uint32_t i = 0; i < COLUMNS * ROWS; i++) {
        const uint32_t first = i / COLUMNS * (COLUMNS + 1) + i % COLUMNS, above = first + COLUMNS + 1;
        const uint32_t square[] = {first, first + 1, above + 1, first, above + 1, above};
        for (int corner = 0; corner < 6; corner++) indices[6 * i + corner] = square[corner];
    }
    cog_morph_target targets[WAVE_COUNT * 2];
    for (int i = 0; i < WAVE_COUNT * 2; i++)
        targets[i] = (cog_morph_target){.name = waves[i / 2].targets[i % 2],
                                        .positions = COG_BYTES(moves[i / 2][i % 2]),
                                        .normals = COG_BYTES(turns[i / 2][i % 2])};
    return mesh_anim_api->morph_mesh_create(
        core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3}},
        COG_BYTES(vertices), COG_BYTES(indices), targets, WAVE_COUNT * 2);
}

static void wave_flag(void) {
    const double time = scene_api->get_time(scene);
    for (int i = 0; i < WAVE_COUNT; i++) {
        mesh_anim_api->morph_set_weight(scene, flag, waves[i].targets[0], (float)cos(waves[i].speed * time));
        mesh_anim_api->morph_set_weight(scene, flag, waves[i].targets[1], (float)sin(waves[i].speed * time));
    }
}

static void add_flag(cog_command_buffer buffer) {
    static constexpr cog_vec3 PLACE = {0.90f, 0.50f, -1};   // of its middle at the pole
    const cog_mesh mesh = make_flag_mesh(), sphere = scene_api->mesh_get("cog:meshes/sphere");
    const cog_material cloth = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = gfx_api->shader_get("flag.wgsl")});
    const cog_material wood = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_get("cog:shaders/lit"), .var_count = 2,
        .vars = (const cog_material_var[]){{"base_color", (const float[]){0.62f, 0.56f, 0.46f, 1}, 4},
                                           {"roughness", &(const float){0.6f}, 1}}});
    const cog_component components[] = {scene_api->transform_component(), scene_api->mesh_component(),
                                        scene_api->material_component()};
    const cog_transform transform = make_transform(PLACE, cog_quat_from_euler(0, 0.4f, 0));
    ecs_api->command_buffer_create_entities(buffer, 1, components, (const void *const[]){&transform, &mesh, &cloth}, 3,
                                            &flag);
    // The pole, a ball drawn out so long that its ends are out of the picture but for the top, and a knob on it.
    const float top = PLACE.y + FLAG_HEIGHT / 2 + 0.06f, x = PLACE.x - 0.012f;
    const cog_transform transforms[] = {
        {{x, top - 3, PLACE.z}, cog_quat_identity(), {0.045f, 6, 0.045f}},
        {{x, top, PLACE.z}, cog_quat_identity(), {0.075f, 0.075f, 0.075f}},
    };
    ecs_api->command_buffer_create_entities(
        buffer, 2, components,
        (const void *const[]){transforms, (const cog_mesh[]){sphere, sphere}, (const cog_material[]){wood, wood}}, 3,
        nullptr);
}

// ---- the controls: the sliders with their buttons, and Talk, in units of which the window is 600 high

enum { SLIDER_WIDTH = 190, THUMB_WIDTH = 18 };

static cog_entity talk_button;

static cog_ui_element make_thumb(const struct slider *slider, float weight) {
    const float at = cog_clamp((weight - slider->lowest) / (slider->highest - slider->lowest), 0, 1);
    return (cog_ui_element){.color = slider->hold > 0 ? YELLOW : PALE, .flags = COG_UI_LEFT | COG_UI_FILL_Y,
                            .width = THUMB_WIDTH, .edges = {-THUMB_WIDTH * at, 0, 0, 0}, .edges_share = {at, 0, 0, 0}};
}

static cog_ui_element make_button(float width, bool is_on) {
    return (cog_ui_element){.color = is_on ? BUTTON : BUTTON_OFF, .flags = COG_UI_TARGET, .align_x = COG_UI_CENTER,
                            .align_y = COG_UI_CENTER, .width = width, .height = 34};
}

static cog_entity record_element(cog_command_buffer buffer, cog_entity parent, cog_ui_element element) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), ui_api->element_component(),
                                scene_api->visibility_component()},
        (const void *const[]){&(cog_node){.parent = parent}, &element,
                              &(cog_visibility){.visible = true, .layers = CONTROLS_LAYER}},
        3, &entity);
    return entity;
}

static void record_label(cog_command_buffer buffer, cog_entity parent, const char *string) {
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"),
                                             string, &(cog_gfx_text_style){.size = 17});
    record_element(buffer, parent, (cog_ui_element){.text = text, .color = WHITE, .flags = COG_UI_AUTO_SIZE});
}

static void add_controls(cog_command_buffer buffer) {
    const cog_transform transform = make_transform((cog_vec3){0}, cog_quat_identity());
    cog_entity camera;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), scene_api->transform_component(),
                                scene_api->camera_component()},
        (const void *const[]){&(cog_node){}, &transform,
                              &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 600,
                                            .layers = CONTROLS_LAYER, .order = 1, .keep_color = true}},
        3, &camera);
    const cog_entity root = record_element(buffer, camera, (cog_ui_element){
        .flags = COG_UI_FILL, .align_x = COG_UI_START, .align_y = COG_UI_CENTER, .padding = {16, 16, 16, 16}});
    const cog_entity panel = record_element(buffer, root, (cog_ui_element){
        .color = PANEL, .flags = COG_UI_AUTO_SIZE | COG_UI_TARGET, .layout = COG_UI_VERTICAL,
        .padding = {14, 12, 14, 14}, .gap_y = 12});
    for (int i = 0; i < SLIDER_COUNT; i++) {
        struct slider *slider = &sliders[i];
        const cog_entity row = record_element(buffer, panel, (cog_ui_element){
            .flags = COG_UI_AUTO_SIZE, .layout = COG_UI_HORIZONTAL, .align_y = COG_UI_END, .gap_x = 10});
        const cog_entity column = record_element(buffer, row, (cog_ui_element){
            .flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = SLIDER_WIDTH, .gap_y = 4});
        record_label(buffer, column, slider->target);
        slider->track = record_element(buffer, column, (cog_ui_element){
            .color = TRACK, .flags = COG_UI_TARGET | COG_UI_DRAGGABLE, .width_share = 1, .height = 34});
        slider->thumb = record_element(buffer, slider->track, make_thumb(slider, 0));
        slider->let_go_button = record_element(buffer, row, make_button(66, false));
        record_label(buffer, slider->let_go_button, "Let go");
    }
    talk_button = record_element(buffer, panel, make_button(SLIDER_WIDTH, true));
    record_label(buffer, talk_button, "Talk");
}

static void show_element(cog_entity entity, cog_ui_element element) {
    *(cog_ui_element *)ecs_api->entity_write(world, entity, ui_api->element_component()) = element;
}

static void answer_slider(struct slider *slider, const cog_ui_interaction *told) {
    if (cog_entity_equal(told->entity, slider->let_go_button) && told->kind == COG_UI_CLICK)
        slider->is_let_go = slider->hold > 0;
    if (!cog_entity_equal(told->entity, slider->track) ||
        (told->kind != COG_UI_DOWN && told->kind != COG_UI_DRAG))
        return;
    const cog_ui_box *box = ecs_api->entity_read(world, slider->track, ui_api->box_component());
    const float at = (told->position.x - box->rect.x - THUMB_WIDTH / 2.0f) / (box->rect.w - THUMB_WIDTH);
    hold_weight(slider, cog_lerp(slider->lowest, slider->highest, cog_clamp(at, 0, 1)));
}

static void answer_controls(void) {
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(ui, &count);
    for (uint32_t i = 0; i < count; i++) {
        if (cog_entity_equal(interactions[i].entity, talk_button) && interactions[i].kind == COG_UI_CLICK)
            switch_talk();
        for (int j = 0; j < SLIDER_COUNT; j++) answer_slider(&sliders[j], &interactions[i]);
    }
}

// Shows what each target weighs now, whoever moves it, and which are held.
static void show_controls(void) {
    for (int i = 0; i < SLIDER_COUNT; i++) {
        float weight;
        mesh_anim_api->morph_get_weight(scene, face, sliders[i].target, &weight);   // 0 while nothing gives it
        show_element(sliders[i].thumb, make_thumb(&sliders[i], weight));
        show_element(sliders[i].let_go_button, make_button(66, sliders[i].hold > 0 && !sliders[i].is_let_go));
    }
    show_element(talk_button, make_button(SLIDER_WIDTH, is_talking));
}

// ---- the game

static void update(void *) {
    ui_api->input(ui);
    if (!face.generation && ecs_api->prefab_get_state(face_prefab, true) == COG_RESOURCE_READY) show_face();
    if (face.generation) {
        answer_controls();
        for (int i = 0; i < SLIDER_COUNT; i++)
            if (sliders[i].is_let_go) let_go(&sliders[i]);
        show_controls();
    }
    wave_flag();
    ui_api->update(ui);
    scene_api->update(scene);
}

static void add_light(cog_command_buffer buffer, float pitch, float yaw, cog_vec3 color, float intensity) {
    const cog_transform transform = make_transform((cog_vec3){0}, cog_quat_from_euler(pitch, yaw, 0));
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
        (const void *const[]){&transform, &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = color,
                                                       .intensity = intensity}},
        2, nullptr);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_plugin_register_builtins_3d();   // the loader of glTF models, and the moving of meshes by joints and targets
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    ui_api = cog_ui_api_get();
    mesh_anim_api = cog_mesh_anim_api_get();

    platform_api->set_window_title("cog: faces");
    platform_api->set_window_size((cog_size){1000, 600});

    fs_api->mount_read_only(fs_api->create_pack("data.pack"), "", 10);   // the example's data/

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    ui = ui_api->create(scene);

    face_prefab = ecs_api->prefab_get("face.glb");   // starts loading it, its motions too
    nod_motion = mesh_anim_api->motion_get("face.glb#motion/Nod");
    talk_motion = mesh_anim_api->motion_get("face.glb#motion/Talk");

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_transform transform = make_transform((cog_vec3){0.03f, 0.13f, 4.75f}, cog_quat_from_euler(-0.012f, 0, 0));
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&transform, &(cog_camera){.fov_y = 0.44f, .layers = WORLD_LAYER,
                                                        .clear_color = {104, 146, 160, 255}}},
        2, nullptr);
    add_light(buffer, -0.62f, -0.65f, (cog_vec3){1, 0.93f, 0.84f}, 3.3f);     // from the left of the picture, above
    add_light(buffer, -0.10f, 0.95f, (cog_vec3){0.70f, 0.85f, 1}, 0.8f);      // from its right, softer
    add_light(buffer, -0.50f, 2.6f, (cog_vec3){0.75f, 0.90f, 1}, 2.2f);       // from behind, for an edge of light
    scene_api->set_ambient_light(scene, (cog_vec3){0.36f, 0.38f, 0.45f});
    add_flag(buffer);
    add_controls(buffer);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);

    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
