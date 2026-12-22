#!/usr/bin/env bash
# Empties the build's cache, .zig-cache, once it outgrows a limit: Zig keeps
# every output it ever built and has no command that removes the old ones
# (https://codeberg.org/ziglang/zig/issues/30193). It goes whole, since a
# cache with a part missing fails builds; the next build makes it anew. The
# examples' saves, its examples-home, stay. A worktree a build runs in is left
# as it is.
#
#   tests/prune_cache.sh [all]
#
# all takes every worktree of the repository rather than this one. LIMIT_GB is
# the limit, 10 where it is unset; 0 empties the cache whatever its size.
set -u
cd "$(dirname "$0")/.." || exit 1
limit=${LIMIT_GB:-10}

# The folders zig, and the build runner it starts, maker, run in, one a line.
build_folders() {
  if [ -d /proc/self ]; then
    local process
    for process in /proc/[0-9]*; do
      case $(cat "$process/comm" 2>/dev/null) in
        zig | maker) readlink "$process/cwd" ;;
      esac
    done
  else
    lsof -a -c zig -c maker -d cwd -Fn 2>/dev/null | sed -n 's/^n//p'
  fi
}

# Moves what the cache $1 holds, but the examples' saves, into the folder $2. A
# cache of its own inside it, made with --cache-dir, keeps its saves too.
move_out() {
  local entry
  for entry in "$1"/* "$1"/.[!.]*; do
    [ -e "$entry" ] || continue
    case $entry in "$2" | */examples-home) continue ;; esac
    if [ -d "$entry/examples-home" ]; then
      move_out "$entry" "$2"
    else
      mv "$entry" "$(mktemp -d "$2/XXXXXX")/" || return 1
    fi
  done
}

prune() {
  local cache=$1/.zig-cache size removed
  [ -d "$cache" ] || return 0
  size=$(du -sk "$cache" 2>/dev/null | cut -f1)
  if [ "$size" -le $((limit * 1024 * 1024)) ]; then
    echo "$cache: $((size / 1024)) MB, kept"
    return 0
  fi
  if build_folders | grep -qE "^$(printf '%s' "$1" | sed 's/[][\.*^$+?(){}|]/\\&/g')(/|$)"; then
    echo "$cache: $((size / 1024)) MB, kept, since a build is running there"
    return 0
  fi
  # Moved first, which is quick, so a build that starts meanwhile finds no half-deleted cache.
  removed=$(mktemp -d "$cache/pruned.XXXXXX") || return 1
  move_out "$cache" "$removed" && rm -rf "$removed" || return 1
  echo "$cache: $((size / 1024)) MB, emptied"
}

if [ "${1:-}" = all ]; then
  failed=0
  while read -r worktree; do prune "$worktree" || failed=1; done < <(git worktree list --porcelain | sed -n 's/^worktree //p')
  exit "$failed"
fi
prune "$(pwd -P)"
