// The small game in raylib: each tile and particle drawn by DrawTexturePro, the people sorted by qsort, and
// BeginBlendMode around each one's sparks.

#include "raylib.h"

#include "../game.h"

typedef struct Actor {
    person who;
    particle puffs[PUFFS], sparks[SPARKS];
} Actor;

static Texture2D tiles, looks[4], particles, hud;
static Font font;
static Actor *actors;
static const Actor **order;
static int count, shown;

static void Resize(int wanted) {
    actors = realloc(actors, (size_t)wanted * sizeof *actors);
    order = realloc(order, (size_t)wanted * sizeof *order);
    for (int i = count; i < wanted; i++) {
        Actor *a = &actors[i];
        a->who = person_make(i);
        for (int n = 0; n < PUFFS; n++) a->puffs[n] = puff_make(&a->who, (float)n / PUFFS);
        for (int n = 0; n < SPARKS; n++) a->sparks[n] = spark_make(&a->who, (float)n / SPARKS);
    }
    count = wanted;
    for (int i = 0; i < count; i++) order[i] = &actors[i];
}

static int CompareByFeet(const void *a, const void *b) {
    float ay = (*(const Actor *const *)a)->who.y, by = (*(const Actor *const *)b)->who.y;
    return (ay > by) - (ay < by);
}

static void Update(void) {
    for (int i = 0; i < count; i++) {
        Actor *a = &actors[i];
        person_step(&a->who);
        for (int n = 0; n < PUFFS; n++) particle_step(&a->puffs[n], &a->who, false);
        for (int n = 0; n < SPARKS; n++) particle_step(&a->sparks[n], &a->who, true);
    }
    qsort(order, (size_t)count, sizeof *order, CompareByFeet);
}

static void DrawParticle(const particle *p, float image, float size, Color color, float alpha) {
    DrawTexturePro(particles, (Rectangle){image, 0, 16, 16}, (Rectangle){p->x, p->y, size, size},
                   (Vector2){size / 2, size / 2}, 0, Fade(color, alpha));
}

static void DrawWorld(void) {
    for (int row = 0; row < ROWS; row++)
        for (int column = 0; column < COLUMNS; column++)
            DrawTextureRec(tiles, (Rectangle){0, (float)(ground[row][column] * TILE), TILE, TILE},
                           (Vector2){(float)(column * TILE), (float)(row * TILE)}, WHITE);
    for (int row = 0; row < ROWS; row++)
        for (int column = 0; column < COLUMNS; column++)
            DrawTextureRec(tiles, (Rectangle){0, (float)(above[row][column] * TILE), TILE, TILE},
                           (Vector2){(float)(column * TILE), (float)(row * TILE)}, WHITE);
    const Color smoke = {204, 204, 217, 255}, fire = {255, 153, 51, 255};
    for (int i = 0; i < count; i++) {
        const Actor *a = order[i];
        const person *p = &a->who;
        for (int n = 0; n < PUFFS; n++)
            DrawParticle(&a->puffs[n], 0, 16 + 16 * a->puffs[n].age, smoke, 0.6f * (1 - a->puffs[n].age));
        DrawTextureRec(looks[p->look], (Rectangle){(float)((int)p->walked * 32), (float)(p->direction * 32), 32, 32},
                       (Vector2){p->x - 16, p->y - 16}, WHITE);
        BeginBlendMode(BLEND_ADDITIVE);
        for (int n = 0; n < SPARKS; n++) DrawParticle(&a->sparks[n], 16, 8, fire, 1 - a->sparks[n].age);
        EndBlendMode();
    }
}

static void DrawHud(void) {
    for (int i = 0; i < BARS; i++) {
        float y = (float)(16 + i * 28), width = roundf(256 * bar_level(i, shown));
        Color color = {bar_colors[i][0], bar_colors[i][1], bar_colors[i][2], 255};
        DrawTextureRec(hud, (Rectangle){0, 0, 256, 20}, (Vector2){16, y}, WHITE);
        DrawTextureRec(hud, (Rectangle){0, 24, width, 20}, (Vector2){16, y}, color);
    }
    for (int i = 0; i < SLOTS; i++) {
        DrawTextureRec(hud, (Rectangle){0, 48, 48, 48}, (Vector2){slot_x(i), slot_y(i)}, WHITE);
        Rectangle item = {(float)(i % 8 * 32), 96, 32, 32};
        DrawTextureRec(hud, item, (Vector2){slot_x(i) + 8, slot_y(i) + 8}, WHITE);
    }
    for (int i = 0; i < LABELS; i++) {
        char text[32];
        Vector2 at;
        label_write(i, shown, count, text);
        label_place(i, &at.x, &at.y);
        DrawTextEx(font, text, at, (float)font.baseSize, 0, (Color){238, 232, 213, 255});
    }
}

// One frame; false once the run has ended.
static bool Frame(void) {
    int wanted = clock_frame(GetTime());
    if (wanted == 0) return false;
    if (wanted > 0) Resize(wanted);
    shown++;
    Update();
    BeginDrawing();
    ClearBackground(BLACK);
    BeginMode2D((Camera2D){.target = {camera_x(shown), camera_y(shown)}, .zoom = 1});
    DrawWorld();
    EndMode2D();
    DrawHud();
    EndDrawing();
    return true;
}

#ifdef __EMSCRIPTEN__
static void DrawPage(void) {
    if (!Frame()) emscripten_cancel_main_loop();
}
#endif

static Texture2D LoadSmooth(const char *name) {
    Texture2D texture = LoadTexture(name);
    SetTextureFilter(texture, TEXTURE_FILTER_BILINEAR);
    return texture;
}

int main(void) {
    InitWindow(1920, 1080, "game");
    tiles = LoadSmooth("tiles.png");
    for (int i = 0; i < 4; i++) looks[i] = LoadSmooth(TextFormat("people%d.png", i));
    particles = LoadSmooth("particles.png");
    hud = LoadSmooth("hud.png");
    // raylib's size is the font's whole height, 1.32 ems, so 20 for 15 pixels an em.
    font = LoadFontEx("font.ttf", 20, NULL, 0);
    map_make();
#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(DrawPage, 0, 1);
#else
    while (!WindowShouldClose() && Frame()) {}
    CloseWindow();
#endif
}
