#!/usr/bin/env bash
# The suite (AGENTS.md, The suite): every line of it this host runs, the
# independent ones at once, each with an install prefix of its own under
# zig-out/suite/, where its log goes too.
#
# It builds and tests in the mode games ship, ReleaseFast, and ReleaseSmall on the
# web.
#
# The lines that open windows run apart. On Linux the host's, and the web's smoke
# run and its test programs, each get an Xvfb and a session bus of their own and
# run as CI's do: Vulkan on lavapipe, where VK_DRIVER_FILES names no driver and
# lavapipe is installed, no implicit Vulkan layers, such as Steam's overlay, and
# Mesa's EGL alone, since wgpu's GLES backend loads every EGL driver into every
# test's process and NVIDIA's holds every process on the machine behind one lock
# in its kernel driver as each opens it. Mesa's EGL draws in software and logs
# fatal errors alone, since beside NVIDIA's driver it warns of a GPU it has no
# driver for, in the output the tests compare. On macOS, with one screen, they
# run one after another, so that no line's window covers another's. The rest run
# beside them, POOL at a time, a quarter of the cores where it is unset. On macOS
# cog.h compiles as C++ last.
#
#   tests/suite.sh [host|release]
#
# host runs the host's own line alone. release runs what the suite leaves out, by
# hand before a release alone: the tests in Debug, single-thread and natively in
# ReleaseSmall, on macOS those in the Simulator, one line after another beside
# the rest, and Pop there, and the builds for other targets:
# on Linux the tools zips, the zips of every target but Apple's, and Windows'
# test programs; on macOS the Apple targets' zips, the Simulator app and the
# zips' links with Apple clang. Prints each line's outcome and time and the end
# of each failed line's log, and fails where any line failed.
set -u
cd "$(dirname "$0")/.."

# Before any line builds, since the cache cannot be emptied under one.
tests/prune_cache.sh

out=zig-out/suite
rm -rf "$out"
mkdir -p "$out"
os=$(uname -s)
part=${1:-full}
case $part in
full | host | release) ;;
*) echo "usage: tests/suite.sh [host|release]" && exit 2 ;;
esac
full_linux=false full_mac=false
if [ "$part" = full ] && [ "$os" = Linux ]; then full_linux=true; fi
if [ "$part" = full ] && [ "$os" = Darwin ]; then full_mac=true; fi
cores=$(getconf _NPROCESSORS_ONLN)
pool=${POOL:-$((cores / 4 > 1 ? cores / 4 : 1))}
begin=$SECONDS

# Runs the command after the line's name into its log, and writes its outcome.
check() {
  local name=$1 start=$SECONDS outcome=green
  shift
  "$@" >"$out/$name.log" 2>&1 || outcome=RED
  echo "$name: $outcome ($((SECONDS - start)) s)" | tee "$out/$name.status"
}

# Runs zig build with the arguments after the line's name, into its prefix.
run_line() {
  local name=$1
  shift
  check "$name" zig build "$@" --prefix "$out/$name"
}

# Runs a line on an Xvfb of its own, started with -displayfd on a display no other server holds, and stopped by its
# ID once the line ends, and with a session bus of its own where dbus-run-session is installed, so that no test reaches
# the desktop's, its screensaver or its portal, nor waits for the one bus every line shares. The bus starts no service
# when asked for one, as the desktop's would: Chromium asks for the portal and the secrets service, which would start
# in the user's own runtime folder. zig build is told not to keep the configuration, which would keep this DISPLAY for
# the next run's.
run_windowed() {
  local name=$1 display pid
  mkfifo "$out/$name.display"
  "${XVFB:-Xvfb}" -displayfd 3 -screen 0 1280x1024x24 -nolisten tcp -noreset 3>"$out/$name.display" \
    >"$out/$name.xvfb.log" 2>&1 &
  pid=$!
  read -r display <"$out/$name.display"
  rm -f "$out/$name.display"
  if [ -z "$display" ]; then
    echo "$name: RED (no Xvfb, see $out/$name.xvfb.log)" | tee "$out/$name.status"
    return
  fi
  if command -v dbus-run-session >/dev/null; then
    DISPLAY=:$display dbus-run-session --config-file="$out/session-bus.conf" -- bash -c 'run_line "$@"' _ "$@" \
      --cache-poison=poisoned 2>"$out/$name.bus.log"
  else
    DISPLAY=:$display run_line "$@" --cache-poison=poisoned
  fi
  kill "$pid"
}

if [ "$os" = Linux ]; then
  cat >"$out/session-bus.conf" <<'EOF'
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>session</type>
  <listen>unix:tmpdir=/tmp</listen>
  <auth>EXTERNAL</auth>
  <policy context="default">
    <allow send_destination="*" eavesdrop="true"/>
    <allow eavesdrop="true"/>
    <allow own="*"/>
  </policy>
</busconfig>
EOF
  if [ -z "${VK_DRIVER_FILES:-}" ] && [ -f /usr/share/vulkan/icd.d/lvp_icd.json ]; then
    export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json
  fi
  export VK_LOADER_LAYERS_DISABLE='~implicit~'
  if [ -z "${__EGL_VENDOR_LIBRARY_FILENAMES:-}" ] && [ -f /usr/share/glvnd/egl_vendor.d/50_mesa.json ]; then
    export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
  fi
  export LIBGL_ALWAYS_SOFTWARE="${LIBGL_ALWAYS_SOFTWARE:-1}" EGL_LOG_LEVEL="${EGL_LOG_LEVEL:-fatal}"
fi

# The lines that open windows, one per line: its name, then zig build's arguments.
if [ "$part" = release ]; then
  echo "host-debug install test check-headers check-wgpu check-vendor check-plugins check-web examples run-minimal run-files run-pop"
  echo "host-single-thread test check-headers check-wgpu examples run-files -Dsingle-thread"
  echo "host-small test -Doptimize=ReleaseSmall"
  if [ "$os" = Linux ]; then
    echo "web-Debug test-web -Dtarget=wasm32-wasi -Doptimize=Debug"
    echo "web-tests-Debug test -Dtarget=wasm32-wasi -Doptimize=Debug"
  fi
else
  echo "host-release install test check-headers check-wgpu check-vendor check-plugins check-web examples run-minimal run-files run-pop -Doptimize=ReleaseFast"
  if $full_linux; then
    echo "web-ReleaseSmall test-web -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall"
    echo "web-tests-ReleaseSmall test -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall"
  fi
fi >"$out/windowed"

# The rest.
{
  if [ "$part" = full ]; then echo "package check-zig -Doptimize=ReleaseFast"; fi
  if [ "$part" = release ]; then
    if [ "$os" = Darwin ]; then
      targets="aarch64-macos aarch64-ios aarch64-ios-simulator"
    else
      echo "tools tools-zip check-tools-zip"
      # Windows' test programs, which only its CI jobs run, built, their runs skipped.
      echo "windows-tests test -Dtarget=x86_64-windows-gnu"
      targets="x86_64-linux-gnu aarch64-linux-gnu x86_64-windows-gnu aarch64-windows-gnu aarch64-linux-android x86_64-linux-android wasm32-wasi"
    fi
    for target in $targets; do
      release=ReleaseFast
      if [ "$target" = wasm32-wasi ]; then release=ReleaseSmall; fi
      for optimize in Debug "$release"; do
        echo "zip-$target-$optimize zip check-zip check-headers check-vendor check-plugins check-zig examples -Dtarget=$target -Doptimize=$optimize"
      done
    done
  fi
} >"$out/headless"

export out
export -f check run_line
if [ "$os" = Linux ]; then
  while read -r name arguments; do
    # shellcheck disable=SC2086 # the arguments are words
    run_windowed "$name" $arguments </dev/null &
  done <"$out/windowed"
else
  (while read -r name arguments; do
    # shellcheck disable=SC2086
    run_line "$name" $arguments </dev/null
  done <"$out/windowed") &
fi
if [ "$part" = release ] && [ "$os" = Darwin ]; then
  (run_line simulator-release test -Dtarget=aarch64-ios-simulator -Doptimize=ReleaseFast
    run_line simulator-debug test -Dtarget=aarch64-ios-simulator
    run_line simulator-single-thread test -Dtarget=aarch64-ios-simulator -Dsingle-thread
    run_line simulator-pop run-pop -Dtarget=aarch64-ios-simulator -Doptimize=ReleaseFast) &
fi
if [ -s "$out/headless" ]; then xargs -P "$pool" -L 1 bash -c 'run_line "$@"' _ <"$out/headless"; fi
wait

# The zips' links with Apple clang: the macOS zips', and the iOS zips' for the device's SDK and the Simulator's.
link_apple_zips() {
  local zip
  for zip in "$out"/zip-aarch64-macos-*/cog-*-macos-aarch64-*.zip; do
    tests/build/zip_links.sh "$zip" cc clang || return 1
  done
  for zip in "$out"/zip-aarch64-ios-*/cog-*-ios-aarch64-debug.zip "$out"/zip-aarch64-ios-*/cog-*-ios-aarch64-release.zip; do
    RUN=none tests/build/zip_links.sh "$zip" cc "xcrun --sdk iphoneos clang -target arm64-apple-ios15.0" || return 1
  done
  for zip in "$out"/zip-aarch64-ios-simulator-*/cog-*-ios-aarch64-simulator-*.zip; do
    RUN=none tests/build/zip_links.sh "$zip" cc "xcrun --sdk iphonesimulator clang -target arm64-apple-ios15.0-simulator" ||
      return 1
  done
}

# What needs the zips: the Simulator app, which needs the host's cogtool and the minimal example for the Simulator,
# and the links with Apple clang.
if [ "$part" = release ] && [ "$os" = Darwin ]; then
  simulator_debug=$out/zip-aarch64-ios-simulator-Debug
  check simulator-app tests/build/simulator_app.sh "$out/host-debug/bin/cogtool" \
    "$simulator_debug/examples/minimal" "$simulator_debug"/cog-*-ios-aarch64-simulator-debug.zip
  check apple-links link_apple_zips
fi
if $full_mac; then
  check cxx clang++ -std=c++11 -Wall -Wextra -Wpedantic -Werror -Iinclude -fsyntax-only tests/headers/cxx.cpp
fi

echo
green=0 red=0
for status in "$out"/*.status; do
  if grep -q RED "$status"; then
    red=$((red + 1))
    name=$(basename "$status" .status)
    echo "--- $name, the end of $out/$name.log:"
    tail -40 "$out/$name.log"
  else
    green=$((green + 1))
  fi
done
# A full run leaves the cache some 19 GB, which a finished worktree would keep.
tests/prune_cache.sh
echo "the suite: $green lines green, $red red, $((SECONDS - begin)) s"
[ "$red" = 0 ]
