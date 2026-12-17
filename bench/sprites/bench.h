// The proof's benchmark, shared by its two sides: the scenario's sizes, its random numbers, and the calls into cog an
// update counts. Each side, world.c on the world and nodes.c on v0.1.0's node API, builds the same scene of sprites
// moving about the view, spawned and despawned a wave at a time; bench.c drives both and prints what they measure.

#ifndef BENCH_H
#define BENCH_H

#include <cog.h>

#include <stdint.h>

// The view in world units, its origin at the centre, and the area the sprites' centres bounce about in.
enum { VIEW_WIDTH = 400, VIEW_HEIGHT = 225, SIDE = VIEW_WIDTH / 2 - 4, TOP = VIEW_HEIGHT / 2 - 4 };

// The sprites alive are WAVES waves, a new one every WAVE_UPDATES updates replacing the oldest.
enum { WAVES = 4, WAVE_UPDATES = 30, RATE = 60 };

// Calls into cog at this update so far: every call a side's update makes goes through CALL.
extern uint32_t calls;
#define CALL(...) (calls++, __VA_ARGS__)

// The sprite every side draws, made by bench.c.
extern cog_gfx_sprite spark;

// The side's name, as printed.
extern const char side[];

// A side: starts a scene whose waves are wave_size sprites, sets its update, then ends it.
void scenario_start(uint32_t wave_size);
void scenario_update(void *payload);
void scenario_end(void);

// The scenario's random numbers, the same on both sides: xorshift32, between min and max.
static inline float random_between(float min, float max) {
    static uint32_t state = 1569;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return min + (max - min) * (float)(state >> 8) / (float)(1u << 24);
}

#endif // BENCH_H
