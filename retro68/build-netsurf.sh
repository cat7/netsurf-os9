#!/bin/sh
# Build NetSurf for Mac OS 9 with Retro68, after retro68/build-libs.sh.
# Run from the repository root inside the Retro68 container.
# Output: build/NetSurf.bin (MacBinary), build/NetSurf.dsk (HFS image),
# build/mac/NetSurf with .rsrc/.finf sidecars for a shared folder.
set -e

ROOT=$(pwd)
OUT=$ROOT/build
PREFIX=$OUT/prefix
SRC=$OUT/src/netsurf
JOBS=${JOBS:-3}

if [ "$1" = "-f" ] || [ ! -d "$SRC" ]; then
	rm -rf "$SRC"
	cp -r "$ROOT/upstream/netsurf" "$SRC"
	rm -f "$SRC/.git"
	for p in "$ROOT"/patches/netsurf/*.patch; do
		[ -f "$p" ] && patch -s -d "$SRC" -p1 < "$p"
	done
fi
rm -rf "$SRC/frontends/os9"
cp -r "$ROOT/frontend" "$SRC/frontends/os9"

export PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig"
CFLAGS="-I$PREFIX/include -I$PREFIX/include/libutf8proc" LDFLAGS="-L$PREFIX/lib" \
	make -C "$SRC" -j"$JOBS" TARGET=os9 NSSHARED="$ROOT/upstream/buildsystem" \
	Q=@ VQ=@

cp "$SRC/NetSurf.bin" "$SRC/NetSurf.dsk" "$OUT/"
mkdir -p "$OUT/mac/.rsrc" "$OUT/mac/.finf"
cp "$SRC/NetSurf.APPL" "$OUT/mac/NetSurf"
cp "$SRC/.rsrc/NetSurf.APPL" "$OUT/mac/.rsrc/NetSurf"
cp "$SRC/.finf/NetSurf.APPL" "$OUT/mac/.finf/NetSurf"
