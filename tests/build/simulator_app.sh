#!/usr/bin/env bash
# CI (architecture.md, Testing): an example, bundled for the Simulator, starts
# there. <cogtool> bundle ios --simulator bundles the executable in <example>,
# the folder zig build examples writes, named as the folder, with the rest of
# the folder as its files and the notices of <zip>, the Simulator's cog zip.
# simulator_start.sh, beside this script, then starts the app in a device of
# its own until cog's start line, "INFO: cog <major>.<minor>.<patch>", comes.
#
#   tests/build/simulator_app.sh <cogtool> <example> <zip>
#
# Fails where the start line never came.
set -euo pipefail

cogtool=$(realpath "$1")
example=$(realpath "$2")
zip=$(realpath "$3")
name=$(basename "$example")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# The zip's notices, and the example's files beside its executable.
unzip -q "$zip" -d "$work/cog"
mkdir "$work/files"
find "$example" -mindepth 1 -maxdepth 1 ! -name "$name" -exec cp -R {} "$work/files/" \;
"$cogtool" bundle ios --simulator --out "$work/out" --cog "$work/cog" --name "$name" --id "com.dvoyni.cog.test.$name" \
  --version 0.1.0 --files "$work/files" "$example/$name"

"$(dirname "$0")/simulator_start.sh" "$work/out/$name.app" '^INFO: cog [0-9]+\.[0-9]+\.[0-9]+$'
