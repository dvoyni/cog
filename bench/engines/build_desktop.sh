#!/usr/bin/env bash
# build_desktop.sh <scene> [engine ...]: builds a scene's Linux build for each engine named, or for all, as each engine
# releases a game, into zig-out/bench-engines/desktop/<scene>/<engine>/, each folder what a player would get. Unlike the
# web's, they are built for speed: nothing is left out to make them small but what the engine's own release leaves out.
# BENCH_ENGINES names the folder of the engines' own files, ~/Projects/bench-engines when unset (README.md).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
scene=${1:?a scene, such as sprites}
shift
engines=${BENCH_ENGINES:-$HOME/Projects/bench-engines}
work=$engines/build/$scene-desktop
out=$root/zig-out/bench-engines/desktop/$scene
mkdir -p "$work"
# The files the scene reads, in a folder of their own. In Text and in the small game a font is among them, the same for all
# but Phaser, which draws from a picture of it.
files=$work/files
rm -rf "$files"
mkdir -p "$files"
case $scene in
  empty) cp "$here/assets/sprite.png" "$files/" ;;
  effects) cp "$here/assets/glow.png" "$files/" ;;
  text) ;;
  game) cp "$here"/assets/game/*.png "$files/" ;;
  *) cp "$here/assets/sprites.png" "$files/" ;;
esac
case $scene in text | game) cp "$root/vendor/jetbrains_mono/JetBrainsMono-Latin1.ttf" "$files/font.ttf" ;; esac
# A C compiler that knows C23 and finds the system's libraries.
clang=$(brew --prefix llvm@22)/bin/clang

# The folder of one engine's build, made anew.
start() {
  rm -rf "${out:?}/$1"
  mkdir -p "$out/$1"
}

# Runs a command with what it says kept in a log, whose end is shown where it fails.
quietly() {
  local log=$work/$1.log
  shift
  "$@" >"$log" 2>&1 || { tail -20 "$log"; return 1; }
}

# An engine's folder and, where the scene has one, the folder of the fast way its docs give: <engine>-fast.
ways() {
  echo "$1"
  if [ -d "$here/$scene/$1-fast" ]; then echo "$1-fast"; fi
}

# ReleaseFast, cog's release mode on desktop, linked statically.
build_cog() {
  local way
  (cd "$root" && zig build -Doptimize=ReleaseFast --prefix "$work/cog")
  for way in $(ways cog); do
    start "$way"
    "$clang" -std=c23 -O3 -s -I"$root/include" "$here/$scene/$way/main.c" "$work/cog/lib/libcog.a" -lm -o "$out/$way/game"
    cp "$files"/* "$out/$way/"
  done
}

# raylib's own release for Linux, linked statically.
build_raylib() {
  local way release=$engines/raylib/raylib-6.2_linux_amd64
  for way in $(ways raylib); do
    start "$way"
    "$clang" -std=gnu23 -O3 -s -I"$release/include" "$here/$scene/$way/main.c" "$release/lib/libraylib.a" -lm -lX11 -o "$out/$way/game"
    cp "$files"/* "$out/$way/"
  done
}

# The game's files zipped onto the end of LÖVE's own program, as its docs release a game, beside LÖVE's library and
# those it brings; the system's own are the player's.
build_love() {
  local way
  for way in $(ways love); do
    start "$way"
    rm -rf "$work/$way"
    cp -r "$here/$scene/$way" "$work/$way"
    cp "$files"/* "$work/$way/"
    rm -f "$work/$way.love"
    (cd "$work/$way" && zip -q -9 -r "../$way.love" .)
    cat "$(command -v love)" "$work/$way.love" >"$out/$way/game"
    chmod +x "$out/$way/game"
    ldd "$(command -v love)" | awk '/liblove|libluajit|libSDL2|libopenal|libmodplug|libtheora|libvorbis|libogg|libmpg123|libfreetype/ {print $3}' |
      xargs -I{} cp -L {} "$out/$way/"
  done
}

build_ebiten() {
  local way
  for way in $(ways ebiten); do
    start "$way"
    rm -rf "$work/$way"
    cp -r "$here/$scene/ebiten" "$work/$way"
    cp -r "$here/$scene/$way/." "$work/$way/"
    cp "$files"/* "$work/$way/"
    (cd "$work/$way" && quietly "$way" go build -trimpath -ldflags "-s -w" -o "$out/$way/game" .)
  done
}

# The profile for speed (Cargo.toml).
build_bevy() {
  local way
  for way in $(ways bevy); do
    start "$way"
    mkdir -p "$work/$way-source"
    cp -r "$here/$scene/bevy/." "$work/$way-source/"
    cp -r "$here/$scene/$way/." "$work/$way-source/"
    (cd "$work/$way-source" && PATH="$(brew --prefix rustup)/bin:$PATH" CARGO_TARGET_DIR="$work/bevy" \
      quietly "$way" cargo build --profile desktop)
    cp "$work/bevy/desktop/game" "$out/$way/"
    find "$here/$scene/bevy" "$here/$scene/$way" -name '*.wesl' -exec cp {} "$out/$way/" \;
    cp "$files"/* "$out/$way/"
  done
}

# Godot's own release template.
build_godot() {
  local way
  for way in $(ways godot); do
    start "$way"
    rm -rf "$work/$way"
    cp -r "$here/$scene/godot" "$work/$way"
    cp -r "$here/$scene/$way/." "$work/$way/"
    cp "$files"/* "$work/$way/"
    cd "$work/$way"
    # The web's template, which its preset names, is not here.
    sed -i 's/^custom_template.*//' export_presets.cfg
    quietly godot-import godot --headless --import
    quietly godot godot --headless --export-release Linux "$out/$way/game"
  done
}

build_defold() {
  start defold
  rm -rf "$work/defold"
  cp -r "$here/$scene/defold" "$work/defold"
  cp "$files"/* "$work/defold/main/"
  # Its atlases are made of files.
  if [ "$scene" = game ]; then cp -r "$here/assets/game/hud" "$work/defold/main/"; fi
  cd "$work/defold"
  # The whole engine, as Defold gives it: what the web's leaves out is named for the web alone.
  sed -i '/^\[native_extension\]/,/^$/d' game.project
  rm game.appmanifest
  quietly defold java -jar "$engines/defold/bob.jar" --platform x86_64-linux --architectures x86_64-linux --archive \
    --variant release --bundle-output bundle resolve distclean build bundle
  cp -r bundle/*/. "$out/defold/"
}

if [ $# -eq 0 ]; then set -- cog raylib love ebiten bevy godot defold; fi
for engine in "$@"; do
  echo "$scene: $engine"
  ("build_$engine")
done
