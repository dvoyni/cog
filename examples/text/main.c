// The text example, on the world: text entities in a 1280 by 720 window under a pixel-perfect camera entity, one world
// unit a pixel. Each text is a cog_gfx_text, laid out once by gfx, and each entity showing one carries a cog_text: the
// text, its colour and its outline. It shows:
// - cog:fonts/default at 12 to 64 pixels per em, sharp at each size; and in five colours;
// - one text, "Outlined", shown by two entities, one with a thin red outline, the other tinted amber with the default
//   font's widest outline, in blue: both draw from the one glyph mesh the scene keeps for the text, in one draw;
// - one paragraph three times, wrapped at 360 pixels and aligned left, centre and right, its lines 1.4 font line
//   heights apart and its characters 0.05 em further apart than the font sets them;
// - a counter whose text is updated every second, which never shows half drawn;
// - the same line in a bitmap font and in a pixel font, both made with gfx_api->font_create from the default font's
//   TTF, embedded in this file;
// - a line with icons among its letters, a coin, a gem and a heart, painted by this file into one atlas and named with
//   gfx_api->icon_register, each as tall as its line and in its own colours, the outline round the letters alone, and
//   with a run of letters from a second font, named with gfx_api->font_register, its letters larger on the same
//   baseline: this file makes it from the default font's TTF, embedded, as if it had been drawn with fewer units to the
//   em;
// - a custom text material, a wave, drawing its CogText and an icon with fields of its own, its entity's instance
//   component;
// - a caret, itself a text entity, stepping through a line twice a second, its transform written to place it after
//   the byte offset of each of the line's characters in turn as gfx_api->font_layout_text gives them, with that offset
//   written beside it.
// Every entity is made through one command buffer, drained once; an update writes the caret's transform, updates two
// texts and calls scene_api->update. Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition

// JetBrains Mono, subset to Latin-1: the TTF cog:fonts/default is made from.
static const unsigned char default_ttf[] = {
#embed "../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf"
};

// Updates per second.
enum { RATE = 60 };

static constexpr cog_color WHITE = {255, 255, 255, 255};

static cog_world world;
static cog_scene scene;
static cog_gfx_font font;   // cog:fonts/default
static cog_command_buffer buffer;   // main's, making every entity

// Text blocks are placed by their top-left corner.
static constexpr cog_vec2 top_left = {-0.5f, 0.5f};

// A text of string laid out by in, in style, its block placed by its top left.
static cog_gfx_text text_of(cog_gfx_font in, const char *string, cog_gfx_text_style style) {
    style.pivot = top_left;
    return gfx_api->text_create(core_api->new_resource_id(), in, string, &style);   // copied
}

// An entity showing shown, its text's top left at x, y, recorded into buffer.
static cog_entity show(float x, float y, cog_text shown) {
    cog_transform at = {{x, y, 0}, cog_quat_identity(), {1, 1, 1}};
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->transform_component(), scene_api->text_component()},
                                            (const void *[]){&at, &shown}, 2, &entity);
    return entity;
}

// An entity showing a new text of string in font, in white, its top left at x, y.
static void text_at(float x, float y, cog_gfx_font in, const char *string, cog_gfx_text_style style) {
    show(x, y, (cog_text){.text = text_of(in, string, style), .color = WHITE});
}

// The default font at several sizes; in colours; and one text shown outlined two ways.
static void add_sizes_colours_and_outlines(void) {
    static const int sizes[] = {12, 16, 24, 32, 48, 64};
    float y = 330;
    for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        char line[32];
        snprintf(line, sizeof line, "Sharp at %d", sizes[i]);
        text_at(-600, y, font, line, (cog_gfx_text_style){.size = (float)sizes[i]});
        y -= (float)sizes[i] * 1.4f;
    }

    static const struct { const char *name; cog_color color; } colours[] = {
        {"red", {235, 70, 70, 255}},     {"green", {80, 200, 100, 255}}, {"blue", {80, 140, 255, 255}},
        {"amber", {255, 185, 40, 255}}, {"violet", {180, 110, 240, 255}},
    };
    for (size_t i = 0; i < sizeof colours / sizeof *colours; i++)
        show(-100 + 140 * (float)i, 330,
             (cog_text){.text = text_of(font, colours[i].name, (cog_gfx_text_style){.size = 32}),
                        .color = colours[i].color});

    cog_gfx_text outlined = text_of(font, "Outlined", (cog_gfx_text_style){.size = 48});
    show(-100, 280, (cog_text){outlined, WHITE, {220, 40, 60, 255}, 1.0f / 16});
    show(160, 280, (cog_text){outlined, {255, 220, 120, 255}, {20, 60, 140, 255}, 1.0f / 8});   // the default font's widest
}

// One paragraph, wrapped and aligned three ways.
#define PARAGRAPH                                                                                                     \
    "This paragraph wraps at spaces, never inside a word, in a block 360 pixels wide. Its lines are 1.4 font line "   \
    "heights apart, and each character 0.05 em further from the next than the font sets it."

static void add_paragraphs(void) {
    static const struct { const char *text; cog_gfx_text_align align; } paragraphs[] = {
        {"Aligned left. " PARAGRAPH, COG_GFX_TEXT_ALIGN_LEFT},
        {"Aligned centre. " PARAGRAPH, COG_GFX_TEXT_ALIGN_CENTER},
        {"Aligned right. " PARAGRAPH, COG_GFX_TEXT_ALIGN_RIGHT},
    };
    for (size_t i = 0; i < sizeof paragraphs / sizeof *paragraphs; i++)
        text_at(-580 + 400 * (float)i, -40, font, paragraphs[i].text,
                (cog_gfx_text_style){.size = 16, .max_width = 360, .align = paragraphs[i].align, .line_height = 1.4f,
                                     .letter_spacing = 0.05f});
}

// The same line in a bitmap font, drawn at its raster size, and in a pixel font, drawn at twice its raster size.
static void add_bitmap_and_pixel_fonts(void) {
    cog_gfx_font bitmap = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(default_ttf),
                                               &(cog_gfx_font_desc){.rendering = COG_GFX_FONT_BITMAP, .raster_size = 24});
    cog_gfx_font pixel = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(default_ttf),
                                              &(cog_gfx_font_desc){.rendering = COG_GFX_FONT_PIXEL, .raster_size = 16});
    text_at(-100, 205, bitmap, "Bitmap font, raster 24, at 24", (cog_gfx_text_style){.size = 24});
    text_at(-100, 170, pixel, "Pixel font, raster 16, at 32", (cog_gfx_text_style){.size = 32});
}

// The icons' pictures: shapes painted at 64 pixels, their edges smooth, into an atlas with mips, as they are drawn at
// about half that size.
enum { ICON_SIZE = 64 };

// How far x, y lies inside a shape, in pixels, below 0 outside it, from the picture's centre, +Y up.
static float measure_coin(float x, float y) {
    return 26 - sqrtf(x * x + y * y);
}

static float measure_gem(float x, float y) {
    float side = (26 - (fabsf(x) + fabsf(y))) * 0.7071f + 5;   // a square on its corner, its corners cut
    return fminf(side, 24 - fmaxf(fabsf(x), fabsf(y)));
}

static float measure_heart(float x, float y) {
    // A square on its corner, and a disc on each of its two upper sides.
    float turned = (22 - (fabsf(x) + fabsf(y + 4))) * 0.7071f;
    return fmaxf(turned, 15.56f - hypotf(fabsf(x) - 11, y - 7));
}

// A picture of the shape measure gives, in color, its rim darker and its upper left lighter, inserted into atlas.
static cog_gfx_sprite paint_icon(cog_gfx_atlas atlas, float (*measure)(float, float), cog_color color) {
    uint8_t pixels[ICON_SIZE][ICON_SIZE][4];
    for (int row = 0; row < ICON_SIZE; row++)
        for (int column = 0; column < ICON_SIZE; column++) {
            float x = (float)column + 0.5f - ICON_SIZE / 2.0f, y = ICON_SIZE / 2.0f - (float)row - 0.5f;
            float depth = measure(x, y);
            float shade = depth < 5 ? 0.6f : depth < 9 && y > x ? 1.35f : 1;
            uint8_t *pixel = pixels[row][column];
            pixel[0] = (uint8_t)fminf((float)color.r * shade, 255);
            pixel[1] = (uint8_t)fminf((float)color.g * shade, 255);
            pixel[2] = (uint8_t)fminf((float)color.b * shade, 255);
            pixel[3] = (uint8_t)(255 * fminf(fmaxf(depth + 0.5f, 0), 1));
        }
    return gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels), (cog_size){ICON_SIZE, ICON_SIZE},
                                 NULL);   // copied
}

// A font whose letters are 1.4 times the default font's: its TTF with that many fewer units to the em, a big-endian
// number 18 bytes into the head table, which the table directory at the file's start gives the offset of.
static cog_gfx_font make_large_font(void) {
    static unsigned char ttf[sizeof default_ttf];
    memcpy(ttf, default_ttf, sizeof ttf);
    const unsigned char *entry = ttf + 12;
    while (memcmp(entry, "head", 4)) entry += 16;
    size_t at = ((size_t)entry[8] << 24 | (size_t)entry[9] << 16 | (size_t)entry[10] << 8 | entry[11]) + 18;
    int units = (ttf[at] << 8 | ttf[at + 1]) * 10 / 14;
    ttf[at] = (unsigned char)(units >> 8);
    ttf[at + 1] = (unsigned char)units;
    return gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(ttf), nullptr);   // copied
}

// Names the icons and the second font, for every text whose style sets markup, and shows a line with them all.
static void add_icons_and_run(void) {
    cog_gfx_atlas atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 256, .mips = 4});
    gfx_api->icon_register("coin", paint_icon(atlas, measure_coin, (cog_color){240, 180, 40, 255}));
    gfx_api->icon_register("gem", paint_icon(atlas, measure_gem, (cog_color){60, 150, 240, 255}));
    gfx_api->icon_register("heart", paint_icon(atlas, measure_heart, (cog_color){225, 50, 70, 255}));
    gfx_api->font_register("large", make_large_font());
    cog_gfx_text line = text_of(font, "Icons in a text: 25\\_\\i{coin} buys a \\i{gem}, "
                                      "\\l{large}mends one \\i{heart}\\l{} of three",
                                (cog_gfx_text_style){.size = 28, .markup = true});
    show(-580, 32, (cog_text){line, {255, 235, 150, 255}, {190, 30, 50, 255}, 1.0f / 16});
}

// A custom text material: a wave, which moves each glyph corner up and down by its x, drawing its CogText and its
// icons.
static const char wave_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/text\n"
    "// amplitude and wavelength in world units, speed in waves per second\n"
    "struct Wave { amplitude: f32, wavelength: f32, speed: f32, unused: f32 }\n"
    "@group(0) @binding(2) var<storage> instances: array<Wave>;\n"
    "struct Glyph {\n"
    "    @builtin(position) position: vec4f,\n"
    "    @location(0) uv: vec2f,\n"
    "    @location(1) @interpolate(flat) page: u32,\n"
    "    @location(2) @interpolate(flat) instance: u32,\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) position: vec3f, @location(2) uv: vec2f,\n"
    "                    @location(7) page: u32) -> Glyph {\n"
    "    let wave = instances[cog_slot(i)];\n"
    "    var p = position;\n"
    "    p.y += wave.amplitude * sin(6.2831853 * (p.x / wave.wavelength - wave.speed * scene.time));\n"
    "    return Glyph(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), uv, page, i);\n"
    "}\n"
    "@fragment fn fs_color(glyph: Glyph) -> @location(0) vec4f {\n"
    "    return cog_text_sample(cog_text(glyph.instance), glyph.uv, glyph.page);\n"
    "}\n";

// The wave's fields, its instance component, as WGSL lays out Wave.
typedef struct wave_fields {
    float amplitude, wavelength, speed, unused;
} wave_fields;

static void add_wave(void) {
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), wave_wgsl, nullptr, 0);
    cog_component waving = ecs_api->component_register("wave", sizeof(wave_fields));
    cog_material wave = scene_api->material_create(core_api->new_resource_id(),
                                            &(cog_material_desc){.shader = shader,
                                                                 .blend = COG_GFX_BLEND_ALPHA,
                                                                 .no_depth_write = true,
                                                                 .instance_component = waving});
    // The entity's own material, which its text keeps, and its fields.
    cog_transform at = {{-100, 115, 0}, cog_quat_identity(), {1, 1, 1}};
    cog_text shown = {.text = text_of(font, "A custom wave \\i{gem} material",
                                      (cog_gfx_text_style){.size = 40, .markup = true}),
                      .color = {120, 220, 255, 255}};
    wave_fields fields = {.amplitude = 6, .wavelength = 240, .speed = 0.5f};
    ecs_api->command_buffer_create_entities(
        buffer, 1, (cog_component[]){scene_api->transform_component(), scene_api->text_component(), scene_api->material_component(), waving},
        (const void *[]){&at, &shown, &wave, &fields}, 4, nullptr);
}

// The counter's text, updated each second by the update.
static cog_gfx_text counter;
static const cog_gfx_text_style counter_style = {.size = 24, .pivot = top_left};
static uint64_t updates;

static void count(void) {
    char text[48];
    snprintf(text, sizeof text, "Updated every second: %llu", (unsigned long long)(updates / RATE));
    gfx_api->text_update(counter, text, &counter_style);
}

// The caret: a text entity of its own, a "|", moved along the line after each character's byte offset in turn, and
// the label beside it, its text updated as it moves.
static const char caret_line[] = "naïve café, déjà vu";   // é and ï are two bytes in UTF-8
static const cog_vec2 caret_line_at = {-600, -290};
static const cog_gfx_text_style caret_style = {.size = 32, .pivot = top_left};
static const cog_gfx_text_style caret_label_style = {.size = 16, .pivot = top_left};
static cog_entity caret;
static cog_gfx_text caret_label;
static uint32_t caret_step;   // which place along the line, from 0 before the first character to after the last

static float right_of(cog_gfx_text_glyph glyph) {
    return glyph.rect.x + glyph.rect.w;
}

// Places the caret at caret_step, between the glyph before its byte offset and the one after; false while the font
// is not ready to lay text out.
static bool place_caret(void) {
    cog_gfx_text_glyph glyphs[sizeof caret_line], bar;
    uint32_t n = gfx_api->font_layout_text(font, caret_line, &caret_style, glyphs, sizeof caret_line);
    if (!n || !gfx_api->font_layout_text(font, "|", &caret_style, &bar, 1)) return false;
    uint32_t at = caret_step % (n + 1);
    uint32_t byte = at < n ? glyphs[at].byte_offset : (uint32_t)strlen(caret_line);
    float x = at == 0   ? glyphs[0].rect.x
              : at == n ? right_of(glyphs[n - 1])
                        : (right_of(glyphs[at - 1]) + glyphs[at].rect.x) / 2;
    // Both blocks are one line of the same font, size and pivot, so they share a baseline; the bar's centre goes at x.
    float bar_centre = bar.rect.x + bar.rect.w / 2;
    cog_transform *placed = ecs_api->entity_write(world, caret, scene_api->transform_component());
    placed->position = (cog_vec3){caret_line_at.x + x - bar_centre, caret_line_at.y, 0};
    char label[48];
    snprintf(label, sizeof label, "caret after byte %u of %u", byte, (unsigned)strlen(caret_line));
    gfx_api->text_update(caret_label, label, &caret_label_style);
    return true;
}

static void update(void *) {
    if (updates % RATE == 0) count();
    if (updates % (RATE / 2) == 0 && place_caret()) caret_step++;
    updates++;
    scene_api->update(scene);
}

static void render(void *, cog_gfx_texture target) {
    scene_api->render_forward(scene, target);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    platform_api->set_window_title("cog: text");
    platform_api->set_window_size((cog_size){1280, 720});
    platform_api->set_update_rate(RATE, 0);

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    font = gfx_api->font_get("cog:fonts/default");
    buffer = ecs_api->world_get_command_buffer(world);

    // One unit is one pixel, the origin at the window's centre, +Y up.
    cog_camera view = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {24, 24, 40, 255}};
    ecs_api->command_buffer_create_entities(buffer, 1, (cog_component[]){scene_api->camera_component()}, (const void *[]){&view}, 1,
                                            nullptr);

    add_sizes_colours_and_outlines();
    add_paragraphs();
    add_bitmap_and_pixel_fonts();
    add_icons_and_run();
    add_wave();
    counter = text_of(font, "", counter_style);
    show(220, -290, (cog_text){.text = counter, .color = WHITE});
    cog_gfx_text line = text_of(font, caret_line, caret_style);
    show(caret_line_at.x, caret_line_at.y, (cog_text){.text = line, .color = WHITE});
    caret = show(caret_line_at.x, caret_line_at.y, (cog_text){.text = text_of(font, "|", caret_style),
                                                                .color = {255, 200, 0, 255}});
    caret_label = text_of(font, "", caret_label_style);
    show(-150, -298, (cog_text){.text = caret_label, .color = {170, 170, 190, 255}});

    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);

    platform_api->on_update(update, nullptr);
    platform_api->on_render(render, nullptr);
    cog_run();
    return 0;
}
