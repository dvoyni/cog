#!/usr/bin/env bash
# CI (architecture.md, Testing): runs <command> under a headless mutter from
# GNOME 48, which offers fifo-v1, for the Wayland tests, from a Debian trixie
# container, since the runner's own mutter is older. mutter runs as this user,
# under a D-Bus session of its own, on a socket of its own in a runtime folder
# of its own shared with the container; the script waits until the socket
# appears, runs <command> with WAYLAND_DISPLAY and XDG_RUNTIME_DIR naming them,
# then removes the container, printing its whole log first where the run
# fails.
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
passwd_file=$(mktemp)
container=
# The container is kept until its log is read, and goes with the folders.
trap 'status=$?; if [ "$status" != 0 ] && [ -n "$container" ]; then echo "mutter'\''s log:" >&2; docker logs "$container" >&2 2>&1 || true; fi
  if [ -n "$container" ]; then docker rm -f "$container" >/dev/null 2>&1 || true; fi; rm -rf "$runtime" "$passwd_file"' EXIT
# The user has an entry in the container's passwd, which dbus-daemon will not
# start without.
docker run --rm --entrypoint cat "$image" /etc/passwd >"$passwd_file"
echo "cog:x:$(id -u):$(id -g):cog:/tmp:/bin/sh" >>"$passwd_file"
container=$(docker run -d --user "$(id -u):$(id -g)" -e HOME=/tmp -e XDG_RUNTIME_DIR="$runtime" \
  -v "$passwd_file:/etc/passwd:ro" -v "$runtime:$runtime" "$image" \
  dbus-run-session -- mutter --headless --wayland --no-x11 --virtual-monitor 1280x1024 --wayland-display=cog-mutter)
until [ -S "$runtime/cog-mutter" ]; do
  if [ "$(docker inspect -f '{{.State.Running}}' "$container")" != true ]; then
    echo "mutter ended before it opened its socket" >&2
    exit 1
  fi
  sleep 0.1
done
XDG_RUNTIME_DIR="$runtime" WAYLAND_DISPLAY=cog-mutter "$@"
