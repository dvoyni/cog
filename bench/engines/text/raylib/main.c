// Text in raylib: DrawTextEx for each paragraph. raylib wraps no text, so the game does, character by character as its
// example of text in a rectangle, once for each time a paragraph changes.

#include "raylib.h"

#include "../paragraph.h"

static Font font;
static paragraph *paragraphs;
static char (*wrapped)[LENGTH + 1];
static int count, shown;
static bool isStill;

static void WrapText(const char *text, char *lines, float width) {
    float x = 0;
    int space = -1;
    float atSpace = 0;
    int i = 0;
    for (; text[i]; i++) {
        lines[i] = text[i];
        if (text[i] == ' ') {
            space = i;
            atSpace = x;
        }
        float advance = (float)font.glyphs[GetGlyphIndex(font, text[i])].advanceX;
        if (x + advance > width && space >= 0 && text[i] != ' ') {
            lines[space] = '\n';
            x -= atSpace + (float)font.glyphs[GetGlyphIndex(font, ' ')].advanceX;
            space = -1;
        }
        x += advance;
    }
    lines[i] = 0;
}

static void Resize(int wanted) {
    paragraphs = realloc(paragraphs, (size_t)wanted * sizeof *paragraphs);
    wrapped = realloc(wrapped, (size_t)wanted * sizeof *wrapped);
    for (int i = count; i < wanted; i++) {
        paragraphs[i] = paragraph_make(i);
        WrapText(paragraphs[i].text, wrapped[i], 472);
    }
    count = wanted;
}

// One frame; false once the run has ended.
static bool Frame(void) {
    int wanted = clock_frame(GetTime());
    if (wanted == 0) return false;
    if (wanted > 0) {
        Resize(wanted / LENGTH);
        isStill = wanted % LENGTH;
        shown = 0;
    }
    shown++;
    float offset = isStill ? page_offset(shown) : 0;
    BeginDrawing();
    ClearBackground(BLACK);
    for (int i = 0; i < count; i++) {
        paragraph *p = &paragraphs[i];
        if (!isStill) {
            paragraph_count(p, shown);
            WrapText(p->text, wrapped[i], 472);
        }
        DrawTextEx(font, wrapped[i], (Vector2){p->x, p->y - offset}, (float)font.baseSize, 0, (Color){p->r, p->g, p->b, 255});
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
    InitWindow(1920, 1080, "text");
    // raylib's size is the font's whole height, 1.32 ems, so 20 for 15 pixels an em.
    font = LoadFontEx("font.ttf", 20, NULL, 0);
    SetTextLineSpacing(19 - font.baseSize);
#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(DrawPage, 0, 1);
#else
    while (!WindowShouldClose() && Frame()) {}
    CloseWindow();
#endif
}
