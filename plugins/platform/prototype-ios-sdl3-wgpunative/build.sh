#!/bin/sh
# PROTOTYPE, throwaway: builds the iOS spike of cog#1182 into an .app.
#
#   build.sh <sim|device> <SDL3.xcframework> <wgpu-native release dir> <out dir> [forceload|plain|stripped]
#
# sim builds for the arm64 iOS Simulator and signs ad hoc; device builds for
# iphoneos and signs with $SIGN_IDENTITY (ad hoc if unset, which a device refuses).
# forceload (the default) links libwgpu_native.a whole with -force_load; plain
# links it as an ordinary archive, which keeps only what something references;
# stripped is forceload with -dead_strip, as Xcode links an app, keeping the
# wgpu* exports with -exported_symbol.
set -eu

target=$1 xcf=$2 wgpu=$3 out=$4 mode=${5:-forceload}
here=$(cd "$(dirname "$0")" && pwd)
minos=15.0

case $target in
sim)
	sdk=iphonesimulator triple=arm64-apple-ios$minos-simulator slice=ios-arm64_x86_64-simulator platform=iPhoneSimulator ;;
device)
	sdk=iphoneos triple=arm64-apple-ios$minos slice=ios-arm64 platform=iPhoneOS ;;
*)
	echo "target must be sim or device" >&2; exit 2 ;;
esac

sysroot=$(xcrun --sdk $sdk --show-sdk-path)
clang=$(xcrun --sdk $sdk --find clang)
app=$out/Spike.app
mkdir -p "$out"
rm -rf "$app"
mkdir -p "$app/Frameworks"

# 1. The Go c-archive, with the SDK's clang as cgo's compiler.
(cd "$here" && GOOS=ios GOARCH=arm64 CGO_ENABLED=1 \
	CC="$clang -isysroot $sysroot -target $triple" \
	CGO_CFLAGS="-isysroot $sysroot -target $triple" \
	CGO_LDFLAGS="-isysroot $sysroot -target $triple" \
	go build -buildmode=c-archive -o "$out/libspike.a" .)

# 2. The executable: the C main, the Go archive, SDL3.framework and wgpu-native.
case $mode in
forceload) wgpulink="-Wl,-force_load,$wgpu/lib/libwgpu_native.a" ;;
plain) wgpulink="$wgpu/lib/libwgpu_native.a" ;;
stripped) wgpulink="-Wl,-force_load,$wgpu/lib/libwgpu_native.a -Wl,-dead_strip -Wl,-exported_symbol,_wgpu*" ;;
*) echo "mode must be forceload, plain or stripped" >&2; exit 2 ;;
esac
"$clang" -isysroot "$sysroot" -target $triple -O2 \
	-o "$app/Spike" "$here/app/main.c" "$out/libspike.a" \
	-F "$xcf/$slice" -framework SDL3 \
	$wgpulink \
	-framework Metal -framework QuartzCore -framework UIKit -framework Foundation \
	-framework CoreFoundation -framework Security -lobjc -liconv -lresolv \
	-Wl,-rpath,@executable_path/Frameworks

# 3. The bundle: Info.plist, and SDL3.framework embedded.
sed -e "s/@PLATFORM@/$platform/" -e "s/@MINOS@/$minos/" "$here/app/Info.plist.in" >"$app/Info.plist"
plutil -convert binary1 "$app/Info.plist"
printf 'APPL????' >"$app/PkgInfo"
cp -R "$xcf/$slice/SDL3.framework" "$app/Frameworks/"
rm -rf "$app/Frameworks/SDL3.framework/Headers" "$app/Frameworks/SDL3.framework/Modules" "$app/Frameworks/SDL3.framework/CMake"

# 4. Signing: the framework first, then the app.
identity=${SIGN_IDENTITY:--}
codesign --force --sign "$identity" --timestamp=none "$app/Frameworks/SDL3.framework"
codesign --force --sign "$identity" --timestamp=none "$app"
echo "built $app"
