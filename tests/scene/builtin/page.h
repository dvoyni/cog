// The shaders and files that architecture.md shows whole, taken from the page itself, for the tests that run them as
// they stand there.

#pragma once

#include <stdio.h>
#include <string.h>

static const char page[] = {
#embed "../../../docs/architecture.md"
    , 0};

// Copies into text the first block of language after where the page says told: empty for none, or for one too long.
static inline void copy_from_page(const char *told, const char *language, char text[2048]) {
    char fence[16];
    snprintf(fence, sizeof fence, "\n```%s\n", language);
    const char *start = strstr(page, told);
    start = start ? strstr(start, fence) : nullptr;
    const char *end = start ? strstr(start + strlen(fence), "\n```\n") : nullptr;
    const size_t size = end ? (size_t)(end + 1 - start) - strlen(fence) : 0;
    text[0] = '\0';
    if (size && size < 2048) snprintf(text, size + 1, "%s", start + strlen(fence));
}
