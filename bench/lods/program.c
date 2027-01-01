// What runs a benchmark's parts (bench.h): those its arguments name, offscreen at 1080p on the machine's GPU.
// bench/shadows/ has it too.

#include "bench.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const cog_core_api *core_api;
const cog_platform_api *platform_api;
const cog_gfx_api *gfx_api;
const cog_ecs_api *ecs_api;
const cog_scene_api *scene_api;
const cog_mesh_anim_api *mesh_anim_api;

static int argument_count;
static char **arguments;

static bool is_asked_for(const part *asked) {
    for (int i = 1; i < argument_count; i++)
        if (strcmp(arguments[i], asked->name) == 0) return true;
    return argument_count < 2 && !asked->is_by_name_alone;
}

// Whether each argument names a part of ran; prints the first that does not.
static bool are_parts_known(const benchmark *ran) {
    for (int i = 1; i < argument_count; i++) {
        uint32_t at = 0;
        while (at < ran->part_count && strcmp(arguments[i], ran->parts[at].name) != 0) at++;
        if (at < ran->part_count) continue;
        printf("no part is named %s\n", arguments[i]);
        return false;
    }
    return true;
}

static int run_parts(void *payload) {
    const benchmark *ran = payload;
    if (!are_parts_known(ran)) return 1;
    bool is_begun = false;
    for (uint32_t i = 0; i < ran->part_count; i++) {
        const part *next = &ran->parts[i];
        if (!is_asked_for(next) || (next->is_run_here && !next->is_run_here())) continue;
        if (!is_begun) {
            find_metrics();
            ran->begin();
            fflush(stdout);
        }
        is_begun = true;
        if (!next->time()) return 1;
    }
    return 0;
}

#ifdef __wasm__
#include <wasi/api.h>

// The program's arguments from the page, since cog's entry calls main with none.
static char **read_page_arguments(int *count) {
    __wasi_size_t found, size;
    if (__wasi_args_sizes_get(&found, &size)) return NULL;
    char **read = calloc(found + 1, sizeof *read), *bytes = malloc(size);
    if (__wasi_args_get((uint8_t **)read, (uint8_t *)bytes)) return NULL;
    *count = (int)found;
    return read;
}
#endif

int run_benchmark(int argc, char **argv, const benchmark *ran) {
#ifdef __wasm__
    argv = read_page_arguments(&argc);
#endif
    argument_count = argc, arguments = argv;
    cog_core_builtin_register();
    cog_core_metrics_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_audio_headless_register();
    cog_ecs_builtin_register();
    cog_scene_builtin_register();
    cog_mesh_anim_builtin_register();
    ran->register_own();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    mesh_anim_api = cog_mesh_anim_api_get();
    const int code = cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true, .size = {1920, 1080}},
                                  run_parts, (void *)ran);
#ifdef __ANDROID__
    // Mali's driver crashes in its static destructors, as its threads still run.
    fflush(NULL);
    _Exit(code);
#endif
    return code;
}
