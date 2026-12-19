/* Minimal downstream consumer of the installed QuirewiseWebp package.
 *
 * Uses only the public header and the installed CMake package:
 *   find_package(QuirewiseWebp CONFIG REQUIRED)
 *   target_link_libraries(consumer PRIVATE Quirewise::Webp)
 *
 * Always performs an in-memory lossless encode -> parse -> decode round-trip.
 * If a file path is passed, it additionally probes/parses that WebP and
 * decodes a still image or renders the first frame of an animation.
 */

#include "quirewise/webp/webp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int roundtrip(void)
{
    static const uint8_t pixels[2 * 2 * 4] = {
        255u, 0u, 0u, 255u,   0u, 255u, 0u, 128u,
        0u, 0u, 255u, 255u,   9u, 8u, 7u, 0u
    };
    uint8_t *encoded = NULL;
    uint8_t *decoded = NULL;
    size_t encoded_size = 0u;
    uint32_t width = 0u;
    uint32_t height = 0u;
    QwWebPInfo info;
    QwWebPStatus status;

    status = qwwebp_encode_lossless(pixels, 2u, 2u, QW_WEBP_PIXEL_RGBA8,
                                    &encoded, &encoded_size);
    if (status != QW_WEBP_OK) {
        fprintf(stderr, "encode failed: %s (%d)\n", qwwebp_status_name(status),
                (int)status);
        return 0;
    }
    status = qwwebp_parse(encoded, encoded_size, &info);
    if (status != QW_WEBP_OK || info.width != 2u || info.height != 2u ||
        info.has_alpha == 0u) {
        fprintf(stderr, "parse failed: %s (%d)\n", qwwebp_status_name(status),
                (int)status);
        qwwebp_free(encoded);
        return 0;
    }
    status = qwwebp_decode_rgba(encoded, encoded_size, &decoded, &width,
                                &height);
    if (status != QW_WEBP_OK || width != 2u || height != 2u ||
        memcmp(decoded, pixels, sizeof(pixels)) != 0) {
        fprintf(stderr, "decode round-trip mismatch\n");
        qwwebp_free(decoded);
        qwwebp_free(encoded);
        return 0;
    }
    qwwebp_free(decoded);
    qwwebp_free(encoded);
    return 1;
}

static int inspect_file(const char *path)
{
    FILE *file = fopen(path, "rb");
    long length;
    uint8_t *data;
    QwWebPInfo info;
    QwWebPStatus status;

    if (!file) {
        fprintf(stderr, "cannot open %s\n", path);
        return 0;
    }
    if (fseek(file, 0, SEEK_END) != 0 || (length = ftell(file)) <= 0 ||
        fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return 0;
    }
    data = (uint8_t *)malloc((size_t)length);
    if (!data || fread(data, 1u, (size_t)length, file) != (size_t)length) {
        free(data);
        fclose(file);
        return 0;
    }
    fclose(file);
    status = qwwebp_parse(data, (size_t)length, &info);
    if (status != QW_WEBP_OK) {
        fprintf(stderr, "parse %s failed: %s (%d)\n", path,
                qwwebp_status_name(status), (int)status);
        free(data);
        return 0;
    }
    printf("file: %s canvas=%ux%u frames=%u animation=%u alpha=%u\n", path,
           info.width, info.height, info.frame_count,
           (unsigned)info.has_animation, (unsigned)info.has_alpha);
    if (info.has_animation) {
        QwWebPAnimation *animation = NULL;
        uint8_t *rgba = NULL;
        uint32_t width = 0u;
        uint32_t height = 0u;
        QwWebPFrameInfo frame;
        status = qwwebp_animation_create(data, (size_t)length, &animation);
        if (status != QW_WEBP_OK) {
            fprintf(stderr, "animation open failed: %s (%d)\n",
                    qwwebp_status_name(status), (int)status);
            free(data);
            return 0;
        }
        status = qwwebp_animation_frame_info(animation, 0u, &frame);
        if (status == QW_WEBP_OK)
            status = qwwebp_animation_render_rgba(animation, 0u, &rgba, &width,
                                                  &height);
        if (status != QW_WEBP_OK) {
            fprintf(stderr, "animation render failed: %s (%d)\n",
                    qwwebp_status_name(status), (int)status);
            qwwebp_free(rgba);
            qwwebp_animation_free(animation);
            free(data);
            return 0;
        }
        printf("frame0: %ux%u duration=%ums codec=%s blend=%u dispose=%u\n",
               width, height, frame.duration_ms,
               frame.codec == QW_WEBP_CODEC_VP8 ? "VP8" : "VP8L",
               (unsigned)frame.blend, (unsigned)frame.dispose);
        qwwebp_free(rgba);
        qwwebp_animation_free(animation);
    } else {
        uint8_t *rgba = NULL;
        uint32_t width = 0u;
        uint32_t height = 0u;
        status = qwwebp_decode_rgba(data, (size_t)length, &rgba, &width,
                                    &height);
        if (status != QW_WEBP_OK) {
            fprintf(stderr, "decode failed: %s (%d)\n",
                    qwwebp_status_name(status), (int)status);
            free(data);
            return 0;
        }
        printf("decoded: %ux%u RGBA bytes=%zu\n", width, height,
               (size_t)width * height * 4u);
        qwwebp_free(rgba);
    }
    free(data);
    return 1;
}

int main(int argc, char **argv)
{
    if (!roundtrip()) return 1;
    if (argc > 1 && !inspect_file(argv[1])) return 1;
    printf("consumer ok: quirewise-webp %s abi=%u\n", qwwebp_version_string(),
           (unsigned)qwwebp_abi_version());
    return 0;
}
