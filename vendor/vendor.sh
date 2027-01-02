#!/usr/bin/env bash
# Rewrites vendor/ from the pinned upstreams below, so that running it again
# on an unchanged pin leaves `git status` clean. Each folder gets its
# upstream's files, its licence and a VERSION file naming where they came from.
#
# Needs bash, curl, tar, unzip, patch, shasum, python3, and a C compiler with
# expat's headers and library for wayland-scanner (a Mac has both with Xcode; on
# Debian, libexpat1-dev). Every download goes into an empty directory of its
# own under a temporary one, which is removed at the end.

set -euo pipefail

MINIAUDIO_REV=877ea4a7c2601c7b0f2a44e83dfac42e6470fea6 # 0.11.26
STB_REV=21866938dc8288aec83f31bb02e655a0d3847cd7 # stb_image 2.34, stb_truetype 1.28, stb_vorbis 1.25, stb_image_write 1.19
STB_IMAGE_RESIZE_REV=a4f303e34a92d1410d510cbe85a1781ce4b8c9fd # stb_image_resize2 2.51

LIBWEBP_VERSION=1.6.0
LIBWEBP_TAR_SHA256=e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564

LIBOPUS_VERSION=1.6.1
LIBOPUS_TAR_SHA256=6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1

MESHOPTIMIZER_REV=9e1f07b159d3cb777f1c67ed31fc11fd117986f4 # v1.3

# One of the fork's non-Windows zips: the Windows ones have CRLF line ends.
WGPU_RELEASE=v29.0.1.1-cog.5
WGPU_ZIP=wgpu-macos-aarch64-release.zip
WGPU_ZIP_SHA256=21e456cb208f1a52887c52c6f3d8796d11819b71e479f1cc2a8ee125e3cdce68
WGPU_NATIVE_REV=6ae1cdfe2cb4482c00ac758f1e609f21ec09a8a7 # the release's commit, for the licences
WEBGPU_HEADERS_REV=673658bc2bd70ec39fc55ebe6bb0173cf6d0a603 # wgpu-native's ffi/webgpu-headers there

LIBX11_REV=b8d5a7046a98a244ee8ca3c9c07fd617c800dde2 # libX11-1.8.14
XORGPROTO_REV=6d3907b6d5dc4aa7d7ee6ee5d7d8714e7466630b # xorgproto-2026.1
LIBXEXT_REV=2a694ba264ccdb205909909abfe8b136f9156ebe # libXext-1.3.7
LIBXCURSOR_REV=8ae6cf61b18ecddf26f72a07bbfbd1ea9f022c36 # libXcursor-1.2.3
LIBXFIXES_REV=70d5b0e37f8a759f3dbc218f22954347ceed094a # libXfixes-6.0.2
LIBXI_REV=9ea632ab9dce9ad6630ef7db9d1850ea3d0a2419 # libXi-1.8.4
LIBXRANDR_REV=540c3ceef2be3e513b18002a858c7a9591dd749a # libXrandr-1.5.5
LIBXRENDER_REV=f30d654658ebf17d41141ed3ec2abf607d8a512e # libXrender-0.9.13
LIBXSCRNSAVER_REV=60c957ba8a727d01b376da0142aef7e18aa86fe1 # libXScrnSaver-1.2.5
LIBXTST_REV=b95aac652cd77f66c4b472aa840b30c337b77715 # libXtst-1.2.6
XKBCOMMON_REV=0d62b9dd1598fae61c7432501ee038446a4f9cf8 # xkbcommon-1.13.3
WAYLAND_VERSION=1.26.0
WAYLAND_REV=87cc8a8728a923fc57938faa81ba0e74f34ecdc7 # 1.26.0
WAYLAND_PROTOCOLS_REV=3eab2dccf4bfdd85c16d312a6c8c8fbc2a6e73a8 # 1.50
LIBDECOR_REV=149c6f0b05663aaa69fdf7f94be2483776d1a311 # 0.2.5

GAMECONTROLLERDB_REV=7593c5fe37f730b9a0dba7f60e1cb2d22ee6e4de

JETBRAINS_MONO_RELEASE=v2.304
JETBRAINS_MONO_ZIP_SHA256=6f6376c6ed2960ea8a963cd7387ec9d76e3f629125bc33d1fdcd7eb7012f7bbf
FONTTOOLS_WHEEL=fonttools-4.69.1-py3-none-any.whl
FONTTOOLS_WHEEL_SHA256=20e9dfac71694d9eeae48bb53c877bdf43b914794d69a769940728a1929cc835

# The test fonts, for tests alone.
PROGGY_REV=139ec08a38096161291792313ef5803fc4f0e37b
PROGGY_CLEAN_SHA256=527d2a443ce051f93f7e77b855609722b8cb220a9f104b4aa037be5c90b71324
NOTO_CJK_REV=523d033d6cb47f4a80c58a35753646f5c3608a78 # Sans2.004
NOTO_SANS_SC_SHA256=faa6c9df652116dde789d351359f3d7e5d2285a2b2a1f04a2d7244df706d5ea9
GOOGLE_FONTS_REV=8b0a1d0f5983c89bc2b93f1b5fb55f9e252744b5
NOTO_SANS_SYMBOLS2_SHA256=7d5fb73b7ca67a6798101741f5d280a3d016a56a197afcd4199dbb57b4b82a21
LATO_SHA256=d636e4683231f931eda222d588e944d082bfd3bdba02f928bee461c0f185b251

VENDOR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

# get URL FILE: downloads URL to FILE, making FILE's directory.
get() {
	mkdir -p "$(dirname "$2")"
	curl -sSfL "$1" -o "$2"
}

# text URL FILE: downloads the text file at URL to FILE with LF line ends,
# so that a checkout matches what this script writes whatever git's autocrlf.
text() {
	get "$1" "$2.crlf"
	tr -d '\r' < "$2.crlf" > "$2"
	rm "$2.crlf"
}

# raw BASE DEST PATH...: copies the text file at BASE/PATH into DEST, for each PATH.
raw() {
	local base=$1 dest=$2 path
	shift 2
	for path in "$@"; do
		text "$base/$path" "$dest/$(basename "$path")"
	done
}

# github REPO REV DEST PATH...: copies each PATH of REPO at REV into DEST.
github() { raw "https://raw.githubusercontent.com/$1/$2" "${@:3}"; }

# gitlab REPO REV DEST PATH...: the same for freedesktop.org's GitLab.
gitlab() { raw "https://gitlab.freedesktop.org/$1/-/raw/$2" "${@:3}"; }

# checksum FILE SHA256: stops unless FILE has that SHA-256.
checksum() {
	echo "$2  $1" | shasum -a 256 -c --status || { echo "$1: SHA-256 is not $2" >&2; exit 1; }
}

# fresh NAME: empties vendor/NAME and prints its path.
fresh() {
	rm -rf "${VENDOR:?}/$1"
	mkdir -p "$VENDOR/$1"
	echo "$VENDOR/$1"
}

miniaudio() {
	local d
	d=$(fresh miniaudio)
	github mackron/miniaudio $MINIAUDIO_REV "$TMP/miniaudio" miniaudio.h LICENSE
	cp "$TMP/miniaudio/LICENSE" "$d/"
	# MA_API static gives every other symbol internal linkage, but not this one variable.
	local lock='ma_atomic_spinlock ma_atomic_global_lock;'
	if [ "$(grep -c -x "$lock" "$TMP/miniaudio/miniaudio.h")" != 1 ]; then
		echo "miniaudio.h: '$lock' is not there once" >&2
		exit 1
	fi
	sed "s/^$lock\$/static $lock/" "$TMP/miniaudio/miniaudio.h" > "$d/miniaudio.h"
	cat > "$d/VERSION" <<- EOF
		miniaudio 0.11.26, with its MP3 and WAV decoders
		https://github.com/mackron/miniaudio commit $MINIAUDIO_REV
		Changed by vendor/vendor.sh: ma_atomic_global_lock is static, since MA_API static leaves it global.
	EOF
}

stb() {
	local d
	d=$(fresh stb)
	github nothings/stb $STB_REV "$d" stb_image.h stb_image_write.h stb_truetype.h stb_vorbis.c LICENSE
	# A progressive JPEG's scan ends at a marker, which the decoder reads up to 32 bits ahead. It left out every block
	# after that, though those bits still held blocks, so a scan could lose its last ones, and the next scan, which
	# refines them, went wrong or was refused. It decodes them until the bits read before the marker are used up.
	patch --quiet --fuzz=0 "$d/stb_image.h" <<- 'EOF'
		--- stb_image.h
		+++ stb_image.h
		@@ -2049,2 +2049,3 @@
		    int            code_bits;   // number of valid bits
		+   int            pad_bits;    // how many of them, the last, are zeros added past the marker
		    unsigned char  marker;      // marker seen while filling entropy buffer
		@@ -2147,2 +2148,3 @@
		       unsigned int b = j->nomore ? 0 : stbi__get8(j->s);
		+      if (j->nomore) j->pad_bits = (j->pad_bits < j->code_bits ? j->pad_bits : j->code_bits) + 8;
		       if (b == 0xff) {
		@@ -3008,2 +3010,3 @@
		    j->nomore = 0;
		+   j->pad_bits = 0;
		    j->img_comp[0].dc_pred = j->img_comp[1].dc_pred = j->img_comp[2].dc_pred = j->img_comp[3].dc_pred = 0;
		@@ -3090,5 +3093,5 @@
		                short *data = z->img_comp[n].coeff + 64 * (i + j * z->img_comp[n].coeff_w);
		-               // if we're out of data, just skip decoding this MCU
		+               // if we're out of data, the bits read before the marker included, just skip decoding this MCU
		                // progressive coeffs got initialized at setup so this is fine
		-               if (!z->nomore) {
		+               if (!z->nomore || z->code_bits > z->pad_bits) {
		                   if (z->spec_start == 0) {
	EOF
	cat > "$d/VERSION" <<- EOF
		stb_image 2.34, stb_image_write 1.19, stb_truetype 1.28 and stb_vorbis 1.25
		https://github.com/nothings/stb commit $STB_REV
		Changed by vendor/vendor.sh: stb_image decodes a progressive JPEG's blocks whose bits it read before a scan's end marker, which it left out.
	EOF

	d=$(fresh stb_image_resize2)
	github nothings/stb_image_resize $STB_IMAGE_RESIZE_REV "$d" stb_image_resize2.h LICENSE
	cat > "$d/VERSION" <<- EOF
		stb_image_resize2 2.51
		https://github.com/nothings/stb_image_resize commit $STB_IMAGE_RESIZE_REV
	EOF
}

# The decoder's files alone, as libwebp's Makefile.am lists them for libwebpdecoder, but for its incremental decoder and
# the files for MIPS, SSE4.1 and AVX2 (src/decoder/native/webp_config.h). They include each other as "src/dec/...", so
# they keep their folders.
libwebp() {
	local d dl=$TMP/libwebp name=libwebp-$LIBWEBP_VERSION files
	d=$(fresh libwebp)
	get "https://storage.googleapis.com/downloads.webmproject.org/releases/webp/$name.tar.gz" "$dl/$name.tar.gz"
	checksum "$dl/$name.tar.gz" $LIBWEBP_TAR_SHA256
	files=(COPYING PATENTS
		src/webp/{decode,encode,format_constants,mux_types,types}.h
		src/dec/{alpha,buffer,frame,io,quant,tree,vp8,vp8l,webp}_dec.c
		src/dec/{alphai,common,vp8,vp8i,vp8li,webpi}_dec.h
		src/dsp/{alpha_processing,cpu,dec,dec_clip_tables,filters,lossless,rescaler,upsampling,yuv}.c
		src/dsp/{alpha_processing,dec,filters,lossless,rescaler,upsampling,yuv}_{neon,sse2}.c
		src/dsp/{common_sse2,cpu,dsp,lossless,lossless_common,neon,yuv}.h
		src/utils/{bit_reader,color_cache,filters,huffman,quant_levels_dec,random,rescaler,thread}_utils.{c,h}
		src/utils/{palette,utils}.{c,h} src/utils/{bit_reader_inl,endian_inl}_utils.h)
	tar -xzf "$dl/$name.tar.gz" -C "$d" --strip-components=1 "${files[@]/#/$name/}"
	cat > "$d/VERSION" <<- EOF
		libwebp $LIBWEBP_VERSION, its decoder's files alone
		https://storage.googleapis.com/downloads.webmproject.org/releases/webp/$name.tar.gz with SHA-256 $LIBWEBP_TAR_SHA256
	EOF
}

# The decoder's files alone, those of libopus's lists its calls reach, floating-point, with SSE's and NEON's one by one
# (src/decoder/native/opus_config.h). They include each other by their folders' names, so they keep them.
libopus() {
	local d dl=$TMP/libopus name=opus-$LIBOPUS_VERSION files
	d=$(fresh libopus)
	get "https://downloads.xiph.org/releases/opus/$name.tar.gz" "$dl/$name.tar.gz"
	checksum "$dl/$name.tar.gz" $LIBOPUS_TAR_SHA256
	files=(COPYING include/opus{,_custom,_defines,_types}.h src/{extensions,opus,opus_decoder}.c src/opus_private.h
		celt/{bands,celt,celt_decoder,celt_lpc,cwrs,entcode,entdec,entenc,kiss_fft,laplace,mathops,mdct,modes,pitch}.c
		celt/{quant_bands,rate,vq}.c
		celt/{_kiss_fft_guts,arch,bands,celt,celt_lpc,cpu_support,cwrs,ecintrin,entcode,entdec,entenc,float_cast}.h
		celt/{kiss_fft,laplace,mathops,mdct,mfrngcod,modes,os_support,pitch,quant_bands,rate,stack_alloc}.h
		celt/{static_modes_float,vq}.h
		celt/arm/{celt,pitch}_neon_intr.c celt/arm/{armcpu,mathops_arm,pitch_arm}.h celt/x86/pitch_sse.{c,h}
		silk/{CNG,LPC_analysis_filter,LPC_fit,LPC_inv_pred_gain,NLSF2A,NLSF_decode,NLSF_stabilize,NLSF_unpack,PLC}.c
		silk/{bwexpander,bwexpander_32,code_signs,dec_API,decode_core,decode_frame,decode_indices,decode_parameters}.c
		silk/{decode_pitch,decode_pulses,decoder_set_fs,gain_quant,init_decoder,lin2log,log2lin,pitch_est_tables}.c
		silk/resampler{,_down2,_down2_3,_private_AR2,_private_down_FIR,_private_IIR_FIR,_private_up2_HQ,_rom}.c
		silk/{shell_coder,sort,stereo_decode_pred,stereo_MS_to_LR,sum_sqr_shift,table_LSF_cos}.c
		silk/tables_{gain,LTP,NLSF_CB_NB_MB,NLSF_CB_WB,other,pitch_lag,pulses_per_block}.c
		silk/{API,Inlines,MacroCount,MacroDebug,PLC,SigProc_FIX,control,debug,define,errors,macros,main}.h
		silk/{pitch_est_defines,resampler_private,resampler_rom,resampler_structs,structs,tables,typedef}.h
		silk/arm/LPC_inv_pred_gain_neon_intr.c silk/arm/{LPC_inv_pred_gain,NSQ_del_dec,biquad_alt}_arm.h
		silk/arm/macros_arm64.h)
	tar -xzf "$dl/$name.tar.gz" -C "$d" --strip-components=1 "${files[@]/#/$name/}"
	cat > "$d/VERSION" <<- EOF
		libopus $LIBOPUS_VERSION, its decoder's files alone
		https://downloads.xiph.org/releases/opus/$name.tar.gz with SHA-256 $LIBOPUS_TAR_SHA256
	EOF
}

# The files alone that unpack views, make tangents, simplify, and order triangles and vertices (src/gltf/meshopt_config.h).
meshoptimizer() {
	local d
	d=$(fresh meshoptimizer)
	github zeux/meshoptimizer $MESHOPTIMIZER_REV "$d/src" src/meshoptimizer.h \
		src/{indexcodec,indexgenerator,simplifier,tangentspace,vcacheoptimizer,vertexcodec,vertexfilter,vfetchoptimizer}.cpp
	github zeux/meshoptimizer $MESHOPTIMIZER_REV "$d" LICENSE.md
	cat > "$d/VERSION" <<- EOF
		meshoptimizer 1.3, the files alone that unpack views, make tangents, simplify, and order triangles and vertices
		https://github.com/zeux/meshoptimizer commit $MESHOPTIMIZER_REV
	EOF
}

webgpu() {
	local d dl=$TMP/wgpu
	d=$(fresh webgpu)
	get "https://github.com/dvoyni/wgpu-native/releases/download/$WGPU_RELEASE/$WGPU_ZIP" "$dl/$WGPU_ZIP"
	checksum "$dl/$WGPU_ZIP" $WGPU_ZIP_SHA256
	unzip -q -j "$dl/$WGPU_ZIP" include/webgpu/webgpu.h include/webgpu/wgpu.h -d "$d"
	if grep -q $'\r' "$d/webgpu.h" "$d/wgpu.h"; then
		echo "$WGPU_ZIP: the headers have CRLF line ends" >&2
		exit 1
	fi
	github dvoyni/wgpu-native $WGPU_NATIVE_REV "$d" LICENSE.MIT LICENSE.APACHE
	text "https://raw.githubusercontent.com/webgpu-native/webgpu-headers/$WEBGPU_HEADERS_REV/LICENSE" "$d/LICENSE.webgpu-headers"
	cat > "$d/VERSION" <<- EOF
		webgpu.h and wgpu.h from wgpu-native $WGPU_RELEASE, the fork's release, taken from $WGPU_ZIP
		https://github.com/dvoyni/wgpu-native/releases/tag/$WGPU_RELEASE
		https://github.com/dvoyni/wgpu-native commit $WGPU_NATIVE_REV: wgpu.h, LICENSE.MIT and LICENSE.APACHE
		https://github.com/webgpu-native/webgpu-headers commit $WEBGPU_HEADERS_REV: webgpu.h and LICENSE.webgpu-headers
	EOF
}

x11() {
	local d inc ext
	d=$(fresh x11)
	inc=$d/include/X11
	ext=$inc/extensions

	# xlib REPO REV NAME DEST HEADER...: copies each header of xorg/lib/REPO at
	# REV into DEST, and its licence to COPYING.NAME.
	xlib() {
		gitlab "xorg/lib/$1" "$2" "$4" "${@:5}"
		text "https://gitlab.freedesktop.org/xorg/lib/$1/-/raw/$2/COPYING" "$d/COPYING.$3"
	}

	xlib libx11 $LIBX11_REV libX11 "$inc" \
		include/X11/XKBlib.h include/X11/Xlib.h include/X11/Xlibint.h include/X11/Xresource.h \
		include/X11/Xutil.h include/X11/cursorfont.h
	gitlab xorg/lib/libx11 $LIBX11_REV "$TMP" include/X11/XlibConf.h.in
	sed -e 's/#undef XTHREADS/#define XTHREADS 1/' -e 's/#undef XUSE_MTSAFE_API/#define XUSE_MTSAFE_API 1/' \
		"$TMP/XlibConf.h.in" > "$inc/XlibConf.h"

	gitlab xorg/proto/xorgproto $XORGPROTO_REV "$inc" \
		include/X11/X.h include/X11/Xatom.h include/X11/Xdefs.h include/X11/Xfuncproto.h \
		include/X11/Xfuncs.h include/X11/Xmd.h include/X11/Xosdefs.h include/X11/Xproto.h \
		include/X11/Xprotostr.h include/X11/Xthreads.h include/X11/keysym.h include/X11/keysymdef.h
	gitlab xorg/proto/xorgproto $XORGPROTO_REV "$ext" \
		include/X11/extensions/XI.h include/X11/extensions/XI2.h include/X11/extensions/XKB.h \
		include/X11/extensions/XKBstr.h include/X11/extensions/randr.h include/X11/extensions/render.h \
		include/X11/extensions/saver.h include/X11/extensions/shapeconst.h \
		include/X11/extensions/xfixeswire.h include/X11/extensions/xtestconst.h
	local proto
	for proto in x11proto xextproto inputproto kbproto randrproto renderproto scrnsaverproto fixesproto; do
		text "https://gitlab.freedesktop.org/xorg/proto/xorgproto/-/raw/$XORGPROTO_REV/COPYING-$proto" \
			"$d/COPYING.xorgproto-$proto"
	done

	xlib libxext $LIBXEXT_REV libXext "$ext" \
		include/X11/extensions/Xext.h include/X11/extensions/Xge.h include/X11/extensions/shape.h
	xlib libxcursor $LIBXCURSOR_REV libXcursor "$TMP" include/X11/Xcursor/Xcursor.h.in
	mkdir -p "$inc/Xcursor"
	sed -e "s/#undef XCURSOR_LIB_MAJOR/#define XCURSOR_LIB_MAJOR 1/" \
		-e "s/#undef XCURSOR_LIB_MINOR/#define XCURSOR_LIB_MINOR 2/" \
		-e "s/#undef XCURSOR_LIB_REVISION/#define XCURSOR_LIB_REVISION 3/" \
		"$TMP/Xcursor.h.in" > "$inc/Xcursor/Xcursor.h"
	xlib libxfixes $LIBXFIXES_REV libXfixes "$ext" include/X11/extensions/Xfixes.h
	xlib libxi $LIBXI_REV libXi "$ext" include/X11/extensions/XInput.h include/X11/extensions/XInput2.h
	xlib libxrandr $LIBXRANDR_REV libXrandr "$ext" include/X11/extensions/Xrandr.h
	xlib libxrender $LIBXRENDER_REV libXrender "$ext" include/X11/extensions/Xrender.h
	xlib libxscrnsaver $LIBXSCRNSAVER_REV libXScrnSaver "$ext" include/X11/extensions/scrnsaver.h
	xlib libxtst $LIBXTST_REV libXtst "$ext" include/X11/extensions/XTest.h

	cat > "$d/VERSION" <<- EOF
		Headers of X11 and the extensions cog's X11 code uses. XlibConf.h and Xcursor.h are made from their .h.in files as their builds make them.
		https://gitlab.freedesktop.org/xorg/lib/libx11 libX11-1.8.14, commit $LIBX11_REV
		https://gitlab.freedesktop.org/xorg/proto/xorgproto xorgproto-2026.1, commit $XORGPROTO_REV
		https://gitlab.freedesktop.org/xorg/lib/libxext libXext-1.3.7, commit $LIBXEXT_REV
		https://gitlab.freedesktop.org/xorg/lib/libxcursor libXcursor-1.2.3, commit $LIBXCURSOR_REV
		https://gitlab.freedesktop.org/xorg/lib/libxfixes libXfixes-6.0.2, commit $LIBXFIXES_REV
		https://gitlab.freedesktop.org/xorg/lib/libxi libXi-1.8.4, commit $LIBXI_REV
		https://gitlab.freedesktop.org/xorg/lib/libxrandr libXrandr-1.5.5, commit $LIBXRANDR_REV
		https://gitlab.freedesktop.org/xorg/lib/libxrender libXrender-0.9.13, commit $LIBXRENDER_REV
		https://gitlab.freedesktop.org/xorg/lib/libxscrnsaver libXScrnSaver-1.2.5, commit $LIBXSCRNSAVER_REV
		https://gitlab.freedesktop.org/xorg/lib/libxtst libXtst-1.2.6, commit $LIBXTST_REV
	EOF
}

xkbcommon() {
	local d
	d=$(fresh xkbcommon)
	github xkbcommon/libxkbcommon $XKBCOMMON_REV "$d/include/xkbcommon" \
		include/xkbcommon/xkbcommon.h include/xkbcommon/xkbcommon-compat.h \
		include/xkbcommon/xkbcommon-compose.h include/xkbcommon/xkbcommon-keysyms.h \
		include/xkbcommon/xkbcommon-names.h
	github xkbcommon/libxkbcommon $XKBCOMMON_REV "$d" LICENSE
	cat > "$d/VERSION" <<- EOF
		xkbcommon 1.13.3
		https://github.com/xkbcommon/libxkbcommon commit $XKBCOMMON_REV
	EOF
}

wayland() {
	local d src=$TMP/wayland protocols=$TMP/wayland-protocols scanner=$TMP/wayland-scanner v xml name
	d=$(fresh wayland)

	gitlab wayland/wayland $WAYLAND_REV "$d/include" \
		src/wayland-client.h src/wayland-client-core.h src/wayland-util.h cursor/wayland-cursor.h
	gitlab wayland/wayland $WAYLAND_REV "$src" \
		src/scanner.c src/wayland-util.c src/wayland-util.h src/wayland-private.h \
		src/wayland-server-core.h src/wayland-version.h.in protocol/wayland.xml COPYING
	cp "$src/COPYING" "$d/COPYING"
	IFS=. read -r -a v <<< "$WAYLAND_VERSION"
	sed -e "s/@WAYLAND_VERSION_MAJOR@/${v[0]}/g" -e "s/@WAYLAND_VERSION_MINOR@/${v[1]}/g" \
		-e "s/@WAYLAND_VERSION_MICRO@/${v[2]}/g" -e "s/@WAYLAND_VERSION@/$WAYLAND_VERSION/g" \
		"$src/wayland-version.h.in" > "$d/include/wayland-version.h"
	cp "$d/include/wayland-version.h" "$src/"

	# wayland-scanner, built from the same commit as the headers, so its output is pinned too.
	echo '#define HAVE_STRNDUP 1' > "$src/config.h"
	cc -std=c99 -D_GNU_SOURCE -include "$src/config.h" -I"$src" "$src/scanner.c" "$src/wayland-util.c" \
		-lexpat -o "$scanner"

	mkdir -p "$d/protocols"
	"$scanner" client-header "$src/wayland.xml" "$d/include/wayland-client-protocol.h"
	"$scanner" private-code "$src/wayland.xml" "$d/protocols/wayland-protocol.c"

	gitlab wayland/wayland-protocols $WAYLAND_PROTOCOLS_REV "$protocols" \
		stable/xdg-shell/xdg-shell.xml \
		unstable/xdg-decoration/xdg-decoration-unstable-v1.xml \
		staging/fifo/fifo-v1.xml \
		staging/xdg-toplevel-icon/xdg-toplevel-icon-v1.xml \
		unstable/text-input/text-input-unstable-v3.xml \
		staging/cursor-shape/cursor-shape-v1.xml \
		stable/tablet/tablet-v2.xml \
		unstable/relative-pointer/relative-pointer-unstable-v1.xml \
		unstable/pointer-constraints/pointer-constraints-unstable-v1.xml \
		staging/fractional-scale/fractional-scale-v1.xml \
		stable/viewporter/viewporter.xml \
		unstable/idle-inhibit/idle-inhibit-unstable-v1.xml \
		COPYING
	cp "$protocols/COPYING" "$d/COPYING.wayland-protocols"
	for xml in "$protocols"/*.xml; do
		name=$(basename "$xml" .xml)
		"$scanner" client-header "$xml" "$d/include/$name-client-protocol.h"
		"$scanner" private-code "$xml" "$d/protocols/$name-protocol.c"
	done

	cat > "$d/VERSION" <<- EOF
		Wayland's client headers, and wayland-scanner's client header and private code for each protocol below.
		wayland-version.h is made from its .h.in as Wayland's build makes it.
		https://gitlab.freedesktop.org/wayland/wayland $WAYLAND_VERSION, commit $WAYLAND_REV: the headers, wayland.xml and wayland-scanner
		https://gitlab.freedesktop.org/wayland/wayland-protocols 1.50, commit $WAYLAND_PROTOCOLS_REV: the other protocols
		Protocols: wayland, xdg-shell, xdg-decoration-unstable-v1, fifo-v1, text-input-unstable-v3, cursor-shape-v1,
		tablet-v2 (which cursor-shape-v1 refers to), relative-pointer-unstable-v1, pointer-constraints-unstable-v1,
		fractional-scale-v1, viewporter, idle-inhibit-unstable-v1, xdg-toplevel-icon-v1
	EOF
}

libdecor() {
	local d
	d=$(fresh libdecor)
	gitlab libdecor/libdecor $LIBDECOR_REV "$d/include" src/libdecor.h
	gitlab libdecor/libdecor $LIBDECOR_REV "$d" LICENSE
	cat > "$d/VERSION" <<- EOF
		libdecor's public header, which cog compiles its calls against and loads libdecor-0.so.0 at run time for.
		https://gitlab.freedesktop.org/libdecor/libdecor 0.2.5, commit $LIBDECOR_REV
	EOF
}

gamecontrollerdb() {
	local d
	d=$(fresh gamecontrollerdb)
	github mdqinc/SDL_GameControllerDB $GAMECONTROLLERDB_REV "$d" gamecontrollerdb.txt LICENSE
	cat > "$d/VERSION" <<- EOF
		SDL_GameControllerDB
		https://github.com/mdqinc/SDL_GameControllerDB commit $GAMECONTROLLERDB_REV
	EOF
}

# pyftsubset: the pinned fontTools' subsetter, installed into a virtual environment once.
PY=$TMP/fonttools
pyftsubset() {
	if [ ! -x "$PY/venv/bin/pyftsubset" ]; then
		get "https://files.pythonhosted.org/packages/py3/f/fonttools/$FONTTOOLS_WHEEL" "$PY/wheel/$FONTTOOLS_WHEEL"
		checksum "$PY/wheel/$FONTTOOLS_WHEEL" $FONTTOOLS_WHEEL_SHA256
		python3 -m venv "$PY/venv"
		"$PY/venv/bin/pip" install -q --no-deps --no-index "$PY/wheel/$FONTTOOLS_WHEEL"
	fi
	"$PY/venv/bin/pyftsubset" "$@"
}

jetbrains_mono() {
	local d dl=$TMP/jetbrains-mono zip=JetBrainsMono-${JETBRAINS_MONO_RELEASE#v}.zip
	d=$(fresh jetbrains_mono)
	get "https://github.com/JetBrains/JetBrainsMono/releases/download/$JETBRAINS_MONO_RELEASE/$zip" "$dl/$zip"
	checksum "$dl/$zip" $JETBRAINS_MONO_ZIP_SHA256
	unzip -q "$dl/$zip" fonts/ttf/JetBrainsMono-Regular.ttf OFL.txt -d "$dl/unzipped"
	cp "$dl/unzipped/OFL.txt" "$d/"

	# Latin-1 with kerning, the copyright and licence names kept, and no hinting, which stb_truetype ignores.
	local args=(fonts/ttf/JetBrainsMono-Regular.ttf --unicodes=U+0020-007E,U+00A0-00FF --layout-features=kern
		--name-IDs=0,1,2,3,4,5,6,13,14 --no-hinting --notdef-outline --no-glyph-names
		--output-file=JetBrainsMono-Latin1.ttf)
	(cd "$dl/unzipped" && pyftsubset "${args[@]}")
	mv "$dl/unzipped/JetBrainsMono-Latin1.ttf" "$d/"

	cat > "$d/VERSION" <<- EOF
		JetBrains Mono $JETBRAINS_MONO_RELEASE, Regular, subset to Latin-1 by vendor/vendor.sh with fontTools 4.69.1:
		pyftsubset ${args[*]}
		https://github.com/JetBrains/JetBrainsMono/releases/tag/$JETBRAINS_MONO_RELEASE, $zip with SHA-256 $JETBRAINS_MONO_ZIP_SHA256
	EOF
}

# Fonts for gfx's tests alone, which reach no library, zip or NOTICES.txt: ProggyClean as it is, a pixel font;
# subsets of a CJK font and a symbol font, small enough to commit, for fallbacks; and a subset of Lato, which kerns.
test_fonts() {
	local d dl=$TMP/test-fonts
	d=$(fresh test_fonts)
	get "https://raw.githubusercontent.com/bluescan/proggyfonts/$PROGGY_REV/ProggyOriginal/ProggyClean.ttf" "$d/ProggyClean.ttf"
	checksum "$d/ProggyClean.ttf" $PROGGY_CLEAN_SHA256
	github bluescan/proggyfonts $PROGGY_REV "$dl/proggy" LICENSE
	cp "$dl/proggy/LICENSE" "$d/LICENSE.ProggyClean"

	local sc=NotoSansSC-Regular.otf symbols=NotoSansSymbols2-Regular.ttf
	get "https://raw.githubusercontent.com/notofonts/noto-cjk/$NOTO_CJK_REV/Sans/SubsetOTF/SC/$sc" "$dl/$sc"
	checksum "$dl/$sc" $NOTO_SANS_SC_SHA256
	github notofonts/noto-cjk $NOTO_CJK_REV "$dl/noto-cjk" LICENSE
	cp "$dl/noto-cjk/LICENSE" "$d/OFL.NotoSansSC.txt"
	get "https://raw.githubusercontent.com/google/fonts/$GOOGLE_FONTS_REV/ofl/notosanssymbols2/$symbols" "$dl/$symbols"
	checksum "$dl/$symbols" $NOTO_SANS_SYMBOLS2_SHA256
	github google/fonts $GOOGLE_FONTS_REV "$dl/symbols" ofl/notosanssymbols2/OFL.txt
	cp "$dl/symbols/OFL.txt" "$d/OFL.NotoSansSymbols2.txt"
	local lato=Lato-Regular.ttf
	get "https://raw.githubusercontent.com/google/fonts/$GOOGLE_FONTS_REV/ofl/lato/$lato" "$dl/$lato"
	checksum "$dl/$lato" $LATO_SHA256
	github google/fonts $GOOGLE_FONTS_REV "$dl/lato" ofl/lato/OFL.txt
	cp "$dl/lato/OFL.txt" "$d/OFL.Lato.txt"

	# 日本語, and the chess knight and king, which the CJK font lacks; the copyright and licence names kept.
	local common=(--name-IDs=0,1,2,3,4,5,6,13,14 --no-hinting --notdef-outline --no-glyph-names)
	local sc_args=("$sc" --unicodes=U+65E5,U+672C,U+8A9E "${common[@]}" --layout-features=
		--output-file=NotoSansSC-Subset.otf)
	local symbols_args=("$symbols" --unicodes=U+2654,U+265E "${common[@]}" --layout-features=
		--output-file=NotoSansSymbols2-Subset.ttf)
	# Printable ASCII and é with their kerning, GPOS pairs.
	local lato_args=("$lato" --unicodes=U+0020-007E,U+00E9 "${common[@]}" --layout-features=kern
		--output-file=Lato-Subset.ttf)
	(cd "$dl" && pyftsubset "${sc_args[@]}" && pyftsubset "${symbols_args[@]}" && pyftsubset "${lato_args[@]}")
	mv "$dl/NotoSansSC-Subset.otf" "$dl/NotoSansSymbols2-Subset.ttf" "$dl/Lato-Subset.ttf" "$d/"

	cat > "$d/VERSION" <<- EOF
		Fonts for gfx's tests alone: none reaches libcog, a zip or NOTICES.txt.

		ProggyClean.ttf by Tristan Grimmer, as it is, under LICENSE.ProggyClean:
		https://github.com/bluescan/proggyfonts commit $PROGGY_REV, ProggyOriginal/ProggyClean.ttf

		NotoSansSC-Subset.otf, under OFL.NotoSansSC.txt: Noto Sans SC Regular, subset by vendor/vendor.sh with fontTools 4.69.1,
		which only vendoring needs:
		pyftsubset ${sc_args[*]}
		https://github.com/notofonts/noto-cjk commit $NOTO_CJK_REV, Sans/SubsetOTF/SC/$sc

		NotoSansSymbols2-Subset.ttf, under OFL.NotoSansSymbols2.txt: Noto Sans Symbols 2 Regular, subset the same way:
		pyftsubset ${symbols_args[*]}
		https://github.com/google/fonts commit $GOOGLE_FONTS_REV, ofl/notosanssymbols2/$symbols

		Lato-Subset.ttf, under OFL.Lato.txt: Lato Regular, subset the same way with its kerning kept:
		pyftsubset ${lato_args[*]}
		https://github.com/google/fonts commit $GOOGLE_FONTS_REV, ofl/lato/$lato
	EOF
}

miniaudio
stb
libwebp
libopus
meshoptimizer
webgpu
x11
xkbcommon
wayland
libdecor
gamecontrollerdb
jetbrains_mono
test_fonts
