/* WebP lossless (VP8L) encoder.
 *
 * Migrated from the in-house Quirewise image codec (Apache-2.0), generalised to
 * accept RGBA8, RGB24 and Gray8 packed input, and split into the raw VP8L
 * payload encoder (used by qwwebp_vp8l_encode_rgba) and the RIFF container
 * wrapper (qwwebp_encode_lossless).
 *
 * The stream is deliberately simple but spec-conforming: no transforms, no
 * color cache, no LZ77 back-references and one Huffman group. Every channel
 * (green, red, blue, alpha) uses a complete 256-symbol code with 8-bit codes,
 * transmitted as literal code lengths plus repeat codes; the unused distance
 * tree is a one-symbol simple code. The result is lossless but unoptimized
 * (roughly four bytes per pixel).
 *
 * VP8L bit order is LSB-first; canonical Huffman codes travel most
 * significant bit first, so each code is emitted through a bit reversal.
 */

#include "qwwebp_internal.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define WEBP_MAX_DIMENSION ((size_t)QW_WEBP_MAX_ENCODE_DIMENSION)
#define WEBP_OUTPUT_LIMIT ((size_t)QW_WEBP_MAX_ENCODE_OUTPUT_BYTES - 64u)

typedef struct WebpBitWriter {
    uint8_t *data;
    size_t size;
    size_t capacity;
    unsigned bit; /* bits used in the last byte (0..7) */
    int failed;
} WebpBitWriter;

static int webp_reserve(WebpBitWriter *writer, size_t additional)
{
    size_t needed;
    size_t capacity;
    uint8_t *grown;

    if (writer->failed) return 0;
    if (writer->size > WEBP_OUTPUT_LIMIT ||
        additional > WEBP_OUTPUT_LIMIT - writer->size) {
        writer->failed = 1;
        return 0;
    }
    needed = writer->size + additional;
    if (needed <= writer->capacity) return 1;
    capacity = writer->capacity ? writer->capacity : 8192u;
    while (capacity < needed) {
        if (capacity > WEBP_OUTPUT_LIMIT / 2u) {
            capacity = WEBP_OUTPUT_LIMIT;
            break;
        }
        capacity *= 2u;
    }
    if (capacity < needed) {
        writer->failed = 1;
        return 0;
    }
    grown = (uint8_t *)realloc(writer->data, capacity);
    if (!grown) {
        writer->failed = 1;
        return 0;
    }
    writer->data = grown;
    writer->capacity = capacity;
    return 1;
}

static int webp_put_bits(WebpBitWriter *writer, uint32_t value, int count)
{
    int index;

    for (index = 0; index < count; ++index) {
        if (writer->bit == 0u) {
            if (!webp_reserve(writer, 1u)) return 0;
            writer->data[writer->size] = 0u;
        }
        if ((value >> index) & 1u)
            writer->data[writer->size] |= (uint8_t)(1u << writer->bit);
        ++writer->bit;
        if (writer->bit == 8u) {
            writer->bit = 0u;
            ++writer->size;
        }
    }
    return 1;
}

static uint32_t webp_reverse_bits(uint32_t value, int count)
{
    uint32_t reversed = 0u;
    int index;

    for (index = 0; index < count; ++index) {
        reversed = (reversed << 1) | (value & 1u);
        value >>= 1;
    }
    return reversed;
}

/* Emit a canonical Huffman code (MSB-first) through the LSB-first writer. */
static int webp_put_code(WebpBitWriter *writer, uint32_t code, int count)
{
    return webp_put_bits(writer, webp_reverse_bits(code, count), count);
}

/* Code-length alphabet codes used by the fixed length tables:
 * symbol 8 -> 1 bit code 0; symbol 16 -> 2-bit code 2; symbol 18 -> 2-bit
 * code 3. */
static int webp_put_code_length_symbol(WebpBitWriter *writer, int symbol)
{
    if (symbol == 8) return webp_put_code(writer, 0u, 1);
    if (symbol == 16) return webp_put_code(writer, 2u, 2);
    if (symbol == 18) return webp_put_code(writer, 3u, 2);
    return 0;
}

/* Emit one normal code whose first `literal_count` symbols all have length 8
 * and the remaining symbols have length 0. */
static int webp_put_fixed_code(WebpBitWriter *writer, int alphabet_size,
                               int literal_count)
{
    static const uint8_t order[19] = {17, 18, 0, 1, 2,  3,  4,  5,  16, 6,
                                      7,  8,  9, 10, 11, 12, 13, 14, 15};
    int lengths[19];
    int index;
    int remaining;
    int tail;

    /* Normal (not simple) code. */
    if (!webp_put_bits(writer, 0u, 1)) return 0;
    /* num_code_lengths = 4 + read(4) = 12. */
    if (!webp_put_bits(writer, 8u, 4)) return 0;
    memset(lengths, 0, sizeof(lengths));
    lengths[8] = 1;
    lengths[16] = 2;
    lengths[18] = 2;
    for (index = 0; index < 12; ++index) {
        if (!webp_put_bits(writer, (uint32_t)lengths[order[index]], 3))
            return 0;
    }
    /* use_length = 0: explicit lengths for the whole alphabet. */
    if (!webp_put_bits(writer, 0u, 1)) return 0;
    /* One literal length 8. */
    if (!webp_put_code_length_symbol(writer, 8)) return 0;
    remaining = literal_count - 1;
    while (remaining > 0) {
        int repeat = remaining > 6 ? 6 : remaining;
        if (repeat < 3) {
            /* Repeats are 3..6; a 1-2 remainder is written as literals. */
            int extra;
            for (extra = 0; extra < repeat; ++extra) {
                if (!webp_put_code_length_symbol(writer, 8)) return 0;
            }
            remaining -= repeat;
            continue;
        }
        if (!webp_put_code_length_symbol(writer, 16) ||
            !webp_put_bits(writer, (uint32_t)(repeat - 3), 2))
            return 0;
        remaining -= repeat;
    }
    tail = alphabet_size - literal_count;
    while (tail > 0) {
        int repeat = tail > 138 ? 138 : tail;
        if (repeat < 11) {
            int extra;
            for (extra = 0; extra < repeat; ++extra) {
                if (!webp_put_code_length_symbol(writer, 0)) return 0;
            }
            tail -= repeat;
            continue;
        }
        if (!webp_put_code_length_symbol(writer, 18) ||
            !webp_put_bits(writer, (uint32_t)(repeat - 11), 7))
            return 0;
        tail -= repeat;
    }
    return 1;
}

/* A one-symbol simple code for the (unused) distance tree. */
static int webp_put_simple_symbol(WebpBitWriter *writer, int symbol)
{
    if (!webp_put_bits(writer, 1u, 1)) return 0; /* simple code */
    if (!webp_put_bits(writer, 0u, 1)) return 0; /* one symbol */
    if (!webp_put_bits(writer, 0u, 1)) return 0; /* 1-bit symbol */
    return webp_put_bits(writer, (uint32_t)symbol, 1);
}

int qwwebp_encode_vp8l_payload(const uint8_t *pixels, uint32_t width,
                               uint32_t height, QwWebPPixelFormat format,
                               uint8_t **out_data, size_t *out_size)
{
    WebpBitWriter writer;
    size_t pixel_count;
    size_t pixel;
    uint8_t *payload;
    size_t payload_size;
    int alpha_used = 0;
    int status;

    if (!pixels || !out_data || !out_size || !width || !height)
        return QW_WEBP_ERR_INVALID_ARGUMENT;
    if (format != QW_WEBP_PIXEL_RGBA8 && format != QW_WEBP_PIXEL_RGB24 &&
        format != QW_WEBP_PIXEL_GRAY8) {
        return QW_WEBP_ERR_INVALID_ARGUMENT;
    }
    *out_data = NULL;
    *out_size = 0u;
    if ((size_t)width > WEBP_MAX_DIMENSION ||
        (size_t)height > WEBP_MAX_DIMENSION) {
        return QW_WEBP_ERR_RESOURCE_LIMIT;
    }
    if (!qwwebp_checked_size_mul((size_t)width, (size_t)height, &pixel_count) ||
        pixel_count > WEBP_OUTPUT_LIMIT / 4u) {
        return QW_WEBP_ERR_RESOURCE_LIMIT;
    }
    if (format == QW_WEBP_PIXEL_RGBA8) {
        for (pixel = 0u; pixel < pixel_count; ++pixel) {
            if (pixels[pixel * 4u + 3u] != 255u) {
                alpha_used = 1;
                break;
            }
        }
    }
    memset(&writer, 0, sizeof(writer));
    /* VP8L header. */
    if (!webp_put_bits(&writer, 0x2fu, 8) ||
        !webp_put_bits(&writer, (uint32_t)(width - 1u), 14) ||
        !webp_put_bits(&writer, (uint32_t)(height - 1u), 14) ||
        !webp_put_bits(&writer, (uint32_t)alpha_used, 1) ||
        !webp_put_bits(&writer, 0u, 3) /* version */
        /* No transforms, no color cache, single Huffman group. */
        || !webp_put_bits(&writer, 0u, 1) || !webp_put_bits(&writer, 0u, 1) ||
        !webp_put_bits(&writer, 0u, 1))
        goto fail;
    /* Five codes: green (280), red (256), blue (256), alpha (256), distance. */
    if (!webp_put_fixed_code(&writer, 280, 256) ||
        !webp_put_fixed_code(&writer, 256, 256) ||
        !webp_put_fixed_code(&writer, 256, 256) ||
        !webp_put_fixed_code(&writer, 256, 256) ||
        !webp_put_simple_symbol(&writer, 0))
        goto fail;
    /* Pixels: green, red, blue, alpha; all code lengths are 8. */
    for (pixel = 0u; pixel < pixel_count; ++pixel) {
        uint8_t red;
        uint8_t green;
        uint8_t blue;
        uint8_t alpha;

        if (format == QW_WEBP_PIXEL_GRAY8) {
            red = green = blue = pixels[pixel];
            alpha = 255u;
        } else if (format == QW_WEBP_PIXEL_RGB24) {
            const uint8_t *source = pixels + pixel * 3u;
            red = source[0];
            green = source[1];
            blue = source[2];
            alpha = 255u;
        } else {
            const uint8_t *source = pixels + pixel * 4u;
            red = source[0];
            green = source[1];
            blue = source[2];
            alpha = source[3];
        }
        if (!webp_put_code(&writer, green, 8) ||
            !webp_put_code(&writer, red, 8) ||
            !webp_put_code(&writer, blue, 8) ||
            !webp_put_code(&writer, alpha, 8))
            goto fail;
        if (writer.failed) goto fail;
    }
    payload_size = writer.size + (writer.bit ? 1u : 0u);
    payload = (uint8_t *)malloc(payload_size ? payload_size : 1u);
    if (!payload) goto fail;
    if (payload_size) memcpy(payload, writer.data, payload_size);
    free(writer.data);
    *out_data = payload;
    *out_size = payload_size;
    return QW_WEBP_OK;

fail:
    status = writer.failed ? QW_WEBP_ERR_RESOURCE_LIMIT
                           : QW_WEBP_ERR_OUT_OF_MEMORY;
    free(writer.data);
    return status;
}

QwWebPStatus qwwebp_vp8l_encode_rgba(const uint8_t *rgba, uint32_t width,
                                     uint32_t height, uint8_t **out_data,
                                     size_t *out_size)
{
    return (QwWebPStatus)qwwebp_encode_vp8l_payload(
        rgba, width, height, QW_WEBP_PIXEL_RGBA8, out_data, out_size);
}

QwWebPStatus qwwebp_encode_lossless(const uint8_t *pixels, uint32_t width,
                                    uint32_t height, QwWebPPixelFormat format,
                                    uint8_t **out_data, size_t *out_size)
{
    uint8_t *payload = NULL;
    size_t payload_size = 0u;
    size_t padded_size;
    size_t total;
    uint8_t *riff;
    uint32_t riff_size;
    uint32_t chunk_size;
    int rc;

    if (!out_data || !out_size) return QW_WEBP_ERR_INVALID_ARGUMENT;
    *out_data = NULL;
    *out_size = 0u;
    rc = qwwebp_encode_vp8l_payload(pixels, width, height, format, &payload,
                                    &payload_size);
    if (rc != QW_WEBP_OK) return (QwWebPStatus)rc;
    if (payload_size > SIZE_MAX - 1u) {
        free(payload);
        return QW_WEBP_ERR_RESOURCE_LIMIT;
    }
    padded_size = payload_size + (payload_size & 1u);
    if (padded_size > SIZE_MAX - 20u ||
        padded_size + 20u > (size_t)QW_WEBP_MAX_ENCODE_OUTPUT_BYTES ||
        padded_size + 12u > (size_t)UINT32_MAX) {
        free(payload);
        return QW_WEBP_ERR_RESOURCE_LIMIT;
    }
    total = 20u + padded_size;
    riff = (uint8_t *)calloc(total, 1u);
    if (!riff) {
        free(payload);
        return QW_WEBP_ERR_OUT_OF_MEMORY;
    }
    memcpy(riff, "RIFF", 4u);
    riff_size = (uint32_t)(total - 8u);
    qwwebp_write_u32_le(riff + 4u, riff_size);
    memcpy(riff + 8u, "WEBP", 4u);
    memcpy(riff + 12u, "VP8L", 4u);
    chunk_size = (uint32_t)payload_size;
    qwwebp_write_u32_le(riff + 16u, chunk_size);
    memcpy(riff + 20u, payload, payload_size);
    free(payload);
    *out_data = riff;
    *out_size = total;
    return QW_WEBP_OK;
}
