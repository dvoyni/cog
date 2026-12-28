// Text entities (api.md, scene and Fonts; architecture.md, Scene, Text, and Graphics, Fonts): an entity showing text 0
// or a stale text left nothing, in this process; then, each in a child stepping an offscreen cog_test_run under a
// pixel-perfect camera, entities of cog_text: "Hello" drawn; a wrapped, aligned and pivoted text where layout places
// it; two entities sharing one glyph mesh in one batch; the glyph mesh built once per layout, in one handle, and what
// an update derives and takes away; texts laid out again in one frame going up in one write; an update keeping the
// glyphs drawn before until the new layout is whole; a fresh font with fallbacks appearing whole, and a font whose id
// still loads; the SDF, bitmap and pixel renderings; colour and outline; and a custom text material.

#include "gfx/builtin/gfx.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/resources.h"
#include "scene/entities.h"
#include "offscreen.h"
#include "gfx/builtin/probe.h"
#include "gfx_calls.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const unsigned char jetbrains_mono[] = {
#embed "../../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf"
};
static const unsigned char proggy_clean[] = {
#embed "../../../vendor/test_fonts/ProggyClean.ttf"
};
static const unsigned char noto_sans_sc[] = {
#embed "../../../vendor/test_fonts/NotoSansSC-Subset.otf"
};

static const cog_gfx_text_style size_32 = {.size = 32};

// A new font of file, in rendering at raster_size, 0 for its default.
static cog_gfx_font font_of(cog_bytes file, cog_gfx_font_rendering rendering, float raster_size) {
    return gfx_api->font_create(core_api->new_resource_id(), file,
                                &(cog_gfx_font_desc){.rendering = rendering, .raster_size = raster_size});
}

#define FONT(file, rendering, raster_size) font_of(COG_BYTES(file), rendering, raster_size)

// A new text of string laid out by font in style.
static cog_gfx_text text_in(cog_gfx_font font, const char *string, const cog_gfx_text_style *style) {
    return gfx_api->text_create(core_api->new_resource_id(), font, string, style);
}

static const cog_color white = {255, 255, 255, 255};

// entity's cog_text, which it carries, to write in place.
static cog_text *text_component(cog_world world, cog_entity entity) {
    return ecs_api->entity_write(world, entity, scene_api->text_component());
}

// entity's cog_text_data in world, NULL for none.
static const cog_text_data *data_of(cog_world world, cog_entity entity) {
    return ecs_api->entity_read(world, entity, scene_api->text_data_component());
}

// ---- with no device

TEST(an_update_leaves_an_entity_showing_text_0_nothing_and_one_showing_a_stale_text_nothing_logging_it) {
    EXPECT_ERROR("scene_api->update: ");
    cog_world world = ecs_api->world_create();
    cog_scene scene = scene_api->create(world);
    cog_entity none = text_entity(world, (cog_gfx_text){}, white, 0, 0);
    cog_gfx_text stale = text_in(gfx_api->font_get("cog:fonts/default"), "Hello", &size_32);
    gfx_api->text_destroy(stale);
    cog_entity gone = text_entity(world, stale, white, 0, 0);
    scene_api->update(scene);
    CHECK(strstr(core_api->get_last_error(), "scene_api->update: ") && strstr(core_api->get_last_error(), "is stale"));
    for (int i = 0; i < 2; i++) {
        cog_entity entity = i ? gone : none;
        CHECK_EQ_UINT(0, mesh_of(world, entity).id);
        CHECK_EQ_UINT(0, material_of(world, entity).id);
        CHECK(!data_of(world, entity));
    }
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
}

// ---- what the drawing children share

// The coverage of font's glyph for codepoint at its raster size, padded as its rendering pads it, so drawn at its raster
// size it lies pixel for pixel on its rect, its rows from its top. The default font's raster size is 32.
static cog_gfx_glyph_raster coverage_of(cog_gfx_font font, uint32_t codepoint) {
    cog_gfx_font_face how = cog_gfx_font_get_face(font);
    return cog_gfx_face_coverage(how.face, cog_gfx_face_glyph_index(how.face, codepoint), how.raster_size,
                                 how.rendering == COG_GFX_FONT_SDF ? cog_gfx_sdf_padding(how.spread) : 0);
}

// The first and last columns of the first run of pixels at least half covered on row of raster.
static void first_run(const cog_gfx_glyph_raster *raster, int32_t row, int32_t *first, int32_t *last) {
    const uint8_t *line = raster->pixels + (size_t)row * (size_t)raster->size.w;
    *first = 0;
    while (*first < raster->size.w && line[*first] < 128) ++*first;
    *last = *first;
    while (*last + 1 < raster->size.w && line[*last + 1] >= 128) ++*last;
}

// The position in the entity of the middle of the first run of pixels at least half covered on the row a quarter of
// the way down glyph's box, its rect in the entity at size: for an H, the middle of its left stem, above its crossbar.
static cog_vec2 first_stroke(cog_gfx_font font, uint32_t codepoint, cog_rect rect, float size) {
    cog_gfx_glyph_raster raster = coverage_of(font, codepoint);
    int32_t row = raster.size.h / 4, first, last;
    first_run(&raster, row, &first, &last);
    core_api->free(raster.pixels);
    float scale = size / cog_gfx_font_get_face(font).raster_size;
    return (cog_vec2){rect.x + scale * (float)(first + last + 1) / 2, rect.y + rect.h - scale * ((float)row + 0.5f)};
}

// The target as the next render draws it, its B, G, R and A bytes row by row from its top left.
static uint8_t drawn[target_width * target_height * 4];

static bool read_target(void) {
    return read_whole_target(drawn);
}

static const uint8_t *pixel_at(int32_t x, int32_t y) {
    return pixel_in(drawn, x, y);
}

// Steps until the text shader is ready, and the scenes have built count glyph meshes, then once more, so the next
// render draws the last.
static bool settle_text(uint64_t count) {
    if (!settle_shader(gfx_api->shader_get("cog:shaders/text"))) return false;
    while (scene_text_meshes_built() < count)
        if (!platform_api->test_step()) return false;
    return platform_api->test_step();
}

// Whether mesh is gone: its handle stale, which a use of it logs.
static bool gone(cog_mesh mesh) {
    scene_api->mesh_get_bounds(mesh);
    return strstr(core_api->get_last_error(), "scene_api->mesh_get_bounds: ") && strstr(core_api->get_last_error(), " is stale");
}

// ---- "Hello" drawn

static void drawing_hello(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_text hello = text_in(font, "Hello", &size_32);
    text_entity(scene_world, hello, white, 0, 0);
    CHECK(settle_text(1));
    CHECK_EQ_FLOAT(32, cog_gfx_font_get_face(font).raster_size, 0);
    cog_gfx_text_glyph glyphs[5];
    CHECK_EQ_UINT(5, gfx_api->font_layout_text(font, "Hello", &size_32, glyphs, 5));
    cog_vec2 stem = first_stroke(font, 'H', glyphs[0].rect, 32), measured = gfx_api->text_get_info(hello).size;
    PROBE({AT(stem.x, stem.y), WHITE, 8}, {AT(0, measured.y / 2 + 4), BLUE}, {AT(0, -measured.y / 2 - 4), BLUE});

    // The ink's columns, over the whole target.
    CHECK(read_target());
    static const uint8_t blue[4] = BLUE;
    int32_t left = target_width, right = -1;
    for (int32_t y = 0; y < target_height; y++)
        for (int32_t x = 0; x < target_width; x++)
            if (memcmp(pixel_at(x, y), blue, 4) != 0) {
                if (x < left) left = x;
                if (x > right) right = x;
            }
    CHECK_EQ_FLOAT((float)target_width / 2 - measured.x / 2, (float)left, 2);
    CHECK_EQ_FLOAT((float)target_width / 2 + measured.x / 2, (float)(right + 1), 2);
}

BODY(drawing_hello)

TEST_CHILD(draws_hello) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_hello);
}

TEST(hello_at_size_32_draws_white_inside_its_hs_stem_the_clear_colour_outside_and_spans_its_measured_width_centred) {
    struct test_child child;
    SPAWN(draws_hello, &child);
    check_child(&child);
}

// ---- a text wrapped, aligned right and pivoted at its top right corner, drawn where layout places it

static void drawing_laid_out(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    static const char text[] = "HH HH HHH";
    // Pivoted so the block lies left of the entity and below it: from -max_width to 0, and from 0 down.
    const cog_gfx_text_style style = {
        .size = 32, .max_width = 130, .align = COG_GFX_TEXT_ALIGN_RIGHT, .pivot = {0.5f, 0.5f}};
    cog_gfx_text laid_out = text_in(font, text, &style);
    text_entity(scene_world, laid_out, white, 0, 0);
    CHECK(settle_text(1));
    cog_gfx_text_glyph glyphs[sizeof text];
    uint32_t count = gfx_api->font_layout_text(font, text, &style, glyphs, sizeof text);
    CHECK_EQ_UINT(9, count);
    // "HH HH" on the first line, "HHH" on the second, its right edge where the first's is.
    float second_line = glyphs[6].rect.y, first_line = glyphs[0].rect.y;
    CHECK(second_line < first_line - 30);
    CHECK_EQ_FLOAT(glyphs[4].rect.x + glyphs[4].rect.w, glyphs[8].rect.x + glyphs[8].rect.w, 0.5f);
    probe_point points[16];
    size_t n = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (!glyphs[i].sprite.id) continue;
        cog_vec2 stem = first_stroke(font, 'H', glyphs[i].rect, 32);
        points[n++] = (probe_point){AT((int32_t)floorf(stem.x), (int32_t)floorf(stem.y)), WHITE, 8};
    }
    CHECK_EQ_UINT(7, n);
    // Left of the shorter second line, right of the block and above it: the clear colour.
    cog_vec2 measured = gfx_api->text_get_info(laid_out).size;
    points[n++] = (probe_point){AT((int32_t)glyphs[6].rect.x - 8, (int32_t)(second_line + glyphs[6].rect.h / 2)), BLUE};
    points[n++] = (probe_point){AT(4, -(int32_t)measured.y / 2), BLUE};
    points[n++] = (probe_point){AT(-(int32_t)measured.x / 2, 4), BLUE};
    probe_check(points, n, __FILE__, __LINE__);
}

BODY(drawing_laid_out)

TEST_CHILD(draws_laid_out) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_laid_out);
}

TEST(a_wrapped_right_aligned_text_pivoted_at_its_top_right_draws_its_glyphs_where_layout_places_them) {
    struct test_child child;
    SPAWN(draws_laid_out, &child);
    check_child(&child);
}

// ---- two entities showing one text: one glyph mesh, one batch, each in its own colour

static void sharing(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_text text = text_in(font, "H", &size_32);
    uint64_t built = scene_text_meshes_built();
    cog_entity red = text_entity(scene_world, text, (cog_color){255, 0, 0, 255}, -100, 0);
    cog_entity green = text_entity(scene_world, text, (cog_color){0, 255, 0, 255}, 100, 0);
    CHECK(settle_text(built + 1));
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    // Built once, and held by both.
    CHECK_EQ_UINT(built + 1, scene_text_meshes_built());
    cog_mesh mesh = mesh_of(scene_world, red);
    CHECK(mesh.id);
    CHECK_EQ_UINT(mesh.id, mesh_of(scene_world, green).id);
    CHECK_EQ_UINT(material_of(scene_world, red).id, material_of(scene_world, green).id);
    // One draw of both, in the camera's one pass.
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(1, pass->draw_count);
    CHECK_EQ_UINT(mesh.id, pass->draws[0].mesh.id);
    CHECK_EQ_UINT(2, pass->draws[0].instance_count);
    cog_gfx_text_glyph glyph;
    CHECK_EQ_UINT(1, gfx_api->font_layout_text(font, "H", &size_32, &glyph, 1));
    cog_vec2 stem = first_stroke(font, 'H', glyph.rect, 32);
    PROBE({AT((int32_t)floorf(stem.x) - 100, (int32_t)floorf(stem.y)), RED, 8},
          {AT((int32_t)floorf(stem.x) + 100, (int32_t)floorf(stem.y)), GREEN, 8});
}

BODY(sharing)

TEST_CHILD(shares) {
    test_register_builtins();
    test_get_apis();
    scene_inspect(true);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_sharing);
}

TEST(two_entities_showing_one_text_share_one_glyph_mesh_and_draw_in_one_batch_each_in_its_own_colour) {
    struct test_child child;
    SPAWN(shares, &child);
    check_child(&child);
}

// ---- the glyph mesh: built once per layout, in one handle; what an update derives, and takes away

// The errors a child logs, counted instead of written, so it checks them itself.
static uint32_t errors_logged;

static void count_errors(void *, cog_log_level level, const char *) {
    if (level >= COG_LOG_ERROR) __atomic_add_fetch(&errors_logged, 1, __ATOMIC_RELAXED);
}

// The texture of the atlas scene binds in group 3 for entity's batch, in the scene's world; 0 for none.
static uint64_t bound_texture(cog_entity entity) {
    const scene_atlas *atlas = ecs_api->entity_read(scene_world, entity, scene_components.atlas);
    return atlas ? atlas->texture.id : 0;
}

static void rebuilding(void) {
    core_api->on_log(count_errors, nullptr);
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_font other = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 0);
    cog_gfx_text hello = text_in(font, "Hello", &size_32), world = text_in(font, "world", &size_32),
                 elsewhere = text_in(other, "Hello", &size_32);
    uint64_t built = scene_text_meshes_built();
    cog_entity first = text_entity(scene_world, hello, white, 0, 50);
    cog_entity second = text_entity(scene_world, world, white, 0, 0);
    cog_entity third = text_entity(scene_world, elsewhere, white, 0, -50);
    CHECK(settle_text(built += 3));
    cog_mesh mesh = mesh_of(scene_world, first);
    cog_material material = material_of(scene_world, first);
    CHECK(mesh.id && material.id);
    // One text material for every font, each entity given its font's atlas, and a glyph mesh per text.
    CHECK_EQ_UINT(material.id, material_of(scene_world, second).id);
    CHECK_EQ_UINT(material.id, material_of(scene_world, third).id);
    uint64_t atlas = gfx_api->atlas_get_texture(gfx_api->font_get_atlas(font)).id,
             other_atlas = gfx_api->atlas_get_texture(gfx_api->font_get_atlas(other)).id;
    CHECK_EQ_UINT(atlas, bound_texture(first));
    CHECK_EQ_UINT(atlas, bound_texture(second));
    CHECK_EQ_UINT(other_atlas, bound_texture(third));
    CHECK(mesh_of(scene_world, second).id && mesh_of(scene_world, second).id != mesh.id);
    // cog_text_data: white, and the default font's SDF outline reach.
    const cog_text_data *data = data_of(scene_world, first);
    CHECK(data);
    for (int i = 0; i < 4; i++) CHECK_EQ_FLOAT(1, data->color[i], 0);
    CHECK_EQ_FLOAT(0, data->outline_width, 0);
    CHECK(data->max_outline > 0);
    CHECK_EQ_UINT(COG_GFX_FONT_SDF, data->rendering);

    // Frames, and the same string and style again, build nothing.
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    gfx_api->text_update(hello, "Hello", &size_32);
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(built, scene_text_meshes_built());

    // Each update of string or style builds it once, into the same mesh, with no change to the entity.
    gfx_api->text_update(hello, "Hello!", &size_32);
    CHECK(settle_text(++built));
    gfx_api->text_update(hello, "Hello!", &(cog_gfx_text_style){.size = 16});
    CHECK(settle_text(++built));
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(built, scene_text_meshes_built());
    CHECK_EQ_UINT(mesh.id, mesh_of(scene_world, first).id);
    CHECK(was_drawn(first));

    // Another text, of the other font, takes its glyph mesh and its font's atlas.
    text_component(scene_world, first)->text = elsewhere;
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(mesh_of(scene_world, third).id, mesh_of(scene_world, first).id);
    CHECK_EQ_UINT(material_of(scene_world, third).id, material_of(scene_world, first).id);
    CHECK_EQ_UINT(other_atlas, bound_texture(first));
    CHECK_EQ_UINT(built, scene_text_meshes_built());
    // hello's mesh, held by no entity, went with the update.
    CHECK(gone(mesh));
    CHECK_EQ_UINT(1, errors_logged);

    // Removing cog_text takes its glyph mesh, its material, its atlas and its cog_text_data away; a material of its own
    // stays.
    cog_material custom = scene_api->material_create(core_api->new_resource_id(),
                                              &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/text"),
                                                                   .blend = COG_GFX_BLEND_ALPHA});
    put(scene_world, second, scene_api->material_component(), &custom);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(custom.id, material_of(scene_world, second).id);
    cog_mesh of_second = mesh_of(scene_world, second);
    // Told as scene's, but for that material and, on an entity showing a text, a mesh of the game's.
    CHECK(is_mesh_derived(scene_world, first) && is_material_derived(scene_world, first));
    CHECK(is_mesh_derived(scene_world, second) && !is_material_derived(scene_world, second));
    cog_mesh cube = scene_api->mesh_get("cog:meshes/cube"), of_first = mesh_of(scene_world, first);
    put(scene_world, first, scene_api->mesh_component(), &cube); // not drawn: it has no pages for the text material
    CHECK(!is_mesh_derived(scene_world, first));
    put(scene_world, first, scene_api->mesh_component(), &of_first);
    put(scene_world, second, scene_api->text_component(), nullptr);
    put(scene_world, first, scene_api->text_component(), nullptr);
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(0, mesh_of(scene_world, second).id);
    CHECK_EQ_UINT(custom.id, material_of(scene_world, second).id);
    CHECK(!data_of(scene_world, second));
    CHECK_EQ_UINT(0, mesh_of(scene_world, first).id);
    CHECK_EQ_UINT(0, material_of(scene_world, first).id);
    CHECK(!data_of(scene_world, first));
    CHECK_EQ_UINT(0, bound_texture(first));
    CHECK_EQ_UINT(0, bound_texture(second));
    CHECK(gone(of_second));
    CHECK_EQ_UINT(2, errors_logged);

    // A stale text leaves the entity nothing, logged.
    cog_gfx_text stale = text_in(font, "stale", &size_32);
    gfx_api->text_destroy(stale);
    put(scene_world, second, scene_api->text_component(), &(cog_text){.text = stale, .color = white});
    CHECK(platform_api->test_step());
    CHECK(strstr(core_api->get_last_error(), "scene_api->update: ") && strstr(core_api->get_last_error(), "is stale"));
    CHECK_EQ_UINT(3, errors_logged);
    CHECK(!data_of(scene_world, second));

    // A destroyed entity lets go of its glyph mesh, and the scene destroys those it keeps.
    cog_mesh of_third = mesh_of(scene_world, third);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(scene_world);
    ecs_api->command_buffer_destroy_entities(buffer, &third, 1);
    drain(scene_world, buffer);
    CHECK(platform_api->test_step());
    CHECK(gone(of_third));
    CHECK_EQ_UINT(4, errors_logged);
    cog_entity last = text_entity(scene_world, world, white, 0, 0);
    CHECK(settle_text(++built));
    cog_mesh of_last = mesh_of(scene_world, last);
    CHECK(of_last.id);
    scene_api->destroy(scene);
    CHECK(gone(of_last));
    CHECK_EQ_UINT(5, errors_logged);
    gfx_api->font_destroy(other);
}

BODY(rebuilding)

TEST_CHILD(rebuilds) {
    test_register_builtins();
    test_get_apis();
    scene_inspect(true);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_rebuilding);
}

TEST(the_glyph_mesh_is_built_once_per_layout_in_one_handle_and_goes_with_the_last_entity_holding_it_or_the_scene) {
    struct test_child child;
    SPAWN(rebuilds, &child);
    check_child(&child);
}

// ---- the glyphs of a scene's texts, in one buffer

// Four texts of a font, each in a quarter of the target.
static struct {
    cog_gfx_font font;
    cog_gfx_text texts[4];
} quarters;

static cog_vec2 quarter(int i) {
    return (cog_vec2){i % 2 ? 60 : -60, i / 2 ? 50 : -50};
}

// Whether each text, of strings[i] at size 32, draws its first H's stem white, and nothing above its line.
static bool quarters_drawn(const char *const strings[4]) {
    if (!read_target()) return false;
    for (int i = 0; i < 4; i++) {
        cog_gfx_text_glyph glyphs[4];
        gfx_api->font_layout_text(quarters.font, strings[i], &size_32, glyphs, 4);
        cog_vec2 stem = first_stroke(quarters.font, 'H', glyphs[0].rect, 32), at = quarter(i);
        static const uint8_t blue[4] = BLUE, full[4] = WHITE;
        int32_t x = (int32_t)floorf(stem.x + at.x), y = (int32_t)floorf(stem.y + at.y);
        if (memcmp(pixel_at(AT(x, y)), full, 4) || memcmp(pixel_at(AT((int32_t)at.x, (int32_t)at.y + 26)), blue, 4))
            return false;
    }
    return true;
}

// What scene writes into glyph buffers, and the buffers made, over 4 frames.
typedef struct frames_cost {
    uint64_t uploads;
    int64_t buffers, parts;
} frames_cost;

static frames_cost four_frames(void) {
    frames_cost before = {scene_glyph_uploads(), TEST_GFX_CALLS(buffer_create), TEST_GFX_CALLS(buffer_create_part)};
    for (int i = 0; i < 4 && platform_api->test_step(); i++) {}
    return (frames_cost){scene_glyph_uploads() - before.uploads, TEST_GFX_CALLS(buffer_create) - before.buffers,
                         TEST_GFX_CALLS(buffer_create_part) - before.parts};
}

static void sharing_a_buffer(void) {
    core_api->on_log(count_errors, nullptr);
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    quarters.font = gfx_api->font_get("cog:fonts/default");
    uint64_t built = scene_text_meshes_built();
    cog_entity entities[4];
    for (int i = 0; i < 4; i++) {
        quarters.texts[i] = text_in(quarters.font, "H", &size_32);
        entities[i] = text_entity(scene_world, quarters.texts[i], white, quarter(i).x, quarter(i).y);
    }
    CHECK(settle_text(built += 4));
    CHECK(quarters_drawn((const char *const[]){"H", "H", "H", "H"}));

    // Still, they cost nothing; laid out again in one frame, one write for the four and no buffer.
    frames_cost still = four_frames();
    CHECK_EQ_UINT(0, still.uploads);
    CHECK_EQ_INT(0, still.parts);
    for (int i = 0; i < 4; i++) gfx_api->text_update(quarters.texts[i], "HH", &size_32);
    frames_cost changed = four_frames();
    CHECK_EQ_UINT(built += 4, scene_text_meshes_built());
    CHECK_EQ_UINT(1, changed.uploads);
    CHECK_EQ_INT(still.buffers, changed.buffers);
    CHECK_EQ_INT(0, changed.parts);
    CHECK(quarters_drawn((const char *const[]){"HH", "HH", "HH", "HH"}));

    // One outgrowing its place, and the buffer with it, too small to see in the middle, leaves the others as they were.
    char many[601] = "";
    memset(many, 'H', sizeof many - 1);
    cog_gfx_text long_one = text_in(quarters.font, "H", &(cog_gfx_text_style){.size = 0.01f});
    text_entity(scene_world, long_one, white, 0, 0);
    CHECK(settle_text(++built));
    gfx_api->text_update(long_one, many, &(cog_gfx_text_style){.size = 0.01f});
    CHECK(settle_text(++built));
    CHECK(quarters_drawn((const char *const[]){"HH", "HH", "HH", "HH"}));

    // The places of those gone are taken by those come after.
    put(scene_world, entities[0], scene_api->text_component(), nullptr);
    put(scene_world, entities[2], scene_api->text_component(), nullptr);
    CHECK(platform_api->test_step());
    for (int i = 0; i < 4; i += 2) {
        cog_text text = {.text = quarters.texts[i], .color = white};
        put(scene_world, entities[i], scene_api->text_component(), &text);
    }
    CHECK(settle_text(built += 2));
    CHECK(quarters_drawn((const char *const[]){"HH", "HH", "HH", "HH"}));

    // The mesh is scene's to lay out, not the game's.
    const float triangle[9] = {};
    scene_api->mesh_update(mesh_of(scene_world, entities[0]), COG_BYTES(triangle), (cog_bytes){});
    CHECK(strstr(core_api->get_last_error(), "scene_api->mesh_update: a text's mesh is scene's to lay out"));
    CHECK_EQ_UINT(1, errors_logged);
    CHECK(quarters_drawn((const char *const[]){"HH", "HH", "HH", "HH"}));
}

BODY(sharing_a_buffer)

TEST_CHILD(shares_a_buffer) {
    test_compose_counting_gfx();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_sharing_a_buffer);
}

TEST(texts_laid_out_again_in_a_frame_go_up_in_one_write_making_no_buffer_and_stay_right_as_it_grows) {
    struct test_child child;
    SPAWN(shares_a_buffer, &child);
    check_child(&child);
}

// ---- texts appearing whole: a fresh font with fallbacks, an update, and a font whose id still loads

// The characters only the CJK font holds.
static const char mixed[] = "K日本g";

// Whether each of count glyphs is ready.
static bool all_ready(const cog_gfx_text_glyph *glyphs, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (state_of(glyphs[i].sprite.id, &cog_gfx_sprite_resource) != COG_RESOURCE_READY) return false;
    return true;
}

static void appearing_whole(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font latin = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 32), cjk = FONT(noto_sans_sc, COG_GFX_FONT_SDF, 0);
    gfx_api->font_set_fallback(latin, cjk);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/text")));
    cog_entity entity = text_entity(scene_world, text_in(latin, mixed, &size_32), white, 0, 0);
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(4, gfx_api->font_layout_text(latin, mixed, &size_32, glyphs, 4));
    CHECK_EQ_UINT(0, mesh_of(scene_world, entity).id);
    // Until its last glyph is rasterized it draws nothing, and then all of it, from the frame it is whole.
    for (bool whole = false; !whole;) {
        CHECK(platform_api->test_step());
        whole = all_ready(glyphs, 4);
        if (was_drawn(entity)) CHECK(whole);
    }
    CHECK(platform_api->test_step());
    CHECK(was_drawn(entity));
    cog_vec2 stem = first_stroke(latin, 'K', glyphs[0].rect, 32);
    PROBE({AT((int32_t)floorf(stem.x), (int32_t)floorf(stem.y)), WHITE, 8});
}

BODY(appearing_whole)

TEST_CHILD(appears_whole) {
    test_register_builtins();
    test_get_apis();
    scene_inspect(true);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_appearing_whole);
}

TEST(a_text_of_a_fresh_font_draws_nothing_until_every_glyph_fallbacks_included_is_rasterized_then_all_of_it) {
    struct test_child child;
    SPAWN(appears_whole, &child);
    check_child(&child);
}

static void updating_whole(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font latin = FONT(jetbrains_mono, COG_GFX_FONT_SDF, 32), cjk = FONT(noto_sans_sc, COG_GFX_FONT_SDF, 0);
    gfx_api->font_set_fallback(latin, cjk);
    cog_gfx_text text = text_in(latin, "K", &size_32);
    uint64_t built = scene_text_meshes_built();
    cog_entity entity = text_entity(scene_world, text, white, 0, 0);
    CHECK(settle_text(++built));
    CHECK(was_drawn(entity));
    cog_mesh mesh = mesh_of(scene_world, entity);
    // "K" laid out alone and as the first of mixed lies in the same place.
    cog_gfx_text_glyph glyphs[4];
    CHECK_EQ_UINT(4, gfx_api->font_layout_text(latin, mixed, &size_32, glyphs, 4));
    cog_gfx_text_glyph alone;
    CHECK_EQ_UINT(1, gfx_api->font_layout_text(latin, "K", &size_32, &alone, 1));
    cog_vec2 stem = first_stroke(latin, 'K', alone.rect, 32);
    PROBE({AT((int32_t)floorf(stem.x), (int32_t)floorf(stem.y)), WHITE, 8});
    gfx_api->text_update(text, mixed, &size_32);
    // Each frame until the new layout is whole draws the entity, its mesh still the old glyphs', which are rebuilt
    // once, only when every new glyph is ready.
    for (bool whole = false; !whole;) {
        CHECK(platform_api->test_step());
        CHECK(was_drawn(entity));
        whole = scene_text_meshes_built() > built;
        if (whole) CHECK(all_ready(glyphs, 4));
    }
    CHECK_EQ_UINT(built + 1, scene_text_meshes_built());
    CHECK_EQ_UINT(mesh.id, mesh_of(scene_world, entity).id);
    CHECK(platform_api->test_step());
    cog_vec2 new_stem = first_stroke(latin, 'K', glyphs[0].rect, 32);
    PROBE({AT((int32_t)floorf(new_stem.x), (int32_t)floorf(new_stem.y)), WHITE, 8});
}

BODY(updating_whole)

TEST_CHILD(updates_whole) {
    test_register_builtins();
    test_get_apis();
    scene_inspect(true);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_updating_whole);
}

TEST(updating_a_text_keeps_the_glyphs_drawn_before_until_the_new_layout_is_whole_then_builds_it_once) {
    struct test_child child;
    SPAWN(updates_whole, &child);
    check_child(&child);
}

// Fonts from their files, as a game's loader makes them.
static void load_font(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    gfx_api->font_create(res, file, nullptr);
}

static void loading_the_font(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    mount_held();
    core_api->loader_register("held/*.ttf", COG_LOADER_READ_FILE, load_font, nullptr);
    cog_gfx_font font = gfx_api->font_get("held/text.ttf");
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->font_get_state(font));
    cog_entity entity = text_entity(scene_world, text_in(font, "H", &size_32), white, 0, 0);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/text")));
    for (bool asked = false; !asked;) {
        CHECK(platform_api->test_step());
        CHECK(!was_drawn(entity));
        core_api->mutex_lock(&held.lock);
        asked = held.asked;
        core_api->mutex_unlock(&held.lock);
    }
    for (int i = 0; i < 4; i++) {
        CHECK(platform_api->test_step());
        CHECK(!was_drawn(entity));
    }
    CHECK_EQ_UINT(0, mesh_of(scene_world, entity).id);
    fs_api->complete_read(held.request, COG_FS_OK, COG_BYTES(jetbrains_mono));
    CHECK(settle_id("held/text.ttf"));
    while (!was_drawn(entity)) CHECK(platform_api->test_step());
    cog_gfx_text_glyph glyph;
    CHECK_EQ_UINT(1, gfx_api->font_layout_text(font, "H", &size_32, &glyph, 1));
    // An SDF font at its default 48 pixels to the em, drawn at 32.
    cog_vec2 stem = first_stroke(font, 'H', glyph.rect, 32);
    PROBE({AT((int32_t)floorf(stem.x), (int32_t)floorf(stem.y)), WHITE, 8});
}

BODY(loading_the_font)

TEST_CHILD(loads_the_font) {
    test_register_builtins();
    test_get_apis();
    scene_inspect(true);
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_loading_the_font);
}

TEST(a_text_of_a_font_whose_id_still_loads_draws_nothing_and_logs_nothing_until_it_loads_then_draws_with_no_call) {
    struct test_child child;
    SPAWN(loads_the_font, &child);
    check_child(&child);
}

// ---- the renderings

// Whether bytes are within tolerance of expected's B, G and R.
static bool near(const uint8_t *bytes, const uint8_t *expected, int tolerance) {
    for (int i = 0; i < 3; i++)
        if (abs(bytes[i] - expected[i]) > tolerance) return false;
    return true;
}

static void drawing_large_sdf(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    // Four times its raster size.
    const cog_gfx_text_style style = {.size = 128};
    text_entity(scene_world, text_in(font, "H", &style), white, 0, 0);
    CHECK(settle_text(1));
    cog_gfx_text_glyph glyph;
    CHECK_EQ_UINT(1, gfx_api->font_layout_text(font, "H", &style, &glyph, 1));
    CHECK(read_target());
    // Across the row a quarter of the way down: two stems of white, the clear colour around them, and at most two
    // pixels between at each of their four edges.
    static const uint8_t white_bgra[4] = WHITE, blue[4] = BLUE;
    int32_t y = target_height / 2 - (int32_t)(glyph.rect.y + glyph.rect.h * 3 / 4);
    int32_t stems = 0, between = 0;
    bool in_stem = false;
    for (int32_t x = target_width / 2 + (int32_t)glyph.rect.x; x < target_width / 2 + glyph.rect.x + glyph.rect.w; x++) {
        const uint8_t *p = pixel_at(x, y);
        if (near(p, white_bgra, 16)) {
            if (!in_stem) stems++;
            in_stem = true;
        } else {
            if (!near(p, blue, 16)) between++;
            in_stem = false;
        }
    }
    CHECK_EQ_INT(2, stems);
    CHECK(between <= 2 * 4);
}

BODY(drawing_large_sdf)

TEST_CHILD(draws_large_sdf) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_large_sdf);
}

TEST(sdf_text_at_four_times_its_raster_size_keeps_sharp_edges) {
    struct test_child child;
    SPAWN(draws_large_sdf, &child);
    check_child(&child);
}

static void drawing_bitmap(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_gfx_font font = FONT(jetbrains_mono, COG_GFX_FONT_BITMAP, 16);
    const cog_gfx_text_style style = {.size = 16};
    cog_gfx_text_glyph glyph;
    CHECK_EQ_UINT(1, gfx_api->font_layout_text(font, "a", &style, &glyph, 1));
    // Moved so the glyph's quad lies on whole pixels, each texel on a pixel.
    float x = roundf(glyph.rect.x), top = roundf(glyph.rect.y + glyph.rect.h);
    text_entity(scene_world, text_in(font, "a", &style), white, x - glyph.rect.x, top - (glyph.rect.y + glyph.rect.h));
    CHECK(settle_text(1));
    CHECK(read_target());
    cog_gfx_glyph_raster raster = coverage_of(font, 'a');
    CHECK_EQ_FLOAT((float)raster.size.w, glyph.rect.w, 1e-3f);
    CHECK_EQ_FLOAT((float)raster.size.h, glyph.rect.h, 1e-3f);
    // White over black: each pixel's linear value is its texel's coverage.
    int32_t partial = 0, wrong = 0;
    for (int32_t j = 0; j < raster.size.h; j++)
        for (int32_t i = 0; i < raster.size.w; i++) {
            uint8_t coverage = raster.pixels[j * raster.size.w + i];
            if (coverage > 16 && coverage < 239) partial++;
            const uint8_t *p = pixel_at(target_width / 2 + (int32_t)x + i, target_height / 2 - (int32_t)top + j);
            if (fabsf(scene_linear(p[2]) - coverage / 255.0f) > 0.02f) wrong++;
        }
    core_api->free(raster.pixels);
    CHECK(partial >= 8);
    CHECK_EQ_INT(0, wrong);
}

BODY(drawing_bitmap)

TEST_CHILD(draws_bitmap) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_bitmap);
}

TEST(bitmap_text_at_its_raster_size_shows_each_glyphs_coverage) {
    struct test_child child;
    SPAWN(draws_bitmap, &child);
    check_child(&child);
}

static void drawing_pixel(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = FONT(proggy_clean, COG_GFX_FONT_PIXEL, 16);
    // Twice its raster size.
    text_entity(scene_world, text_in(font, "Hi, pixels!", &size_32), white, 0, 0);
    CHECK(settle_text(1));
    CHECK(read_target());
    static const uint8_t white_bgra[4] = WHITE, blue[4] = BLUE;
    int32_t text = 0, between = 0;
    for (int32_t y = 0; y < target_height; y++)
        for (int32_t x = 0; x < target_width; x++) {
            const uint8_t *p = pixel_at(x, y);
            if (near(p, white_bgra, 1)) text++;
            else if (!near(p, blue, 1)) between++;
        }
    CHECK(text > 100);
    CHECK_EQ_INT(0, between);
}

BODY(drawing_pixel)

TEST_CHILD(draws_pixel) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_pixel);
}

TEST(pixel_text_at_twice_its_raster_size_has_no_pixels_between_text_and_background) {
    struct test_child child;
    SPAWN(draws_pixel, &child);
    check_child(&child);
}

// ---- colour and outline

// Where the H of font's text drawn at its raster size, its rect rect, is probed, on the row a quarter of the way
// down: its left stem's middle, about 2 pixels left of the stem, and the middle of the gap between its stems, gap
// pixels wide.
typedef struct h_points {
    int32_t stem[2], outside[2], gap[2];
    int32_t gap_width;
} h_points;

static h_points h_points_of(cog_gfx_font font, cog_rect rect) {
    cog_gfx_glyph_raster raster = coverage_of(font, 'H');
    int32_t row = raster.size.h / 4, first, last, second = 0;
    first_run(&raster, row, &first, &last);
    const uint8_t *line = raster.pixels + (size_t)row * (size_t)raster.size.w;
    for (second = last + 1; second < raster.size.w && line[second] < 128;) second++;
    core_api->free(raster.pixels);
    float y = rect.y + rect.h - (float)row - 0.5f;
    return (h_points){
        {AT((int32_t)floorf(rect.x + (float)(first + last + 1) / 2), (int32_t)floorf(y))},
        {AT((int32_t)floorf(rect.x + (float)first - 1.5f), (int32_t)floorf(y))},
        {AT((int32_t)floorf(rect.x + (float)(last + second + 1) / 2), (int32_t)floorf(y))},
        second - last - 1,
    };
}

#define AT_POINT(p) (p)[0], (p)[1]

// Writes entity's cog_text's outline: its colour and width.
static void set_outline(cog_entity entity, cog_color color, float width) {
    cog_text *text = text_component(scene_world, entity);
    text->outline_color = color;
    text->outline_width = width;
}

static void colouring(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    // At 64 pixels to the em, its widest outline 1/16 em, 4 pixels.
    cog_gfx_font font = gfx_api->font_create(core_api->new_resource_id(), COG_BYTES(jetbrains_mono),
                                             &(cog_gfx_font_desc){.raster_size = 64, .max_outline = 1.0f / 16});
    const cog_gfx_text_style size_64 = {.size = 64};
    cog_gfx_text text = text_in(font, "H", &size_64);
    cog_entity entity = text_entity(scene_world, text, white, 0, 0);
    CHECK(settle_text(1));
    cog_gfx_text_glyph glyph;
    CHECK_EQ_UINT(1, gfx_api->font_layout_text(font, "H", &size_64, &glyph, 1));
    h_points h = h_points_of(font, glyph.rect);
    // The gap's middle lies 2 pixels past the SDF's reach.
    CHECK((float)h.gap_width / 2 >= cog_gfx_font_get_face(font).spread + 2);
    PROBE({AT_POINT(h.stem), WHITE, 8}, {AT_POINT(h.outside), BLUE, 8}, {AT_POINT(h.gap), BLUE});
    // The colour multiplies it, and an update of the text keeps it.
    text_component(scene_world, entity)->color = (cog_color){255, 0, 0, 255};
    PROBE({AT_POINT(h.stem), RED, 8}, {AT_POINT(h.outside), BLUE, 8});
    gfx_api->text_update(text, "H ", &size_64);
    CHECK(settle_text(2));
    PROBE({AT_POINT(h.stem), RED, 8});
    gfx_api->text_update(text, "H", &size_64);
    CHECK(settle_text(3));
    // An outline of the font's widest reaches 2 pixels out and not the gap's middle; one wider is clamped to it.
    set_outline(entity, (cog_color){0, 255, 0, 255}, 1.0f / 16);
    PROBE({AT_POINT(h.stem), RED, 8}, {AT_POINT(h.outside), GREEN, 8}, {AT_POINT(h.gap), BLUE});
    set_outline(entity, (cog_color){0, 255, 0, 255}, 1);
    PROBE({AT_POINT(h.stem), RED, 8}, {AT_POINT(h.outside), GREEN, 8}, {AT_POINT(h.gap), BLUE});
    set_outline(entity, (cog_color){0, 255, 0, 255}, 0);
    PROBE({AT_POINT(h.stem), RED, 8}, {AT_POINT(h.outside), BLUE, 8}, {AT_POINT(h.gap), BLUE});

    // On a bitmap font at its raster size, an outline changes nothing.
    cog_gfx_font bitmap = FONT(jetbrains_mono, COG_GFX_FONT_BITMAP, 64);
    text_component(scene_world, entity)->text = text_in(bitmap, "H", &size_64);
    CHECK(settle_text(4));
    CHECK_EQ_UINT(1, gfx_api->font_layout_text(bitmap, "H", &size_64, &glyph, 1));
    h = h_points_of(bitmap, glyph.rect);
    set_outline(entity, (cog_color){0, 255, 0, 255}, 1.0f / 16);
    PROBE({AT_POINT(h.stem), RED, 8}, {AT_POINT(h.outside), BLUE, 8}, {AT_POINT(h.gap), BLUE});
}

BODY(colouring)

TEST_CHILD(colours) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_colouring);
}

TEST(the_text_colour_multiplies_it_and_an_outline_surrounds_sdf_glyphs_clamped_to_max_outline_and_not_bitmap_ones) {
    struct test_child child;
    SPAWN(colours, &child);
    check_child(&child);
}

// ---- a custom text material

// cog:shaders/text's glyphs, sampled from the font's atlas in group 3, which scene binds, drawn in the tint of its
// instance component, through its CogText's alpha.
static const char tinted_text_wgsl[] =
    "#include cog:wgsl/scene\n"
    "#include cog:wgsl/text\n"
    "@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
    "struct Glyph {\n"
    "    @builtin(position) position: vec4f,\n"
    "    @location(0) uv: vec2f,\n"
    "    @location(1) @interpolate(flat) page: u32,\n"
    "    @location(2) @interpolate(flat) instance: u32,\n"
    "}\n"
    "@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f, @location(2) uv: vec2f,\n"
    "                    @location(7) page: u32) -> Glyph {\n"
    "    return Glyph(scene.projection * scene.view * cog_world(i) * vec4f(p, 1.0), uv, page, i);\n"
    "}\n"
    "@fragment fn fs_color(g: Glyph) -> @location(0) vec4f {\n"
    "    let sample = textureSample(cog_atlas, cog_atlas_sampler, g.uv, g.page).r;\n"
    "    return vec4f(instances[cog_slot(g.instance)].rgb, cog_text_color(cog_text(g.instance), sample).a);\n"
    "}\n";

static void drawing_custom(void) {
    make_scene_clearing_to((cog_color){0, 0, 255, 255});
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    cog_gfx_shader shader = gfx_api->shader_create(core_api->new_resource_id(), tinted_text_wgsl, nullptr, 0);
    cog_component tint = ecs_api->component_register("tint", 16);
    cog_material custom = scene_api->material_create(
        core_api->new_resource_id(),
        &(cog_material_desc){.shader = shader, .blend = COG_GFX_BLEND_ALPHA, .instance_component = tint});
    cog_gfx_text text = text_in(font, "H", &size_32);
    cog_entity entity = text_entity(scene_world, text, white, 0, 0);
    const float green[4] = {0, 1, 0, 1};
    put(scene_world, entity, scene_api->material_component(), &custom);
    put(scene_world, entity, tint, green);
    CHECK(settle_shader(shader));
    CHECK(settle_text(1));
    CHECK_EQ_UINT(custom.id, material_of(scene_world, entity).id);
    cog_gfx_text_glyph glyphs[2];
    CHECK_EQ_UINT(1, gfx_api->font_layout_text(font, "H", &size_32, glyphs, 1));
    h_points h = h_points_of(font, glyphs[0].rect);
    PROBE({AT_POINT(h.stem), GREEN, 8}, {AT_POINT(h.gap), BLUE});
    // An update of the text, and a change of its colour, keep the material and its fields.
    gfx_api->text_update(text, "HH", &size_32);
    CHECK(settle_text(2));
    text_component(scene_world, entity)->color = (cog_color){255, 0, 0, 255};
    CHECK(platform_api->test_step());
    CHECK_EQ_UINT(custom.id, material_of(scene_world, entity).id);
    CHECK_EQ_UINT(2, gfx_api->font_layout_text(font, "HH", &size_32, glyphs, 2));
    h_points first = h_points_of(font, glyphs[0].rect), second = h_points_of(font, glyphs[1].rect);
    PROBE({AT_POINT(first.stem), GREEN, 8}, {AT_POINT(second.stem), GREEN, 8}, {AT_POINT(second.gap), BLUE});
}

BODY(drawing_custom)

TEST_CHILD(draws_custom) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_custom);
}

TEST(a_custom_text_material_stays_through_the_update_reading_its_own_fields_the_entitys_cogtext_and_group_3s_atlas) {
    struct test_child child;
    SPAWN(draws_custom, &child);
    check_child(&child);
}
