#!/bin/sh
# Rebuilds losslayer.so, the Vulkan layer wgpunative's device loss test loads,
# for Linux x64 from any system with zig and curl: it fetches the Vulkan
# headers it compiles against, checking their archive's SHA-256, into a
# temporary folder, and cross-compiles losslayer.c beside this script.
#
#   sh plugins/wgpunative/testdata/losslayer/build.sh
set -eu

headers_version=v1.3.296
headers_sha256=e204e0b3c19f622d197df945737f5db913d6621830999b8578d34e80a7c90585

here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

curl -fsSL -o "$work/headers.tar.gz" \
  "https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/$headers_version.tar.gz"
echo "$headers_sha256  $work/headers.tar.gz" | shasum -a 256 -c - >/dev/null
tar -xzf "$work/headers.tar.gz" -C "$work"

zig cc -target x86_64-linux-gnu.2.17 -shared -fPIC -O2 -fvisibility=hidden -s \
  -Wl,--build-id=none -I "$work/Vulkan-Headers-${headers_version#v}/include" \
  -o "$here/losslayer.so" "$here/losslayer.c"
