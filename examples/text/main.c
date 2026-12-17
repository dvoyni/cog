// The text example: text nodes in a 1280 by 720 window under a pixel-perfect camera, one world unit a pixel. It shows:
// - cog:fonts/default at 12 to 64 pixels per em, sharp at each size; in five colours; and with two outlines;
// - one paragraph three times, wrapped at 360 pixels and aligned left, centre and right, its lines 1.4 font line
//   heights apart and its characters 0.05 em further apart than the font sets them;
// - a counter rebuilt every second, which never shows half drawn;
// - the same line in a bitmap font and in a pixel font, both made with cog_gfx_font_create from the default font's
//   TTF, embedded in this file;
// - a custom text material, a wave, extending CogText;
// - a caret, itself a text node, stepping through a line twice a second, placed after the byte offset of each of its
//   characters in turn as cog_gfx_font_layout_text gives them, with that offset written beside it.
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <stdio.h>
#include <string.h>

// JetBrains Mono, subset to Latin-1: the TTF cog:fonts/default is made from.
static const unsigned char default_ttf[] = {
#embed "../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf"
};

enum { RATE = 60 };   // updates per second

static cog_scene scene;
static cog_gfx_font font;   // cog:fonts/default

// Text blocks are placed by their top-left corner.
static constexpr cog_vec2 top_left = {-0.5f, 0.5f};

// A text node of text in font, its block's top left at x, y.
static cog_legacy_node text_at(float x, float y, cog_gfx_font in, const char *text, cog_gfx_text_style style) {
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    style.pivot = top_left;
    cog_legacy_node_set_text(node, in, text, &style);
    cog_legacy_node_set_position(node, (cog_vec3){x, y, 0});
    return node;
}

// The default font at several sizes; in colours; and outlined.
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
        cog_legacy_node_set_text_color(text_at(-100 + 140 * (float)i, 330, font, colours[i].name, (cog_gfx_text_style){.size = 32}),
                                colours[i].color);

    cog_legacy_node thin = text_at(-100, 280, font, "Outlined", (cog_gfx_text_style){.size = 48});
    cog_legacy_node_set_text_outline(thin, (cog_color){220, 40, 60, 255}, 1.0f / 16);
    cog_legacy_node thick = text_at(160, 280, font, "and tinted", (cog_gfx_text_style){.size = 48});
    cog_legacy_node_set_text_color(thick, (cog_color){255, 220, 120, 255});
    cog_legacy_node_set_text_outline(thick, (cog_color){20, 60, 140, 255}, 1.0f / 8);   // the default font's widest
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
    cog_gfx_font bitmap = cog_gfx_font_create(cog_new_resource_id(), COG_BYTES(default_ttf),
                                              &(cog_gfx_font_desc){.rendering = COG_GFX_FONT_BITMAP, .raster_size = 24});
    cog_gfx_font pixel = cog_gfx_font_create(cog_new_resource_id(), COG_BYTES(default_ttf),
                                             &(cog_gfx_font_desc){.rendering = COG_GFX_FONT_PIXEL, .raster_size = 16});
    text_at(-100, 205, bitmap, "Bitmap font, raster 24, at 24", (cog_gfx_text_style){.size = 24});
    text_at(-100, 170, pixel, "Pixel font, raster 16, at 32", (cog_gfx_text_style){.size = 32});
}

// A custom text material: CogText followed by a wave, which moves each glyph corner up and down by its x.
static const char wave_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/text\n"
    "// amplitude and wavelength in world units, speed in waves per second\n"
    "struct Wave { text: CogText, amplitude: f32, wavelength: f32, speed: f32, unused: f32 }\n"
    "@group(0) @binding(2) var<storage> instances: array<Wave>;\n"
    "@group(1) @binding(0) var atlas_texture: texture_2d_array<f32>;\n"
    "@group(1) @binding(1) var atlas_sampler: sampler;\n"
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
    "    let sample = textureSample(atlas_texture, atlas_sampler, glyph.uv, glyph.page).r;\n"
    "    return cog_text_color(instances[cog_slot(glyph.instance)].text, sample);\n"
    "}\n";

static void add_wave(void) {
    static const float fields[4] = {6, 240, 0.5f, 0};   // amplitude, wavelength, speed
    cog_gfx_shader shader = cog_gfx_shader_create(cog_new_resource_id(), wave_wgsl, nullptr, 0);
    // The wave's instance data: CogText, then its own fields.
    cog_component waving = cog_component_register("wave", COG_TEXT_INSTANCE_SIZE + sizeof fields);
    cog_material wave = cog_material_create(cog_new_resource_id(),
                                            &(cog_material_desc){.shader = shader,
                                                                 .blend = COG_GFX_BLEND_ALPHA,
                                                                 .no_depth_write = true,
                                                                 .instance_component = waving});
    cog_material_set_binding(wave, "atlas_texture",
                             (cog_gfx_bind){.texture = cog_gfx_atlas_get_texture(cog_gfx_font_get_atlas(font))});
    cog_material_set_binding(wave, "atlas_sampler",
                             (cog_gfx_bind){.sampler = cog_gfx_sampler_get("cog:samplers/linear_clamp")});
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_material(node, wave);   // before the text, which then keeps it
    cog_legacy_node_set_text(node, font, "A custom wave material", &(cog_gfx_text_style){.size = 40, .pivot = top_left});
    cog_legacy_node_set_text_color(node, (cog_color){120, 220, 255, 255});
    cog_legacy_node_set_position(node, (cog_vec3){-100, 115, 0});
    cog_legacy_node_set_material_instance_data(node, COG_TEXT_INSTANCE_SIZE, COG_BYTES(fields));
}

// The counter, rebuilt each second by the update.
static cog_legacy_node counter;
static const cog_gfx_text_style counter_style = {.size = 24, .pivot = top_left};
static uint64_t updates;

static void count(void) {
    char text[48];
    snprintf(text, sizeof text, "Rebuilt every second: %llu", (unsigned long long)(updates / RATE));
    cog_legacy_node_set_text(counter, font, text, &counter_style);
}

// The caret: a text node of its own, a "|", moved along the line after each character's byte offset in turn.
static const char caret_line[] = "naïve café, déjà vu";   // é and ï are two bytes in UTF-8
static const cog_vec2 caret_line_at = {-600, -290};
static const cog_gfx_text_style caret_style = {.size = 32, .pivot = top_left};
static const cog_gfx_text_style caret_label_style = {.size = 16, .pivot = top_left};
static cog_legacy_node caret, caret_label;
static uint32_t caret_step;   // which place along the line, from 0 before the first character to after the last

static float right_of(cog_gfx_text_glyph glyph) {
    return glyph.rect.x + glyph.rect.w;
}

// Places the caret at caret_step, between the glyph before its byte offset and the one after; false while the font
// is not ready to lay text out.
static bool place_caret(void) {
    cog_gfx_text_glyph glyphs[sizeof caret_line], bar;
    uint32_t n = cog_gfx_font_layout_text(font, caret_line, &caret_style, glyphs, sizeof caret_line);
    if (!n || !cog_gfx_font_layout_text(font, "|", &caret_style, &bar, 1)) return false;
    uint32_t at = caret_step % (n + 1);
    uint32_t byte = at < n ? glyphs[at].byte_offset : (uint32_t)strlen(caret_line);
    float x = at == 0   ? glyphs[0].rect.x
              : at == n ? right_of(glyphs[n - 1])
                        : (right_of(glyphs[at - 1]) + glyphs[at].rect.x) / 2;
    // Both blocks are one line of the same font, size and pivot, so they share a baseline; the bar's centre goes at x.
    float bar_centre = bar.rect.x + bar.rect.w / 2;
    cog_legacy_node_set_position(caret, (cog_vec3){caret_line_at.x + x - bar_centre, caret_line_at.y, 0});
    char label[48];
    snprintf(label, sizeof label, "caret after byte %u of %u", byte, (unsigned)strlen(caret_line));
    cog_legacy_node_set_text(caret_label, font, label, &caret_label_style);
    return true;
}

static void update(void *) {
    if (updates % RATE == 0) count();
    if (updates % (RATE / 2) == 0 && place_caret()) caret_step++;
    updates++;
}

static void render(void *, cog_gfx_texture target) {
    cog_scene_render_forward(scene, target);
}

int main(void) {
    cog_set_window_title("cog: text");
    cog_set_window_size((cog_size){1280, 720});
    cog_set_update_rate(RATE, 0);

    // One unit is one pixel, the origin at the window's centre, +Y up.
    scene = cog_scene_create(cog_world_create());
    cog_legacy_node_set_camera(cog_legacy_node_create(scene, (cog_legacy_node){}),
                        &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = {24, 24, 40, 255}});
    font = cog_gfx_font_get("cog:fonts/default");

    add_sizes_colours_and_outlines();
    add_paragraphs();
    add_bitmap_and_pixel_fonts();
    add_wave();
    counter = text_at(220, -290, font, "", counter_style);
    text_at(caret_line_at.x, caret_line_at.y, font, caret_line, caret_style);
    caret = text_at(caret_line_at.x, caret_line_at.y, font, "|", caret_style);
    cog_legacy_node_set_text_color(caret, (cog_color){255, 200, 0, 255});
    caret_label = text_at(-150, -298, font, "", caret_label_style);
    cog_legacy_node_set_text_color(caret_label, (cog_color){170, 170, 190, 255});

    cog_on_update(update, nullptr);
    cog_on_render(render, nullptr);
    cog_run();
    return 0;
}
