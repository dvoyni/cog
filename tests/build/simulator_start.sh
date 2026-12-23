#!/usr/bin/env bash
# CI (architecture.md, Testing): <app>, a bundled Simulator app, starts in a
# Simulator device of the script's own, an iPhone on the newest iOS runtime,
# booted with no window. The app is installed and launched with its console,
# which the script reads line by line, with no time limit, until a line that
# matches <line>, an extended regular expression, comes there, where it stops
# the app, or until the app ends. Then it deletes the device, however it ended.
#
#   tests/build/simulator_start.sh <app> <line>
#
# Fails where no such line came.
set -euo pipefail

app=$(realpath "$1")
awaited=$2
name=$(basename "$app" .app)
id=$(plutil -extract CFBundleIdentifier raw "$app/Info.plist")
device=
finish() {
  if [ -n "$device" ]; then
    xcrun simctl shutdown "$device" >/dev/null 2>&1 || true
    xcrun simctl delete "$device"
  fi
}
trap finish EXIT

# The newest iOS runtime, the one supporting the most devices where two are
# as new, and the newest iPhone it supports, which it lists first.
runtimes=$(xcrun simctl list runtimes -j)
runtime=$(jq -r '[.runtimes[] | select(.platform == "iOS" and .isAvailable)]
  | sort_by((.version | split(".") | map(tonumber)), (.supportedDeviceTypes | length)) | last | .identifier' <<<"$runtimes")
type=$(jq -r --arg runtime "$runtime" '.runtimes[] | select(.identifier == $runtime)
  | [.supportedDeviceTypes[] | select(.productFamily == "iPhone")] | first | .identifier' <<<"$runtimes")
device=$(xcrun simctl create "cog $name $$" "$type" "$runtime")
xcrun simctl bootstatus "$device" -b >/dev/null
xcrun simctl install "$device" "$app"

# The console ends with the app, which the awaited line ends.
came=
while IFS= read -r line; do
  printf '%s\n' "$line"
  if [ -z "$came" ] && [[ $line =~ $awaited ]]; then
    came=1
    xcrun simctl terminate "$device" "$id" >/dev/null 2>&1 || true
  fi
done < <(xcrun simctl launch --console "$device" "$id" 2>&1)
if [ -z "$came" ]; then
  echo "$name never logged a line matching $awaited in the Simulator" >&2
  exit 1
fi
