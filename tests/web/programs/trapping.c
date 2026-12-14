// The web's smoke run: a test program whose second test traps, as abort() does on the web, which smoke.js runs through
// runner.js.

#include "test.h"

#include <stdlib.h>

TEST(passes_first) {
    CHECK(true);
}

TEST(traps) {
    abort();
}
