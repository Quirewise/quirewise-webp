/* WebP ALPH chunk decoder.
 *
 * Migrated from the in-house Quirewise image codec (Apache-2.0). Handles both
 * compression methods and all four filter methods defined by the WebP
 * container specification.
 */

#include "qwwebp_internal.h"

#include <stdlib.h>
#include <string.h>

QwWebPStatus qwwebp_alpha_decode(const uint8_t *data, size_t size,
                                 uint32_t width, uint32_t height,
                                 uint8_t **out_alpha)
{
    uint32_t *decoded_argb = NULL;
    uint8_t *alpha = NULL;
    size_t pixel_count;
    uint8_t flags;
    uint8_t compression;
    uint8_t filter;
    uint8_t preprocessing;
    int rc = QW_WEBP_ERR_FORMAT;

    if (!out_alpha) return QW_WEBP_ERR_INVALID_ARGUMENT;
    *out_alpha = NULL;
    if (!data || size < 1u) return QW_WEBP_ERR_FORMAT;
    if (!qwwebp_dimensions_within_limits(width, height) ||
        !qwwebp_checked_size_mul((size_t)width, (size_t)height, &pixel_count)) {
        return QW_WEBP_ERR_RESOURCE_LIMIT;
    }
    flags = data[0];
    compression = (uint8_t)(flags & 3u);
    filter = (uint8_t)((flags >> 2) & 3u);
    preprocessing = (uint8_t)((flags >> 4) & 3u);
    if ((flags & 0xc0u) != 0u || compression > 1u || preprocessing > 1u)
        return QW_WEBP_ERR_FORMAT;
    alpha = (uint8_t *)malloc(pixel_count ? pixel_count : 1u);
    if (!alpha) return QW_WEBP_ERR_OUT_OF_MEMORY;
    if (compression == 0u) {
        if (size - 1u != pixel_count) goto done;
        memcpy(alpha, data + 1u, pixel_count);
    } else {
        if (size <= 1u) goto done;
        rc = qwwebp_vp8l_decode_stream_argb(data + 1u, size - 1u, width,
                                            height, &decoded_argb);
        if (rc != QW_WEBP_OK) goto done;
        for (size_t i = 0u; i < pixel_count; ++i)
            alpha[i] = (uint8_t)(decoded_argb[i] >> 8);
    }
    if (filter) {
        for (uint32_t y = 0u; y < height; ++y) {
            for (uint32_t x = 0u; x < width; ++x) {
                size_t index = (size_t)y * width + x;
                int left = x ? alpha[index - 1u] : 0;
                int top = y ? alpha[index - width] : 0;
                int top_left = x && y ? alpha[index - width - 1u] : 0;
                int prediction;
                if (!x && !y) {
                    prediction = 0;
                } else if (!x) {
                    prediction = top;
                } else if (!y) {
                    prediction = left;
                } else if (filter == 1u) {
                    prediction = left;
                } else if (filter == 2u) {
                    prediction = top;
                } else if (filter == 3u) {
                    prediction = left + top - top_left;
                    if (prediction < 0) prediction = 0;
                    if (prediction > 255) prediction = 255;
                } else {
                    prediction = 0;
                }
                alpha[index] = (uint8_t)(alpha[index] + prediction);
            }
        }
    }
    *out_alpha = alpha;
    alpha = NULL;
    rc = QW_WEBP_OK;

done:
    free(alpha);
    free(decoded_argb);
    return (QwWebPStatus)rc;
}
