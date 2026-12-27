// Sprites in raylib: an array of them, each drawn by DrawTexturePro.

#include "raylib.h"

#include <stdlib.h>

#include "../../clock.h"

typedef struct Sprite {
    float x, y, vx, vy, angle, spin, size;
    Rectangle image;
    Color tint;
} Sprite;

static Texture2D atlas;
static Sprite *sprites;
static int count;

static void Resize(int wanted) {
    sprites = realloc(sprites, (size_t)wanted * sizeof *sprites);
    for (int i = count; i < wanted; i++) {
        Sprite s = {.x = random_next() * 1920};
        s.y = random_next() * 1080;
        s.vx = random_next() * 400 - 200;
        s.vy = random_next() * 400 - 200;
        s.angle = random_next() * 360;
        s.spin = (random_next() * 6 - 3) * RAD2DEG;
        s.size = 16 * (0.5f + random_next());
        s.image = (Rectangle){(float)(i % 4 * 256), (float)(i / 4 % 4 * 256), 16, 16};
        s.tint = (Color){.r = (unsigned char)(102 + 153 * random_next()), .a = 255};
        s.tint.g = (unsigned char)(102 + 153 * random_next());
        s.tint.b = (unsigned char)(102 + 153 * random_next());
        sprites[i] = s;
    }
    count = wanted;
}

// One frame; false once the run has ended.
static bool Frame(void) {
    int wanted = clock_frame(GetTime());
    if (wanted == 0) return false;
    if (wanted > 0) Resize(wanted);
    const float step = 1.0f / 60;
    for (int i = 0; i < count; i++) {
        Sprite *s = &sprites[i];
        s->x += s->vx * step;
        s->y += s->vy * step;
        if ((s->x < 0 && s->vx < 0) || (s->x > 1920 && s->vx > 0)) s->vx = -s->vx;
        if ((s->y < 0 && s->vy < 0) || (s->y > 1080 && s->vy > 0)) s->vy = -s->vy;
        s->angle += s->spin * step;
    }
    BeginDrawing();
    ClearBackground(BLACK);
    for (int i = 0; i < count; i++) {
        const Sprite *s = &sprites[i];
        DrawTexturePro(atlas, s->image, (Rectangle){s->x, s->y, s->size, s->size}, (Vector2){s->size / 2, s->size / 2},
                       s->angle, s->tint);
    }
    EndDrawing();
    return true;
}

#ifdef __EMSCRIPTEN__
static void DrawPage(void) {
    if (!Frame()) emscripten_cancel_main_loop();
}
#endif

int main(void) {
    InitWindow(1920, 1080, "sprites");
    atlas = LoadTexture("sprites.png");
    SetTextureFilter(atlas, TEXTURE_FILTER_BILINEAR);
#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(DrawPage, 0, 1);
#else
    while (!WindowShouldClose() && Frame()) {}
    CloseWindow();
#endif
}
