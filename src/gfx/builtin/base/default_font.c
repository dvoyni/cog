// cog_gfx_default_font_register, and the file of "cog:fonts/default" beside it, in an object file of their own: nothing
// else of gfx's names them, so a static or web game that does not call it links none of the file (architecture.md,
// Graphics, Fonts).

#include "gfx/builtin/base/base.h"

static const unsigned char file[] = {
#embed "../../../../vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf"
};

void cog_gfx_default_font_register(void) {
    cog_gfx_font_set_default(COG_BYTES(file));
}
