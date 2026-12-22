#!/bin/sh
# Build the NetSurf libraries for PowerPC Mac OS with Retro68, using
# NetSurf's own build system. Run inside the Retro68 container from the
# repository root. Output: build/prefix/{include,lib}.
set -e

ROOT=$(pwd)
TC=/Retro68-build/toolchain/bin
OUT=$ROOT/build
PREFIX=$OUT/prefix
SRC=$OUT/src
JOBS=${JOBS:-3}

CFLAGS_T="-mcpu=750 -O2 -ffunction-sections -fdata-sections -fno-strict-aliasing -Wno-error=incompatible-pointer-types -I$PREFIX/include -I$ROOT/retro68/include"

LIBS="${*:-zlib libpng libjpeg-turbo macTLS libwapcaplet libparserutils libhubbub libdom libcss libnsutils libnslog libutf8proc libnsgif libnsbmp}"

mkdir -p "$PREFIX" "$SRC"

# A static library built with CMake and Retro68's Carbon toolchain file
build_cmake() {
	cmake -S "$SRC/$lib" -B "$SRC/$lib/obj" \
		-DCMAKE_TOOLCHAIN_FILE=/Retro68-build/toolchain/powerpc-apple-macos/cmake/retrocarbon.toolchain.cmake \
		-DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="$CFLAGS_T" \
		-DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_LIBDIR=lib \
		-DCMAKE_PREFIX_PATH="$PREFIX" "$@" >"$SRC/$lib.cmake.log"
	cmake --build "$SRC/$lib/obj" -j"$JOBS" >"$SRC/$lib.build.log"
	cmake --install "$SRC/$lib/obj" >/dev/null
}

# macTLS and its BearSSL: the sources its own build manifest lists, without
# the shared-library wrapper and the Open Transport stubs
build_mactls() {
	d=$SRC/macTLS
	srcs=$(sed -n 's/^    "\(.*\.c\)",$/\1/p' "$d/os9/macmake.toml" |
		grep -v "ostls_ot_stubs\|ostls_provider\|probe\|selftest\|smoketest")
	mkdir -p "$d/obj"
	for f in $srcs; do
		echo "$f"
	done | xargs -P"$JOBS" -I{} sh -c '
		o="$1/obj/$(echo "{}" | tr / _ | sed "s/^\.\._//").o"
		"$2/powerpc-apple-macos-gcc" $3 -std=gnu99 -D__RETRO68__=1 \
			-include "$1/os9/ostls_cw8_prefix.h" -I"$1/os9" \
			-I"$1/bearssl/inc" -I"$1/bearssl/src" -Wno-error \
			-c "$1/os9/{}" -o "$o"' _ "$d" "$TC" "$CFLAGS_T"
	rm -f "$PREFIX/lib/libmactls.a"
	"$TC/powerpc-apple-macos-ar" rcs "$PREFIX/lib/libmactls.a" "$d"/obj/*.o
	mkdir -p "$PREFIX/include/macTLS"
	cp "$d"/os9/*.h "$PREFIX/include/macTLS/"
}
for lib in $LIBS; do
	echo "=== $lib"
	rm -rf "$SRC/$lib"
	cp -r "$ROOT/upstream/$lib" "$SRC/$lib"
	for p in "$ROOT"/patches/"$lib"/*.patch; do
		[ -f "$p" ] && patch -s -d "$SRC/$lib" -p1 < "$p"
	done
	if [ "$lib" = macTLS ]; then
		build_mactls
		continue
	fi
	case $lib in
	libpng)
		build_cmake -DPNG_SHARED=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF \
			-DPNG_FRAMEWORK=OFF -DZLIB_ROOT="$PREFIX"
		# the pkg-config file names it png16
		ln -sf liblibpng16_static.a "$PREFIX/lib/libpng16.a"
		continue ;;
	libjpeg-turbo)
		build_cmake -DCMAKE_SYSTEM_PROCESSOR=powerpc \
			-DENABLE_SHARED=OFF -DWITH_TURBOJPEG=OFF \
			-DWITH_SIMD=OFF -DWITH_TOOLS=OFF -DWITH_TESTS=OFF
		continue ;;
	esac
	if [ "$lib" = zlib ]; then
		(cd "$SRC/zlib" &&
		 CC="$TC/powerpc-apple-macos-gcc" AR="$TC/powerpc-apple-macos-ar" \
		 RANLIB="$TC/powerpc-apple-macos-ranlib" CFLAGS="$CFLAGS_T" \
		 ./configure --static --prefix="$PREFIX" >/dev/null &&
		 make -j"$JOBS" libz.a >/dev/null && make install >/dev/null)
		continue
	fi
	EXTRA=
	case $lib in
	libdom) EXTRA="WITH_EXPAT_BINDING=no" ;;	# XML binding only needed for SVG
	esac
	CFLAGS="$CFLAGS_T" make -C "$SRC/$lib" -j"$JOBS" \
		NSSHARED="$ROOT/upstream/buildsystem" \
		HOST=powerpc-apple-macos BUILD_CC=gcc \
		CC="$TC/powerpc-apple-macos-gcc" AR="$TC/powerpc-apple-macos-ar" \
		PREFIX="$PREFIX" COMPONENT_TYPE=lib-static \
		PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig" \
		PKGCONFIG="env PKG_CONFIG_LIBDIR=$PREFIX/lib/pkgconfig pkg-config" \
		Q=@ VQ=@ \
		$EXTRA install
done
