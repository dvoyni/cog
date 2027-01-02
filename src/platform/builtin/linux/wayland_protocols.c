// wayland-scanner's code for each vendored Wayland protocol, the core one included, since it holds the interface tables
// libwayland-client would otherwise give, compiled into cog (architecture.md, Platform code and Libraries). wayland.h
// names the tables after cog, so that they clash with no copy a game links, and its requests call the loaded library.

#include "platform/builtin/linux/wayland.h"

#include "cursor-shape-v1-protocol.c"
#include "fifo-v1-protocol.c"
#include "fractional-scale-v1-protocol.c"
#include "idle-inhibit-unstable-v1-protocol.c"
#include "pointer-constraints-unstable-v1-protocol.c"
#include "relative-pointer-unstable-v1-protocol.c"
#include "tablet-v2-protocol.c"
#include "text-input-unstable-v3-protocol.c"
#include "viewporter-protocol.c"
#include "wayland-protocol.c"
#include "xdg-decoration-unstable-v1-protocol.c"
#include "xdg-shell-protocol.c"
#include "xdg-toplevel-icon-v1-protocol.c"
