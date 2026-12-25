#!/usr/bin/env bash
# build_web.sh <scene> [engine ...]: builds a scene's web build for each engine named, or for all, as small as the
# engine's own docs lead to with its source unpatched, into zig-out/bench-engines/web/<scene>/<engine>/, each folder what
# a server would hold. A scene is a folder beside this file, empty/ the smallest, holding a folder for each engine: its
# source, its page and the options its build takes for that scene. What is done for each engine stands here beside it.
# BENCH_ENGINES names the folder of the engines' own files, ~/Projects/bench-engines when unset (README.md).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
scene=${1:?a scene, such as empty}
shift
engines=${BENCH_ENGINES:-$HOME/Projects/bench-engines}
work=$engines/build/$scene
out=$root/zig-out/bench-engines/web/$scene
mkdir -p "$work"

# The folder of one engine's build, made anew: start <folder> [its page] [the picture, where the page fetches it].
start() {
  rm -rf "${out:?}/$1"
  mkdir -p "$out/$1"
  if [ -n "${2:-}" ]; then cp "$here/$scene/$2" "$out/$1/index.html"; fi
  if [ -n "${3:-}" ]; then cp "$here/assets/sprite.png" "$out/$1/"; fi
}

# Runs a command with what it says kept in a log, whose end is shown where it fails.
quietly() {
  local log=$work/$1.log
  shift
  "$@" >"$log" 2>&1 || { tail -20 "$log"; return 1; }
}

# ReleaseSmall, cog's release mode on the web, and the plugins and decoders the scene registers alone.
build_cog() {
  start cog cog/index.html fetched
  (cd "$root" && zig build -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall --prefix "$work/cog")
  zig cc -target wasm32-wasi -mexec-model=reactor -std=c23 -Os -s -I"$root/include" "$here/$scene/cog/main.c" \
    "$work/cog/lib/libcog.a" -o "$out/cog/game.wasm"
  cp "$work/cog/lib/cog.js" "$out/cog/"
}

# A library of the modules and formats in make_options alone, by raylib's own switches, then Emscripten's for size.
build_raylib() {
  start raylib
  local options
  mapfile -t options <"$here/$scene/raylib/make_options"
  rm -rf "$work/raylib"
  mkdir -p "$work/raylib"
  # Without what an earlier build left in it.
  git -C "$engines/raylib/src" archive HEAD src | tar x -C "$work/raylib"
  quietly raylib-library make -j8 -C "$work/raylib/src" PLATFORM=PLATFORM_WEB GRAPHICS=GRAPHICS_API_OPENGL_ES3 \
    CUSTOM_CFLAGS="-Oz -flto" "${options[@]}"
  cd "$here/assets"
  quietly raylib emcc -Oz -flto --closure 1 "$here/$scene/raylib/main.c" -I"$work/raylib/src" \
    "$work/raylib/src/libraylib.web.a" -DPLATFORM_WEB -sUSE_GLFW=3 -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 \
    -sENVIRONMENT=web -sMALLOC=emmalloc --preload-file sprite.png --shell-file "$here/$scene/raylib/shell.html" \
    -o "$out/raylib/index.html"
}

# Ebitengine's docs have nothing on size, so Go's own flags alone, which leave out the symbols and the paths.
build_ebiten() {
  start ebiten ebiten/index.html
  rm -rf "$work/ebiten"
  cp -r "$here/$scene/ebiten" "$work/ebiten"
  cp "$here/assets/sprite.png" "$work/ebiten/"
  cd "$work/ebiten"
  GOOS=js GOARCH=wasm go build -trimpath -ldflags "-s -w" -o "$out/ebiten/game.wasm" .
  cp "$(go env GOROOT)/lib/wasm/wasm_exec.js" "$out/ebiten/"
}

# The parts of Bevy the scene uses and its size profile (Cargo.toml), then wasm-bindgen and wasm-opt, as its docs say,
# once for each renderer.
build_bevy() {
  local renderer path
  path="$(brew --prefix rustup 2>/dev/null)/bin:$PATH"
  for renderer in webgpu webgl2; do
    start "bevy-$renderer" bevy/index.html fetched
    (cd "$here/$scene/bevy" && PATH=$path CARGO_TARGET_DIR="$work/bevy-$renderer" quietly "bevy-$renderer" cargo build \
      --release --target wasm32-unknown-unknown --features "$renderer") &
  done
  wait -n && wait -n
  for renderer in webgpu webgl2; do
    wasm-bindgen --target web --no-typescript --out-dir "$out/bevy-$renderer" --out-name game \
      "$work/bevy-$renderer/wasm32-unknown-unknown/release/game.wasm"
    wasm-opt -Oz "$out/bevy-$renderer/game_bg.wasm" -o "$out/bevy-$renderer/game_bg.wasm"
  done
}

# A web template of Godot's own of the parts in scons_options alone, as its "Optimizing for size" says.
build_godot() {
  start godot
  local options
  mapfile -t options <"$here/$scene/godot/scons_options"
  # Godot looks for Closure beside Emscripten's own emcc, which Homebrew keeps elsewhere.
  (cd "$engines/godot/src" && PATH="$(brew --prefix emscripten)/libexec:$PATH" quietly godot-template scons -j16 \
    platform=web target=template_release production=yes optimize=size_extra lto=full threads=no deprecated=no \
    javascript_eval=no use_closure_compiler=yes minizip=no brotli=no modules_enabled_by_default=no "${options[@]}")
  rm -rf "$work/godot"
  cp -r "$here/$scene/godot" "$work/godot"
  cp "$here/assets/sprite.png" "$work/godot/"
  cp "$engines/godot/src/bin/godot.web.template_release.wasm32.nothreads.zip" "$work/godot/web.zip"
  cd "$work/godot"
  quietly godot-import godot --headless --import
  quietly godot godot --headless --export-release Web "$out/godot/index.html"
}

# The engine without the parts game.appmanifest names, which Defold's own server builds, the default of its tools.
build_defold() {
  start defold
  rm -rf "$work/defold"
  cp -r "$here/$scene/defold" "$work/defold"
  cp "$here/assets/sprite.png" "$work/defold/main/"
  cd "$work/defold"
  quietly defold java -jar "$engines/defold/bob.jar" --platform wasm-web --architectures wasm-web --archive \
    --variant release --bundle-output bundle resolve distclean build bundle
  cp -r bundle/*/. "$out/defold/"
}

# The packages of PixiJS and Phaser, at the versions package.json names, and their bundlers.
npm_packages() {
  mkdir -p "$engines/build/npm"
  cp "$here/package.json" "$here/package-lock.json" "$engines/build/npm/" 2>/dev/null || cp "$here/package.json" "$engines/build/npm/"
  cp "$here/pixi.vite.js" "$engines/build/npm/pixi.vite.js" # beside the packages, where Vite looks for its own
  (cd "$engines/build/npm" && quietly npm npm install --no-audit --no-fund)
}

# PixiJS' custom build: its extensions left out, bundled and minified, once for each renderer.
build_pixi() {
  npm_packages
  local renderer
  for renderer in webgpu webgl2; do
    start "pixi-$renderer" pixi/index.html fetched
    quietly "pixi-$renderer" env ENTRY="$here/$scene/pixi/main.js" OUT="$out/pixi-$renderer" \
      MODULES="$engines/build/npm/node_modules" RENDERER_FILE="$here/$scene/pixi/renderer.$renderer.js" \
      "$engines/build/npm/node_modules/.bin/vite" build --config "$engines/build/npm/pixi.vite.js"
  done
}

# Phaser's custom build: the parts phaser.js requires, by the webpack config its own is made with.
build_phaser() {
  npm_packages
  start phaser phaser/index.html fetched
  quietly phaser env NODE_PATH="$engines/build/npm/node_modules" "$engines/build/npm/node_modules/.bin/webpack" \
    --config "$here/phaser.webpack.js" --env entry="$here/$scene/phaser/main.js" --env out="$out/phaser" \
    --env modules="$engines/build/npm/node_modules"
}

if [ $# -eq 0 ]; then set -- cog raylib ebiten bevy godot defold pixi phaser; fi
for engine in "$@"; do
  echo "$scene: $engine"
  ("build_$engine")
done
