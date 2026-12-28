/* Animated WebP frame access and canvas compositing.
 *
 * Migrated from the in-house Quirewise image codec (Apache-2.0): the internal
 * animation object, frame decode helper, canvas fill/blend logic and public
 * animation functions were moved into this standalone package.
 *
 * Changes for the standalone package:
 *   - the frame reader returns RGBA8 with alpha preserved (the old layer
 *     flattened to RGB24 over white); an explicit _rgb24 helper keeps the
 *     legacy opaque output available;
 *   - metadata exposes the frame rectangle, duration, raw ANMF flags and
 *     typed blend/dispose methods;
 *   - blending always uses the spec formula when the ANMF B bit is 0, rather
 *     than skipping it when metadata says the frame has no alpha (a frame
 *     without alpha has alpha 255, so the result is identical for valid input).
 */

#include "qwwebp_internal.h"

#include <stdlib.h>
#include <string.h>

struct QwWebPAnimation {
    uint8_t *owned_encoded;
    QwWebPDocument document;
    uint8_t *canvas;
    size_t next_frame;
    size_t pixel_count;
    uint32_t width;
    uint32_t height;
    QwWebPCancelFn cancel;
    void *cancel_user;
};

static int webp_animation_cancelled(const QwWebPAnimation *animation)
{
    return animation->cancel != NULL &&
           animation->cancel(animation->cancel_user) != 0;
}

/* A failure while a frame is being committed may leave the canvas partially
 * disposed/composited.  Mark the incremental state invalid so the next render
 * resets and replays from frame 0 instead of building on a torn canvas. */
static void webp_animation_invalidate(QwWebPAnimation *animation)
{
    animation->next_frame = animation->document.frame_count + 1u;
}

void qwwebp_animation_set_cancel(QwWebPAnimation *animation,
                                 QwWebPCancelFn cancel, void *user)
{
    if (animation == NULL) {
        return;
    }
    animation->cancel = cancel;
    animation->cancel_user = user;
}

static QwWebPStatus webp_canvas_fill(QwWebPAnimation *animation)
{
    uint32_t argb = animation->document.background_argb;
    uint8_t red = (uint8_t)(argb >> 16);
    uint8_t green = (uint8_t)(argb >> 8);
    uint8_t blue = (uint8_t)argb;
    uint8_t alpha = (uint8_t)(argb >> 24);
    for (size_t i = 0u; i < animation->pixel_count; ++i) {
        if ((i & 0x3fffu) == 0u && webp_animation_cancelled(animation)) {
            return QW_WEBP_ERR_CANCELLED;
        }
        animation->canvas[i * 4u] = red;
        animation->canvas[i * 4u + 1u] = green;
        animation->canvas[i * 4u + 2u] = blue;
        animation->canvas[i * 4u + 3u] = alpha;
    }
    return webp_animation_cancelled(animation) ? QW_WEBP_ERR_CANCELLED
                                                : QW_WEBP_OK;
}

static QwWebPStatus webp_canvas_fill_frame(QwWebPAnimation *animation,
                                           const QwWebPFrame *frame)
{
    uint32_t argb = animation->document.background_argb;
    uint8_t color[4] = {
        (uint8_t)(argb >> 16), (uint8_t)(argb >> 8),
        (uint8_t)argb, (uint8_t)(argb >> 24)
    };
    for (uint32_t y = 0u; y < frame->height; ++y) {
        size_t start = ((size_t)(frame->y + y) * animation->width + frame->x) * 4u;
        if (webp_animation_cancelled(animation)) {
            return QW_WEBP_ERR_CANCELLED;
        }
        for (uint32_t x = 0u; x < frame->width; ++x) {
            memcpy(animation->canvas + start + (size_t)x * 4u,
                   color, sizeof(color));
        }
    }
    return webp_animation_cancelled(animation) ? QW_WEBP_ERR_CANCELLED
                                                : QW_WEBP_OK;
}

/* Exact integer form of the WebP container alpha-blending formula:
 *   A = sa + da * (1 - sa / 255)
 *   C = (sc * sa + dc * da * (1 - sa / 255)) / A
 * rounded to nearest for each channel. */
static void webp_blend_pixel(uint8_t *destination, const uint8_t *source)
{
    uint32_t source_alpha = source[3];
    uint32_t destination_alpha = destination[3];
    uint32_t alpha_numerator = source_alpha * 255u +
        destination_alpha * (255u - source_alpha);
    if (!alpha_numerator) {
        memset(destination, 0, 4u);
        return;
    }
    for (size_t channel = 0u; channel < 3u; ++channel) {
        uint32_t numerator = (uint32_t)source[channel] * source_alpha * 255u +
            (uint32_t)destination[channel] * destination_alpha *
                (255u - source_alpha);
        destination[channel] = (uint8_t)(
            (numerator + alpha_numerator / 2u) / alpha_numerator);
    }
    destination[3] = (uint8_t)((alpha_numerator + 127u) / 255u);
}

static QwWebPStatus webp_canvas_composite_frame(QwWebPAnimation *animation,
                                                const QwWebPFrame *frame,
                                                const uint8_t *rgba)
{
    for (uint32_t y = 0u; y < frame->height; ++y) {
        size_t destination_start =
            ((size_t)(frame->y + y) * animation->width + frame->x) * 4u;
        size_t source_start = (size_t)y * frame->width * 4u;
        if ((y & 3u) == 0u && webp_animation_cancelled(animation)) {
            return QW_WEBP_ERR_CANCELLED;
        }
        for (uint32_t x = 0u; x < frame->width; ++x) {
            if ((x & 0x3fffu) == 0u && x != 0u &&
                webp_animation_cancelled(animation)) {
                return QW_WEBP_ERR_CANCELLED;
            }
            uint8_t *destination = animation->canvas + destination_start +
                                   (size_t)x * 4u;
            const uint8_t *source = rgba + source_start + (size_t)x * 4u;
            if (frame->blend == QW_WEBP_BLEND_NONE) {
                memcpy(destination, source, 4u);
            } else {
                webp_blend_pixel(destination, source);
            }
        }
    }
    return webp_animation_cancelled(animation) ? QW_WEBP_ERR_CANCELLED
                                                : QW_WEBP_OK;
}

void qwwebp_animation_free(QwWebPAnimation *animation)
{
    if (!animation) return;
    qwwebp_document_clear(&animation->document);
    free(animation->canvas);
    free(animation->owned_encoded);
    free(animation);
}

static QwWebPStatus qwwebp_animation_create_impl(const void *data, size_t size,
                                                 int copy_encoded,
                                                 QwWebPAnimation **out_animation)
{
    QwWebPAnimation *animation;
    QwWebPDocument document;
    size_t pixel_count;
    size_t rgba_size;
    size_t total_frame_pixels = 0u;
    int rc;

    if (!data || !size || !out_animation)
        return QW_WEBP_ERR_INVALID_ARGUMENT;
    *out_animation = NULL;
    if (!qwwebp_probe(data, size)) return QW_WEBP_ERR_FORMAT;
    memset(&document, 0, sizeof(document));
    rc = qwwebp_document_parse(data, size, &document);
    if (rc != QW_WEBP_OK) {
        qwwebp_document_clear(&document);
        return (QwWebPStatus)rc;
    }
    if (!document.has_animation) {
        qwwebp_document_clear(&document);
        return QW_WEBP_ERR_UNSUPPORTED;
    }
    if (!qwwebp_dimensions_within_limits(document.width, document.height)) {
        qwwebp_document_clear(&document);
        return QW_WEBP_ERR_RESOURCE_LIMIT;
    }
    for (size_t i = 0u; i < document.frame_count; ++i) {
        size_t frame_pixels;
        QwWebPFrame *frame = &document.frames[i];
        if (!qwwebp_dimensions_within_limits(frame->width, frame->height) ||
            !qwwebp_checked_size_mul((size_t)frame->width,
                                     (size_t)frame->height, &frame_pixels) ||
            frame_pixels >
                (size_t)QW_WEBP_MAX_ANIMATION_TOTAL_PIXELS - total_frame_pixels) {
            qwwebp_document_clear(&document);
            return QW_WEBP_ERR_RESOURCE_LIMIT;
        }
        total_frame_pixels += frame_pixels;
    }
    animation = (QwWebPAnimation *)calloc(1u, sizeof(*animation));
    if (!animation) {
        qwwebp_document_clear(&document);
        return QW_WEBP_ERR_OUT_OF_MEMORY;
    }
    if (copy_encoded) {
        animation->owned_encoded = (uint8_t *)malloc(size);
        if (!animation->owned_encoded) {
            qwwebp_document_clear(&document);
            free(animation);
            return QW_WEBP_ERR_OUT_OF_MEMORY;
        }
        memcpy(animation->owned_encoded, data, size);
        qwwebp_document_clear(&document);
        rc = qwwebp_document_parse(animation->owned_encoded, size,
                                   &animation->document);
        if (rc != QW_WEBP_OK) {
            free(animation->owned_encoded);
            free(animation);
            return (QwWebPStatus)rc;
        }
    } else {
        animation->document = document;
        memset(&document, 0, sizeof(document));
    }
    if (!qwwebp_checked_size_mul((size_t)animation->document.width,
                                 (size_t)animation->document.height,
                                 &pixel_count) ||
        pixel_count > SIZE_MAX / 4u ||
        !qwwebp_checked_size_mul(pixel_count, 4u, &rgba_size)) {
        qwwebp_animation_free(animation);
        return QW_WEBP_ERR_FORMAT;
    }
    animation->canvas = (uint8_t *)malloc(rgba_size ? rgba_size : 1u);
    if (!animation->canvas) {
        qwwebp_animation_free(animation);
        return QW_WEBP_ERR_OUT_OF_MEMORY;
    }
    animation->width = animation->document.width;
    animation->height = animation->document.height;
    animation->pixel_count = pixel_count;
    webp_canvas_fill(animation);
    *out_animation = animation;
    return QW_WEBP_OK;
}

QwWebPStatus qwwebp_animation_create(const void *data, size_t size,
                                     QwWebPAnimation **out_animation)
{
    return qwwebp_animation_create_impl(data, size, 1, out_animation);
}

QwWebPStatus qwwebp_animation_create_borrowed(const void *data, size_t size,
                                              QwWebPAnimation **out_animation)
{
    return qwwebp_animation_create_impl(data, size, 0, out_animation);
}

QwWebPStatus qwwebp_animation_canvas(const QwWebPAnimation *animation,
                                     uint32_t *out_width,
                                     uint32_t *out_height)
{
    if (!animation) return QW_WEBP_ERR_INVALID_ARGUMENT;
    if (out_width) *out_width = animation->width;
    if (out_height) *out_height = animation->height;
    return QW_WEBP_OK;
}

size_t qwwebp_animation_frame_count(const QwWebPAnimation *animation)
{
    return animation ? animation->document.frame_count : 0u;
}

uint16_t qwwebp_animation_loop_count(const QwWebPAnimation *animation)
{
    return animation ? animation->document.loop_count : 0u;
}

uint32_t qwwebp_animation_background(const QwWebPAnimation *animation)
{
    return animation ? animation->document.background_argb : 0u;
}

QwWebPStatus qwwebp_animation_frame_info_fill(const QwWebPFrame *frame,
                                              QwWebPFrameInfo *out_info)
{
    if (!frame || !out_info) return QW_WEBP_ERR_INVALID_ARGUMENT;
    memset(out_info, 0, sizeof(*out_info));
    out_info->x = frame->x;
    out_info->y = frame->y;
    out_info->width = frame->width;
    out_info->height = frame->height;
    out_info->duration_ms = frame->duration_ms;
    out_info->codec = frame->codec;
    out_info->blend = frame->blend;
    out_info->dispose = frame->dispose;
    out_info->flags = frame->flags;
    out_info->has_alpha = frame->has_alpha;
    return QW_WEBP_OK;
}

QwWebPStatus qwwebp_animation_frame_info(const QwWebPAnimation *animation,
                                         size_t index,
                                         QwWebPFrameInfo *out_info)
{
    if (!animation || !out_info) return QW_WEBP_ERR_INVALID_ARGUMENT;
    if (index >= animation->document.frame_count)
        return QW_WEBP_ERR_INVALID_ARGUMENT;
    return qwwebp_animation_frame_info_fill(&animation->document.frames[index],
                                            out_info);
}

QwWebPStatus qwwebp_animation_frame_duration(const QwWebPAnimation *animation,
                                             size_t index,
                                             uint32_t *out_duration_ms)
{
    if (!animation || !out_duration_ms ||
        index >= animation->document.frame_count) {
        return QW_WEBP_ERR_INVALID_ARGUMENT;
    }
    *out_duration_ms = animation->document.frames[index].duration_ms;
    return QW_WEBP_OK;
}

QwWebPStatus qwwebp_animation_render_rgba(QwWebPAnimation *animation,
                                          size_t index, uint8_t **out_rgba,
                                          uint32_t *out_width,
                                          uint32_t *out_height)
{
    uint8_t *rgba = NULL;
    uint8_t *snapshot;
    size_t output_size;

    if (!animation || !out_rgba) return QW_WEBP_ERR_INVALID_ARGUMENT;
    *out_rgba = NULL;
    if (index >= animation->document.frame_count)
        return QW_WEBP_ERR_INVALID_ARGUMENT;
    if (webp_animation_cancelled(animation))
        return QW_WEBP_ERR_CANCELLED;
    if (index < animation->next_frame) {
        QwWebPStatus fill_status = webp_canvas_fill(animation);
        if (fill_status != QW_WEBP_OK) return fill_status;
        animation->next_frame = 0u;
    }
    while (animation->next_frame <= index) {
        size_t current = animation->next_frame;
        QwWebPFrame *frame = &animation->document.frames[current];
        int rc;
        QwWebPStatus composite_status;
        if (webp_animation_cancelled(animation))
            return QW_WEBP_ERR_CANCELLED;
        if (current > 0u &&
            animation->document.frames[current - 1u].dispose ==
                QW_WEBP_DISPOSE_BACKGROUND) {
            QwWebPStatus dispose_status =
                webp_canvas_fill_frame(animation,
                                       &animation->document.frames[current - 1u]);
            if (dispose_status != QW_WEBP_OK) {
                webp_animation_invalidate(animation);
                return dispose_status;
            }
        }
        if (webp_animation_cancelled(animation))
            return QW_WEBP_ERR_CANCELLED;
        rc = qwwebp_decode_frame_rgba(frame, &rgba);
        if (rc != QW_WEBP_OK) {
            webp_animation_invalidate(animation);
            return (QwWebPStatus)rc;
        }
        if (webp_animation_cancelled(animation)) {
            free(rgba);
            webp_animation_invalidate(animation);
            return QW_WEBP_ERR_CANCELLED;
        }
        composite_status = webp_canvas_composite_frame(animation, frame, rgba);
        free(rgba);
        rgba = NULL;
        if (composite_status != QW_WEBP_OK) {
            webp_animation_invalidate(animation);
            return composite_status;
        }
        ++animation->next_frame;
        if (webp_animation_cancelled(animation))
            return QW_WEBP_ERR_CANCELLED;
    }
    if (!qwwebp_checked_size_mul(animation->pixel_count, 4u, &output_size)) {
        return QW_WEBP_ERR_RESOURCE_LIMIT;
    }
    snapshot = (uint8_t *)malloc(output_size ? output_size : 1u);
    if (!snapshot) return QW_WEBP_ERR_OUT_OF_MEMORY;
    {
        size_t done = 0u;
        while (done < output_size) {
            size_t chunk = output_size - done;
            if (chunk > (size_t)1u << 20) chunk = (size_t)1u << 20;
            if (webp_animation_cancelled(animation)) {
                free(snapshot);
                return QW_WEBP_ERR_CANCELLED;
            }
            memcpy(snapshot + done, animation->canvas + done, chunk);
            done += chunk;
        }
    }
    if (webp_animation_cancelled(animation)) {
        free(snapshot);
        return QW_WEBP_ERR_CANCELLED;
    }
    if (out_width) *out_width = animation->width;
    if (out_height) *out_height = animation->height;
    *out_rgba = snapshot;
    return QW_WEBP_OK;
}

QwWebPStatus qwwebp_animation_render_rgb24(QwWebPAnimation *animation,
                                           size_t index, uint8_t **out_rgb,
                                           uint32_t *out_width,
                                           uint32_t *out_height)
{
    uint8_t *rgba = NULL;
    uint8_t *rgb = NULL;
    uint32_t width = 0u;
    uint32_t height = 0u;
    size_t rgb_size;
    QwWebPStatus status;

    if (!animation || !out_rgb) return QW_WEBP_ERR_INVALID_ARGUMENT;
    *out_rgb = NULL;
    if (webp_animation_cancelled(animation))
        return QW_WEBP_ERR_CANCELLED;
    status = qwwebp_animation_render_rgba(animation, index, &rgba, &width,
                                          &height);
    if (status != QW_WEBP_OK) return status;
    if (!qwwebp_checked_size_mul((size_t)width, (size_t)height, &rgb_size) ||
        !qwwebp_checked_size_mul(rgb_size, 3u, &rgb_size)) {
        free(rgba);
        return QW_WEBP_ERR_RESOURCE_LIMIT;
    }
    rgb = (uint8_t *)malloc(rgb_size ? rgb_size : 1u);
    if (!rgb) {
        free(rgba);
        return QW_WEBP_ERR_OUT_OF_MEMORY;
    }
    {
        uint32_t y;
        status = QW_WEBP_OK;
        for (y = 0u; y < height; ++y) {
            if (webp_animation_cancelled(animation)) {
                status = QW_WEBP_ERR_CANCELLED;
                break;
            }
            status = qwwebp_rgba_to_rgb24_over_white(
                rgba + (size_t)y * width * 4u, width, 1u,
                rgb + (size_t)y * width * 3u);
            if (status != QW_WEBP_OK) {
                break;
            }
        }
    }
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
