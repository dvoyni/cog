// Effects in raylib: an array of glows, each drawn by DrawTexturePro into a RenderTexture2D with additive blending, then
// the bloom's passes, each a texture drawn through a shader into the next.

#include "raylib.h"

#include <stdlib.h>

#include "../../clock.h"

typedef struct Sprite {
    float x, y, vx, vy, angle, spin, size;
    Color tint;
} Sprite;

#ifdef __EMSCRIPTEN__
#define GLSL "#version 300 es\nprecision highp float;\n"
#else
#define GLSL "#version 330\n"
#endif
#define INPUTS GLSL "in vec2 fragTexCoord;\nout vec4 finalColor;\nuniform sampler2D texture0;\n"

static const char threshold_code[] = INPUTS
    "void main() { finalColor = vec4(max(texture(texture0, fragTexCoord).rgb - 0.5, 0.0), 1.0); }\n";
static const char blur_code[] = INPUTS
    "uniform vec2 texel;\n"
    "void main() {\n"
    "    vec4 sum = vec4(0.0);\n"
    "    for (int i = -8; i <= 8; i++)\n"
    "        sum += exp(float(-i * i) / 32.0) * vec4(texture(texture0, fragTexCoord + float(i) * texel).rgb, 1.0);\n"
    "    finalColor = vec4(sum.rgb / sum.a, 1.0);\n"
    "}\n";
static const char add_code[] = INPUTS
    "uniform sampler2D blurred;\n"
    "void main() { finalColor = vec4(texture(texture0, fragTexCoord).rgb + texture(blurred, fragTexCoord).rgb, 1.0); }\n";

static Texture2D glow;
static RenderTexture2D drawn, halves[2];
static Shader threshold, blur, add;
static int blur_texel, add_blurred;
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
        s.size = 256 * (0.5f + random_next());
        s.tint = (Color){.r = (unsigned char)(40 * random_next()), .a = 255};
        s.tint.g = (unsigned char)(40 * random_next());
        s.tint.b = (unsigned char)(40 * random_next());
        sprites[i] = s;
    }
    count = wanted;
}

// Draws a target through the shader begun over the whole of the one now drawn into, whose rows run the other way.
static void DrawWhole(RenderTexture2D source, float width, float height) {
    Rectangle all = {0, 0, (float)source.texture.width, -(float)source.texture.height};
    DrawTexturePro(source.texture, all, (Rectangle){0, 0, width, height}, (Vector2){0, 0}, 0, WHITE);
}

static void DrawBlurred(RenderTexture2D target, RenderTexture2D source, Vector2 texel) {
    BeginTextureMode(target);
    BeginShaderMode(blur);
    SetShaderValue(blur, blur_texel, &texel, SHADER_UNIFORM_VEC2);
    DrawWhole(source, 960, 540);
    EndShaderMode();
    EndTextureMode();
}

static RenderTexture2D LoadTarget(int width, int height) {
    RenderTexture2D target = LoadRenderTexture(width, height);
    SetTextureFilter(target.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(target.texture, TEXTURE_WRAP_CLAMP);
    return target;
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
    BeginTextureMode(drawn);
    ClearBackground(BLACK);
    BeginBlendMode(BLEND_ADDITIVE);
    for (int i = 0; i < count; i++) {
        const Sprite *s = &sprites[i];
        DrawTexturePro(glow, (Rectangle){0, 0, 256, 256}, (Rectangle){s->x, s->y, s->size, s->size},
                       (Vector2){s->size / 2, s->size / 2}, s->angle, s->tint);
    }
    EndBlendMode();
    EndTextureMode();
    BeginTextureMode(halves[0]);
    BeginShaderMode(threshold);
    DrawWhole(drawn, 960, 540);
    EndShaderMode();
    EndTextureMode();
    DrawBlurred(halves[1], halves[0], (Vector2){1.0f / 960, 0});
    DrawBlurred(halves[0], halves[1], (Vector2){0, 1.0f / 540});
    BeginShaderMode(add);
    SetShaderValueTexture(add, add_blurred, halves[0].texture);
    DrawWhole(drawn, 1920, 1080);
    EndShaderMode();
    EndDrawing();
    return true;
}

#ifdef __EMSCRIPTEN__
static void DrawPage(void) {
    if (!Frame()) emscripten_cancel_main_loop();
}
#endif

int main(void) {
    InitWindow(1920, 1080, "effects");
    glow = LoadTexture("glow.png");
    SetTextureFilter(glow, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(glow, TEXTURE_WRAP_CLAMP);
    drawn = LoadTarget(1920, 1080);
    halves[0] = LoadTarget(960, 540);
    halves[1] = LoadTarget(960, 540);
    threshold = LoadShaderFromMemory(NULL, threshold_code);
    blur = LoadShaderFromMemory(NULL, blur_code);
    add = LoadShaderFromMemory(NULL, add_code);
    blur_texel = GetShaderLocation(blur, "texel");
    add_blurred = GetShaderLocation(add, "blurred");
#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(DrawPage, 0, 1);
#else
    while (!WindowShouldClose() && Frame()) {}
    CloseWindow();
#endif
}
