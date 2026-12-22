# NetSurf for Mac OS 9

A Carbon frontend for the upstream NetSurf browser engine, built with
Retro68 for PowerPC Mac OS 9.

The NetSurf sources and libraries are unmodified git submodules under
`upstream/`. The few changes they need are in `patches/<project>/`, applied
to a copy of each at build time. The frontend lives in `frontend/` and is
copied into NetSurf's tree as `frontends/os9`.

## Building

Inside the Retro68 container (ghcr.io/autc04/retro68), with Universal
Interfaces installed and gperf and pkg-config available, from the
repository root:

    retro68/build-libs.sh
    retro68/build-netsurf.sh

The application is written to `build/NetSurf.bin` (MacBinary),
`build/NetSurf.dsk` (HFS disk image) and `build/mac/` (data fork with
`.rsrc`/`.finf` sidecars, for a shared folder).

## Status

Pages are laid out and drawn with QuickDraw; built-in pages (about:,
resource:) work, and http and https are fetched over Open Transport with TLS from macTLS (BearSSL). There is no JavaScript.
