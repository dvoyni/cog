// How long a frame stops as the first light of a scene asks for shadows in the middle of a game (bench.h): until then
// the scene's things are drawn by the variants of their shaders that read none, and then each material's that does is
// compiled, with what draws it into a map. Each material is timed alone, and then ten at once.
//
// Every one is of a shader of its own, lit's text with two numbers in it that no other has, one in the vertex stage
// and one in the fragment's, since a driver keeps what it has compiled, and the second of a kind would cost nothing.

#include "bench.h"

#include "scene/builtin/scene.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char lit_wgsl[] = {
#embed <scene/builtin/wgsl/lit.wgsl>
    , 0};

typedef struct kind {
    const char *name;
    uint32_t material_count;
    uint32_t texture_count; // of lit's, in its order
    float alpha_cutoff;
    bool is_fading;
} kind;

static const kind kinds[] = {{.name = "a colour alone", .material_count = 1},
                             {.name = "a picture", .material_count = 1, .texture_count = 1},
                             {.name = "its five pictures", .material_count = 1, .texture_count = 5},
                             {.name = "a picture and a cutoff", .material_count = 1, .texture_count = 1,
                              .alpha_cutoff = .5f},
                             {.name = "a picture, between two levels", .material_count = 1, .texture_count = 1,
                              .is_fading = true},
                             {.name = "ten of a picture, each another", .material_count = 10, .texture_count = 1}};
enum { KIND_COUNT = sizeof kinds / sizeof *kinds, MOST_MATERIALS = 10 };

// Copies text to at, with each place where mark stands followed by added; the end of what it wrote.
static char *copy_with(char *at, const char *text, const char *mark, const char *added) {
    const char *found = strstr(text, mark);
    if (!found) return NULL;
    const size_t before = (size_t)(found - text) + strlen(mark);
    memcpy(at, text, before);
    strcpy(at + before, added);
    strcat(at + before, found + strlen(mark));
    return at;
}

// A shader that draws as lit does and that no program had before.
static cog_gfx_shader create_own_shader(void) {
    static uint32_t made_count;
    const double unique = fmod(core_api->get_time() * 1e6, 1e6) + 1e6 * (double)++made_count;
    char place[64], light[64];
    snprintf(place, sizeof place, " + vec4f(0.0, %.9e, 0.0, 0.0)", unique * 1e-13);
    snprintf(light, sizeof light, " + %.9e", unique * 1e-13);
    char *first = malloc(sizeof lit_wgsl + 64), *second = malloc(sizeof lit_wgsl + 128);
    cog_gfx_shader shader = {0};
    if (copy_with(first, lit_wgsl, "world * vec4f(shape.position, 1.0)", place) &&
        copy_with(second, first, "cog_lighting(surface, in.layers)", light))
        shader = gfx_api->shader_create(core_api->new_resource_id(), second, NULL, 0);
    else
        printf("lit.wgsl has no longer the lines that first_light.c changes\n");
    free(first);
    free(second);
    return shader;
}

static cog_material create_own_material(const kind *of, cog_gfx_shader shader) {
    static const char *const names[] = {"base_color_texture", "metallic_roughness_texture", "normal_texture",
                                        "emissive_texture", "occlusion_texture"};
    cog_material_texture textures[5];
    for (uint32_t i = 0; i < of->texture_count; i++)
        textures[i] = (cog_material_texture){names[i], gfx_api->texture_get("cog:textures/white")};
    return scene_api->material_create(core_api->new_resource_id(),
                                      &(cog_material_desc){.shader = shader, .cull = COG_GFX_CULL_BACK,
                                                           .alpha_cutoff = of->alpha_cutoff, .textures = textures,
                                                           .texture_count = of->texture_count});
}

// A round thing of 2 m with all that lit's pictures want of a mesh.
static cog_mesh get_mesh(void) {
    static cog_mesh mesh;
    if (mesh.id) return mesh;
    shape made = create_dense_shape(5000, 2514);
    const size_t own = offsetof(vertex, joints), size = own + sizeof(cog_vec4);
    unsigned char *vertices = malloc(made.vertex_count * size);
    for (uint32_t i = 0; i < made.vertex_count; i++) {
        memcpy(vertices + i * size, &made.vertices[i], own);
        memcpy(vertices + i * size + own, &(cog_vec4){1, 0, 0, 1}, sizeof(cog_vec4));
    }
    const cog_mesh_layout layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X2,
                                     COG_GFX_VERTEX_FLOAT32X4}};
    mesh = scene_api->mesh_create(core_api->new_resource_id(), layout, (cog_bytes){vertices, made.vertex_count * size},
                                  (cog_bytes){made.indices, made.index_count * sizeof *made.indices});
    free(vertices);
    free_shape(&made);
    return mesh;
}

// The pipelines that the last frame's picture was drawn with.
typedef struct drawn_pipelines {
    uint64_t ids[2 * MOST_MATERIALS];
    uint32_t count;
} drawn_pipelines;

static drawn_pipelines read_pipelines(void) {
    drawn_pipelines read = {0};
    uint32_t pass_count;
    const scene_inspected_pass *passes = scene_inspection(&pass_count);
    for (uint32_t i = 0; i < pass_count; i++)
        for (uint32_t d = 0; passes[i].camera.index && d < passes[i].draw_count && read.count < 2 * MOST_MATERIALS; d++)
            read.ids[read.count++] = passes[i].draws[d].pipeline.id;
    return read;
}

// Whether the last frame drew as many things as before, each by a pipeline that before has not.
static bool is_drawn_anew(const drawn_pipelines *before) {
    const drawn_pipelines now = read_pipelines();
    for (uint32_t i = 0; i < now.count; i++)
        for (uint32_t k = 0; k < before->count; k++)
            if (now.ids[i] == before->ids[k]) return false;
    return now.count == before->count;
}

// What a kind's first light gave, in milliseconds.
typedef struct first_light {
    double usual, longest, until_shown; // a frame before it, the longest after, and how long until all show shadows
} first_light;

static bool take_first_light(const kind *of, first_light *taken) {
    enum { FRAME_COUNT = 40 };
    const stage opened = open_empty(100, (cog_vec3){0, 1, 0}, 0);
    cog_gfx_shader shaders[MOST_MATERIALS];
    cog_material materials[MOST_MATERIALS];
    cog_mesh_lods lods = {0};
    show(NULL, &default_settings);
    for (uint32_t i = 0; i < of->material_count; i++) {
        shaders[i] = create_own_shader();
        if (!shaders[i].id) return false;
        materials[i] = create_own_material(of, shaders[i]);
        const cog_transform place = {{(float)i * 3 - 1.5f * (float)(of->material_count - 1), 1, -30}, {0, 0, 0, 1},
                                     {1, 1, 1}};
        const cog_mesh mesh = get_mesh();
        cog_component shown = scene_api->mesh_component();
        const void *value = &mesh;
        if (of->is_fading) {
            // At nine tenths of the size at which its second level comes, so half way between the two.
            create_props();
            const model *after = &props[PROP_MODEL_COUNT - 1];
            const cog_scene_detail seen =
                scene_api->camera_get_detail(opened.scene, opened.camera, (cog_size){1920, 1080});
            const float pixels = after->diagonal * cog_scene_detail_get_pixels(&seen, place.position);
            const cog_mesh_lod levels[] = {{after->whole, 0}, {props[PROP_MODEL_COUNT - 2].whole, pixels / .9f}};
            lods = scene_api->mesh_lods_create(core_api->new_resource_id(), levels, 2);
            shown = scene_api->mesh_lods_component(), value = &lods;
        }
        put_entity(opened.world, (cog_component[]){scene_api->transform_component(), shown,
                                                   scene_api->material_component()},
                   (const void *[]){&place, value, &materials[i]}, 3);
    }
    show(&opened, NULL);
    double draws = 0, triangles = 0;
    bool is_shown = wait_until_drawn(of->name, of->is_fading ? 2 : of->material_count, &draws, &triangles);
    scene_inspect(true);
    double usual[FRAME_COUNT];
    for (int i = 0; i < FRAME_COUNT; i++) {
        const double began = core_api->get_time();
        run_frame();
        usual[i] = (core_api->get_time() - began) * 1e3;
    }
    const drawn_pipelines before = read_pipelines();
    set_casting(&opened, opened.sun, true);
    *taken = (first_light){.usual = sort_and_get_median(usual, FRAME_COUNT)};
    const double asked = core_api->get_time();
    for (bool is_anew = false; is_shown && !is_anew;) {
        const double began = core_api->get_time();
        run_frame();
        const double ended = core_api->get_time();
        taken->longest = fmax(taken->longest, (ended - began) * 1e3);
        taken->until_shown = (ended - asked) * 1e3;
        is_anew = is_drawn_anew(&before);
        is_shown = ended - asked < 30;
    }
    if (!is_shown) printf("%s: no shadow in half a minute\n", of->name);
    scene_inspect(false);
    show(NULL, NULL);
    run_last_frame();
    close_stage(&opened);
    for (uint32_t i = 0; i < of->material_count; i++) {
        scene_api->material_destroy(materials[i]);
        gfx_api->shader_destroy(shaders[i]);
    }
    if (of->is_fading) scene_api->mesh_lods_destroy(lods);
    return is_shown;
}

bool time_first_light(void) {
    static double usual[KIND_COUNT][ROUND_COUNT], longest[KIND_COUNT][ROUND_COUNT];
    static double until_shown[KIND_COUNT][ROUND_COUNT];
    for (uint32_t round = 0; round < ROUND_COUNT; round++)
        for (uint32_t i = 0; i < KIND_COUNT; i++) {
            first_light taken;
            if (!take_first_light(&kinds[i], &taken)) return false;
            usual[i][round] = taken.usual, longest[i][round] = taken.longest;
            until_shown[i][round] = taken.until_shown;
        }
    printf("\n%-44s  %-15s  %-15s  %-15s\n%-44s", "as the first light asks, by a material", "a frame before",
           "the longest", "until it shows", "ms, the least and the median");
    for (int i = 0; i < 3; i++) printf("  %7s %7s", "least", "median");
    printf("\n");
    for (uint32_t i = 0; i < KIND_COUNT; i++) {
        printf("%-44s", kinds[i].name);
        print_times(usual[i]);
        print_times(longest[i]);
        print_times(until_shown[i]);
        printf("\n");
    }
    fflush(stdout);
    return true;
}
