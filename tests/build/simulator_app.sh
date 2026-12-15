#!/usr/bin/env bash
# CI (architecture.md, Testing): an example, bundled for the Simulator, starts
# there. <cogtool> bundle ios --simulator bundles the executable in <example>,
# the folder zig build examples writes, named as the folder, with the rest of
# the folder as its files and the notices of <zip>, the Simulator's cog zip.
# The script makes a Simulator device of its own, an iPhone on the newest iOS
# runtime, boots it with no window, installs the app and launches it with its
# console, which it reads line by line, with no time limit, until cog's start
# line, "INFO: cog <major>.<minor>.<patch>", comes there, where it stops the
# app, or until the app ends. Then it deletes the device, however it ended.
#
#   tests/build/simulator_app.sh <cogtool> <example> <zip>
#
# Fails where the start line never came.
set -euo pipefail

cogtool=$(realpath "$1")
example=$(realpath "$2")
zip=$(realpath "$3")
name=$(basename "$example")
id=com.dvoyni.cog.test.$name
work=$(mktemp -d)
device=
finish() {
  if [ -n "$device" ]; then
    xcrun simctl shutdown "$device" >/dev/null 2>&1 || true
    xcrun simctl delete "$device"
  fi
  rm -rf "$work"
}
trap finish EXIT

# The zip's notices, and the example's files beside its executable.
unzip -q "$zip" -d "$work/cog"
mkdir "$work/files"
find "$example" -mindepth 1 -maxdepth 1 ! -name "$name" -exec cp -R {} "$work/files/" \;
"$cogtool" bundle ios --simulator --out "$work/out" --cog "$work/cog" --name "$name" --id "$id" \
  --version 0.1.0 --files "$work/files" "$example/$name"

# The newest iOS runtime, the one supporting the most devices where two are
# as new, and the newest iPhone it supports, which it lists first.
runtimes=$(xcrun simctl list runtimes -j)
runtime=$(jq -r '[.runtimes[] | select(.platform == "iOS" and .isAvailable)]
  | sort_by((.version | split(".") | map(tonumber)), (.supportedDeviceTypes | length)) | last | .identifier' <<<"$runtimes")
type=$(jq -r --arg runtime "$runtime" '.runtimes[] | select(.identifier == $runtime)
  | [.supportedDeviceTypes[] | select(.productFamily == "iPhone")] | first | .identifier' <<<"$runtimes")
device=$(xcrun simctl create "cog $name $$" "$type" "$runtime")
xcrun simctl bootstatus "$device" -b >/dev/null
xcrun simctl install "$device" "$work/out/$name.app"

# The console ends with the app, which the start line ends.
start='^INFO: cog [0-9]+\.[0-9]+\.[0-9]+$'
started=
while IFS= read -r line; do
  printf '%s\n' "$line"
  if [ -z "$started" ] && [[ $line =~ $start ]]; then
    started=1
    xcrun simctl terminate "$device" "$id" >/dev/null 2>&1 || true
  fi
done < <(xcrun simctl launch --console "$device" "$id" 2>&1)
if [ -z "$started" ]; then
  echo "$name never logged cog's start line in the Simulator" >&2
  exit 1
fi
