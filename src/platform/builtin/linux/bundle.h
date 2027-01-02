// What Linux's two windows take from the game's bundle, the folder cogtool makes (architecture.md, Shipping): the
// executable's file name, which the bundle's .desktop entry is named after, and the icons beside it.

#ifndef COG_PLATFORM_LINUX_BUNDLE_H
#define COG_PLATFORM_LINUX_BUNDLE_H

#include "cog.h"

#include <stddef.h>

// The executable's file name, from /proc/self/exe; "cog" where it cannot be read.
const char *cog_linux_get_app_name(void);

// The sizes, in pixels, at which cogtool bundle linux makes the icon, one PNG each.
constexpr size_t cog_linux_icon_count = 8;

// Reads the icons beside the executable, icons/hicolor/<size>x<size>/apps/<its name>.png, into icons, from the smallest
// on, and gives their count: RGBA with straight alpha, each to be let go by cog_decoder_release_image. A size that is
// not there is left out, as all are where the game runs from its build; one that is no such picture is too, with a
// warning.
size_t cog_linux_read_icons(cog_decoded_image icons[static cog_linux_icon_count]);

#endif // COG_PLATFORM_LINUX_BUNDLE_H
