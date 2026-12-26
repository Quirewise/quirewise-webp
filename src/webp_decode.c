/* High-level still-image decoding and shared helpers.
 *
 * The per-frame VP8/VP8L/ALPH decode helper is migrated from the in-house
 * Quirewise image codec (Apache-2.0). The static container decode path is new and
 * deliberately rejects animated input instead of silently returning its
 * first frame.
 */

#include "qwwebp_internal.h"

#include <stdlib.h>
#include <string.h>

uint32_t qwwebp_abi_version(void)
{
    return QUIREWISE_WEBP_ABI_VERSION;
}

const char *qwwebp_version_string(void)
{
    return QUIREWISE_WEBP_VERSION_STRING;
}

const char *qwwebp_status_name(QwWebPStatus status)
{
    switch (status) {
    case QW_WEBP_OK: return "ok";
    case QW_WEBP_ERR_INVALID_ARGUMENT: return "invalid_argument";
    case QW_WEBP_ERR_OUT_OF_MEMORY: return "out_of_memory";
    case QW_WEBP_ERR_IO: return "io";
    case QW_WEBP_ERR_FORMAT: return "format";
    case QW_WEBP_ERR_UNSUPPORTED: return "unsupported";
    case QW_WEBP_ERR_DECODE: return "decode";
    case QW_WEBP_ERR_EMPTY: return "empty";
    case QW_WEBP_ERR_RESOURCE_LIMIT: return "resource_limit";
    case QW_WEBP_ERR_INTERNAL: return "internal";
    default: return "unknown";
    }
}

void qwwebp_free(void *memory)
{
    free(memory);
}

int qwwebp_decode_frame_rgba(const QwWebPFrame *frame, uint8_t **out_rgba)
{
    uint8_t *decoded = NULL;
    uint8_t *alpha = NULL;
    size_t pixel_count;
    int rc;

    if (!frame || !out_rgba || !frame->image_data || !frame->image_size ||
        !frame->width || !frame->height ||
        (frame->codec != QW_WEBP_CODEC_VP8 &&
         frame->codec != QW_WEBP_CODEC_VP8L)) {
        return QW_WEBP_ERR_INVALID_ARGUMENT;
    }
    *out_rgba = NULL;
    if (!qwwebp_dimensions_within_limits(frame->width, frame->height))
        return QW_WEBP_ERR_RESOURCE_LIMIT;
    if (frame->codec == QW_WEBP_CODEC_VP8L) {
        rc = (int)qwwebp_vp8l_decode_rgba(frame->image_data, frame->image_size,
                                          frame->width, frame->height,
                                          &decoded);
    } else {
        rc = (int)qwwebp_vp8_decode_rgba(frame->image_data, frame->image_size,
                                         frame->width, frame->height,
                                         &decoded);
    }
    if (rc != QW_WEBP_OK) return rc;
    if (!decoded) return QW_WEBP_ERR_DECODE;
    if (frame->alpha_data) {
        if (!qwwebp_checked_size_mul((size_t)frame->width,
                                     (size_t)frame->height, &pixel_count)) {
            free(decoded);
            return QW_WEBP_ERR_RESOURCE_LIMIT;
        }
        rc = (int)qwwebp_alpha_decode(frame->alpha_data, frame->alpha_size,
                                      frame->width, frame->height, &alpha);
        if (rc != QW_WEBP_OK) {
            free(decoded);
            free(alpha);
            return rc;
        }
        for (size_t i = 0u; i < pixel_count; ++i)
            decoded[i * 4u + 3u] = alpha[i];
        free(alpha);
    }
    *out_rgba = decoded;
    return QW_WEBP_OK;
}

QwWebPStatus qwwebp_rgba_to_rgb24_over_white(const uint8_t *rgba,
                                             uint32_t width, uint32_t height,
                                             uint8_t *out_rgb)
{
    size_t pixel_count;
    if (!rgba || !out_rgb || !width || !height)
        return QW_WEBP_ERR_INVALID_ARGUMENT;
    if (!qwwebp_dimensions_within_limits(width, height) ||
        !qwwebp_checked_size_mul((size_t)width, (size_t)height, &pixel_count)) {
        return QW_WEBP_ERR_RESOURCE_LIMIT;
    }
    for (size_t i = 0u; i < pixel_count; ++i) {
        uint32_t alpha = rgba[i * 4u + 3u];
        for (size_t channel = 0u; channel < 3u; ++channel) {
            uint32_t color = rgba[i * 4u + channel];
            out_rgb[i * 3u + channel] = (uint8_t)(
                (color * alpha + 255u * (255u - alpha) + 127u) / 255u);
        }
    }
    return QW_WEBP_OK;
}

QwWebPStatus qwwebp_decode_rgba(const void *data, size_t size,
                                uint8_t **out_rgba, uint32_t *out_width,
                                uint32_t *out_height)
{
    QwWebPDocument document;
    QwWebPFrame *frame;
    uint8_t *rgba = NULL;
    int rc;

    if (!out_rgba) return QW_WEBP_ERR_INVALID_ARGUMENT;
    *out_rgba = NULL;
    rc = qwwebp_document_parse(data, size, &document);
    if (rc != QW_WEBP_OK) return (QwWebPStatus)rc;
    if (document.has_animation) {
        qwwebp_document_clear(&document);
        return QW_WEBP_ERR_UNSUPPORTED;
    }
    if (document.frame_count != 1u || !document.frames) {
        qwwebp_document_clear(&document);
        return QW_WEBP_ERR_FORMAT;
    }
    frame = &document.frames[0];
    if (!qwwebp_dimensions_within_limits(document.width, document.height)) {
        qwwebp_document_clear(&document);
        return QW_WEBP_ERR_RESOURCE_LIMIT;
    }
    rc = qwwebp_decode_frame_rgba(frame, &rgba);
    if (rc != QW_WEBP_OK) {
        qwwebp_document_clear(&document);
        free(rgba);
        return (QwWebPStatus)rc;
    }
    if (out_width) *out_width = document.width;
    if (out_height) *out_height = document.height;
    qwwebp_document_clear(&document);
    *out_rgba = rgba;
    return QW_WEBP_OK;
}

QwWebPStatus qwwebp_decode_rgb24(const void *data, size_t size,
                                 uint8_t **out_rgb, uint32_t *out_width,
                                 uint32_t *out_height)
{
    uint8_t *rgba = NULL;
    uint8_t *rgb = NULL;
    uint32_t width = 0u;
    uint32_t height = 0u;
    size_t pixel_count;
    size_t rgb_size;
    QwWebPStatus status;

    if (!out_rgb) return QW_WEBP_ERR_INVALID_ARGUMENT;
    *out_rgb = NULL;
    status = qwwebp_decode_rgba(data, size, &rgba, &width, &height);
    if (status != QW_WEBP_OK) return status;
    if (!qwwebp_checked_size_mul((size_t)width, (size_t)height, &pixel_count) ||
        !qwwebp_checked_size_mul(pixel_count, 3u, &rgb_size)) {
        free(rgba);
        return QW_WEBP_ERR_RESOURCE_LIMIT;
    }
    rgb = (uint8_t *)malloc(rgb_size ? rgb_size : 1u);
    if (!rgb) {
        free(rgba);
        return QW_WEBP_ERR_OUT_OF_MEMORY;
    }
    status = qwwebp_rgba_to_rgb24_over_white(rgba, width, height, rgb);
    free(rgba);
    if (status != QW_WEBP_OK) {
        free(rgb);
        return status;
    }
    if (out_width) *out_width = width;
    if (out_height) *out_height = height;
    *out_rgb = rgb;
    return QW_WEBP_OK;
}
