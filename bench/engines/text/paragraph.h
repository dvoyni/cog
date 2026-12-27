// The paragraphs of Text, for the engines in C. Every other engine's code makes the same ones.
//
// A load is a number of characters, 500 to a paragraph; one character more, which no paragraph takes, asks for the page
// still: it moves up and down and no text changes. A page is four columns of five paragraphs, and those past it are
// drawn over it, a page 2 pixels off the one before.

#include <stdint.h>
#include <string.h>

#include "../clock.h"

enum { LENGTH = 500, COUNTER = 30, COUNTER_DIGITS = 6, SWING = 100 };

static const char *const words[] = {
    "the", "engine", "draws", "a", "page", "of", "text", "again", "in", "every", "frame", "and", "each", "line", "breaks",
    "where", "its", "words", "no", "longer", "fit", "so", "that", "old", "river", "stone", "light", "under", "quiet",
    "morning", "garden", "window", "travel", "between", "mountain", "summer", "little", "yellow", "lantern", "harbour",
    "winter", "silver", "branches", "remember", "distance", "machine", "number", "measure", "carefully", "with", "from",
    "over", "paper", "letters", "sentence", "paragraph", "because", "nothing", "stays", "same", "for", "long", "enough", "here",
};

typedef struct paragraph {
    char    text[LENGTH + 1];
    float   x, y;      // its top left, from the page's, down
    uint8_t r, g, b;
} paragraph;

static void write_number(char *at, int digits, int number) {
    while (digits--) {
        at[digits] = (char)('0' + number % 10);
        number /= 10;
    }
}

static paragraph paragraph_make(int i) {
    paragraph p = {.text = "Paragraph 0000 has been drawn 000000 times."};
    write_number(p.text + 10, 4, i + 1);
    p.r = (uint8_t)(153 + 102 * random_next());
    p.g = (uint8_t)(153 + 102 * random_next());
    p.b = (uint8_t)(153 + 102 * random_next());
    for (size_t length = strlen(p.text); length < LENGTH - 1;) {
        const char *word = words[(int)(random_next() * 64) % 64];
        p.text[length++] = ' ';
        for (; *word && length < LENGTH - 1; word++) p.text[length++] = *word;
    }
    p.text[LENGTH - 1] = '.';
    int shift = i / 20 % 8 * 2;
    p.x = (float)(i % 4 * 480 + 4 + shift);
    p.y = (float)(i / 4 % 5 * 216 + 4 + shift);
    return p;
}

static void paragraph_count(paragraph *p, int shown) { write_number(p->text + COUNTER, COUNTER_DIGITS, shown); }

// How far up a still page stands at its nth frame.
static float page_offset(int shown) {
    int at = shown % (2 * SWING);
    return (float)(at < SWING ? at : 2 * SWING - at);
}
