#!/usr/bin/env bash
# CI (architecture.md, Testing): runs <command> under a headless weston, which
# lacks fifo-v1, for the Wayland tests' last resort. Starts weston with its
# kiosk shell on a socket of its own, in a runtime folder of its own, waits
# until the socket appears, runs <command> with WAYLAND_DISPLAY and
# XDG_RUNTIME_DIR naming them, then stops it.
#
#   tests/build/with_weston.sh <command>...
#
# Exits with <command>'s code.
set -euo pipefail

runtime=$(mktemp -d)
log=$(mktemp)
chmod 700 "$runtime"
XDG_RUNTIME_DIR="$runtime" weston --backend=headless-backend.so --renderer=pixman --shell=kiosk-shell.so \
  --socket=cog-weston --width=1280 --height=1024 --no-config >"$log" 2>&1 &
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
