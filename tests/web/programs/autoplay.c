// The web's smoke run: a test program whose test passes only where Chromium lets audio start without a user's
// gesture, as a launch option of runner.js's can, which smoke.js runs with it and without. Chromium is muted.

#include "test.h"

TEST(audio_starts_without_a_gesture) {
    CHECK(test_web_run_script("return new AudioContext().state === 'running'"));
}
