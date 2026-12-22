// The game that uses Steam's plugin, which cogtool's tests bundle, linked statically and dynamically, and never run. Its
// app id of 0 opens no Steam even where it is run by hand.

#include <cog.h>

int main(void) {
    cog_plugin_register_builtins();
    cog_storefront_steam_register(0);
    return 0;
}
