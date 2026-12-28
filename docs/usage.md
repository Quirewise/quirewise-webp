# Quirewise WebP usage guide

This document describes the public C11 API, ownership and error rules, build
and install consumption, animation semantics, and limitations.

## 1. Header and linking

```c
#include "quirewise/webp/webp.h"
```

Link `Quirewise::Webp` (CMake) or `quirewise_webp` (static archive or shared
library). The library has no dependencies beyond the C standard library. The
public header includes only `<stddef.h>` and `<stdint.h>` and is C++-safe
(`extern "C"` guards).

Version and ABI:

```c
qwwebp_version_string();   /* "1.0.0" */
qwwebp_abi_version();      /* 1 */
```

`QUIREWISE_WEBP_ABI_VERSION` changes only on ABI-incompatible declaration
changes. The CMake package uses `SameMajorVersion` compatibility: a consumer
asking for `find_package(QuirewiseWebp 1.0 CONFIG REQUIRED)` accepts 1.x.

## 2. Error and memory contract

`QwWebPStatus` values are stable negative codes with the same numeric values
as the wider Quirewise status taxonomy:

| Code | Name | Meaning |
|---|---|---|
| 0 | `QW_WEBP_OK` | success |
| -1 | `QW_WEBP_ERR_INVALID_ARGUMENT` | caller error: NULL argument, bad index, bad format enum, zero dimensions |
| -2 | `QW_WEBP_ERR_OUT_OF_MEMORY` | allocation failure |
| -3 | `QW_WEBP_ERR_IO` | reserved for adapters; not returned by in-memory functions |
| -4 | `QW_WEBP_ERR_FORMAT` | malformed/truncated container or bitstream |
| -5 | `QW_WEBP_ERR_UNSUPPORTED` | structurally valid but unsupported (e.g. still image passed to animation API, or animation passed to static decode) |
| -6 | `QW_WEBP_ERR_DECODE` | decoded state missing after a successful codec call |
| -8 | `QW_WEBP_ERR_EMPTY` | reserved/not returned by current entry points |
| -11 | `QW_WEBP_ERR_RESOURCE_LIMIT` | dimension, pixel, frame-count, frame-pixel or output-size limit exceeded |
| -14 | `QW_WEBP_ERR_INTERNAL` | reserved |

`qwwebp_status_name()` returns a stable lower-case token (`"ok"`, `"format"`,
`"unsupported"`, `"resource_limit"`, ...).

Memory rules:

* Buffers returned through `out_rgba`, `out_rgb`, `out_data`, `out_size`, or
  `out_alpha` are `malloc`-owned. Release them with `qwwebp_free()`
  (`free()`-compatible; accepts `NULL`). Never pass them to `free` twice after
  `qwwebp_free`.
* On failure, an out pointer is set to `NULL` (when non-NULL) and no partial
  buffer is returned. `out_size` is set to 0 where applicable.
* Option pointers documented as nullable (`out_width`, `out_height`,
  `out_info`) may be `NULL`. Required out pointers must be non-NULL.
* `qwwebp_animation_create()` copies the encoded input. The `_borrowed`
  variant references the caller's bytes: keep the buffer alive and unmodified
  until `qwwebp_animation_free()`.
* A `QwWebPAnimation` is not thread-safe. Calls on the same object must be
  serialized. Separate objects may be used concurrently.

## 3. Container inspection

```c
int qwwebp_probe(const void *data, size_t size);
QwWebPStatus qwwebp_parse(const void *data, size_t size, QwWebPInfo *out_info);
```

`qwwebp_probe` checks `RIFF` at offset 0 and `WEBP` at offset 8 (size ≥ 12). It
does not validate the rest of the file.

`qwwebp_parse` validates the complete RIFF structure: RIFF size and padding,
chunk sizes and ordering, VP8/VP8L/ALPH headers, ANIM/ANMF fields, VP8X flags
consistency, frame rectangles within the canvas, and resource limits. It
reports:

| Field | Meaning |
|---|---|
| `width`, `height` | canvas size (image size for a still file) |
| `frame_count` | 1 for a still file; number of ANMF frames for an animation |
| `has_animation` | 1 when ANIM/ANMF are present |
| `has_alpha` | 1 when any frame carries transparency (ALPH or VP8L alpha) |
| `loop_count` | ANIM loop count; 0 means infinite; 0 for still files |
| `background_argb` | ANIM background colour as `0xAARRGGBB`; 0 for still files |
| `has_iccp`, `has_exif`, `has_xmp` | chunk presence only (payloads are not decoded) |
| `reserved` | always zero |

On failure `*out_info` is zeroed. The combination of `has_animation` and
`frame_count` lets a consumer choose the static or animation decode path
without guessing.

## 4. Still-image decode

```c
QwWebPStatus qwwebp_decode_rgba(const void *data, size_t size,
                                uint8_t **out_rgba,
                                uint32_t *out_width, uint32_t *out_height);
QwWebPStatus qwwebp_decode_rgb24(const void *data, size_t size,
                                 uint8_t **out_rgb,
                                 uint32_t *out_width, uint32_t *out_height);
```

* `qwwebp_decode_rgba` accepts still VP8/VP8L files, with or without ALPH, and
  returns `width * height * 4` row-major RGBA8 with alpha preserved (never
  composited to white). Animated input is rejected with
  `QW_WEBP_ERR_UNSUPPORTED`; use the animation API so no frame is dropped.
* `qwwebp_decode_rgb24` returns `width * height * 3` RGB24 after compositing
  over opaque white: `out = (rgb * a + 255 * (255 - a) + 127) / 255`. This is a
  convenience for output formats without alpha; prefer `_rgba` when alpha
  matters.
* `qwwebp_rgba_to_rgb24_over_white(rgba, width, height, out_rgb)` exposes the
  same conversion separately.

Low-level entry points decode raw chunk payloads (bytes after the 8-byte RIFF
chunk header; no container framing):

```c
QwWebPStatus qwwebp_vp8_decode_rgba(const uint8_t *data, size_t size,
                                    uint32_t width, uint32_t height,
                                    uint8_t **out_rgba);
QwWebPStatus qwwebp_vp8l_decode_rgba(const uint8_t *data, size_t size,
                                     uint32_t width, uint32_t height,
                                     uint8_t **out_rgba);
QwWebPStatus qwwebp_alpha_decode(const uint8_t *data, size_t size,
                                 uint32_t width, uint32_t height,
                                 uint8_t **out_alpha);
```

`width`/`height` must match the dimensions in the bitstream (for VP8L, the
VP8L header; for VP8, the key-frame header). For `qwwebp_alpha_decode`, the
payload includes the ALPH flags byte and must be exactly the ALPH chunk
payload; the result is `width * height` alpha samples.

## 5. Lossless encoding

```c
QwWebPStatus qwwebp_encode_lossless(const uint8_t *pixels, uint32_t width,
                                    uint32_t height, QwWebPPixelFormat format,
                                    uint8_t **out_data, size_t *out_size);
QwWebPStatus qwwebp_vp8l_encode_rgba(const uint8_t *rgba, uint32_t width,
                                     uint32_t height, uint8_t **out_data,
                                     size_t *out_size);
```

Input layouts (packed, row-major, no padding):

| Format | Bytes/pixel | Stored as |
|---|---|---|
| `QW_WEBP_PIXEL_RGBA8` | 4 (R,G,B,A) | exact RGBA; alpha preserved |
| `QW_WEBP_PIXEL_RGB24` | 3 (R,G,B) | R,G,B with A=255 |
| `QW_WEBP_PIXEL_GRAY8` | 1 | R=G=B=gray with A=255 |

`qwwebp_encode_lossless` writes a complete RIFF/WebP file with one VP8L chunk.
`qwwebp_vp8l_encode_rgba` writes only the raw VP8L payload (no RIFF framing,
no ALPH) for callers that build their own container.

The encoder is deterministic, lossless and spec-conforming, but intentionally
simple: fixed 8-bit literal Huffman codes, no transforms, no LZ77, no colour
cache. Output is approximately `4 * width * height` bytes plus framing.
`alpha_is_used` in the VP8L header is set only when an RGBA8 input actually
contains a non-opaque alpha sample. Limits: width and height ≤ 16383, output
≤ 128 MiB, pixel count bounded by output size.

Not implemented: lossy VP8 encoding, animation encoding, metadata/ICC writing.
There is no placeholder entry point that returns success for these.

## 6. Animated WebP

```c
QwWebPStatus qwwebp_animation_create(const void *data, size_t size,
                                     QwWebPAnimation **out_animation);
QwWebPStatus qwwebp_animation_create_borrowed(const void *data, size_t size,
                                              QwWebPAnimation **out_animation);
void qwwebp_animation_free(QwWebPAnimation *animation);
```

`create` copies the input; `create_borrowed` borrows it. A still WebP returns
`QW_WEBP_ERR_UNSUPPORTED`; non-WebP/malformed input returns
`QW_WEBP_ERR_FORMAT`. Structurally valid animations are checked against the
dimension, 4096-frame and cumulative-frame-pixel limits.

Metadata accessors:

```c
QwWebPStatus qwwebp_animation_canvas(const QwWebPAnimation *a,
                                     uint32_t *out_width, uint32_t *out_height);
size_t   qwwebp_animation_frame_count(const QwWebPAnimation *a);
uint16_t qwwebp_animation_loop_count(const QwWebPAnimation *a);
uint32_t qwwebp_animation_background(const QwWebPAnimation *a); /* 0xAARRGGBB */
QwWebPStatus qwwebp_animation_frame_info(const QwWebPAnimation *a,
                                         size_t index,
                                         QwWebPFrameInfo *out_info);
QwWebPStatus qwwebp_animation_frame_duration(const QwWebPAnimation *a,
                                             size_t index,
                                             uint32_t *out_duration_ms);
```

`QwWebPFrameInfo` describes one ANMF frame in display order:

| Field | Meaning |
|---|---|
| `x`, `y` | top-left corner on the canvas in pixels (`ANMF X * 2`, `Y * 2`) |
| `width`, `height` | frame size in pixels |
| `duration_ms` | display duration in milliseconds (24-bit field, reported as stored) |
| `codec` | `QW_WEBP_CODEC_VP8` or `QW_WEBP_CODEC_VP8L` |
| `blend` | `QW_WEBP_BLEND_ALPHA` (ANMF B=0) or `QW_WEBP_BLEND_NONE` (B=1) |
| `dispose` | `QW_WEBP_DISPOSE_NONE` (D=0) or `QW_WEBP_DISPOSE_BACKGROUND` (D=1) |
| `flags` | raw ANMF flags byte (bits 0=D, 1=B) |
| `has_alpha` | 1 when this frame carries an alpha channel |

Rendering:

```c
QwWebPStatus qwwebp_animation_render_rgba(QwWebPAnimation *a, size_t index,
                                          uint8_t **out_rgba,
                                          uint32_t *out_width,
                                          uint32_t *out_height);
QwWebPStatus qwwebp_animation_render_rgb24(QwWebPAnimation *a, size_t index,
                                           uint8_t **out_rgb,
                                           uint32_t *out_width,
                                           uint32_t *out_height);
```

Both return a newly allocated snapshot of the **composited canvas** at display
frame `index`: RGBA8 with alpha preserved, or RGB24 over white. `render_rgba`
supports any order; requesting an index before the current position resets and
replays from frame 0. An invalid index returns `QW_WEBP_ERR_INVALID_ARGUMENT`
and no buffer.

Compositing rules (WebP container specification):

1. The canvas starts filled with `background_argb` (all four channels).
2. Before rendering frame `i > 0`, if frame `i-1` has dispose=BACKGROUND, its
   rectangle is refilled with `background_argb`.
3. Frame `i` is rendered at `(x, y)`:
   * blend=ALPHA: source-over using the spec formula, with exact integer
     rounding. A frame without alpha has alpha 255, so this reduces to an
     overwrite for opaque content.
   * blend=NONE: overwrite the rectangle with the frame's RGBA.
4. Frame durations and loop count are reported to the caller; the library does
   not play or sleep.

Notes:

* `has_alpha` is per frame. The VP8X alpha flag is validated against the
  actual frame alpha chunks during parsing.
* Background colour handling follows the specification's canvas-assembly
  pseudocode. Because the specification describes the background as a hint
  that viewers are not required to use, some decoders start transparent and
  differ for non-opaque or non-zero backgrounds.
* Alpha blending is done on sRGB-encoded values with exact integer rounding;
  libwebp's fixed-point animation decoder may differ by at most 1 LSB per
  channel on semi-transparent blends.
* Frame duration 0 is reported as 0; small-duration clamping is an application
  policy.

## 7. Resource limits

| Limit | Value | Applies to |
|---|---|---|
| Maximum side | 32768 | decode canvas/frame |
| Maximum decoded pixels | 20,000,000 | decode canvas/frame |
| Maximum animation frames | 4096 | parse/animation |
| Maximum cumulative frame pixels | 1,000,000,000 | animation create |
| Maximum encode side | 16383 | encode |
| Maximum encode output | 128 MiB | encode |
| Maximum encode pixels | output limit / 4 | encode |

Violations return `QW_WEBP_ERR_RESOURCE_LIMIT`. The parser also rejects
malformed sizes and frame rectangles outside the canvas with
`QW_WEBP_ERR_FORMAT`.

## 8. Build, install and consume

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix "$PWD/install"
```

For a shared build configure a separate directory with
`-DQUIREWISE_WEBP_BUILD_SHARED=ON` and install it into a separate prefix. On
Windows shared builds the DLL is installed to `bin/` (`libquirewise_webp.dll`
with MinGW, `quirewise_webp.dll` with MSVC); add that directory to `PATH` (or
copy the DLL next to the consumer executable) at run time.

Consumer `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.21)
project(consumer C)
find_package(QuirewiseWebp 1.0 CONFIG REQUIRED)
add_executable(consumer main.c)
target_link_libraries(consumer PRIVATE Quirewise::Webp)
```

```sh
cmake -S examples/consumer -B consumer-build -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build consumer-build
./consumer-build/consumer
```

For a static link the only runtime dependencies are the C runtime; for a
shared link the consumer depends only on `quirewise_webp` and the C runtime.

## 9. Release verification

```sh
python scripts/make_release.py --work release-work --dist dist
python scripts/make_release.py --verify dist
```

`--verify` checks every file listed in `SHA256SUMS`, rejects missing files,
unexpected files, and any hash mismatch. A tampered package therefore fails
verification with a non-zero exit status. The checksum file can also be
consumed by `sha256sum -c SHA256SUMS` on Unix-like systems.

## 10. Known limitations and non-goals

The retained backlog of unsupported standard features, ordered by standard
section and priority, is in [capabilities.md](capabilities.md) (“后续扩展清单
/ Extension backlog”). Unsupported items are not placeholders and are not
counted as supported.

* No lossy encoding, animation encoding, metadata/ICC writing, streaming
  decode, incremental frame delivery, threading, alpha premultiplication,
  colour management, or linear-light compositing.
* VP8 key frames only, 8-bit only; no inter frames, no 10/12-bit, no YUV
  output.
* ICCP/EXIF/XMP payloads are validated for presence/order but not exposed.
* Strict container validation: reserved bits and non-canonical feature flags
  are rejected rather than ignored; unknown chunks are tolerated only where
  the container layout allows them and are not preserved on write.
* The lossless encoder does not optimise compression ratio (fixed literal
  codes); it is intended for correct, deterministic, dependency-free writing
  where file size is secondary.
* The animation decoder renders composited canvases on demand; it does not
  schedule playback or enforce browser-style minimum frame durations.


## Animation cancellation (M7)

`qwwebp_animation_set_cancel(animation, cancel, user)` installs an optional
callback polled during `qwwebp_animation_render_rgba` / `_rgb24`.  A non-zero
return aborts the render with `QW_WEBP_ERR_CANCELLED` (the appended status code
-12), returns no output buffer, frees per-frame temporaries and leaves the
animation reusable: the next render either continues from committed frames or
resets/replays from frame 0 when a frame was being composited at cancellation.
Polling granularity is documented in `webp.h`: frame boundaries, dispose fill
rows, composite rows/every 4096 pixels, snapshot copies in 1 MiB chunks, and
RGB24 conversion rows; a single VP8/VP8L frame decode itself is not
interruptible inside the codec.  NULL animation or NULL callback clears/ignores
safely.
