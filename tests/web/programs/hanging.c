// The web's smoke run: a test program whose second test stops stepping, looping for good, which smoke.js runs through
// runner.js with a short timeout.

#include "test.h"

TEST(passes_first) {
    CHECK(true);
}

TEST(stops_stepping) {
    for (volatile bool looping = true; looping;) {}
}
