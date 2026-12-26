// The small game's rules, for the engines in C. Every other engine's code has the same ones, but for its particles
// where the engine has a feature for them, which then moves them by itself.
//
// A load is a number of people. They walk a map of two layers of tiles, a little larger than the screen, across or
// down, and turn back at walls; each has 20 puffs of smoke and 20 sparks alive. All are drawn in order, a person's smoke, the
// person, then its sparks, which are added to what is there, and the people by how low they stand. y goes down.

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "../clock.h"

enum { TILE = 32, COLUMNS = 64, ROWS = 38, PUFFS = 20, SPARKS = 20 };
enum { LABELS = 20, SLOTS = 40, SLOT_COLUMNS = 10, BARS = 3 };

static const float STEP = 1.0f / 60;

// Tiles by their place in tiles.png: 0 to 3 grass, 4 to 7 what lies on it, 8 to 11 a wall.
static uint8_t ground[ROWS][COLUMNS], above[ROWS][COLUMNS];

static void map_make(void) {
    for (int row = 0; row < ROWS; row++)
        for (int column = 0; column < COLUMNS; column++) {
            ground[row][column] = (uint8_t)(random_next() * 4);
            bool is_wall = random_next() < 0.08f || row == 0 || row == ROWS - 1 || column == 0 || column == COLUMNS - 1;
            above[row][column] = (uint8_t)((is_wall ? 8 : 4) + (int)(random_next() * 4));
        }
}

static bool is_wall_at(float x, float y) { return above[(int)y / TILE][(int)x / TILE] >= 8; }

typedef struct particle {
    float x, y, vx, vy, age; // it lives a second
} particle;

typedef struct person {
    float   x, y, speed;
    float   walked;    // frames of its walk, of which there are 8
    int     look;      // which of the four atlases
    uint8_t direction; // down, up, left or right, as the rows of its atlas
} person;

static person person_make(int i) {
    int column, row;
    do {
        column = 1 + (int)(random_next() * (COLUMNS - 2));
        row = 1 + (int)(random_next() * (ROWS - 2));
    } while (above[row][column] >= 8);
    person p = {.x = (float)(column * TILE + 8) + random_next() * 16, .look = i % 4};
    p.y = (float)(row * TILE + 8) + random_next() * 16;
    p.direction = (uint8_t)(random_next() * 4);
    p.speed = 40 + 60 * random_next();
    p.walked = random_next() * 8;
    return p;
}

static void person_step(person *p) {
    static const float dx[] = {0, 0, -1, 1}, dy[] = {1, -1, 0, 0};
    p->x += dx[p->direction] * p->speed * STEP;
    p->y += dy[p->direction] * p->speed * STEP;
    if (is_wall_at(p->x + dx[p->direction] * 14, p->y + dy[p->direction] * 14)) p->direction ^= 1;
    p->walked = fmodf(p->walked + 10 * STEP, 8);
}

// The particles' own random numbers, so that they leave the people's as they are.
static float particle_random(void) {
    static uint32_t state = 1;
    state = state * 1664525 + 1013904223;
    return (float)(state >> 8) / 16777216;
}

// A puff is 16 pixels across at first and 32 at last, of the first image in particles.png, of the colour 204, 204, 217
// at 0.6 of its age left; a spark 8, of the second, 255, 153, 51, at its age left.
static particle puff_make(const person *p, float age) {
    float x = p->x + particle_random() * 12 - 6, vx = particle_random() * 20 - 10, vy = -20 - particle_random() * 20;
    return (particle){x, p->y + 12, vx, vy, age};
}

static particle spark_make(const person *p, float age) {
    float angle = particle_random() * 6.2831853f, speed = 20 + particle_random() * 60;
    return (particle){p->x + particle_random() * 16 - 8, p->y - 4, cosf(angle) * speed, sinf(angle) * speed, age};
}

static void particle_step(particle *q, const person *p, bool is_spark) {
    q->age += STEP;
    if (q->age >= 1) *q = is_spark ? spark_make(p, q->age - 1) : puff_make(p, q->age - 1);
    q->x += q->vx * STEP;
    q->y += q->vy * STEP;
}

// The camera's top left at the nth frame, in whole pixels, so that tiles leave no seams.
static float camera_x(int shown) { return roundf(64 + 64 * sinf((float)shown * 0.01f)); }
static float camera_y(int shown) { return roundf(68 + 68 * sinf((float)shown * 0.013f)); }

// How full each of the HUD's bars is, 0 to 1.
static float bar_level(int bar, int shown) { return 0.5f + 0.5f * sinf((float)shown * 0.02f + (float)bar * 2); }

// A label's words at the nth frame: 0 to 2 over the bars, 3 to 9 a list at the top right, the rest the first row of
// slots' numbers. The first 6 change.
static void label_write(int label, int shown, int people, char text[32]) {
    static const char *const bars[] = {"Health", "Mana", "Stamina"};
    if (label < 3) snprintf(text, 32, "%s %3d/100", bars[label], (int)(100 * bar_level(label, shown)));
    else if (label == 3) snprintf(text, 32, "Frame %06d", shown);
    else if (label == 4) snprintf(text, 32, "Camera %3d, %3d", (int)camera_x(shown), (int)camera_y(shown));
    else if (label == 5) snprintf(text, 32, "Gold %05d", 1000 + shown / 10);
    else if (label == 6) snprintf(text, 32, "People %d", people);
    else if (label == 7) snprintf(text, 32, "Level 7 ranger");
    else if (label == 8) snprintf(text, 32, "Find the old lantern");
    else if (label == 9) snprintf(text, 32, "Inventory");
    else snprintf(text, 32, "%d", (label - 9) % 10);
}

enum { CHANGING_LABELS = 6 };

// Where things of the HUD stand on the screen, by their top left. The words are of JetBrains Mono, 15 pixels an em, in
// 238, 232, 213.
static void label_place(int label, float *x, float *y) {
    if (label < 3) *x = 24, *y = (float)(16 + label * 28);
    else if (label < 9) *x = 1700, *y = (float)(16 + (label - 3) * 22);
    else if (label == 9) *x = 702, *y = 838;
    else *x = (float)(702 + (label - 10) * 52 + 5), *y = 861;
}
static float slot_x(int slot) { return (float)(702 + slot % SLOT_COLUMNS * 52); }
static float slot_y(int slot) { return (float)(860 + slot / SLOT_COLUMNS * 52); }
static const uint8_t bar_colors[BARS][3] = {{214, 64, 64}, {70, 120, 224}, {224, 178, 64}};
