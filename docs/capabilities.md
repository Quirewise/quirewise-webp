# Quirewise WebP capability matrix and extension backlog

Version 1.0.0 · ABI 1 · Apache-2.0 · public header `include/quirewise/webp/webp.h`

This document is the authoritative capability overview for the standalone
`quirewise-webp` package. It complements the summary in [README](../README.md)
and the API guide in [usage.md](usage.md).

Status vocabulary (never mixed):

* **verified** — implemented and covered by in-tree tests and/or independent
  reference cross-checks in the current verification record.
* **implemented** — available but with narrower evidence.
* **probe only** — signature/header inspection only.
* **unsupported** — no implementation and no placeholder success path.
* **N/A** — not applicable to WebP.

No placeholder, skeleton or constant-failure path is counted as supported.
Everything not marked **verified** is listed in the extension backlog below;
nothing in that backlog is part of 1.0.0.

## Standard coverage

| Standard / section | Feature | Status | Notes |
|---|---|---|---|
| WebP Container: RIFF header, chunk padding, sizes | Probe and structural validation | verified | `qwwebp_probe`, `qwwebp_parse`; strict chunk order/size/padding/reserved-bit/flag checks |
| WebP Container: Simple lossless (`VP8L` only) | Still decode | verified | Full 8-bit VP8L stream; RGBA8 output (alpha preserved) or RGB24 over white |
| WebP Container: Simple lossy (`VP8 ` only) | Still decode | verified | 8-bit key frame; YCbCr→RGB fixed-point; RGBA8 alpha 255 |
| WebP Container: Extended (`VP8X`, `ALPH`, `VP8 `/`VP8L`) | Still decode | verified | VP8+ALPH and VP8L; feature flags validated against chunks |
| WebP Container: `ANIM` / `ANMF` | Animation decode | verified | Canvas, loop count, background, per-frame rectangle, duration, blend/dispose, codec, alpha |
| WebP Container: Canvas assembly and alpha blending | Compositing | verified | Background init, dispose-to-background, spec alpha-blend with exact integer rounding, overwrite when B=1; see behaviour notes |
| WebP Container: `ICCP`, `EXIF`, `XMP ` | Metadata presence | verified | Presence reported; chunk ordering validated; payloads not decoded |
| WebP Container: unknown chunks | Tolerance | verified (partial) | Ignored only where layout allows; not preserved on write; non-canonical known-chunk ordering rejected |
| WebP Container: multi-page | — | N/A | WebP defines a still image or an animation; animation frames are exposed by `QwWebPAnimation` |
| RFC 6386 VP8: key frame, 8-bit | Decode | verified | Segmentation, loop filter, token partitions 1/2/4/8, all B_PRED modes, multi-macroblock, odd dimensions, fancy chroma upsampling; bit-exact vs libwebp 1.6.0 on tested corpus |
| RFC 6386 VP8: inter / non-key frames | Decode | unsupported | Rejected; WebP still/animation frames are key frames |
| RFC 6386 VP8: 10/12-bit and direct YUV output | Decode | unsupported | 8-bit RGBA/RGB output only; high-bit-depth and YUV output are extensions (see X05) |
| WebP Lossless Bitstream: transforms, LZ77, colour cache, meta-prefix, multiple Huffman groups | Decode | verified | Full stream support; colour-indexing, predictor, subtract-green and colour transforms |
| WebP Lossless Bitstream: encoding | Encode | verified (subset) | Real spec-conforming VP8L encoder, fixed 8-bit literal codes: no transforms, LZ77, colour cache or optimisation; RGBA8/RGB24/Gray8 input |
| WebP Container: still lossy encode | Encode | unsupported | No lossy/VP8 encoder; see X01 |
| WebP Container: animation encode | Encode | unsupported | No `ANIM`/`ANMF` writer; see X02 |
| ALPH chunk: compression 0 (raw) and 1 (lossless), filters 0–3 | Decode | verified | Preprocessing bits accepted as informative (level reduction not applied) |
| ALPH chunk: encode | Encode | unsupported | Part of X01/X11 |
| ICC colour management, linear-light blending | Rendering | unsupported | Blending is done on sRGB-encoded values; see X06 |
| Streaming / incremental decode | API | unsupported | Whole input buffer required; see X07 |
| Animation playback scheduling | API | unsupported | Caller applies `duration_ms`/`loop_count`; see X08 |

### Behaviour notes

* **Alpha blending rounding**: the container-specification formula is
  evaluated with exact integer rounding. libwebp's fixed-point animation
  decoder can differ by at most 1 LSB per channel on semi-transparent blends.
* **Background colour**: `ANIM` background (including alpha) initialises the
  canvas and fills disposed rectangles, following the container
  specification's canvas-assembly pseudocode. libwebp's `WebPAnimDecoder`
  treats the background as a transparent hint, so non-opaque/non-zero
  backgrounds differ by design; frame rectangles and disposal geometry agree.
* **VP8 colour conversion**: fixed-point BT.601-style YCbCr→RGB; decoders may
  differ by small rounding amounts on lossy input in general, though the
  tested corpus matched libwebp bit-exactly.
* **Strict validation**: reserved bits must be zero, reconstruction/colour
  chunks must follow canonical order, and VP8X flags must match present
  chunks; files relying on future reserved-bit extensions are rejected.

## 后续扩展清单（扩展计划 / Extension backlog）

This is the retained backlog of unsupported standard features and planned
extensions. **None of these items is implemented in 1.0.0, none is counted as
supported, and the list is not a release-date commitment.** Every item must
be implemented, tested and evidenced before its matrix status changes to
verified. Priorities: **P1** = next-stage priority for broader bidirectional
coverage; **P2** = subsequent capability/quality/API extension; **P3** =
platform, verification and tooling work.

| ID | Priority | Standard / area | Extension item | Current status | Notes / dependency |
|---|---|---|---|---|---|
| X01 | P1 | WebP Container "Simple/Extended lossy" + RFC 6386 VP8 | 有损编码：静态有损编码（8-bit VP8 关键帧、质量/量化控制、VP8+ALPH 写出） | unsupported | Real VP8 encoder incl. quantisation, loop filter, token coding, rate/quality trade-off; no placeholder exists today |
| X02 | P1 | WebP Container "Animation" (`ANIM`/`ANMF`) | 动画编码与封装（帧时长/矩形/blend-dispose/loop/背景；VP8L 和/或 VP8 帧） | unsupported | Could reuse the VP8L encoder and container writer; requires frame muxer, validation and tests |
| X03 | P1 | WebP Container "Color Profile" / "Metadata" | 元数据写出与负载读取/透传（`ICCP`/`EXIF`/`XMP`；重编码时可选复制） | unsupported | Current API reports chunk presence and validates order only |
| X04 | P1 | RFC 6386 VP8 | VP8 帧间/非关键帧解码（帧间预测、运动矢量、参考帧管理） | unsupported | WebP still/animation use key frames; needed for standalone VP8 completeness |
| X05 | P2 | RFC 6386 VP8 / WebP | VP8 高位深（10/12-bit）与 YUV/色度直接输出；可选 BT.601/BT.709 转换 | unsupported | Current subset is 8-bit RGBA/RGB only; high-bit-depth is outside the current 8-bit WebP subset and must be specified before implementation |
| X06 | P2 | WebP Container colour profile + blending note | ICC 色彩管理与线性光 alpha 混合（sRGB/线性转换、profile 应用） | unsupported | Current blending operates on sRGB-encoded values; spec marks linear blending as SHOULD |
| X07 | P2 | WebP Container / API | 流式/增量解码与有界内存（增量 RIFF/chunk 输入、调用方分配器/上限、回调交付） | unsupported | Current API requires the complete encoded buffer in memory |
| X08 | P2 | WebP Container "Animation" duration note | 播放调度辅助：最小帧时长钳制、循环计时、帧截止时间 | unsupported | Library reports `duration_ms`/`loop_count`; scheduling remains application policy |
| X09 | P2 | WebP Lossless Bitstream / RFC 6386 VP8 | 压缩率/速度优化：VP8L 变换、LZ77、colour cache、meta-prefix Huffman、多组码；有损码率控制/熵编码 | unsupported | Current lossless encoder is a conforming fixed-literal-code subset (~4 bytes/pixel) |
| X10 | P2 | WebP Container "Unknown Chunks" / reserved fields | 容器策略可配置与重写保留：写出时保留未知 chunk、可选放宽保留位处理、显式尾部数据策略 | unsupported | Current behaviour is strict validation; no writer to preserve chunks |
| X11 | P2 | WebP Container "Alpha" | ALPH 编码与高级 alpha 处理：有损 alpha、抖动、按 informative level-reduction 提示处理 | unsupported | Current decoder accepts preprocessing bits as informative but does not apply level reduction |
| X12 | P2 | WebP Container "Canvas Assembly" | 原始帧（未合成）访问与可定制合成钩子；可 seek 帧缓存 | unsupported | Current API exposes composited canvases plus per-frame metadata; raw frames would let advanced callers re-composite |
| X13 | P2 | Library/API | 线程/并发：并行帧解码、线程安全快照、显式内存/输出预算 | unsupported | Animation objects are documented as not thread-safe; separate objects may be used concurrently |
| X14 | P3 | Platform matrix | 平台实机验证：Linux GCC/Clang、macOS AppleClang、Windows MSVC、32-bit/ARM | unsupported (CI-only) | CI workflow is configured; local verification for 1.0.0 is Windows x64 GCC 15.2 only |
| X15 | P3 | Verification | 内存/模糊/性能验证：ASan/LSan/Valgrind、持续 fuzz、吞吐/内存基准 | unsupported | Deterministic mutation smoke and truncation tests exist; no sanitizer/fuzz/perf campaign yet |
| X16 | P3 | Conformance / corpus | WebP conformance 语料/运行器映射：格式语料条目、来源/许可清单、跨工具差分套件 | unsupported | In-house synthetic fixtures cover the current tests; conformance corpus has no WebP entries yet |
| X17 | P3 | API/ABI | API/ABI 增强：结构化错误详情、分配器钩子、取消/资源预算、可 seek reader 对象 | unsupported | Any breaking change requires ABI 2; additive functions stay within ABI 1 |

**多页（multi-page）不列入扩展清单（N/A）**：WebP 标准只定义静态图或动画，动画帧由
`QwWebPAnimation` 按顺序暴露，不是多页文档；因此多页能力为 N/A，而不是待扩展项。

**Explicitly not a backlog item**: multi-page documents (N/A for WebP). WebP
animations are exposed as ordered frames (`QwWebPAnimation`), not pages.

**Tracking rule**: this extension list, the capability matrix in
[README](../README.md), the package `CHANGELOG.md`, the release notes
produced by downstream consumers and the project verification record must
remain consistent. Unsupported items stay listed here even after
a release is closed; they are removed only when implemented, tested and
evidenced, at which point the corresponding matrix row changes status and the
change is recorded in `CHANGELOG.md`.
