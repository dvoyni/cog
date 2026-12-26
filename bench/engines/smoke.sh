#!/usr/bin/env bash
# smoke.sh <scene> [build ...]: a desktop smoke of run.js on an Xvfb of its own, so that no window opens on the desktop
# somebody uses and no picture is taken of it. Vulkan and OpenGL are Mesa's in software there: it shows what is drawn, never
# how fast. XVFB names the program where it is not on PATH.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
folder=$(mktemp -d)
mkfifo "$folder/display"
"${XVFB:-Xvfb}" -displayfd 3 -screen 0 1920x1080x24 -nolisten tcp -noreset 3>"$folder/display" >"$folder/log" 2>&1 &
server=$!
trap 'kill "$server" 2>/dev/null; rm -rf "$folder"' EXIT
read -r display <"$folder/display"
unset WAYLAND_DISPLAY
export DISPLAY=:$display BENCH_OWN_DISPLAY=1 LC_ALL=C
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json VK_LOADER_LAYERS_DISABLE='~implicit~'
export __GLX_VENDOR_LIBRARY_NAME=mesa __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
scene=$1
shift
node "$here/run.js" "$scene" desktop --smoke "$@"
