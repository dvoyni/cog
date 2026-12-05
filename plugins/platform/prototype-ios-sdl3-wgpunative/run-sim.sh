#!/bin/sh
# PROTOTYPE, throwaway: runs the iOS spike of cog#1182 on a booted Simulator.
#
#   run-sim.sh <simulator udid> <Spike.app> <out dir> [KEY=VALUE env for the app...]
#
# Installs and launches the app with its stdout on the console, lets it run 15 s,
# backgrounds it by launching Settings and brings it back by launching it again,
# twice, taking a screenshot of the Simulator's screen at each step.
set -eu
udid=$1 app=$2 out=$3
shift 3
mkdir -p "$out"
for kv in "$@"; do export "SIMCTL_CHILD_$kv"; done
id=com.dvoyni.cog.iosspike
mark() { echo "[harness $(date +%T)] $1" | tee -a "$out/marks.log"; }
: >"$out/marks.log"
xcrun simctl install "$udid" "$app"
xcrun simctl launch --console-pty --terminate-running-process "$udid" $id >"$out/console.log" 2>&1 &
console=$!
until grep -q SpikeMain "$out/console.log" 2>/dev/null; do sleep 0.2; done
mark "launched"
sleep 15
mark "screenshot 1"; xcrun simctl io "$udid" screenshot "$out/1-foreground.png" >/dev/null 2>&1
for i in 1 2; do
	mark "background $i: launching com.apple.Preferences"; xcrun simctl launch "$udid" com.apple.Preferences >/dev/null
	sleep 8
	xcrun simctl io "$udid" screenshot "$out/$((i * 2))-background$i.png" >/dev/null 2>&1
	mark "foreground $i: launching $id again"; xcrun simctl launch "$udid" $id >/dev/null
	sleep 8
	xcrun simctl io "$udid" screenshot "$out/$((i * 2 + 1))-foreground$i.png" >/dev/null 2>&1
done
mark "terminating"
xcrun simctl terminate "$udid" $id || true
sleep 1
kill $console 2>/dev/null || true
