# Test data provenance and licences

All files under `tests/data/` are test fixtures. They are not installed,
exported or shipped in release packages; they exist for `ctest` and fixture
reproducibility.

## `webp/*.webp` (39 still images + 2 animations, 41 files)

Copied byte-for-byte from the in-house Quirewise image repository
(`quirewise-image` commit `2a3c34121142dd0a7f355fdda22af525e07bc408`, Apache-2.0
licence; originally added in commit `236cd67` "Quirewise 0.5.0: image
package"). The upstream provenance record states that the `webp/` fixtures are
small synthetic files generated for the WebP decoder tests and contain no
third-party imagery.

They were produced for independent known-input testing: the VP8 context,
filter, quantiser, segmentation and partition fixtures, and the 11-frame
`rgb_frames_u1.webp` and 3-frame `vp8_context_animation.webp` animations, were
encoded before this standalone package and are not produced by its encoder.
The two animation fixtures were used as independent golden inputs for frame
order, count, duration, blend/dispose flags and RGB output.

SHA-256 hashes of all fixture and expected files are recorded in
`tests/data/webp/SHA256SUMS`. The fixture set may be verified with
`sha256sum -c` (or Python `hashlib`) from `tests/data/webp/`.

## `webp/anim_blend_dispose.webp`, `webp/anim_background.webp` and `expected/`

Generated on 2026-12-16 by `tests/tools/make_animation_fixtures.py` using the
independent libwebp 1.6.0 tools (`cwebp`, `webpmux`, `dwebp`) as offline
encoders/decoders. They are synthetic solid-colour frames (2x2) placed on 6x4,
4x2 and 2x2 canvases; they contain no third-party imagery.

* `anim_blend_dispose.webp`: canvas 6x4, loop 3, transparent background,
  four 2x2 frames at `(0,0)`, `(0,0)`, `(4,2)`, `(2,2)` with durations
  100/200/300/400 ms. Frame 0 is opaque red; frame 1 is half-transparent blue
  blended over frame 0; frame 2 is opaque green with dispose=background and
  blend=none; frame 3 is opaque magenta with blend=none. It exercises partial
  rectangles, alpha blending over opaque and transparent pixels, no-blend
  overwrite and disposal to the background.
* `anim_background.webp`: canvas 4x2, loop 2, background ARGB `0x0A141E28`,
  three 2x2 frames at `(0,0)`, `(0,0)`, `(2,0)` with durations 100/200/300 ms.
  It exercises background initialisation with non-zero, non-opaque alpha,
  alpha blending, and dispose-to-background of an alpha-blended rectangle.

`anim_vp8_alpha.webp`: canvas 2x2, loop 2, transparent background, two
full-canvas lossy VP8+ALPH frames (`cwebp -q 100 -alpha_q 100 -exact`) with
blend=none and dispose=none, durations 100/200 ms. It exercises ALPH inside
ANMF for animated VP8 frames.

`still_metadata.webp`: `rgb_u1.webp` wrapped by `webpmux` with dummy ICC
(128 bytes), EXIF (`Exif\0\0` + 32 bytes) and XMP chunks. The payloads are
synthetic placeholders, not real metadata; the file exercises VP8X feature
flags, metadata presence reporting and chunk-order validation only. Its image
pixels are identical to `rgb_u1.webp`.

`expected/<name>.frame<N>.rgba` are raw RGBA8 canvases. For the two lossless
VP8L samples they are computed directly from the WebP container specification
by the same generator script (ANIM background, ANMF rectangle, blend formula
with exact integer rounding, dispose rule). For `anim_vp8_alpha.webp` they are
the frame pixels decoded independently by libwebp `dwebp -pam` (the frames use
blend=none, so decoded frame pixels equal the composited canvas). They are not
produced by the C decoder under test. The script is an offline development
tool; building the library and running `ctest` do not invoke it and do not
require libwebp.

## Regenerating the self-made fixtures

Requirements: Python 3 (standard library only) and libwebp
`cwebp`/`webpmux`/`dwebp` on `PATH`.

```sh
python tests/tools/make_animation_fixtures.py --out tests/data/webp
```

The generator overwrites `anim_blend_dispose.webp`, `anim_background.webp`,
`anim_vp8_alpha.webp`, `still_metadata.webp` and the files under `expected/`;
hashes may change if a different libwebp version is used even though the
decoded pixels and expected canvases are unchanged. `rgb_u1.webp` must be
present (it is a committed fixture) when regenerating `still_metadata.webp`.
