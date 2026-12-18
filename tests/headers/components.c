// A game that registers its components in main(), as a game does, linked statically and against the dynamic library:
// scene's components hold their public ids, names and sizes, and the game's come after them and scene's one private
// component, in its order. It prints what differs and exits with 1.

#include "cog_test.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void expect(cog_component component, const char *name, uint32_t size) {
    const char *given = NULL;
    uint32_t given_size = 0;
    if (!cog_component_info(component, &given, &given_size) || strcmp(given, name) != 0 || given_size != size) {
        printf("component %u is %s of %u bytes, not %s of %u\n", component, given ? given : "none", given_size, name,
               size);
        failures++;
    }
}

static int body(void *payload) {
    (void)payload;
    return 0;
}

int main(void) {
    cog_component velocity = cog_component_register("velocity", 8);
    cog_component frozen = cog_component_register("frozen", 0);
    expect(COG_TRANSFORM, "cog_transform", sizeof(cog_transform));
    expect(COG_NODE, "cog_node", sizeof(cog_node));
    expect(COG_SPRITE, "cog_sprite", sizeof(cog_sprite));
    expect(COG_TEXT_DATA, "cog_text_data", sizeof(cog_text_data));
    expect(COG_CLIP, "cog_clip", sizeof(cog_clip));
    if (velocity != COG_CLIP + 2 || frozen != COG_CLIP + 3) {
        printf("the game's components are %u and %u, not %u and %u\n", velocity, frozen, COG_CLIP + 2, COG_CLIP + 3);
        failures++;
    }
    if (failures) return 1;

    // Run as a game runs, offscreen and quiet, so the check opens no window and prints nothing.
    cog_test_desc desc = {0};
    desc.offscreen = true;
    cog_set_log_level(COG_LOG_WARN);
    return cog_test_run(&desc, body, NULL);
}
