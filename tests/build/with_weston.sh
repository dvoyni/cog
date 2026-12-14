#!/usr/bin/env bash
# CI (architecture.md, Testing): runs <command> under a headless weston, which
# lacks fifo-v1 and xdg-decoration, for the Wayland tests' last resort and
# libdecor's frame. Starts weston with its desktop shell, whose windows keep
# the sizes they ask, never idling, its output at --scale's integer scale, 1
# by default, on a socket of its own, in a runtime folder of its own, waits
# until the socket appears, runs <command> with WAYLAND_DISPLAY and
# XDG_RUNTIME_DIR naming them, then stops it.
#
#   tests/build/with_weston.sh [--scale=<n>] <command>...
#
# Exits with <command>'s code.
set -euo pipefail

scale=1
case "${1:-}" in
--scale=*)
  scale=${1#--scale=}
  shift
  ;;
esac

runtime=$(mktemp -d)
log=$(mktemp)
chmod 700 "$runtime"
XDG_RUNTIME_DIR="$runtime" weston --backend=headless-backend.so --renderer=pixman --shell=desktop-shell.so \
  --socket=cog-weston --width=1280 --height=1024 --scale="$scale" --idle-time=0 --no-config >"$log" 2>&1 &
weston_pid=$!
trap 'kill "$weston_pid" 2>/dev/null || true; rm -rf "$runtime" "$log"' EXIT
until [ -S "$runtime/cog-weston" ]; do
  if ! kill -0 "$weston_pid" 2>/dev/null; then
    cat "$log" >&2
    echo "weston ended before it opened its socket" >&2
    exit 1
  fi
  sleep 0.1
done
XDG_RUNTIME_DIR="$runtime" WAYLAND_DISPLAY=cog-weston "$@"
