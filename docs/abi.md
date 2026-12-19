# Public ABI and symbol manifest

* Version: `1.0.0` (`QUIREWISE_WEBP_VERSION_STRING`)
* ABI version: `1` (`QUIREWISE_WEBP_ABI_VERSION`, `qwwebp_abi_version()`)
* Header: `include/quirewise/webp/webp.h`
* CMake target: `Quirewise::Webp` (package `QuirewiseWebp`, config mode)
* Libraries: `libquirewise_webp.a` (static), `libquirewise_webp.so` /
  `libquirewise_webp.dylib` / `libquirewise_webp.dll` + import library
  (shared; MinGW prefixes the DLL as `libquirewise_webp.dll`)

An ABI bump is required for any incompatible change to the declarations,
struct layouts, enum values or ownership rules below. New functions may be
added within ABI 1; existing status values and enum values are append-only.

## Exported symbols (25)

The shared library exports only the functions declared with `QW_WEBP_API` in
the public header. The verified Windows x64 DLL exports exactly this set:

```
qwwebp_abi_version
qwwebp_version_string
qwwebp_status_name
qwwebp_free
qwwebp_probe
qwwebp_parse
qwwebp_decode_rgba
qwwebp_decode_rgb24
qwwebp_rgba_to_rgb24_over_white
qwwebp_vp8_decode_rgba
qwwebp_vp8l_decode_rgba
qwwebp_alpha_decode
qwwebp_encode_lossless
qwwebp_vp8l_encode_rgba
qwwebp_animation_create
qwwebp_animation_create_borrowed
qwwebp_animation_free
qwwebp_animation_canvas
qwwebp_animation_frame_count
qwwebp_animation_loop_count
qwwebp_animation_background
qwwebp_animation_frame_info
qwwebp_animation_frame_duration
qwwebp_animation_render_rgba
qwwebp_animation_render_rgb24
```

Internal helpers (`qwwebp_document_parse`, `qwwebp_vp8_parse_keyframe_header`,
etc.) are compiled into the static archive for the in-tree coverage tests but
are **not** part of the public ABI and are hidden from shared-library exports
(`C_VISIBILITY_PRESET hidden` on Unix-like builds, explicit `dllexport` on
Windows). They may change or disappear without an ABI bump.

## Struct and enum layout

* `QwWebPInfo`: 9 fixed-width fields + 3 reserved bytes; field order and types
  are part of ABI 1.
* `QwWebPFrameInfo`: 12 fixed-width fields + 3 reserved bytes.
* Enums (`QwWebPStatus`, `QwWebPCodec`, `QwWebPBlend`, `QwWebPDispose`,
  `QwWebPPixelFormat`) use `int`-compatible representation; values are part
  of ABI 1. Status values are 0 and negative; `QW_WEBP_CODEC_VP8 = 1`,
  `QW_WEBP_CODEC_VP8L = 2`; blend ALPHA=0/NONE=1; dispose NONE=0/BACKGROUND=1;
  pixel format RGBA8=0/RGB24=1/GRAY8=2.

## Ownership and failure rules

* All returned buffers are `malloc`-owned and freed with `qwwebp_free()`.
* On failure, required out pointers are set to `NULL` and no partial object is
  returned. `out_info` is zeroed on parse failure.
* `QwWebPAnimation` created by `qwwebp_animation_create` owns a copy of the
  input; `_borrowed` requires caller buffer lifetime through
  `qwwebp_animation_free`.
* `QwWebPAnimation` objects are not thread-safe; independent objects are
  independent.
* No callback, allocator, logging or error-object hooks exist; the library is
  deterministic and performs no I/O.

## Compatibility with the wider Quirewise status taxonomy

`QwWebPStatus` numeric values match the Quirewise `QwStatus` values for the
codes that are returned (`0`, `-1`, `-2`, `-4`, `-5`, `-6`, `-11`, `-14`), so
Quirewise image adapters can cast/map directly. `QW_WEBP_ERR_IO = -3` and
`QW_WEBP_ERR_EMPTY = -8` are reserved for adapters and not returned by current
entry points.

## Verified export checks

* `objdump -p install-shared/bin/libquirewise_webp.dll` lists exactly the 25
  names above (25 forwarder entries + 25 named entries, no internal symbols).
* Static consumer imports only `KERNEL32.dll` and `msvcrt.dll`; shared consumer
  imports those plus `libquirewise_webp.dll`.
* Installed `QuirewiseWebpConfigVersion.cmake` accepts `1.x` and rejects other
  major versions (`SameMajorVersion`).
