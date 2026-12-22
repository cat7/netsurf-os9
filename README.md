# NetSurf for Mac OS 9

A Carbon frontend for upstream [NetSurf](https://www.netsurf-browser.org/),
built with [Retro68](https://github.com/autc04/Retro68).

Upstream sources are git submodules under `upstream/`, unmodified.
Portability fixes that upstream lacks are patch files under `patches/<library>/`,
applied to a copy of the library at build time.

## Building

Inside the Retro68 container (with `gperf` installed), from the repository root:

    retro68/build-libs.sh

builds the NetSurf libraries into `build/prefix`.
