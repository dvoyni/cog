// Texts with icons among their letters (api.md, scene; architecture.md, Scene, Text, and Graphics, Fonts), each in a
// child stepping an offscreen cog_test_run under a pixel-perfect camera: an icon in its picture's colours in SDF,
// bitmap and pixel fonts, through its own atlas's filter, fading with its text and with no outline; one drawn small
// through its atlas's mips; a text with icons as one draw, one with a run in another font too, and draws broken where the icons' atlas changes; a text
// gaining and losing its icons with no change to its entity; a custom text material over one; and one cut by its
// entity's clip.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "scene/entities.h"
#include "offscreen.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

static const unsigned char jetbrains_mono[] = {
#embed "../../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf"
};

static const cog_color red = {255, 0, 0, 255}, magenta = {255, 0, 255, 255}, black = {0, 0, 0, 255};

// A new atlas of filter with mips, 0 for none.
static cog_gfx_atlas make_atlas(cog_gfx_filter filter, uint32_t mips) {
    return gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB,
                                                                                    .filter = filter,
                                                                                    .page_size = 64,
                                                                                    .mips = mips});
}

// The colours of the quadrants picture, from its top left, as the target reads them, in BGRA order.
static const uint8_t quadrants[4][4] = {GREEN, BLUE, YELLOW, WHITE};

// Registers as name a picture of 16 by 16 pixels, each quadrant of one colour, in atlas, pivoted off its centre, sliced
// and wrapping, none of which an icon reads.
static void register_quadrants(const char *name, cog_gfx_atlas atlas) {
    uint8_t pixels[16][16][4];
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            const uint8_t *bgra = quadrants[(y >= 8) * 2 + (x >= 8)];
            memcpy(pixels[y][x], (uint8_t[]){bgra[2], bgra[1], bgra[0], 255}, 4);
        }
    const cog_gfx_sprite_desc desc = {
        .flags = COG_GFX_SPRITE_WRAP, .pivot = {0.5f, 0.5f}, .nine_slice = {2, 2, 2, 2}};
    gfx_api->icon_register(name, gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels),
                                                       (cog_size){16, 16}, &desc));
}

static const cog_gfx_text_style size_32 = {.size = 32, .markup = true};

static cog_gfx_text make_text(cog_gfx_font font, const char *string) {
    return gfx_api->text_create(core_api->new_resource_id(), font, string, &size_32);
}

// The rect of the glyph-th glyph of string laid out by font in style, in its entity.
static cog_rect glyph_rect_get(cog_gfx_font font, const char *string, const cog_gfx_text_style *style, uint32_t glyph) {
    cog_gfx_text_glyph glyphs[16];
    uint32_t count = gfx_api->font_layout_text(font, string, style, glyphs, 16);
    return test_check(glyph < count, __FILE__, __LINE__, "the text is laid out") ? glyphs[glyph].rect : (cog_rect){};
}

// Steps until every entity of count is given a mesh and the next render draws it with shader.
static bool settle(cog_gfx_shader shader, const cog_entity *entities, uint32_t count) {
    if (!settle_shader(shader)) return false;
    for (uint32_t i = 0; i < count; i++)
        while (!mesh_of(scene_world, entities[i]).id)
            if (!platform_api->test_step()) return false;
    return platform_api->test_step();
}

static bool settle_text(const cog_entity *entities, uint32_t count) {
    return settle(gfx_api->shader_get("cog:shaders/text"), entities, count);
}

// The target as the next render draws it, and its pixel over world position x, y.
static uint8_t drawn[target_width * target_height * 4];

static const uint8_t *drawn_pixel_get(float x, float y) {
    return pixel_in(drawn, (int32_t)floorf((float)target_width / 2 + x), (int32_t)floorf((float)target_height / 2 - y));
}

// Whether the middle of each quadrant of the icon drawn in rect reads its colour, at alpha over black.
static bool shows_quadrants(cog_rect rect, float alpha) {
    for (int i = 0; i < 4; i++) {
        uint8_t expected[4] = {0, 0, 0, 255};
        for (int c = 0; c < 3; c++) expected[c] = srgb_byte(quadrants[i][c] ? alpha : 0);
        const uint8_t *read = drawn_pixel_get(rect.x + rect.w * (i % 2 ? 0.75f : 0.25f),
                                              rect.y + rect.h * (i < 2 ? 0.75f : 0.25f));
        if (!probe_near(read, expected, 2)) return false;
    }
    return true;
}

// Whether any pixel of drawn over rect is of color, whose channels are 0 or 255: over 128 in those it has, and under
// 64 in the others.
static bool has_color(cog_rect rect, cog_color color) {
    const uint8_t bgr[3] = {color.b, color.g, color.r};
    for (float y = rect.y + 0.5f; y < rect.y + rect.h; y++)
        for (float x = rect.x + 0.5f; x < rect.x + rect.w; x++) {
            const uint8_t *read = drawn_pixel_get(x, y);
            bool is = true;
            for (int c = 0; c < 3; c++) is &= bgr[c] ? read[c] > 128 : read[c] < 64;
            if (is) return true;
        }
    return false;
}

// ---- in each rendering: its own colours, filter and alpha, and no outline

static void drawing_in_each_rendering(void) {
    make_scene_clearing_to(black);
    register_quadrants("sharp", make_atlas(COG_GFX_FILTER_NEAREST, 0));
    register_quadrants("smooth", make_atlas(COG_GFX_FILTER_LINEAR, 0));
    // The fonts' atlases are sampled linearly but the pixel one's, so each icon's is of the other filter.
    static const struct {
        cog_gfx_font_rendering rendering;
        const char *string;
        float y;
        bool smooth;
    } cases[] = {
        {COG_GFX_FONT_SDF, "H\\i{sharp}", 60, false},
        {COG_GFX_FONT_BITMAP, "H\\i{sharp}", 0, false},
        {COG_GFX_FONT_PIXEL, "H\\i{smooth}", -60, true},
    };
    cog_entity entities[3];
    cog_rect letters[3], icons[3];
    for (int i = 0; i < 3; i++) {
        cog_gfx_font font = gfx_api->font_create(
            core_api->new_resource_id(), COG_BYTES(jetbrains_mono),
            &(cog_gfx_font_desc){.rendering = cases[i].rendering, .raster_size = i == 2 ? 16 : 32});
        entities[i] = text_entity(scene_world, make_text(font, cases[i].string), red, 0, cases[i].y);
        cog_text *text = ecs_api->entity_write(scene_world, entities[i], scene_api->text_component());
        text->outline_color = magenta;
        text->outline_width = 1.0f / 8;
        letters[i] = glyph_rect_get(font, cases[i].string, &size_32, 0);
        icons[i] = glyph_rect_get(font, cases[i].string, &size_32, 1);
        letters[i].y += cases[i].y;
        icons[i].y += cases[i].y;
    }
    CHECK(settle_text(entities, 3));
    CHECK(read_whole_target(drawn));
    for (int i = 0; i < 3; i++) {
        cog_rect icon = icons[i];
        CHECK(shows_quadrants(icon, 1));
        // The letter is in the text's colour, outlined in an SDF font alone, and around the icon nothing is drawn.
        CHECK(has_color(letters[i], red));
        CHECK_EQ_INT(cases[i].rendering == COG_GFX_FONT_SDF, has_color(letters[i], magenta));
        CHECK(probe_near(drawn_pixel_get(icon.x + icon.w + 2, icon.y + icon.h / 2), (uint8_t[])BLACK, 0));
        CHECK(probe_near(drawn_pixel_get(icon.x + icon.w * 3 / 4, icon.y + icon.h + 2), (uint8_t[])BLACK, 0));
        CHECK(probe_near(drawn_pixel_get(icon.x + icon.w * 3 / 4, icon.y - 2), (uint8_t[])BLACK, 0));
        // Beside the line between its left quadrants, green over yellow: whole colours, or some of each's red.
        const uint8_t *above = drawn_pixel_get(icon.x + icon.w / 4, icon.y + icon.h / 2 + 0.75f);
        CHECK_EQ_INT(cases[i].smooth, above[2] > 32);
    }
    // At half its alpha a text fades its icons too, whatever its colour.
    for (int i = 0; i < 3; i++)
        ((cog_text *)ecs_api->entity_write(scene_world, entities[i], scene_api->text_component()))->color.a = 128;
    CHECK(read_whole_target(drawn));
    for (int i = 0; i < 3; i++) CHECK(shows_quadrants(icons[i], 128 / 255.0f));
}

BODY(drawing_in_each_rendering)

TEST_CHILD(draws_in_each_rendering) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_in_each_rendering);
}

TEST(an_icon_shows_its_own_colours_through_its_own_filter_in_every_rendering_fading_with_its_text_and_never_outlined) {
    struct test_child child;
    SPAWN(draws_in_each_rendering, &child);
    check_child(&child);
}

// ---- drawn small, through its atlas's mips

static void drawing_small(void) {
    make_scene_clearing_to(black);
    // White in the middle 2 by 2 pixels of every 4 by 4, black around them: a quarter of the light, which its atlas's
    // full size, read a point each 4 pixels, gives nowhere evenly.
    uint8_t pixels[32][32][4];
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            uint8_t light = (x + 1) % 4 >= 2 && (y + 1) % 4 >= 2 ? 255 : 0;
            memcpy(pixels[y][x], (uint8_t[]){light, light, light, 255}, 4);
        }
    cog_gfx_atlas atlas = make_atlas(COG_GFX_FILTER_LINEAR, 4);
    gfx_api->icon_register("dots", gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(pixels),
                                                         (cog_size){32, 32}, nullptr));
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    // 8 pixels a side, a quarter of its picture's.
    const cog_gfx_text_style style = {.size = 8 / gfx_api->font_get_metrics(font).line_height, .markup = true};
    cog_entity entity = text_entity(
        scene_world, gfx_api->text_create(core_api->new_resource_id(), font, "\\i{dots}", &style), red, 0, 0);
    CHECK(settle_text(&entity, 1));
    CHECK(read_whole_target(drawn));
    cog_rect rect = glyph_rect_get(font, "\\i{dots}", &style, 0);
    CHECK_EQ_FLOAT(8, rect.h, 1e-3f);
    uint8_t quarter = srgb_byte(0.25);
    for (float y = -2; y < 3; y++)
        for (float x = -2; x < 3; x++)
            CHECK(probe_near(drawn_pixel_get(rect.x + rect.w / 2 + x, rect.y + rect.h / 2 + y),
                             (uint8_t[]){quarter, quarter, quarter, 255}, 6));
}

BODY(drawing_small)

TEST_CHILD(draws_small) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_small);
}

TEST(an_icon_drawn_at_a_quarter_of_its_pictures_size_reads_its_atlass_mips) {
    struct test_child child;
    SPAWN(draws_small, &child);
    check_child(&child);
}

// ---- draws

// The textures of the atlases scene binds in group 3 for entity's batch: its font's, and its icons'.
static scene_atlas bound_atlas_get(cog_entity entity) {
    const scene_atlas *atlas = ecs_api->entity_read(scene_world, entity, scene_components.atlas);
    return atlas ? *atlas : (scene_atlas){};
}

static uint64_t white_texture_get(void) {
    return gfx_api->atlas_get_texture(gfx_api->sprite_get_info(gfx_api->sprite_get("cog:sprites/white")).atlas).id;
}

static void drawing_in_one(void) {
    make_scene_clearing_to(black);
    cog_gfx_atlas one = make_atlas(COG_GFX_FILTER_NEAREST, 0), other = make_atlas(COG_GFX_FILTER_NEAREST, 0);
    register_quadrants("one/a", one);
    register_quadrants("one/b", one);
    register_quadrants("other", other);
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_text priced = make_text(font, "5\\i{one/a} 7\\i{one/b}");
    const cog_entity shared[] = {text_entity(scene_world, priced, red, -100, 0),
                                 text_entity(scene_world, priced, red, 100, 0)};
    CHECK(settle_text(shared, 2));
    // Its letters and both icons, for both entities, in one draw.
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(2, pass->draws[0].instance_count);
    CHECK_EQ_UINT(gfx_api->atlas_get_texture(one).id, bound_atlas_get(shared[0]).icon_texture.id);

    // Entities the game gives one mesh, each of its own text: a draw while both atlases stay, and one more where the
    // icons' changes, a text with none reading the white sprite's.
    const cog_entity texts[] = {text_entity(scene_world, make_text(font, "\\i{one/b}"), red, 0, 50),
                                text_entity(scene_world, make_text(font, "\\i{other}"), red, 0, 0),
                                text_entity(scene_world, make_text(font, "a"), red, 0, -50),
                                text_entity(scene_world, make_text(font, "b"), red, 0, -80)};
    CHECK(settle_text(texts, 4));
    CHECK_EQ_UINT(gfx_api->atlas_get_texture(other).id, bound_atlas_get(texts[1]).icon_texture.id);
    CHECK_EQ_UINT(white_texture_get(), bound_atlas_get(texts[2]).icon_texture.id);
    cog_mesh mesh = mesh_of(scene_world, shared[0]);
    for (int i = 0; i < 4; i++) put(scene_world, texts[i], scene_api->mesh_component(), &mesh);
    CHECK(platform_api->test_step());
    pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(3, pass->draw_count);
    CHECK_EQ_UINT(3, pass->draws[0].instance_count);
    CHECK_EQ_UINT(1, pass->draws[1].instance_count);
    CHECK_EQ_UINT(2, pass->draws[2].instance_count);
}

BODY(drawing_in_one)

// Letters of two fonts and an icon among them, in one draw, a run's from the text's font's atlas.
static void drawing_a_run(void) {
    make_scene_clearing_to(black);
    register_quadrants("quad", make_atlas(COG_GFX_FILTER_NEAREST, 0));
    // The same letter from the same file in both fonts, so drawn alike, each as its own font's glyph.
    cog_gfx_font fonts[2];
    for (int i = 0; i < 2; i++)
        fonts[i] = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(jetbrains_mono),
                                        &(cog_gfx_font_desc){.raster_size = i ? 20 : 32});
    gfx_api->font_register("run", fonts[1]);
    static const char string[] = "H\\l{run}H\\i{quad}";
    cog_gfx_text_glyph glyphs[3];
    CHECK_EQ_UINT(3, gfx_api->font_layout_text(fonts[0], string, &size_32, glyphs, 3));
    CHECK(glyphs[0].sprite.id != glyphs[1].sprite.id);
    cog_entity entity = text_entity(scene_world, make_text(fonts[0], string), red, 0, 0);
    CHECK(settle_text(&entity, 1));
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(gfx_api->atlas_get_texture(gfx_api->font_get_atlas(fonts[0])).id, bound_atlas_get(entity).texture.id);
    CHECK(read_whole_target(drawn));
    CHECK(has_color(glyphs[0].rect, red) && has_color(glyphs[1].rect, red));
    CHECK(shows_quadrants(glyphs[2].rect, 1));
}

BODY(drawing_a_run)

TEST_CHILD(draws_a_run) {
    cog_plugin_register_builtins();
    test_get_apis();
    scene_inspect(true);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_a_run);
}

TEST(a_text_with_a_run_in_another_font_and_an_icon_in_it_is_one_draw_from_its_fonts_atlas) {
    struct test_child child;
    SPAWN(draws_a_run, &child);
    check_child(&child);
}

TEST_CHILD(draws_in_one) {
    cog_plugin_register_builtins();
    test_get_apis();
    scene_inspect(true);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_in_one);
}

TEST(a_text_with_icons_is_one_draw_and_texts_of_one_mesh_batch_only_while_their_icons_atlas_is_the_same) {
    struct test_child child;
    SPAWN(draws_in_one, &child);
    check_child(&child);
}

// ---- a text gaining and losing its icons

static void gaining_icons(void) {
    make_scene_clearing_to(black);
    cog_gfx_atlas atlas = make_atlas(COG_GFX_FILTER_NEAREST, 0);
    register_quadrants("quad", atlas);
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_text text = make_text(font, "HH");
    const cog_entity entities[] = {text_entity(scene_world, text, red, -100, 0),
                                   text_entity(scene_world, text, red, 100, 0)};
    CHECK(settle_text(entities, 2));
    // Each new string is built once, and the entities follow its icons' atlas in the same update.
    static const char *const strings[] = {"H\\i{quad}", "HH"};
    for (int i = 0; i < 2; i++) {
        uint64_t built = scene_text_meshes_built();
        gfx_api->text_update(text, strings[i], nullptr);
        while (scene_text_meshes_built() == built) CHECK(platform_api->test_step());
        uint64_t texture = i ? white_texture_get() : gfx_api->atlas_get_texture(atlas).id;
        for (int e = 0; e < 2; e++) CHECK_EQ_UINT(texture, bound_atlas_get(entities[e]).icon_texture.id);
        CHECK(read_whole_target(drawn));
        cog_rect rect = glyph_rect_get(font, strings[i], &size_32, 1);
        for (int e = 0; e < 2; e++) {
            cog_rect at = {rect.x + (e ? 100 : -100), rect.y, rect.w, rect.h};
            CHECK_EQ_INT(!i, shows_quadrants(at, 1));
        }
        // Frames in which nothing changes build nothing.
        for (int f = 0; f < 4; f++) CHECK(platform_api->test_step());
        CHECK_EQ_UINT(built + 1, scene_text_meshes_built());
    }
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(gaining_icons)

TEST_CHILD(gains_icons) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_gaining_icons);
}

TEST(a_text_updated_to_hold_an_icon_and_back_draws_it_with_no_change_to_its_entities_building_each_once) {
    struct test_child child;
    SPAWN(gains_icons, &child);
    check_child(&child);
}

// ---- a custom text material, and a clip

// cog:shaders/text's glyphs, their text's colour changed to its instance component's before cog_text_sample.
static const char recolored_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/text\n"
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
    "struct Glyph {\n"
    "    @builtin(position) position: vec4f,\n"
    "    @location(0) uv: vec2f,\n"
    "    @location(1) @interpolate(flat) page: u32,\n"
    "    @location(2) @interpolate(flat) instance: u32,\n"
    "    @location(3) local: vec2f,\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f, @location(2) uv: vec2f,\n"
    "                    @location(7) page: u32) -> Glyph {\n"
    "    return Glyph(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), uv, page, i, p.xy);\n"
    "}\n"
    "@fragment fn fs_color(g: Glyph) -> @location(0) vec4f {\n"
    "    var text = cog_text(g.instance);\n"
    "    text.color = instances[cog_slot(g.instance)];\n"
    "    let color = cog_text_sample(text, g.uv, g.page);\n"
    "    cog_clip(g.instance, g.local);\n"
    "    return color;\n"
    "}\n";

static void drawing_custom_and_clipped(void) {
    make_scene_clearing_to(black);
    register_quadrants("quad", make_atlas(COG_GFX_FILTER_NEAREST, 0));
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    static const char string[] = "H\\i{quad}";
    cog_gfx_text text = make_text(font, string);
    const cog_entity entities[] = {text_entity(scene_world, text, red, -100, 0),
                                   text_entity(scene_world, text, red, 100, 0)};
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), recolored_wgsl, nullptr, 0);
    cog_component color = ecs_api->component_register("color", 16);
    cog_material material = scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = shader, .blend = COG_GFX_BLEND_ALPHA, .instance_component = color});
    put(scene_world, entities[0], scene_api->material_component(), &material);
    put(scene_world, entities[0], color, (const float[4]){1, 0, 1, 1});
    CHECK(settle(shader, entities, 2));
    CHECK(settle_text(entities, 2));
    CHECK(read_whole_target(drawn));
    cog_rect letter = glyph_rect_get(font, string, &size_32, 0), icon = glyph_rect_get(font, string, &size_32, 1);
    cog_rect letters[2] = {letter, letter}, icons[2] = {icon, icon};
    for (int i = 0; i < 2; i++) {
        letters[i].x += i ? 100 : -100;
        icons[i].x += i ? 100 : -100;
        CHECK(has_color(letters[i], i ? red : magenta));
        CHECK(!has_color(letters[i], i ? magenta : red));
        CHECK(shows_quadrants(icons[i], 1));
    }
    // Both cut through the icon's middle: its left half drawn, its right not.
    for (int i = 0; i < 2; i++)
        put(scene_world, entities[i], scene_api->clip_component(),
            &(cog_clip){{-1000, -1000, 1000 + icon.x + icon.w / 2, 2000}});
    CHECK(read_whole_target(drawn));
    for (int i = 0; i < 2; i++)
        for (int quadrant = 0; quadrant < 4; quadrant++) {
            const uint8_t *read = drawn_pixel_get(icons[i].x + icon.w * (quadrant % 2 ? 0.75f : 0.25f),
                                             icons[i].y + icon.h * (quadrant < 2 ? 0.75f : 0.25f));
            CHECK(probe_near(read, quadrant % 2 ? (const uint8_t[])BLACK : quadrants[quadrant], 2));
        }
}

BODY(drawing_custom_and_clipped)

TEST_CHILD(draws_custom_and_clipped) {
    cog_plugin_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_custom_and_clipped);
}

TEST(a_custom_text_material_recolours_letters_alone_through_cog_text_sample_and_a_clip_cuts_icons_as_glyphs) {
    struct test_child child;
    SPAWN(draws_custom_and_clipped, &child);
    check_child(&child);
}
