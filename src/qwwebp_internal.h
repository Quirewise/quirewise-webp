#ifndef QUIREWISE_WEBP_INTERNAL_H
#define QUIREWISE_WEBP_INTERNAL_H

/*
 * Internal interfaces shared by the Quirewise WebP implementation and its
 * in-tree tests. This header is NOT installed and is not part of the public
 * ABI. The public contract lives in <quirewise/webp/webp.h>.
 */

#include "quirewise/webp/webp.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* ------------------------------------------------------------------------- */
/* Small dependency-free primitives                                           */
/* ------------------------------------------------------------------------- */

static inline int qwwebp_dimensions_within_limits(uint32_t width,
                                                  uint32_t height)
{
    return width != 0u && height != 0u &&
           width <= QW_WEBP_MAX_DIMENSION &&
           height <= QW_WEBP_MAX_DIMENSION &&
           (size_t)width <= (size_t)QW_WEBP_MAX_DECODED_PIXELS / (size_t)height;
}

static inline int qwwebp_checked_size_add(size_t left, size_t right,
                                          size_t *out)
{
    if (!out || right > SIZE_MAX - left) return 0;
    *out = left + right;
    return 1;
}

static inline int qwwebp_checked_size_mul(size_t left, size_t right,
                                          size_t *out)
{
    if (!out || (left != 0u && right > SIZE_MAX / left)) return 0;
    *out = left * right;
    return 1;
}

static inline uint16_t qwwebp_read_u16_le(const uint8_t *data)
{
    return (uint16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8));
}

static inline uint32_t qwwebp_read_u24_le(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16);
}

static inline uint32_t qwwebp_read_u32_le(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static inline void qwwebp_write_u16_le(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
}

static inline void qwwebp_write_u24_le(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
    data[2] = (uint8_t)(value >> 16);
}

static inline void qwwebp_write_u32_le(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
    data[2] = (uint8_t)(value >> 16);
    data[3] = (uint8_t)(value >> 24);
}

/* ------------------------------------------------------------------------- */
/* Container model                                                            */
/* ------------------------------------------------------------------------- */

typedef struct QwWebPFrame {
    const uint8_t *alpha_data;
    size_t alpha_size;
    const uint8_t *image_data;
    size_t image_size;
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    uint32_t duration_ms;
    QwWebPCodec codec;
    QwWebPBlend blend;
    QwWebPDispose dispose;
    uint32_t flags;
    uint8_t has_alpha;
} QwWebPFrame;

typedef struct QwWebPDocument {
    QwWebPFrame *frames;
    size_t frame_count;
    uint32_t width;
    uint32_t height;
    uint32_t background_argb;
    uint16_t loop_count;
    uint8_t has_animation;
    uint8_t has_alpha;
    uint8_t has_iccp;
    uint8_t has_exif;
    uint8_t has_xmp;
} QwWebPDocument;

int qwwebp_document_parse(const void *data, size_t size,
                          QwWebPDocument *out_document);
void qwwebp_document_clear(QwWebPDocument *document);

/* Decode one parsed frame (VP8 or VP8L plus optional ALPH) to RGBA8. */
int qwwebp_decode_frame_rgba(const QwWebPFrame *frame, uint8_t **out_rgba);

/* Shared helper: decode and composite metadata. */
QwWebPStatus qwwebp_animation_frame_info_fill(const QwWebPFrame *frame,
                                              QwWebPFrameInfo *out_info);

/* ------------------------------------------------------------------------- */
/* VP8 decoder internals                                                      */
/* ------------------------------------------------------------------------- */

typedef struct QwWebPVP8Header {
    uint32_t width;
    uint32_t height;
    uint32_t first_partition_size;
    size_t first_partition_offset;
    uint8_t version;
    uint8_t show_frame;
    uint8_t horizontal_scale;
    uint8_t vertical_scale;
    uint8_t color_space;
    uint8_t clamp_type;
    uint8_t segmentation_enabled;
    uint8_t segmentation_map_updated;
    uint8_t segmentation_data_updated;
    uint8_t segmentation_feature_mode;
    int8_t segment_quantizer_delta[4];
    int8_t segment_filter_delta[4];
    uint8_t segment_map_probability[3];
    uint8_t loop_filter_type;
    uint8_t loop_filter_level;
    uint8_t loop_filter_sharpness;
    uint8_t loop_filter_delta_enabled;
    int8_t reference_filter_delta[4];
    int8_t mode_filter_delta[4];
    uint8_t token_partition_count;
    uint8_t base_quantizer;
    int8_t quantizer_delta[5];
    uint8_t skip_coeff_enabled;
    uint8_t skip_coeff_probability;
    uint8_t coefficient_probabilities[4][8][3][11];
    size_t first_partition_position;
    uint32_t first_partition_range;
    uint32_t first_partition_value;
    uint8_t first_partition_bit_count;
} QwWebPVP8Header;

typedef struct QwWebPVP8Macroblock {
    uint8_t segment_id;
    uint8_t skip_coeff;
    uint8_t y_mode;
    uint8_t uv_mode;
    uint8_t b_mode[16];
} QwWebPVP8Macroblock;

typedef int (*QwWebPVP8MacroblockConsumer)(
    void *context,
    size_t macroblock_x,
    size_t macroblock_y,
    const QwWebPVP8Macroblock *macroblock,
    const int16_t coefficients[25][16]);

typedef struct QwWebPVP8TokenPartition {
    const uint8_t *data;
    size_t size;
} QwWebPVP8TokenPartition;

/* VP8 TM_PRED (mode 3) saturates its prediction sample to the 8-bit range
 * before the residual is added; clipping only the final sum is not equivalent
 * when left + above - top_left overflows or underflows. */
static inline uint8_t qwwebp_vp8_tm_predict_byte(uint8_t left, uint8_t above,
                                                 uint8_t top_left)
{
    int value = (int)left + (int)above - (int)top_left;
    if (value < 0) return 0u;
    if (value > 255) return 255u;
    return (uint8_t)value;
}

int qwwebp_vp8_parse_keyframe_header(const uint8_t *data, size_t size,
                                     uint32_t expected_width,
                                     uint32_t expected_height,
                                     QwWebPVP8Header *out_header);
int qwwebp_vp8_decode_macroblock_modes(
    const uint8_t *data, size_t size, const QwWebPVP8Header *header,
    QwWebPVP8Macroblock **out_macroblocks, size_t *out_macroblock_count);
int qwwebp_vp8_decode_coefficients(
    const uint8_t *data, size_t size, const QwWebPVP8Header *header,
    const QwWebPVP8Macroblock *macroblocks, size_t macroblock_count,
    QwWebPVP8MacroblockConsumer consumer, void *consumer_context);
int qwwebp_vp8_parse_token_partitions(
    const uint8_t *data, size_t size, const QwWebPVP8Header *header,
    QwWebPVP8TokenPartition out_partitions[8],
    size_t *out_partition_count);
int qwwebp_vp8_decode_token_coefficients(
    const uint8_t *data, size_t size, const QwWebPVP8Header *header,
    const QwWebPVP8Macroblock *macroblocks, size_t macroblock_count);
int qwwebp_vp8_bpred_above_right(const uint8_t *plane, size_t stride,
                                 size_t macroblock_columns,
                                 size_t macroblock_x, size_t macroblock_y,
                                 uint8_t out_samples[4]);

/* VP8L bitstream decode (raw chunk payload) to internal 0xAARRGGBB pixels. */
int qwwebp_vp8l_decode_argb(const uint8_t *data, size_t size,
                            uint32_t expected_width, uint32_t expected_height,
                            uint32_t **out_argb);

/* Decode a headerless VP8L image-stream (implicit dimensions) to ARGB. */
int qwwebp_vp8l_decode_stream_argb(const uint8_t *data, size_t size,
                                   uint32_t width, uint32_t height,
                                   uint32_t **out_argb);

/* Lossless VP8L encoder: produces a raw VP8L chunk payload (no RIFF). */
int qwwebp_encode_vp8l_payload(const uint8_t *pixels, uint32_t width,
                               uint32_t height, QwWebPPixelFormat format,
                               uint8_t **out_data, size_t *out_size);

#endif /* QUIREWISE_WEBP_INTERNAL_H */
