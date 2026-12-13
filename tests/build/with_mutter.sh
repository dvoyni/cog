#!/usr/bin/env bash
# CI (architecture.md, Testing): runs <command> under a headless mutter from
# GNOME 48, which offers fifo-v1, for the Wayland tests, from a Debian trixie
# container, since the runner's own mutter is older. mutter runs as this user,
# under a D-Bus session of its own, on a socket of its own in a runtime folder
# of its own shared with the container; the script waits until the socket
# appears, runs <command> with WAYLAND_DISPLAY and XDG_RUNTIME_DIR naming them,
# then stops the container.
#
#   tests/build/with_mutter.sh <command>...
#
# Exits with <command>'s code.
set -euo pipefail

image=cog-mutter
if ! docker image inspect "$image" >/dev/null 2>&1; then
  docker build -t "$image" - <<'EOF'
FROM debian:trixie
RUN apt-get update && apt-get install -y --no-install-recommends mutter dbus libgl1-mesa-dri libegl-mesa0 \
  && rm -rf /var/lib/apt/lists/*
EOF
fi

runtime=$(mktemp -d)
chmod 700 "$runtime"
container=$(docker run -d --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -e XDG_RUNTIME_DIR="$runtime" \
  -v "$runtime:$runtime" "$image" \
  dbus-run-session -- mutter --headless --wayland --no-x11 --virtual-monitor 1280x1024 --wayland-display=cog-mutter)
# mutter's own log, where the run fails, before the container goes.
trap 'status=$?; if [ "$status" != 0 ]; then docker logs "$container" 2>&1 | tail -n 20 >&2 || true; fi
  docker stop "$container" >/dev/null 2>&1 || true; rm -rf "$runtime"' EXIT
until [ -S "$runtime/cog-mutter" ]; do
  if [ "$(docker inspect -f '{{.State.Running}}' "$container" 2>/dev/null)" != true ]; then
    echo "mutter ended before it opened its socket" >&2
    exit 1
  fi
  sleep 0.1
done
XDG_RUNTIME_DIR="$runtime" WAYLAND_DISPLAY=cog-mutter "$@"
