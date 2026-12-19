// The ui example: a game's interface written with ui through cog.h alone, every feature on one screen, with the
// helpers a game copies (helpers.h). What it shows is example.c's.

#include "example.h"

int main(void) {
    example_start();
    cog_run();
    return 0;
}
