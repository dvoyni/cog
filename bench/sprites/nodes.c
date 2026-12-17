// The proof on v0.1.0's node API, built against the library at its tag: each sprite is a node, its position kept by the
// game and set each update, a call a sprite, and each wave's sprites created and the oldest destroyed a call or more
// each.

#include "bench.h"

#include <math.h>
#include <stdlib.h>

const char side[] = "C, v0.1.0";

static cog_scene scene;
static uint32_t wave_size, updates;
// WAVES waves of wave_size sprites, the newest replacing the oldest: each one's node, position and velocity.
static cog_node *nodes;
static cog_vec3 *positions;
static cog_vec2 *velocities;

void scenario_start(uint32_t size) {
    wave_size = size;
    updates = 0;
    nodes = calloc((size_t)WAVES * size, sizeof *nodes);
    positions = calloc((size_t)WAVES * size, sizeof *positions);
    velocities = calloc((size_t)WAVES * size, sizeof *velocities);
    scene = cog_scene_create();
    cog_node camera = cog_node_create(scene, (cog_node){0});
    cog_node_set_camera(camera, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = VIEW_HEIGHT});
}

void scenario_end(void) {
    cog_scene_destroy(scene);
    free(nodes);
    free(positions);
    free(velocities);
}

// Spawns the next wave, bursting out from one point, in the oldest one's place once WAVES are out.
static void spawn_wave(void) {
    float x = random_between(-SIDE, SIDE), y = random_between(-TOP, TOP);
    uint32_t wave = updates / WAVE_UPDATES, first = (wave % WAVES) * wave_size;
    for (uint32_t i = 0; i < wave_size; i++) {
        uint32_t slot = first + i;
        if (wave >= WAVES) CALL(cog_node_destroy(nodes[slot]));
        float angle = random_between(0, 6.2831853f), speed = random_between(10, 40);
        velocities[slot] = (cog_vec2){speed * cosf(angle), speed * sinf(angle)};
        positions[slot] = (cog_vec3){x, y, 0};
        nodes[slot] = CALL(cog_node_create(scene, (cog_node){0}));
        CALL(cog_node_set_sprite(nodes[slot], spark, (cog_vec2){0, 0}));
        CALL(cog_node_set_sprite_color(nodes[slot], (cog_color){(uint8_t)(i * 37), (uint8_t)(i * 91), 200, 255}));
    }
}

void scenario_update(void *payload) {
    (void)payload;
    const float step = 1.0f / RATE;
    if (updates % WAVE_UPDATES == 0) spawn_wave();
    uint32_t alive = updates / WAVE_UPDATES + 1;
    alive = (alive < WAVES ? alive : WAVES) * wave_size;
    for (uint32_t slot = 0; slot < alive; slot++) {
        cog_vec3 *at = &positions[slot];
        cog_vec2 *velocity = &velocities[slot];
        at->x += velocity->x * step;
        at->y += velocity->y * step;
        if ((at->x < -SIDE && velocity->x < 0) || (at->x > SIDE && velocity->x > 0)) {
            velocity->x = -velocity->x;
            CALL(cog_node_set_scale(nodes[slot], (cog_vec3){velocity->x < 0 ? -1 : 1, 1, 1}));
        }
        if ((at->y < -TOP && velocity->y < 0) || (at->y > TOP && velocity->y > 0)) velocity->y = -velocity->y;
        CALL(cog_node_set_position(nodes[slot], *at));
    }
    updates++;
}
