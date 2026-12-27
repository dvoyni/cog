// A prebaked atlas's sprites drawn (api.md, Atlases and scene; architecture.md, Graphics, Atlases, and Scene, Sprites):
// each in a child stepping an offscreen cog_test_run and read back: a sheet the test packs, its borders baked in, draws
// its regions, plain, 9-sliced, wrapped, both, pivoted, tinted, of a design size and through a mip, as an atlas cog
// packs of the same art does, within filtering's rounding, in one draw, and the same again after a device loss, with no
// call of the game's; a KTX2's regions from its blocks; a flipbook of its regions; and a text with one as its icon,
// whole again after a loss once the sheet is back.

#include "gfx/ktx2.h"
#include "gfx/png.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "gfx/builtin/probe.h"
#include "run.h"
#include "test.h"

#include <math.h>
#include <string.h>

#include "offscreen.h"

// The art: 16 by 12, red, green, blue and yellow quadrants, white in its middle and a black frame, so its opposite
// edges differ from its neighbours' on the sheet.
constexpr int32_t art_width = 16, art_height = 12;

static void paint(uint8_t rgba[4], int32_t x, int32_t y) {
    static const uint8_t colors[4][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 0, 255}};
    static const uint8_t white[4] = {255, 255, 255, 255};
    bool middle = x >= 6 && x < 10 && y >= 4 && y < 8;
    memcpy(rgba, middle ? white : colors[(y >= art_height / 2) * 2 + (x >= art_width / 2)], 4);
}

static int32_t clamp(int32_t value, int32_t size) {
    return value < 0 ? 0 : value >= size ? size - 1 : value;
}

// The sheet: the art twice, 2 pixels of border around each, as 2 mips need, from its own edges at the left and from its
// opposite ones, for a wrapped sprite, at the right.
constexpr int32_t border = 2, sheet_width = 2 * (art_width + 2 * border), sheet_height = art_height + 2 * border;
static const cog_rect plain_rect = {border, border, art_width, art_height},
                      wrapped_rect = {art_width + 3 * border, border, art_width, art_height};

static cog_bytes pack_sheet(void) {
    static uint8_t rgba[sheet_height][sheet_width][4];
    for (int32_t y = 0; y < sheet_height; y++)
        for (int32_t x = 0; x < sheet_width; x++) {
            bool wrapped = x >= sheet_width / 2;
            int32_t at_x = x % (sheet_width / 2) - border, at_y = y - border;
            if (wrapped)
                paint(rgba[y][x], (at_x + art_width) % art_width, (at_y + art_height) % art_height);
            else
                paint(rgba[y][x], clamp(at_x, art_width), clamp(at_y, art_height));
        }
    return png_of(rgba, (cog_size){sheet_width, sheet_height});
}

// The sprites compared, one of each atlas, and how each is drawn.
static const struct {
    cog_gfx_sprite_desc desc;
    cog_vec2 size; // {0, 0} its design size
} ways[] = {
    {{}, {}},
    {{}, {8, 6}}, // its mip 1
    {{.nine_slice = {3, 3, 3, 3}}, {90, 60}},
    {{.flags = COG_GFX_SPRITE_WRAP}, {80, 60}},
    {{.flags = COG_GFX_SPRITE_WRAP, .nine_slice = {3, 3, 3, 3}, .size = {32, 24}}, {90, 60}},
    {{.pivot = {0.5f, -0.5f}, .size = {40, 30}}, {}},
};
constexpr int way_count = sizeof ways / sizeof *ways;

static const cog_gfx_atlas_image_desc prebaked_desc = {.mips = 2};

// A sheet's atlas and its regions, in its sub-ids.
static cog_resource region_part(int way) {
    char id[24];
    snprintf(id, sizeof id, "sheet#%d", way);
    return core_api->resource_id(id);
}

static void load_sheet(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    cog_bytes file = pack_sheet();
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(res, file, &prebaked_desc);
    core_api->free((void *)file.ptr);
    for (int way = 0; way < way_count; way++)
        gfx_api->atlas_add_region(region_part(way), atlas,
                                  ways[way].desc.flags & COG_GFX_SPRITE_WRAP ? wrapped_rect : plain_rect,
                                  &ways[way].desc);
}

static uint8_t target[target_width * target_height * 4];

static float linear_of(uint8_t srgb) {
    float value = srgb / 255.0f;
    return value <= 0.04045f ? value / 12.92f : powf((value + 0.055f) / 1.055f, 2.4f);
}

// Whether two pixels are the same but for filtering's rounding: the pages are of two sizes, so their UVs round apart,
// and a GPU weighs texels in steps of 1/256 of linear light, up to 13 of 255 levels of a dark sRGB channel.
static bool filtered_alike(const uint8_t *a, const uint8_t *b) {
    for (int channel = 0; channel < 3; channel++)
        if (fabsf(linear_of(a[channel]) - linear_of(b[channel])) > 3 / 256.0f) return false;
    return true;
}

// Checks that the target's right half, the prebaked's, is its left half, the packed's, and that something is drawn.
static void check_halves(void) {
    CHECK(read_whole_target(target));
    constexpr int32_t half = target_width / 2;
    int drawn = 0;
    for (int32_t y = 0; y < target_height; y++) {
        for (int32_t x = 0; x < half; x++) {
            CHECK(filtered_alike(pixel_in(target, half + x, y), pixel_in(target, x, y)));
            drawn += pixel_in(target, x, y)[0] != 96 || pixel_in(target, x, y)[2] != 0;
        }
    }
    // The larger ones' areas, at least.
    CHECK(drawn > 2 * 90 * 60 + 80 * 60);
}

static void drawing_as_packed(void) {
    make_scene_clearing_to((cog_color){0, 0, 96, 255});
    core_api->loader_register("sheet", 0, load_sheet, nullptr);
    const char *id = "sheet";
    core_api->resources_load(&id, 1);
    cog_gfx_atlas packed = gfx_api->atlas_create(
        core_api->new_resource_id(),
        &(cog_gfx_atlas_desc){.format = COG_GFX_FORMAT_RGBA8_SRGB, .page_size = 256, .mips = 2});
    static uint8_t art[art_height][art_width][4];
    for (int32_t y = 0; y < art_height; y++)
        for (int32_t x = 0; x < art_width; x++) paint(art[y][x], x, y);
    cog_gfx_sprite packed_sprites[way_count];
    for (int way = 0; way < way_count; way++)
        packed_sprites[way] = gfx_api->atlas_insert(core_api->new_resource_id(), packed, COG_BYTES(art),
                                                    (cog_size){art_width, art_height}, &ways[way].desc);
    // The entities come before the sheet has decoded: each draws as soon as it has. An atlas's one after another.
    for (int i = 0; i < 2 * way_count; i++) {
        int way = i % way_count, half = i / way_count;
        cog_gfx_sprite sprite = half ? (cog_gfx_sprite){region_part(way).id} : packed_sprites[way];
        cog_entity entity = sprite_entity(scene_world, sprite, ways[way].size,
                                          (float)(way % 3) * 104 - 264 + (float)half * 320, way < 3 ? 48 : -48);
        if (!way) write_sprite_color(scene_world, entity, (cog_color){255, 128, 255, 200});
    }
    CHECK(settle_id(id));
    CHECK(settle_sprite((cog_gfx_sprite){region_part(way_count - 1).id}));
    scene_inspect(true);
    check_halves();
    // All of an atlas's are one draw.
    const scene_inspected_pass *pass = passes_drawn(1);
    CHECK(pass);
    CHECK_EQ_UINT(2, pass->draw_count);
    CHECK_EQ_UINT(way_count, pass->draws[1].instance_count);

    // The game updates its own packed sprites after a loss, and does nothing for the sheet's.
    platform_api->test_lose_device();
    CHECK(platform_api->test_step());
    while (!cog_gfx_has_device() || core_api->get_resource_state(id) == COG_RESOURCE_PENDING)
        CHECK(platform_api->test_step());
    for (int way = 0; way < way_count; way++) gfx_api->sprite_update(packed_sprites[way], COG_BYTES(art));
    CHECK(settle_id(id));
    CHECK(settle_sprite((cog_gfx_sprite){region_part(0).id}));
    check_halves();
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(drawing_as_packed)

TEST_CHILD(prebaked_draws_as_packed) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_as_packed);
}

TEST(a_prebaked_atlass_regions_draw_as_an_atlas_cog_packs_draws_the_same_art_every_way_in_one_draw_and_again_after_a_loss) {
    struct test_child child;
    SPAWN(prebaked_draws_as_packed, &child);
    check_child(&child);
}

// ---- a sheet of compressed blocks

static void drawing_blocks(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    // Every device with WebGPU has one of the two.
    const bool bc = gfx_api->is_format_supported(COG_GFX_FORMAT_BC7);
    const cog_bytes file = bc ? COG_BYTES(quadrants_bc7_ktx2) : COG_BYTES(quadrants_astc_ktx2);
    const float half = bc ? 8 : 12;
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(core_api->new_resource_id(), file, nullptr);
    // Each quadrant of the picture, inside its edges, side by side, before the sheet is read.
    cog_gfx_sprite sprite = {};
    for (int i = 0; i < 4; i++) {
        sprite = gfx_api->atlas_add_region(
            core_api->new_resource_id(), atlas,
            (cog_rect){(float)(i % 2) * half + 1, (float)(i / 2) * half + 1, half - 2, half - 2}, nullptr);
        sprite_entity(scene_world, sprite, (cog_vec2){40, 40}, (float)i * 60 - 90, 0);
    }
    CHECK(settle_sprite(sprite));
    static const uint8_t colours[4][3] = {{230, 40, 30}, {40, 200, 60}, {30, 60, 220}, {240, 240, 240}};
    probe_point points[5] = {{AT(-60, 0), BLACK}};
    for (int i = 0; i < 4; i++)
        points[1 + i] = (probe_point){AT(i * 60 - 90, 0), {colours[i][2], colours[i][1], colours[i][0], 255}, 2};
    CHECK(probe_check(points, 5, __FILE__, __LINE__));
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(drawing_blocks)

TEST_CHILD(prebaked_draws_blocks) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_drawing_blocks);
}

TEST(a_prebaked_atlas_of_a_ktx2_draws_its_regions_from_its_blocks) {
    struct test_child child;
    SPAWN(prebaked_draws_blocks, &child);
    check_child(&child);
}

// ---- a flipbook of regions

static void playing_regions(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_bytes file = pack_sheet();
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(core_api->new_resource_id(), file,
                                                      &(cog_gfx_atlas_image_desc){.filter = COG_GFX_FILTER_NEAREST});
    core_api->free((void *)file.ptr);
    // The art's red and green quadrants, each a frame, added before the sheet has decoded.
    cog_gfx_sprite frames[2];
    for (int i = 0; i < 2; i++)
        frames[i] = gfx_api->atlas_add_region(core_api->new_resource_id(), atlas,
                                              (cog_rect){(float)(border + i * 10), border, 6, 4},
                                              &(cog_gfx_sprite_desc){.size = {60, 40}});
    cog_animation run = scene_api->animation_create_flipbook(core_api->new_resource_id(), frames, 2, nullptr, 4);
    cog_entity entity = sprite_entity(scene_world, frames[0], (cog_vec2){0, 0}, 0, 0);
    CHECK(settle_sprite(frames[1]));
    PROBE({AT(0, 0), RED}, {AT(-29, 18), RED}, {AT(-31, 0), BLACK});
    scene_api->animation_play(scene, entity, run, true, 0);
    bool seen_green = false;
    for (int step = 0; step < 64 && !seen_green; step++) {
        CHECK(read_whole_target(target));
        const uint8_t *middle = pixel_in(target, AT(0, 0));
        CHECK(probe_near(middle, (const uint8_t[4])RED, 0) || probe_near(middle, (const uint8_t[4])GREEN, 0));
        seen_green = middle[1] == 255;
    }
    CHECK(seen_green);
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(playing_regions)

TEST_CHILD(prebaked_plays) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_playing_regions);
}

TEST(a_flipbook_of_a_prebaked_atlass_regions_shows_each_at_its_design_size) {
    struct test_child child;
    SPAWN(prebaked_plays, &child);
    check_child(&child);
}

// ---- a text's icon

// How many of the target's pixels are white, the letters', and how many yellow, the icon's.
static void count_drawn(int *letters, int *icon) {
    *letters = *icon = 0;
    CHECK(read_whole_target(target));
    for (int32_t i = 0; i < target_width * target_height; i++) {
        const uint8_t *pixel = target + (size_t)i * 4;
        bool bright = pixel[1] > 250 && (pixel[0] > 250 || pixel[2] > 250);
        *letters += bright && pixel[0] > 250 && pixel[2] > 250;
        *icon += bright && pixel[0] != pixel[2];
    }
}

static void showing_an_icon(void) {
    make_scene_clearing_to((cog_color){0, 0, 0, 255});
    cog_bytes file = pack_sheet();
    cog_resource res = core_api->new_resource_id();
    cog_gfx_atlas atlas = gfx_api->atlas_create_image(res, file, nullptr);
    // The art's yellow quadrant, clear of the white middle.
    cog_gfx_sprite yellow = gfx_api->atlas_add_region(core_api->new_resource_id(), atlas,
                                                      (cog_rect){border + 11, border + 8, 5, 4}, nullptr);
    gfx_api->icon_register("yellow", yellow);
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"),
                                             "HH\\i{yellow}", &(cog_gfx_text_style){.size = 80, .markup = true});
    text_entity(scene_world, text, (cog_color){255, 255, 255, 255}, 0, 0);
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/text")));
    int letters = 0, icon = 0;
    while (!letters || !icon) count_drawn(&letters, &icon);

    // A text draws whole or not at all, so it waits for the sheet the game gives again, and draws as before with it.
    platform_api->test_lose_device();
    CHECK(platform_api->test_step());
    while (!cog_gfx_has_device()) CHECK(platform_api->test_step());
    CHECK(settle_shader(gfx_api->shader_get("cog:shaders/text")));
    int letters_again, icon_again;
    count_drawn(&letters_again, &icon_again);
    CHECK(!letters_again && !icon_again);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, gfx_api->sprite_get_state(yellow));
    CHECK_EQ_UINT(atlas.id, gfx_api->atlas_create_image(res, file, nullptr).id);
    core_api->free((void *)file.ptr);
    while (!letters_again) count_drawn(&letters_again, &icon_again);
    CHECK_EQ_INT(letters, letters_again);
    CHECK_EQ_INT(icon, icon_again);
    CHECK_EQ_STR("", core_api->get_last_error());
}

BODY(showing_an_icon)

TEST_CHILD(prebaked_shows_an_icon) {
    test_register_builtins();
    test_get_apis();
    platform_api->on_render(render_scene, nullptr);
    run_offscreen(body_showing_an_icon);
}

TEST(a_text_draws_a_prebaked_atlass_region_as_its_icon_and_whole_again_after_a_loss_once_the_sheet_is_back) {
    struct test_child child;
    SPAWN(prebaked_shows_an_icon, &child);
    check_child(&child);
}
