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
# The picture the scene reads.
picture=$here/assets/$(case $scene in empty) echo sprite.png ;; effects) echo glow.png ;; *) echo sprites.png ;; esac)
out=$root/zig-out/bench-engines/web/$scene
mkdir -p "$work"

# The folder of one engine's build, made anew: start <folder> [its page] [the picture, where the page fetches it].
start() {
  rm -rf "${out:?}/$1"
  mkdir -p "$out/$1"
  if [ -n "${2:-}" ]; then cp "$here/$scene/$2" "$out/$1/index.html"; fi
  if [ -n "${3:-}" ]; then cp "$picture" "$out/$1/"; fi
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

# ReleaseSmall, cog's release mode on the web, and the plugins and decoders the scene registers alone.
build_cog() {
  local way
  (cd "$root" && zig build -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall --prefix "$work/cog")
  for way in $(ways cog); do
    start "$way" cog/index.html fetched
    zig cc -target wasm32-wasi -mexec-model=reactor -std=c23 -Os -s -I"$root/include" "$here/$scene/$way/main.c" \
      "$work/cog/lib/libcog.a" -o "$out/$way/game.wasm"
    cp "$work/cog/lib/cog.js" "$out/$way/"
  done
}

# cog again, its C compiled with -Oz, and that with wasm-opt over the game, as cog may be built one day: a copy of the
# tree with the flag added.
build_cog_smaller() {
  start cog-oz cog/index.html fetched
  start cog-oz-wasm-opt cog/index.html fetched
  rm -rf "$work/cog-oz"
  mkdir -p "$work/cog-oz"
  git -C "$root" archive HEAD | tar x -C "$work/cog-oz"
  cd "$work/cog-oz"
  sed -i 's/^const c_flags = \[_\]\[\]const u8{ /&"-Oz", /' build.zig
  grep -q '^const c_flags.*"-Oz"' build.zig
  zig build -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall --prefix out
  zig cc -target wasm32-wasi -mexec-model=reactor -std=c23 -Os -s -Iinclude "$here/$scene/cog/main.c" out/lib/libcog.a \
    -o "$out/cog-oz/game.wasm"
  # The features Zig's wasm uses, which a stripped module no longer names.
  wasm-opt -Oz --enable-simd --enable-bulk-memory --enable-bulk-memory-opt --enable-sign-ext --enable-nontrapping-float-to-int \
    --enable-mutable-globals --enable-multivalue --enable-reference-types --enable-extended-const \
    "$out/cog-oz/game.wasm" -o "$out/cog-oz-wasm-opt/game.wasm"
  cp out/lib/cog.js "$out/cog-oz/"
  cp out/lib/cog.js "$out/cog-oz-wasm-opt/"
}

# A library of the modules and formats in make_options alone, by raylib's own switches, then Emscripten's for size.
build_raylib() {
  local options way
  mapfile -t options <"$here/$scene/raylib/make_options"
  local emcc_options
  mapfile -t emcc_options <"$here/$scene/raylib/emcc_options"
  rm -rf "$work/raylib"
  mkdir -p "$work/raylib"
  # Without what an earlier build left in it.
  git -C "$engines/raylib/src" archive HEAD src | tar x -C "$work/raylib"
  quietly raylib-library make -j8 -C "$work/raylib/src" PLATFORM=PLATFORM_WEB GRAPHICS=GRAPHICS_API_OPENGL_ES3 \
    CUSTOM_CFLAGS="-Oz -flto" "${options[@]}"
  cd "$here/assets"
  for way in $(ways raylib); do
    start "$way"
    quietly "$way" emcc -Oz -flto --closure 1 "$here/$scene/$way/main.c" -I"$work/raylib/src" \
      "$work/raylib/src/libraylib.web.a" -DPLATFORM_WEB -sUSE_GLFW=3 -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 \
      -sENVIRONMENT=web -sMALLOC=emmalloc "${emcc_options[@]}" --preload-file "$(basename "$picture")" \
      --shell-file "$here/$scene/raylib/shell.html" -o "$out/$way/index.html"
  done
}

# Ebitengine's docs have nothing on size, so Go's own flags alone, which leave out the symbols and the paths.
build_ebiten() {
  local way
  for way in $(ways ebiten); do
    start "$way" ebiten/index.html
    rm -rf "$work/$way"
    cp -r "$here/$scene/ebiten" "$work/$way"
    cp -r "$here/$scene/$way/." "$work/$way/"
    cp "$picture" "$work/$way/"
    cd "$work/$way"
    GOOS=js GOARCH=wasm go build -trimpath -ldflags "-s -w" -o "$out/$way/game.wasm" .
    cp "$(go env GOROOT)/lib/wasm/wasm_exec.js" "$out/$way/"
  done
}

# The parts of Bevy the scene uses and its size profile (Cargo.toml), then wasm-bindgen and wasm-opt, as its docs say,
# once for each renderer, and its fast way for WebGPU alone, whose storage buffers it needs.
build_bevy() {
  local renderer path build way builds="bevy-webgpu bevy-webgl2"
  path="$(brew --prefix rustup 2>/dev/null)/bin:$PATH"
  if [ -d "$here/$scene/bevy-fast" ]; then builds+=" bevy-fast-webgpu"; fi
  for build in $builds; do
    renderer=${build##*-}
    way=${build%-*}
    start "$build" bevy/index.html fetched
    mkdir -p "$work/$build-source"
    cp -r "$here/$scene/bevy/." "$work/$build-source/"
    cp -r "$here/$scene/$way/." "$work/$build-source/"
    find "$here/$scene/bevy" "$here/$scene/$way" -name '*.wesl' -exec cp {} "$out/$build/" \;
    (cd "$work/$build-source" && PATH=$path CARGO_TARGET_DIR="$work/$build" quietly "$build" cargo build \
      --release --target wasm32-unknown-unknown --features "$renderer") &
  done
  for build in $builds; do wait -n; done
  for build in $builds; do
    wasm-bindgen --target web --no-typescript --out-dir "$out/$build" --out-name game \
      "$work/$build/wasm32-unknown-unknown/release/game.wasm"
    wasm-opt -Oz "$out/$build/game_bg.wasm" -o "$out/$build/game_bg.wasm"
  done
}

# A web template of Godot's own of the parts in scons_options alone, as its "Optimizing for size" says.
build_godot() {
  local options
  mapfile -t options <"$here/$scene/godot/scons_options"
  # Godot looks for Closure beside Emscripten's own emcc, which Homebrew keeps elsewhere.
  (cd "$engines/godot/src" && PATH="$(brew --prefix emscripten)/libexec:$PATH" quietly godot-template scons -j16 \
    platform=web target=template_release production=yes optimize=size_extra lto=full threads=no deprecated=no \
    javascript_eval=no use_closure_compiler=yes minizip=no brotli=no modules_enabled_by_default=no "${options[@]}")
  local way
  for way in $(ways godot); do
    start "$way"
    rm -rf "$work/$way"
    cp -r "$here/$scene/godot" "$work/$way"
    cp -r "$here/$scene/$way/." "$work/$way/"
    cp "$picture" "$work/$way/"
    cp "$engines/godot/src/bin/godot.web.template_release.wasm32.nothreads.zip" "$work/$way/web.zip"
    cd "$work/$way"
    quietly godot-import godot --headless --import
    quietly godot godot --headless --export-release Web "$out/$way/index.html"
  done
}

# The engine without the parts game.appmanifest names, which Defold's own server builds, the default of its tools.
build_defold() {
  start defold
  rm -rf "$work/defold"
  cp -r "$here/$scene/defold" "$work/defold"
  cp "$picture" "$work/defold/main/"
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
  local renderer way
  for way in $(ways pixi); do
    for renderer in webgpu webgl2; do
      start "$way-$renderer" pixi/index.html fetched
      quietly "$way-$renderer" env ENTRY="$here/$scene/$way/main.js" OUT="$out/$way-$renderer" \
        MODULES="$engines/build/npm/node_modules" RENDERER_FILE="$here/$scene/pixi/renderer.$renderer.js" \
        "$engines/build/npm/node_modules/.bin/vite" build --config "$engines/build/npm/pixi.vite.js"
    done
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

if [ $# -eq 0 ]; then set -- cog cog_smaller raylib ebiten bevy godot defold pixi phaser; fi
for engine in "$@"; do
  echo "$scene: $engine"
  ("build_$engine")
done
