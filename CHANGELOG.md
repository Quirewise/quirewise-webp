# Changelog

## Unreleased

### Fixed

- VP8 TM_PRED now saturates `left + above - top_left` to the 8-bit range
  before adding the residual, as required by the format.  Previously only the
  final sum was clipped, so negative residuals after an overflowing prediction
  produced wrong luma/chroma pixels (observed in animated WebP frames).  Added
  luma/chroma TM saturation unit coverage and a raw VP8 regression vector.

## 1.0.0 - 2026-12-16

Initial standalone release of `quirewise-webp`.

* Extracted and independently maintained the in-house WebP container parser
  (RIFF/VP8X/ALPH/ANIM/ANMF), VP8 key-frame decoder, VP8L lossless decoder,
  ALPH decoder and VP8L lossless encoder from the Quirewise image codec.
* New public C11 API (`include/quirewise/webp/webp.h`) with independent
  version 1.0.0 and ABI 1, stable status codes, explicit ownership rules and
  `qwwebp_free()`.
* Still-image decode to RGBA8 with alpha preserved (`qwwebp_decode_rgba`);
  explicit RGB24-over-white compatibility helper (`qwwebp_decode_rgb24`).
  Static decode rejects animated input instead of returning the first frame.
* Lossless encoding now accepts Gray8, RGB24 and RGBA8; RGBA8 transparency is
  encoded and round-trips bit-exactly. Raw VP8L payload encoding is available
  via `qwwebp_vp8l_encode_rgba`.
* Animated WebP access migrated to the standalone package:
  * canvas size, loop count, background colour, frame count;
  * per-frame rectangle, duration, codec, raw ANMF flags, typed blend and
    dispose methods, alpha presence;
  * composited canvas snapshots as RGBA8 (alpha preserved) or RGB24 over
    white, with sequential and random access.
* Compositing uses the container-specification alpha-blend formula (exact
  integer rounding), applies dispose-to-background before the next frame, and
  initialises the canvas from the ANIM background colour.
* Standalone CMake build and install: static or shared library, public header,
  `QuirewiseWebp` config package (`Quirewise::Webp`), docs and examples.
* Tests: migrated VP8 coverage/reconstruction suites, animation and error
  tests, public-API acceptance tests with independent fixtures, self-made
  partial-frame animation samples, truncation/corruption/limit cases and
  deterministic mutation smoke.
* Release tooling: `scripts/make_release.py` builds/tests/installs static and
  shared variants, archives source and install trees, writes `SHA256SUMS` and
  verifies/tamper-detects releases.
* CI workflow covering Linux (GCC/Clang), macOS and Windows (MSVC), including
  installed-package consumers and checksum tamper detection.
* Full standard-coverage matrix and the retained extension backlog
  (`docs/capabilities.md`); installed documentation now includes `docs/`.

### Limitations at 1.0.0

* No lossy encoding, animation encoding, metadata/ICC writing.
* VP8 key frames only, 8-bit output only.
* ICCP/EXIF/XMP payloads are not decoded; presence is reported only.
* Lossless encoder uses fixed literal codes (no transforms/LZ77/cache).
* No streaming/incremental decode or linear-light alpha blending.

## 1.1.0 (M7, ABI 1)

* Added append-only cooperative cancellation for animated rendering:
  `qwwebp_animation_set_cancel(animation, cancel, user)` and
  `QW_WEBP_ERR_CANCELLED = -12`.  No existing signature or struct layout
  changed; ABI stays 1.
* `qwwebp_animation_render_rgba` now polls the callback before rendering,
  at each frame boundary before/after the dispose fill, decode and canvas
  composite, inside the canvas fill / background fill / alpha-blend composite
  loops (every few rows / 4096 pixels) and while copying the snapshot (1 MiB
  chunks).  `qwwebp_animation_render_rgb24` polls before rendering and between
  RGB24 conversion rows.
* A cancelled render returns `QW_WEBP_ERR_CANCELLED`, publishes no buffer and
  frees temporary frame buffers.  A torn canvas (cancellation while a frame is
  being composited) marks the incremental state invalid so the next render
  resets and replays from frame 0; subsequent requests therefore produce the
  same output as a fresh animation.
* Granularity note: a single VP8/VP8L frame decode is one package call without
  an internal cancel hook; cancellation inside one very large frame takes
  effect when that frame's decode returns.  Surrounding fill/composite/snapshot
  loops are interruptible.
