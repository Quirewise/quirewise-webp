# Dependency manifest

Package: **quirewise-webp** 1.0.0 (ABI 1, Apache-2.0)
Repository layout: standalone C11 library, examples, tests, packaging and CI.

## Runtime dependencies

**None beyond the ISO C standard library.**

* No third-party libraries are linked, vendored, loaded dynamically or
  dlopen'ed.
* No sibling Quirewise packages are required at build, link or run time (no
  dependency on Image, PDF, SDK, CLI, Types, Core, Deflate, or any other
  package).
* No file, network, environment or process access is performed by the library.
* No generated external tables or font/asset bundles are included.

Platform runtime libraries observed on the verified Windows x64 build:

| Consumer linkage | Non-system imports |
|---|---|
| static | none (only `KERNEL32.dll`, `msvcrt.dll`) |
| shared | `libquirewise_webp.dll` (this package) plus `KERNEL32.dll`, `msvcrt.dll` |

On Unix-like systems only the C runtime and the package's own shared library
(`libquirewise_webp.so.1` / `libquirewise_webp.dylib`) are expected.

## Build and install dependencies

| Tool | Requirement | Needed for |
|---|---|---|
| CMake | ≥ 3.21 | configuring, building, installing, package config |
| C11 compiler | GCC, Clang, MSVC or equivalent | building the library and tests |
| Ninja | optional | recommended generator; platform generators also work |
| Python 3 | ≥ 3.8, standard library only | optional: `scripts/make_release.py`, `scripts`/`tests/tools` fixture generator |

`ctest` runs compiled C tests only; Python is not required to build or test
the library.

## Test and verification tooling (not shipped, not required)

* All committed fixtures and expected outputs are in `tests/data/`; `ctest`
  reads only those files. No network access is used.
* `tests/tools/make_animation_fixtures.py` is an **offline development tool**
  used to regenerate the three self-made animation fixtures. It requires the
  external libwebp command-line tools `cwebp`, `webpmux` and `dwebp` on `PATH`.
  It is not invoked by the build, tests or CI release job.
* During the 1.0.0 verification, libwebp 1.6.0 (`WebPDecodeRGBA`,
  `WebPAnimDecoder`, `cwebp`, `dwebp`, `webpinfo`) was used **offline only**
  as an independent reference for cross-checking; no libwebp source,
  libraries, headers or binaries are included in this repository, packages or
  CI, and no test depends on them.
* No external reference program is required to rebuild, test or consume this
  package.

## Source and data provenance

| Component | Origin | Licence |
|---|---|---|
| Container/VP8/VP8L/ALPH codec, VP8L encoder, animation compositor | In-house Quirewise image codec (Apache-2.0), extracted and adapted; see `tests/data/PROVENANCE.md` for fixture provenance | Apache-2.0 |
| VP8 probability and quantiser tables | Standard RFC 6386 constants transcribed in this project | Apache-2.0 (project expression of standard constants) |
| 41 original WebP fixtures | In-house `quirewise-image` tests (synthetic; commit `2a3c34121142dd0a7f355fdda22af525e07bc408`) | Apache-2.0; see `tests/data/PROVENANCE.md` |
| 3 self-made animation fixtures and expected canvases | Generated offline with libwebp tools from synthetic frames; expected canvases from the container spec or independent `dwebp` output | project test data; see `tests/data/PROVENANCE.md` |

No third-party project source code, ported implementation, generated table or
binary is present in the product. See `LICENSE` and `README.md`.

## Exported ABI

The shared library exports the 25 public functions declared in
`include/quirewise/webp/webp.h`; see `docs/abi.md` for the list and ownership
rules. Internal helpers are hidden from the shared-library export table.

## Reverse-dependency statement

This package has no reverse dependency on any other Quirewise repository and
can be configured, built, installed and consumed from an isolated directory
containing only this repository (or its release archives).
