#ifndef QUIREWISE_WEBP_H
#define QUIREWISE_WEBP_H

/*
 * Quirewise WebP codec, first-party implementation.
 *
 * Self-contained ISO C11: no third-party libraries, no sibling Quirewise
 * packages, no runtime dependencies beyond the C standard library.
 *
 * Implemented in this release:
 *   - RIFF/WebP container: probe, strict structural validation, still and
 *     animated input, ICCP/EXIF/XMP presence, alpha and animation flags.
 *   - VP8 (lossy key frame) 8-bit decode to RGBA8.
 *   - VP8L (lossless) 8-bit decode to RGBA8, including the full VP8L
 *     transform set (predictor, colour, subtract-green, colour-indexing),
 *     LZ77 back-references, colour cache and meta-prefix codes.
 *   - ALPH chunk decode (raw and lossless-compressed, all four filters).
 *   - Still-image lossless VP8L encode from Gray8, RGB24 or RGBA8.
 *   - Animated WebP frame access: canvas size, frame count, per-frame
 *     rectangle, duration, blending method, disposal method, codec, alpha
 *     presence and spec-compliant canvas compositing (RGBA8 or RGB24 over
 *     white).
 *
 * Not implemented (the corresponding calls fail explicitly; there is no
 * placeholder "success" path):
 *   - Lossy VP8 (or any lossy) encoding.
 *   - Animation, metadata or colour-profile writing.
 *   - VP8 inter-frame (non-key-frame) streams.
 *   - 10/12-bit VP8 sample depths, ICC colour management, YUV output.
 *   - Decoding EXIF/XMP/ICCP payloads (their presence is reported only).
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Public symbol visibility / DLL import-export.
 * QUIREWISE_WEBP_SHARED is defined by the installed shared-library target;
 * QUIREWISE_WEBP_BUILDING_SHARED is defined while building it. Only the
 * functions below are part of the exported ABI. */
#if defined(_WIN32)
#  if defined(QUIREWISE_WEBP_BUILDING_SHARED)
#    define QW_WEBP_API __declspec(dllexport)
#  elif defined(QUIREWISE_WEBP_SHARED)
#    define QW_WEBP_API __declspec(dllimport)
#  else
#    define QW_WEBP_API
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define QW_WEBP_API __attribute__((visibility("default")))
#else
#  define QW_WEBP_API
#endif

/* ------------------------------------------------------------------------- */
/* Version and ABI                                                            */
/* ------------------------------------------------------------------------- */

#define QUIREWISE_WEBP_VERSION_MAJOR 1
#define QUIREWISE_WEBP_VERSION_MINOR 0
#define QUIREWISE_WEBP_VERSION_PATCH 0
#define QUIREWISE_WEBP_VERSION_STRING "1.0.0"

/* Bumped only for ABI-incompatible changes to the declarations below. */
#define QUIREWISE_WEBP_ABI_VERSION 1u

QW_WEBP_API uint32_t qwwebp_abi_version(void);
QW_WEBP_API const char *qwwebp_version_string(void);

/* ------------------------------------------------------------------------- */
/* Resource limits                                                            */
/* ------------------------------------------------------------------------- */

/* Decode: maximum canvas/frame side and decoded pixels. */
#define QW_WEBP_MAX_DIMENSION 32768u
#define QW_WEBP_MAX_DECODED_PIXELS 20000000u
/* Decode: maximum number of ANMF frames in one animation. */
#define QW_WEBP_MAX_ANIMATION_FRAMES 4096u
/* Decode: cumulative frame pixels across an animation (DoS guard). */
#define QW_WEBP_MAX_ANIMATION_TOTAL_PIXELS 1000000000u
/* Encode: maximum image side (VP8L/WebP container limit) and output bytes. */
#define QW_WEBP_MAX_ENCODE_DIMENSION 16383u
#define QW_WEBP_MAX_ENCODE_OUTPUT_BYTES (128u * 1024u * 1024u)

/* ------------------------------------------------------------------------- */
/* Status and memory contract                                                 */
/* ------------------------------------------------------------------------- */

/*
 * Status values are stable negative codes. They intentionally use the same
 * numeric values as the wider Quirewise status taxonomy so adapters can map
 * them without a translation table.
 *
 * Memory contract:
 *   - Every successful call that returns pixels or encoded bytes writes a
 *     malloc-owned buffer through its out pointer. The caller releases it
 *     with qwwebp_free(). qwwebp_free(NULL) is a no-op.
 *   - On failure the out pointer is set to NULL (when non-NULL), no buffer is
 *     returned, and no partial object is exposed.
 *   - qwwebp_animation_create() copies the encoded input; the borrowed
 *     variant does not, and the caller must keep the input buffer alive until
 *     qwwebp_animation_free().
 *   - A QwWebPAnimation is not thread-safe. A caller may render frames in any
 *     order on one thread; rendering a frame before the current position
 *     replays from frame 0. Separate animation objects may be used
 *     concurrently.
 *   - All functions accept NULL option pointers where documented; passing an
 *     unexpected NULL argument returns QW_WEBP_ERR_INVALID_ARGUMENT unless
 *     documented otherwise.
 */
typedef enum QwWebPStatus {
    QW_WEBP_OK = 0,
    QW_WEBP_ERR_INVALID_ARGUMENT = -1,
    QW_WEBP_ERR_OUT_OF_MEMORY = -2,
    QW_WEBP_ERR_IO = -3,
    QW_WEBP_ERR_FORMAT = -4,
    QW_WEBP_ERR_UNSUPPORTED = -5,
    QW_WEBP_ERR_DECODE = -6,
    QW_WEBP_ERR_EMPTY = -8,
    QW_WEBP_ERR_RESOURCE_LIMIT = -11,
    QW_WEBP_ERR_CANCELLED = -12,
    QW_WEBP_ERR_INTERNAL = -14
} QwWebPStatus;

/* Stable lower-case token for a status ("ok", "format", "unsupported", ...). */
QW_WEBP_API const char *qwwebp_status_name(QwWebPStatus status);

/* Releases any buffer returned by this library. NULL is accepted. */
QW_WEBP_API void qwwebp_free(void *memory);

/* ------------------------------------------------------------------------- */
/* Capability enums                                                           */
/* ------------------------------------------------------------------------- */

typedef enum QwWebPCodec {
    QW_WEBP_CODEC_VP8 = 1,  /* lossy VP8 key frame */
    QW_WEBP_CODEC_VP8L = 2  /* lossless VP8L */
} QwWebPCodec;

/* ANMF Blending method bit (B). 0 = alpha-blend, 1 = do not blend. */
typedef enum QwWebPBlend {
    QW_WEBP_BLEND_ALPHA = 0,
    QW_WEBP_BLEND_NONE = 1
} QwWebPBlend;

/* ANMF Disposal method bit (D). 0 = leave canvas, 1 = fill frame rect with
 * the ANIM background colour. */
typedef enum QwWebPDispose {
    QW_WEBP_DISPOSE_NONE = 0,
    QW_WEBP_DISPOSE_BACKGROUND = 1
} QwWebPDispose;

/* Packed, row-major input pixel layouts accepted by the lossless encoder. */
typedef enum QwWebPPixelFormat {
    QW_WEBP_PIXEL_RGBA8 = 0, /* 4 bytes per pixel: R,G,B,A */
    QW_WEBP_PIXEL_RGB24 = 1, /* 3 bytes per pixel: R,G,B */
    QW_WEBP_PIXEL_GRAY8 = 2  /* 1 byte per pixel; stored as R=G=B, A=255 */
} QwWebPPixelFormat;

/* ------------------------------------------------------------------------- */
/* Container inspection                                                       */
/* ------------------------------------------------------------------------- */

/* Returns 1 when the leading bytes are a RIFF/WEBP signature, 0 otherwise.
 * This is a cheap signature check; qwwebp_parse() validates the structure. */
QW_WEBP_API int qwwebp_probe(const void *data, size_t size);

typedef struct QwWebPInfo {
    uint32_t width;           /* canvas width in pixels */
    uint32_t height;          /* canvas height in pixels */
    uint32_t frame_count;     /* 1 for a still image, ANMF count for animation */
    uint16_t loop_count;      /* ANIM loop count; 0 means infinitely. Still: 0 */
    uint32_t background_argb; /* ANIM background as 0xAARRGGBB. Still: 0 */
    uint8_t has_animation;    /* 1 when ANIM/ANMF chunks are present */
    uint8_t has_alpha;        /* 1 when any frame carries transparency */
    uint8_t has_iccp;         /* 1 when an ICCP chunk is present (not decoded) */
    uint8_t has_exif;         /* 1 when an EXIF chunk is present (not decoded) */
    uint8_t has_xmp;          /* 1 when an XMP  chunk is present (not decoded) */
    uint8_t reserved[3];      /* always zero */
} QwWebPInfo;

/* Validates the complete RIFF structure and every frame sub-chunk, then
 * reports canvas and feature metadata. Returns QW_WEBP_ERR_FORMAT for
 * malformed input, QW_WEBP_ERR_RESOURCE_LIMIT when limits are exceeded and
 * QW_WEBP_ERR_UNSUPPORTED when the file is structurally valid but outside
 * the supported WebP subset. On failure *out_info is zeroed. */
QW_WEBP_API QwWebPStatus qwwebp_parse(const void *data, size_t size, QwWebPInfo *out_info);

/* ------------------------------------------------------------------------- */
/* Still-image decoding                                                       */
/* ------------------------------------------------------------------------- */

/*
 * Decodes a still WebP (VP8 or VP8L, optionally with an ALPH chunk) to a
 * newly allocated RGBA8 buffer (width * height * 4, row-major, no padding,
 * alpha preserved and never flattened). The caller frees the buffer with
 * qwwebp_free(). Animated input is rejected with QW_WEBP_ERR_UNSUPPORTED:
 * use the animation API below so no frame is silently dropped.
 * out_width/out_height may be NULL.
 */
QW_WEBP_API QwWebPStatus qwwebp_decode_rgba(const void *data, size_t size,
                                uint8_t **out_rgba, uint32_t *out_width,
                                uint32_t *out_height);

/*
 * Same as qwwebp_decode_rgba(), but composites the decoded RGBA over an
 * opaque white background and returns RGB24 (width * height * 3, row-major).
 * This convenience exists for consumers whose target pixel format has no
 * alpha channel; it discards transparency by design. Prefer
 * qwwebp_decode_rgba() whenever alpha matters.
 */
QW_WEBP_API QwWebPStatus qwwebp_decode_rgb24(const void *data, size_t size,
                                 uint8_t **out_rgb, uint32_t *out_width,
                                 uint32_t *out_height);

/*
 * Converts an RGBA8 buffer to RGB24 over opaque white using
 *   out = (rgb * a + 255 * (255 - a) + 127) / 255
 * per channel. width * height must not exceed QW_WEBP_MAX_DECODED_PIXELS.
 * Returns QW_WEBP_ERR_INVALID_ARGUMENT for bad pointers/size and
 * QW_WEBP_ERR_RESOURCE_LIMIT for oversized images.
 */
QW_WEBP_API QwWebPStatus qwwebp_rgba_to_rgb24_over_white(const uint8_t *rgba,
                                             uint32_t width, uint32_t height,
                                             uint8_t *out_rgb);

/* ------------------------------------------------------------------------- */
/* Low-level chunk decoding                                                   */
/* ------------------------------------------------------------------------- */

/*
 * Decode a raw 'VP8 ' or 'VP8L' chunk payload (the bytes after the 8-byte
 * chunk header inside the RIFF container, without ALPH) to RGBA8. width and
 * height must match the dimensions carried in the bitstream; for VP8, alpha
 * is 255. These entry points are for conformance tests and callers that
 * already parsed the container; most users should call qwwebp_decode_rgba().
 * out_rgba is freed with qwwebp_free().
 */
QW_WEBP_API QwWebPStatus qwwebp_vp8_decode_rgba(const uint8_t *data, size_t size,
                                    uint32_t width, uint32_t height,
                                    uint8_t **out_rgba);
QW_WEBP_API QwWebPStatus qwwebp_vp8l_decode_rgba(const uint8_t *data, size_t size,
                                     uint32_t width, uint32_t height,
                                     uint8_t **out_rgba);

/*
 * Decode an ALPH chunk payload (the bytes after the 'ALPH' chunk header; the
 * first byte is the flags byte) into width * height 8-bit alpha samples.
 * Supports compression methods 0 (raw, with filters) and 1 (lossless VP8L
 * stream, taking the green channel). out_alpha is freed with qwwebp_free().
 */
QW_WEBP_API QwWebPStatus qwwebp_alpha_decode(const uint8_t *data, size_t size,
                                 uint32_t width, uint32_t height,
                                 uint8_t **out_alpha);

/* ------------------------------------------------------------------------- */
/* Encoding                                                                   */
/* ------------------------------------------------------------------------- */

/*
 * Encodes a still image as a complete RIFF/WebP file containing a single
 * VP8L (lossless) chunk. The result decodes bit-exactly to the input pixels
 * (RGBA8 preserves alpha; Gray8 is encoded as R=G=B and decodes as RGBA with
 * alpha 255; RGB24 decodes with alpha 255). No transforms, LZ77, colour
 * cache or entropy optimisation are used, so output is approximately four
 * bytes per pixel plus framing; it is a real, spec-conforming lossless
 * encoder, not a size-optimised one.
 *
 * Limitations, reported explicitly: lossy (VP8) encoding, animation
 * encoding and metadata/ICC writing are not implemented.
 * On success *out_data is malloc-owned and released with qwwebp_free();
 * *out_size is the total RIFF byte length.
 */
QW_WEBP_API QwWebPStatus qwwebp_encode_lossless(const uint8_t *pixels, uint32_t width,
                                    uint32_t height, QwWebPPixelFormat format,
                                    uint8_t **out_data, size_t *out_size);

/*
 * Encodes RGBA8 pixels to a raw VP8L chunk payload (no RIFF header) for
 * callers that build their own container or animation. The caller frees the
 * buffer with qwwebp_free(). Width/height limits are those of
 * qwwebp_encode_lossless().
 */
QW_WEBP_API QwWebPStatus qwwebp_vp8l_encode_rgba(const uint8_t *rgba, uint32_t width,
                                     uint32_t height, uint8_t **out_data,
                                     size_t *out_size);

/* ------------------------------------------------------------------------- */
/* Animated WebP frame access                                                 */
/* ------------------------------------------------------------------------- */

typedef struct QwWebPAnimation QwWebPAnimation;

typedef struct QwWebPFrameInfo {
    uint32_t x;          /* left edge on canvas in pixels (ANMF X * 2) */
    uint32_t y;          /* top edge on canvas in pixels (ANMF Y * 2) */
    uint32_t width;      /* frame width in pixels */
    uint32_t height;     /* frame height in pixels */
    uint32_t duration_ms;/* display time in milliseconds (24-bit field) */
    QwWebPCodec codec;   /* QW_WEBP_CODEC_VP8 or QW_WEBP_CODEC_VP8L */
    QwWebPBlend blend;   /* ANMF B bit: alpha-blend (0) or overwrite (1) */
    QwWebPDispose dispose;/* ANMF D bit: none (0) or background (1) */
    uint32_t flags;      /* raw ANMF flags byte (bits 0=D, 1=B; others 0) */
    uint8_t has_alpha;   /* 1 when this frame carries an alpha channel */
    uint8_t reserved[3]; /* always zero */
} QwWebPFrameInfo;

/*
 * Opens an animated WebP and prepares incremental canvas compositing.
 * Animated input only: a still WebP returns QW_WEBP_ERR_UNSUPPORTED.
 * qwwebp_animation_create() copies the encoded bytes; the _borrowed variant
 * references the caller's buffer, which must stay alive and unmodified until
 * qwwebp_animation_free(). Non-WebP or malformed input returns
 * QW_WEBP_ERR_FORMAT; a structurally valid still WebP returns
 * QW_WEBP_ERR_UNSUPPORTED.
 *
 * The animation object owns its decoded state and exposes:
 *   - canvas dimensions and loop count;
 *   - frame count and per-frame metadata (rectangle, duration, blend, dispose,
 *     codec, alpha presence);
 *   - composited canvas frames as RGBA8 (alpha preserved) or as RGB24 over
 *     white (legacy/opaque convenience).
 *
 * Compositing follows the WebP container specification:
 *   - the canvas starts filled with background_argb;
 *   - before each frame, if the previous frame's dispose is BACKGROUND, its
 *     rectangle is refilled with background_argb;
 *   - each frame is rendered at (x, y): blend ALPHA uses the spec source-over
 *     formula with exact integer rounding; blend NONE overwrites the rectangle;
 *   - a frame without alpha has alpha 255, so alpha-blend behaves as overwrite.
 * Frame order is display order (0-based). Frame 0 is the first displayed
 * frame; there is no separate default/still image in an animated file.
 */
QW_WEBP_API QwWebPStatus qwwebp_animation_create(const void *data, size_t size,
                                     QwWebPAnimation **out_animation);
QW_WEBP_API QwWebPStatus qwwebp_animation_create_borrowed(const void *data, size_t size,
                                              QwWebPAnimation **out_animation);

QW_WEBP_API void qwwebp_animation_free(QwWebPAnimation *animation);

/* Cooperative cancellation for animated rendering (appended API; ABI 1
 * unchanged).  The callback returns non-zero to request cancellation and is
 * polled by qwwebp_animation_render_rgba/rgb24:
 *   - before rendering and before/after each frame's dispose fill, decode and
 *     canvas composite (so a jump from next_frame to `index` can stop between
 *     frames);
 *   - inside the canvas fill, background dispose fill, alpha-blend composite
 *     and snapshot-copy loops (at least every 4096 pixels / 1 MiB copied);
 *   - between rows of the RGB24 conversion.
 * A cancelled render returns QW_WEBP_ERR_CANCELLED, publishes no output
 * buffer, frees all temporary frame buffers, and leaves the animation usable:
 * frames already committed before cancellation remain a valid prefix, and the
 * next render either continues from them or resets/replays for an earlier
 * index.  Granularity note: a single VP8/VP8L frame decode itself is one
 * package call without an internal cancel hook, so cancellation inside one
 * very large frame takes effect after that frame's decode returns (the
 * surrounding compositing/snapshot loops are interruptible).  The animation
 * object stays single-threaded; set the callback before rendering.  Passing a
 * NULL callback clears it; `user` is passed through unchanged. */
typedef int (*QwWebPCancelFn)(void *user);
QW_WEBP_API void qwwebp_animation_set_cancel(QwWebPAnimation *animation,
                                             QwWebPCancelFn cancel,
                                             void *user);

/* Canvas size and loop count (0 = infinite). NULL animation is invalid for
 * the dimension accessor; the loop-count accessor returns 0 for NULL. */
QW_WEBP_API QwWebPStatus qwwebp_animation_canvas(const QwWebPAnimation *animation,
                                     uint32_t *out_width,
                                     uint32_t *out_height);
QW_WEBP_API size_t qwwebp_animation_frame_count(const QwWebPAnimation *animation);
QW_WEBP_API uint16_t qwwebp_animation_loop_count(const QwWebPAnimation *animation);
/* Background colour as 0xAARRGGBB (the ANIM chunk stores BGRA bytes). */
QW_WEBP_API uint32_t qwwebp_animation_background(const QwWebPAnimation *animation);

/* Per-frame metadata. index must be < frame count. */
QW_WEBP_API QwWebPStatus qwwebp_animation_frame_info(const QwWebPAnimation *animation,
                                         size_t index,
                                         QwWebPFrameInfo *out_info);
QW_WEBP_API QwWebPStatus qwwebp_animation_frame_duration(const QwWebPAnimation *animation,
                                             size_t index,
                                             uint32_t *out_duration_ms);

/*
 * Renders the composited canvas at frame `index` (display order). The
 * returned buffer is a snapshot owned by the caller and freed with
 * qwwebp_free(): RGBA8 (width * height * 4, alpha preserved) for _rgba, or
 * RGB24 over white (width * height * 3) for _rgb24. out_width/out_height may
 * be NULL. Rendering a frame before the current position resets and replays
 * from frame 0, so random access is supported. On failure no buffer is
 * returned and the animation's position is left unchanged if the failure
 * happens before any frame is committed.
 */
QW_WEBP_API QwWebPStatus qwwebp_animation_render_rgba(QwWebPAnimation *animation,
                                          size_t index, uint8_t **out_rgba,
                                          uint32_t *out_width,
                                          uint32_t *out_height);
QW_WEBP_API QwWebPStatus qwwebp_animation_render_rgb24(QwWebPAnimation *animation,
                                           size_t index, uint8_t **out_rgb,
                                           uint32_t *out_width,
                                           uint32_t *out_height);

#ifdef __cplusplus
}
#endif

#endif /* QUIREWISE_WEBP_H */
