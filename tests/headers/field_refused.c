// A row whose macro does not take its field, REFUSED_ROW, one build each: `zig build check-headers` compiles it as C
// and as C++ and expects the macro's error (build.zig, refused_rows).

#include "cog/plugins/ecs.h"

typedef struct refused {
    cog_entity  entity;
    cog_prefab  prefab;
    float       number;
    const char *shared;
    char       *own;
} refused;

const cog_field refused_rows[] = {REFUSED_ROW};
