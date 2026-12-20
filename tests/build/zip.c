// zig build check-zip: game.c, linked from a zip with its README's lines as a
// game links. It calls into cog and into cog/math.h's libm calls, and linked
// statically, with CHECK_WGPU, into wgpu-native, whose system libraries the
// static line adds; the web has none, so its line leaves CHECK_WGPU out.

#include <cog.h>
#include <cog/math.h>
#include <stdio.h>

#ifdef CHECK_WGPU
// From wgpu.h, which vendor/ holds.
uint32_t wgpuGetVersion(void);
#endif

static const cog_core_api *core_api; // got right after the composition

int main(int argc, char **argv) {
    cog_plugin_register_builtins();
    core_api = cog_core_api_get();
    (void)argv;
    // PCG's reference pcg32_srandom_r(42, 54) gives 0xa15c02b7 first.
    cog_rng rng = core_api->rng_seed(42);
    if (core_api->rng_u32(&rng) != 0xa15c02b7u) {
        fprintf(stderr, "core_api->rng_u32: not PCG's first value\n");
        return 1;
    }
    // An angle the compiler cannot fold, so that sinf and cosf come from libm.
    cog_quat q = cog_quat_from_euler((float)argc, 0.0f, 0.0f);
    if (q.w <= 0.0f) {
        fprintf(stderr, "cog_quat_from_euler: w %f\n", (double)q.w);
        return 1;
    }
#ifdef CHECK_WGPU
    if (wgpuGetVersion() == 0) {
        fprintf(stderr, "wgpuGetVersion: 0\n");
        return 1;
    }
#endif
    return 0;
}
