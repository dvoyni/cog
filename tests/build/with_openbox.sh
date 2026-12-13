#!/usr/bin/env bash
# CI (architecture.md, Testing): runs <command> under openbox on the X server
# DISPLAY names, such as xvfb-run's, for the X11 tests that need a window
# manager, as minimising does. Starts openbox, waits until it names its check
# window on the root, as EWMH's managers do, runs <command>, then stops it and
# removes that name from the root.
#
#   tests/build/with_openbox.sh <command>...
#
# Exits with <command>'s code.
set -euo pipefail

openbox &
openbox_pid=$!
# openbox leaves its check window's name on the root of a server that outlives
# it, as a -noreset Xvfb does, so the name goes with it.
trap 'kill "$openbox_pid" 2>/dev/null || true; wait "$openbox_pid" 2>/dev/null || true; xprop -root -remove _NET_SUPPORTING_WM_CHECK 2>/dev/null || true' EXIT
until xprop -root _NET_SUPPORTING_WM_CHECK | grep -q 'window id'; do
  if ! kill -0 "$openbox_pid" 2>/dev/null; then
    echo "openbox ended before it managed the screen" >&2
    exit 1
  fi
  sleep 0.1
done
"$@"
