# Quirewise WebP

A standalone **WebP decoder, lossless encoder and animation frame access**
library in ISO C11. Self-contained: no third-party libraries and no sibling
Quirewise packages. Only the C standard library is required.

* Public header: `include/quirewise/webp/webp.h`
* CMake package: `find_package(QuirewiseWebp 1.0 CONFIG REQUIRED)`,
  target `Quirewise::Webp`
* Independent version: `1.0.0`; ABI: `QUIREWISE_WEBP_ABI_VERSION` = 1
* License: Apache-2.0 (see [LICENSE](LICENSE))
* Dependencies: none beyond the C standard library; see
  [DEPENDENCIES.md](DEPENDENCIES.md) and the ABI manifest in [docs/abi.md](docs/abi.md)

## Capability matrix

Status meanings: **verified（已实现并实测）** = implemented and covered by the
in-tree tests and/or independent reference cross-checks;
**implemented（已实现未实测）** = available but with narrower test coverage;
**probe only（仅探测）** = signature recognition only; **unsupported（不支持）**
= no code path, calls fail explicitly or the API does not exist (never a
placeholder success); **placeholder（占位）** = always-failing placeholder (none
here); **N/A** = the concept does not apply to WebP. The full standard-coverage
table and the retained extension backlog are in
[docs/capabilities.md](docs/capabilities.md).

| Area | Feature | Status | Notes |
|---|---|---|---|
| Container | RIFF/WebP probe (`WEBP` @ 8) | verified | `qwwebp_probe` |
| Container | Full structural validation (`qwwebp_parse`) | verified | Simple VP8/VP8L; extended VP8X/ICCP/ALPH/ANIM/ANMF; strict chunk order, sizes, padding, reserved bits; reports canvas, frame count, loop, background, alpha, ICCP/EXIF/XMP presence |
| Container | Metadata payloads (ICCP/EXIF/XMP) | unsupported | Presence is reported; payloads are not decoded or written |
| Decode | VP8 lossy key frame, 8-bit | verified | Segmentation, loop filter, token partitions 1/2/4/8, all B_PRED modes, multiple macroblocks, odd dimensions, fancy chroma upsampling; YCbCr→RGB |
| Decode | VP8L lossless, 8-bit RGBA | verified | Full VP8L stream: transforms (predictor, colour, subtract-green, colour-indexing), LZ77, colour cache, meta-prefix, multiple Huffman groups |
| Decode | ALPH chunk | verified | Compression 0 (raw) and 1 (lossless), filters 0–3; preprocessing bits ignored per spec |
| Decode | Static RGBA8 output | verified | `qwwebp_decode_rgba`, alpha preserved |
| Decode | Static RGB24 over opaque white | verified | `qwwebp_decode_rgb24` convenience; discards alpha by design |
| Decode | Raw VP8 / VP8L / ALPH chunk entry points | verified | `qwwebp_vp8_decode_rgba`, `qwwebp_vp8l_decode_rgba`, `qwwebp_alpha_decode` |
| Decode | VP8 inter frames (non-key-frame) | unsupported | Key frames only; inter-frame input is rejected |
| Decode | 10/12-bit VP8 / YUV output | unsupported | 8-bit RGBA/RGB output only |
| Encode | Still lossless VP8L from Gray8, RGB24, RGBA8 | verified | `qwwebp_encode_lossless`; RGBA8 preserves alpha; raw payload via `qwwebp_vp8l_encode_rgba` |
| Encode | Lossy VP8 (or any lossy) encoding | unsupported | No API; no placeholder |
| Encode | Animation, ICCP/EXIF/XMP writing | unsupported | No API; no placeholder |
| Animation | ANIM/ANMF parsing and validation | verified | Canvas, loop count, background, frame rectangles, duration, B/D flags, codec, per-frame alpha |
| Animation | Frame count, order, per-frame duration | verified | `qwwebp_animation_frame_count`, `qwwebp_animation_frame_duration`, `qwwebp_animation_frame_info` |
| Animation | Blend (alpha / overwrite) and dispose (none / background) | verified | Spec compositing; RGBA canvas preserves alpha |
| Animation | Random access and sequential rendering | verified | `qwwebp_animation_render_rgba` / `_rgb24`; backward seeks replay from frame 0 |
| Animation | Canvas background and dispose-to-background | verified | ANIM background colour used; see “Behaviour notes” below |
| Animation | Playback scheduling / wall-clock loop timing | unsupported | Caller applies `duration_ms` and `loop_count`; decoder only reports and renders frames |
| Animation | Animation encoding | unsupported | Decoder/reader only |
| Multi-page | Multiple pages per file | N/A | WebP defines a still image or an animation, not multi-page documents |

### Partially supported subsets and limits

* **VP8 decode** is a key-frame-only, 8-bit decoder. It rejects inter frames,
  unsupported versions, non-zero colour space, and streams outside the
  configured resource limits. YCbCr→RGB uses fixed-point BT.601-style
  coefficients; decoders may differ by small rounding amounts on lossy input.
* **VP8L encode** is a real, spec-conforming lossless encoder but deliberately
  simple: no transforms, no LZ77 back-references, no colour cache, one Huffman
  group with fixed 8-bit literal codes. Output is roughly four bytes per pixel
  plus framing (larger than an optimised encoder) and decodes bit-exactly.
* **Alpha blending** uses the container-specification formula with exact
  integer rounding. libwebp's fixed-point animation decoder can differ by at
  most 1 LSB per channel on partially transparent blends.
* **Background colour**: the ANIM background colour (including a non-opaque
  alpha) initialises the canvas and fills disposed frame rectangles, following
  the container specification's canvas-assembly pseudocode. Some viewers
  (including libwebp's `WebPAnimDecoder`) treat it as a hint and start
  transparent instead; for non-opaque/non-zero backgrounds the rendered
  canvases therefore differ. Frame content, rectangles and disposal geometry
  agree.
* **Blending colour space**: blending is performed on sRGB-encoded 8-bit
  values; linear-light blending (a SHOULD in the container specification) is
  not implemented.
* **Container strictness**: chunk ordering for reconstruction/colour chunks is
  enforced, reserved bits must be zero, odd chunk padding must be zero, and
  VP8X feature flags must agree with the chunks present. Files that rely on
  future reserved-bit extensions or non-canonical feature flags are rejected
  rather than silently interpreted.
* **Resource limits** (see `webp.h`): maximum dimension 32768, maximum decoded
  pixels 20,000,000, maximum 4096 animation frames, cumulative frame pixels
  1,000,000,000, encoder dimension 16383, encoder output 128 MiB.
* **No streaming**: the complete encoded input is parsed in memory; the
  animation object holds one RGBA canvas.

## 后续扩展清单（扩展计划 / Extension backlog）

以下未支持的标准特性全部保留为后续扩展项；**均不属于 1.0.0 能力，不计为已支持，也不存在占位成功路径**。完整表（含标准章节、依赖与状态）见 [docs/capabilities.md](docs/capabilities.md)。

| 优先级 | 扩展项 |
|---|---|
| P1 | 有损编码（VP8 关键帧，8-bit；含 ALPH 写出）；动画编码与封装（`ANIM`/`ANMF` 写出）；元数据写出与负载读取（`ICCP`/`EXIF`/`XMP`）；VP8 帧间/非关键帧解码 |
| P2 | VP8 10/12-bit 与 YUV 输出；ICC 色彩管理与线性光 alpha 混合；流式/增量解码与有界内存；播放调度辅助；压缩率/速度优化（VP8L 变换、LZ77、cache、meta-prefix 等）；容器策略可配置与未知 chunk 写回保留；ALPH 编码/预处理；原始帧（未合成）访问与可定制合成；线程/并发与缓存预算 |
| P3 | 平台矩阵实机验证（Linux GCC/Clang、macOS、Windows MSVC）；ASan/LSan/Valgrind、持续 fuzz 与性能基准；WebP conformance 语料/运行器映射；API/ABI 增强（错误详情、分配器钩子、取消/预算、可 seek reader） |

**N/A**：多页（WebP 仅静态图或动画；动画帧由 `QwWebPAnimation` 暴露，不属于多页文档）。扩展项在实现、测试并留证之前不得从“不支持”改为已支持；本清单不构成发布日期承诺，并在后续版本中持续保留。

## API overview

```c
#include "quirewise/webp/webp.h"

QwWebPInfo info;
if (qwwebp_parse(data, size, &info) == QW_WEBP_OK) {
    /* info.width, info.height, info.frame_count, info.has_animation, ... */
}

uint8_t *rgba = NULL;
uint32_t width = 0, height = 0;
if (qwwebp_decode_rgba(data, size, &rgba, &width, &height) == QW_WEBP_OK) {
    /* width * height * 4, row-major RGBA8, alpha preserved */
    qwwebp_free(rgba);
}

/* Lossless encode (Gray8 / RGB24 / RGBA8), output free with qwwebp_free. */
uint8_t *webp = NULL;
size_t webp_size = 0;
if (qwwebp_encode_lossless(rgba, width, height, QW_WEBP_PIXEL_RGBA8,
                           &webp, &webp_size) == QW_WEBP_OK) {
    qwwebp_free(webp);
}

/* Animation frame access. */
QwWebPAnimation *animation = NULL;
if (qwwebp_animation_create(data, size, &animation) == QW_WEBP_OK) {
    size_t count = qwwebp_animation_frame_count(animation);
    for (size_t i = 0; i < count; ++i) {
        QwWebPFrameInfo frame;
        uint8_t *canvas = NULL;
        uint32_t w = 0, h = 0;
        qwwebp_animation_frame_info(animation, i, &frame);
        qwwebp_animation_render_rgba(animation, i, &canvas, &w, &h);
        /* frame.duration_ms, frame.x/y/width/height, frame.blend,
         * frame.dispose, frame.codec, frame.has_alpha; canvas is RGBA8. */
        qwwebp_free(canvas);
    }
    qwwebp_animation_free(animation);
}
```

Error codes are stable negative values compatible with the Quirewise status
taxonomy (`QW_WEBP_OK = 0`, `QW_WEBP_ERR_FORMAT = -4`,
`QW_WEBP_ERR_UNSUPPORTED = -5`, `QW_WEBP_ERR_RESOURCE_LIMIT = -11`, ...).
`qwwebp_status_name()` returns a stable lower-case token. See
[docs/usage.md](docs/usage.md) for the full contract, ownership rules and
animation semantics.

Memory contract: every successful call that returns pixels or encoded bytes
writes a `malloc`-owned buffer released with `qwwebp_free()` (which accepts
`NULL`). On failure no buffer or partial object is returned. Animation objects
created with `qwwebp_animation_create()` own a copy of the encoded input;
`qwwebp_animation_create_borrowed()` borrows the caller's buffer, which must
outlive the animation. Animation objects are not thread-safe; separate objects
may be used concurrently.

## Build

Requires CMake ≥ 3.21 and a C11 compiler. No dependencies.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Static is the default. Build a shared library separately (each install prefix
contains one linkage):

```sh
cmake -S . -B build-shared -DCMAKE_BUILD_TYPE=Release \
  -DQUIREWISE_WEBP_BUILD_SHARED=ON -DBUILD_TESTING=ON
cmake --build build-shared
ctest --test-dir build-shared --output-on-failure
cmake --install build-shared --prefix "$PWD/install-shared"
```

Install the static build with `cmake --install build --prefix <prefix>`. The
install tree contains:

```
include/quirewise/webp/webp.h
lib/libquirewise_webp.a          (or libquirewise_webp.so / quirewise_webp.lib)
bin/libquirewise_webp.dll        (Windows shared, MinGW; MSVC: quirewise_webp.dll)
lib/cmake/QuirewiseWebp/         (package config, version and targets)
share/doc/QuirewiseWebp/         (README, LICENSE, CHANGELOG, SECURITY, DEPENDENCIES, docs/)
```

## Consume from CMake

```cmake
cmake_minimum_required(VERSION 3.21)
project(my_app C)
find_package(QuirewiseWebp 1.0 CONFIG REQUIRED)
add_executable(my_app main.c)
target_link_libraries(my_app PRIVATE Quirewise::Webp)
```

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/install
cmake --build build
```

A minimal consumer using only the public header and installed package is in
[examples/consumer](examples/consumer). The direct-call example
[examples/webp_demo.c](examples/webp_demo.c) is built by default as
`webp_demo`; run it with no arguments for a built-in round-trip, or
`webp_demo info|decode|encode|anim ...`.

## Tests

The repository contains the fixtures and tests, so `ctest` is self-contained
(no network or external tools):

| Test | What it proves |
|---|---|
| `quirewise_webp_public_test` | Public API only: probe/parse, still RGBA/RGB24 decode and goldens, raw VP8/VP8L/ALPH decode, lossless round-trip for Gray8/RGB24/RGBA8 and determinism, alpha preservation, animation metadata/order/duration/blend/dispose on the 11-frame VP8L and 3-frame VP8 fixtures plus three self-made samples (partial frames with blend/dispose, non-opaque background, VP8+ALPH frames), random access, ownership, truncation/corruption/unsupported/resource-limit errors |
| `quirewise_webp_codec_test` | Deep VP8 coverage and reconstruction tests (`tests/webp_vp8_coverage_test.c` and `tests/webp_vp8_recon_test.c` are linked into this test; library sources are compiled directly so internal interfaces stay non-exported): 39 static fixtures (multi-macroblock, odd dimensions, loop filter, segmentation, token partitions, B_PRED modes, probability contexts, ALPH filters), malformed-input cases, frame-count/canvas limits, 512-case deterministic mutation smoke, and RGB goldens for both animation fixtures |

Fixtures live under `tests/data/webp/` with provenance in
[tests/data/PROVENANCE.md](tests/data/PROVENANCE.md). `anim_blend_dispose.webp`
and `anim_background.webp` are generated with the independent libwebp tools
(`cwebp`/`webpmux`) for their containers and decoded frames; expected
composited canvases in `tests/data/webp/expected/` are computed directly from
the container specification by `tests/tools/make_animation_fixtures.py`
(offline development tool; not used by build or tests).

## Release packaging and checksums

`scripts/make_release.py` configures, builds, tests and installs both static
and shared libraries into separate clean prefixes, archives source plus the
two install trees, and writes `SHA256SUMS`:

```sh
python scripts/make_release.py --work release-work --dist dist
python scripts/make_release.py --verify dist        # exits non-zero on tamper
```

The source archive is produced with `git archive HEAD` and requires a clean
working tree. A modified, added, missing or replaced release file is rejected
by `--verify`. The generated `SHA256SUMS` uses the conventional
`<sha256>  <filename>` format and can also be checked with
`sha256sum -c SHA256SUMS` on Unix-like systems.

## Verified platforms

| Platform | Compiler / build | Status |
|---|---|---|
| Windows x64 | GCC 15.2 (MinGW-w64), CMake, Ninja; static and shared; installed consumer | verified for 1.0.0 |
| Linux x64 | GCC and Clang; static and shared; installed consumer | CI workflow configured; not run for this local release |
| macOS | AppleClang; static; installed consumer | CI workflow configured; not run for this local release |
| Windows x64 | MSVC (`cl`) | CI workflow configured; not run for this local release |

## Provenance and licence

Apache-2.0 licensed; see [LICENSE](LICENSE). The VP8/VP8L/ALPH/container codec was
extracted from the in-house Quirewise image codec (Apache-2.0) and adapted to this
standalone public API; no third-party source code, libraries, generated tables
or ported implementations are included. VP8 probability and quantiser tables
are standard RFC 6386 constants transcribed in this project for the in-house
decoder. Test fixtures are synthetic and contain no third-party imagery; see
[tests/data/PROVENANCE.md](tests/data/PROVENANCE.md).




