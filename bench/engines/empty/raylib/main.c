// The empty game in raylib: one sprite, read from sprite.png, in the middle of the window.

#include "raylib.h"

#include <emscripten.h>

static Texture2D sprite;

static void draw(void) {
    BeginDrawing();
    ClearBackground(BLACK);
    DrawTexturePro(sprite, (Rectangle){0, 0, 16, 16}, (Rectangle){928, 508, 64, 64}, (Vector2){0}, 0, WHITE);
    EndDrawing();
}

int main(void) {
    InitWindow(1920, 1080, "empty");
    sprite = LoadTexture("sprite.png");
    emscripten_set_main_loop(draw, 0, 1);
}
