// PCG32: PCG's reference pcg32, XSH RR on a 64-bit LCG (api.md, Time, random).

#include "core/builtin/core.h"
#include "cog.h"

// The stream every seed selects, the one PCG's pcg32-demo seeds with.
constexpr uint64_t stream = 54;

static uint32_t next(cog_rng *rng) {
    uint64_t old = rng->state;
    rng->state = old * 6364136223846793005ull + rng->inc;
    uint32_t xorshifted = (uint32_t)(((old >> 18) ^ old) >> 27);
    uint32_t rot = (uint32_t)(old >> 59);
    return (xorshifted >> rot) | (xorshifted << (-rot & 31));
}

// pcg32_srandom_r(rng, seed, stream).
cog_rng core_rng_seed(uint64_t seed) {
    cog_rng rng = {0, stream << 1 | 1};
    next(&rng);
    rng.state += seed;
    next(&rng);
    return rng;
}

uint32_t core_rng_u32(cog_rng *rng) {
    if (!rng) {
        core_fail_at_call("core_api->rng_u32", "rng is NULL");
        return 0;
    }
    return next(rng);
}

float core_rng_float(cog_rng *rng) {
    if (!rng) {
        core_fail_at_call("core_api->rng_float", "rng is NULL");
        return 0;
    }
    // The top 24 bits, which a float holds exactly.
    return (float)(next(rng) >> 8) * 0x1p-24f;
}

int32_t core_rng_range(cog_rng *rng, int32_t min, int32_t max) {
    if (!rng) {
        core_fail_at_call("core_api->rng_range", "rng is NULL");
        return 0;
    }
    if (min > max) {
        int32_t swap = min;
        min = max;
        max = swap;
    }
    // How many values to choose from, 0 standing for all 2^32. As pcg32_boundedrand_r, draws below
    // 2^32 % span are drawn again, so every value is as likely.
    uint32_t span = (uint32_t)max - (uint32_t)min + 1;
    uint32_t r = next(rng);
    if (span != 0) {
        uint32_t threshold = -span % span;
        while (r < threshold) r = next(rng);
        r %= span;
    }
    return (int32_t)((uint32_t)min + r);
}
