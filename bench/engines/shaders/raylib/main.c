// Shaders in raylib: an array of sprites, each drawn by DrawTexturePro between a BeginShaderMode and an EndShaderMode of
// its own, since a uniform holds for a whole batch.

#include "raylib.h"

#include <stdlib.h>

#include "../../clock.h"

// The images stand every 256 pixels of the 1024: a fragment's place on its own, in pixels.
static const char dissolve_glsl[] =
#ifdef __EMSCRIPTEN__
    "#version 300 es\nprecision highp float;\n"
#else
    "#version 330\n"
#endif
    "in vec2 fragTexCoord;\nin vec4 fragColor;\nout vec4 finalColor;\n"
    "uniform sampler2D texture0;\nuniform float moment;\n"
    "float hash(vec2 c) { return fract(52.9829189 * fract(dot(c, vec2(0.06711056, 0.00583715)))); }\n"
    "float noise(vec2 p) {\n"
    "    p *= 0.4;\n"
    "    vec2 c = floor(p), f = p - c;\n"
    "    f = f * f * (3.0 - 2.0 * f);\n"
    "    return mix(mix(hash(c), hash(c + vec2(1.0, 0.0)), f.x),\n"
    "               mix(hash(c + vec2(0.0, 1.0)), hash(c + vec2(1.0, 1.0)), f.x), f.y);\n"
    "}\n"
    "void main() {\n"
    "    vec4 color = texture(texture0, fragTexCoord);\n"
    "    float n = noise(fract(fragTexCoord * 4.0) * 256.0);\n"
    "    float edge = 1.0 - smoothstep(moment, moment + 0.15, n);\n"
    "    finalColor = vec4(mix(color.rgb, vec3(1.0, 0.6, 0.1), edge), color.a * step(moment, n)) * fragColor;\n"
    "}\n";

typedef struct Sprite {
    float x, y, vx, vy, angle, spin, size, moment;
    Rectangle image;
    Color tint;
} Sprite;

static Texture2D atlas;
static Shader dissolve;
static int momentAt;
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
        s.moment = random_next();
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
        s->moment += step / 2;
        if (s->moment >= 1) s->moment -= 1;
    }
    BeginDrawing();
    ClearBackground(BLACK);
    for (int i = 0; i < count; i++) {
        const Sprite *s = &sprites[i];
        BeginShaderMode(dissolve);
        SetShaderValue(dissolve, momentAt, &s->moment, SHADER_UNIFORM_FLOAT);
        DrawTexturePro(atlas, s->image, (Rectangle){s->x, s->y, s->size, s->size}, (Vector2){s->size / 2, s->size / 2},
                       s->angle, s->tint);
        EndShaderMode();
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
    InitWindow(1920, 1080, "shaders");
    atlas = LoadTexture("sprites.png");
    SetTextureFilter(atlas, TEXTURE_FILTER_BILINEAR);
    dissolve = LoadShaderFromMemory(NULL, dissolve_glsl);
    momentAt = GetShaderLocation(dissolve, "moment");
#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(DrawPage, 0, 1);
#else
    while (!WindowShouldClose() && Frame()) {}
    CloseWindow();
#endif
}
