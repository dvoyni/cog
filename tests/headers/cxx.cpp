// cog_test.h, and with it cog.h and cog_math.h, as a C++ game sees them, using COG_BYTES and COG_GFX_SET_GROUP:
// built with zig c++ -std=c++11 -Wall -Wextra -Wpedantic -Werror, and linked against libcog.a.

#include "cog_test.h"

static int body(void *payload) {
    cog_bytes bytes = COG_BYTES(*static_cast<int *>(payload));
    COG_ASSERT(bytes.size == sizeof(int));

    cog_gfx_bind bind = {};
    bind.data = bytes;
    COG_GFX_SET_GROUP(1, bind, bind);
    return 0;
}

int main() {
    int value = 1;
    cog_test_desc desc = {};
    return cog_test_run(&desc, body, &value);
}
