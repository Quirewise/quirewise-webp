/* Quirewise WebP direct-call example.
 *
 * Demonstrates the public C11 API only:
 *   webp_demo                       built-in encode/decode round-trip demo
 *   webp_demo info  <in.webp>       probe + container metadata
 *   webp_demo decode <in.webp> <out.rgba>   static RGBA decode (still images)
 *   webp_demo encode <in.rgba> <width> <height> <out.webp>  lossless encode
 *   webp_demo anim  <in.webp>       animated WebP metadata + composited frames
 *
 * This is a demonstration, not an installed tool. It has no dependency other
 * than the library and the C standard library.
 */

#include "quirewise/webp/webp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *read_file(const char *path, size_t *out_size)
{
    FILE *file = fopen(path, "rb");
    long length;
    unsigned char *data;
    if (!file) {
        fprintf(stderr, "cannot open %s\n", path);
        return NULL;
    }
    if (fseek(file, 0, SEEK_END) != 0 || (length = ftell(file)) < 0 ||
        fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    data = (unsigned char *)malloc((size_t)length ? (size_t)length : 1u);
    if (!data || fread(data, 1u, (size_t)length, file) != (size_t)length) {
        free(data);
        fclose(file);
        return NULL;
    }
    fclose(file);
    *out_size = (size_t)length;
    return data;
}

static int write_file(const char *path, const void *data, size_t size)
{
    FILE *file = fopen(path, "wb");
    if (!file) {
        fprintf(stderr, "cannot create %s\n", path);
        return 0;
    }
    if (size && fwrite(data, 1u, size, file) != size) {
        fclose(file);
        return 0;
    }
    return fclose(file) == 0;
}

static unsigned long long fnv1a(const unsigned char *data, size_t size)
{
    unsigned long long hash = 1469598103934665603ULL;
    for (size_t i = 0u; i < size; ++i) {
        hash ^= data[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

static int command_info(const char *path)
{
    size_t size = 0u;
    unsigned char *data = read_file(path, &size);
    QwWebPInfo info;
    QwWebPStatus status;
    if (!data) return 1;
    status = qwwebp_parse(data, size, &info);
    free(data);
    if (status != QW_WEBP_OK) {
        fprintf(stderr, "parse failed: %s (%d)\n", qwwebp_status_name(status),
                (int)status);
        return 1;
    }
    printf("abi=%u version=%s canvas=%ux%u frames=%u animation=%u alpha=%u "
           "loop=%u background=0x%08x iccp=%u exif=%u xmp=%u\n",
           (unsigned)qwwebp_abi_version(), qwwebp_version_string(),
           info.width, info.height, info.frame_count,
           (unsigned)info.has_animation, (unsigned)info.has_alpha,
           (unsigned)info.loop_count, (unsigned)info.background_argb,
           (unsigned)info.has_iccp, (unsigned)info.has_exif,
           (unsigned)info.has_xmp);
    return 0;
}

static int command_decode(const char *input, const char *output)
{
    size_t size = 0u;
    unsigned char *data = read_file(input, &size);
    unsigned char *rgba = NULL;
    uint32_t width = 0u;
    uint32_t height = 0u;
    QwWebPStatus status;
    int ok;
    if (!data) return 1;
    status = qwwebp_decode_rgba(data, size, &rgba, &width, &height);
    free(data);
    if (status != QW_WEBP_OK) {
        fprintf(stderr, "decode failed: %s (%d)\n", qwwebp_status_name(status),
                (int)status);
        return 1;
    }
    ok = write_file(output, rgba, (size_t)width * height * 4u);
    printf("decoded %ux%u RGBA (%zu bytes, fnv=0x%016llx) -> %s\n", width,
           height, (size_t)width * height * 4u,
           fnv1a(rgba, (size_t)width * height * 4u), output);
    qwwebp_free(rgba);
    return ok ? 0 : 1;
}

static int command_encode(const char *input, const char *width_text,
                          const char *height_text, const char *output)
{
    size_t size = 0u;
    unsigned char *pixels = read_file(input, &size);
    uint32_t width = (uint32_t)strtoul(width_text, NULL, 10);
    uint32_t height = (uint32_t)strtoul(height_text, NULL, 10);
    unsigned char *encoded = NULL;
    size_t encoded_size = 0u;
    QwWebPStatus status;
    int ok;
    if (!pixels) return 1;
    if (size != (size_t)width * height * 4u) {
        fprintf(stderr, "input is not width*height*4 RGBA bytes\n");
        free(pixels);
        return 1;
    }
    status = qwwebp_encode_lossless(pixels, width, height,
                                    QW_WEBP_PIXEL_RGBA8, &encoded,
                                    &encoded_size);
    free(pixels);
    if (status != QW_WEBP_OK) {
        fprintf(stderr, "encode failed: %s (%d)\n", qwwebp_status_name(status),
                (int)status);
        return 1;
    }
    ok = write_file(output, encoded, encoded_size);
    printf("encoded %ux%u lossless VP8L (%zu bytes) -> %s\n", width, height,
           encoded_size, output);
    qwwebp_free(encoded);
    return ok ? 0 : 1;
}

static int command_anim(const char *path)
{
    size_t size = 0u;
    unsigned char *data = read_file(path, &size);
    QwWebPAnimation *animation = NULL;
    uint32_t canvas_width = 0u;
    uint32_t canvas_height = 0u;
    size_t frame_count;
    QwWebPStatus status;
    if (!data) return 1;
    status = qwwebp_animation_create(data, size, &animation);
    free(data);
    if (status != QW_WEBP_OK) {
        fprintf(stderr, "animation open failed: %s (%d)\n",
                qwwebp_status_name(status), (int)status);
        return 1;
    }
    status = qwwebp_animation_canvas(animation, &canvas_width, &canvas_height);
    if (status != QW_WEBP_OK) {
        qwwebp_animation_free(animation);
        return 1;
    }
    frame_count = qwwebp_animation_frame_count(animation);
    printf("animation canvas=%ux%u frames=%zu loop=%u background=0x%08x\n",
           canvas_width, canvas_height, frame_count,
           (unsigned)qwwebp_animation_loop_count(animation),
           (unsigned)qwwebp_animation_background(animation));
    for (size_t i = 0u; i < frame_count; ++i) {
        QwWebPFrameInfo info;
        unsigned char *rgba = NULL;
        uint32_t width = 0u;
        uint32_t height = 0u;
        const char *blend;
        const char *dispose;
        status = qwwebp_animation_frame_info(animation, i, &info);
        if (status != QW_WEBP_OK) break;
        blend = info.blend == QW_WEBP_BLEND_NONE ? "none" : "alpha";
        dispose = info.dispose == QW_WEBP_DISPOSE_BACKGROUND ? "background"
                                                             : "none";
        status = qwwebp_animation_render_rgba(animation, i, &rgba, &width,
                                              &height);
        if (status != QW_WEBP_OK) break;
        printf("  frame %zu: rect=(%u,%u) %ux%u duration=%ums codec=%s "
               "blend=%s dispose=%s flags=0x%02x alpha=%u canvas_fnv=0x%016llx\n",
               i, info.x, info.y, info.width, info.height, info.duration_ms,
               info.codec == QW_WEBP_CODEC_VP8 ? "VP8" : "VP8L", blend,
               dispose, (unsigned)info.flags, (unsigned)info.has_alpha,
               fnv1a(rgba, (size_t)width * height * 4u));
        qwwebp_free(rgba);
    }
    qwwebp_animation_free(animation);
    return status == QW_WEBP_OK ? 0 : 1;
}

static int builtin_demo(void)
{
    /* 3x2 RGBA: opaque red, opaque green, half-transparent blue, plus
     * transparent and gray pixels. Exercises encode, parse, decode and the
     * RGBA -> RGB24-over-white helper. */
    static const unsigned char pixels[3 * 2 * 4] = {
        255u, 0u, 0u, 255u,   0u, 255u, 0u, 255u,   0u, 0u, 255u, 128u,
        10u, 20u, 30u, 0u,    128u, 128u, 128u, 255u, 200u, 100u, 50u, 255u
    };
    unsigned char *encoded = NULL;
    unsigned char *decoded = NULL;
    unsigned char rgb[3 * 2 * 3];
    size_t encoded_size = 0u;
    uint32_t width = 0u;
    uint32_t height = 0u;
    QwWebPInfo info;
    QwWebPStatus status;

    status = qwwebp_encode_lossless(pixels, 3u, 2u, QW_WEBP_PIXEL_RGBA8,
                                    &encoded, &encoded_size);
    if (status != QW_WEBP_OK) return 1;
    status = qwwebp_parse(encoded, encoded_size, &info);
    if (status != QW_WEBP_OK) {
        qwwebp_free(encoded);
        return 1;
    }
    status = qwwebp_decode_rgba(encoded, encoded_size, &decoded, &width,
                                &height);
    if (status != QW_WEBP_OK || width != 3u || height != 2u ||
        memcmp(decoded, pixels, sizeof(pixels)) != 0) {
        fprintf(stderr, "built-in round-trip failed\n");
        qwwebp_free(decoded);
        qwwebp_free(encoded);
        return 1;
    }
    status = qwwebp_rgba_to_rgb24_over_white(decoded, width, height, rgb);
    if (status != QW_WEBP_OK) {
        qwwebp_free(decoded);
        qwwebp_free(encoded);
        return 1;
    }
    printf("quirewise-webp %s (abi %u): %ux%u lossless encoded=%zu bytes, "
           "RGBA round-trip exact, alpha=%u\n",
           qwwebp_version_string(), (unsigned)qwwebp_abi_version(), width,
           height, encoded_size, (unsigned)info.has_alpha);
    qwwebp_free(decoded);
    qwwebp_free(encoded);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 1) return builtin_demo();
    if (argc == 3 && strcmp(argv[1], "info") == 0)
        return command_info(argv[2]);
    if (argc == 4 && strcmp(argv[1], "decode") == 0)
        return command_decode(argv[2], argv[3]);
    if (argc == 6 && strcmp(argv[1], "encode") == 0)
        return command_encode(argv[2], argv[3], argv[4], argv[5]);
    if (argc == 3 && strcmp(argv[1], "anim") == 0)
        return command_anim(argv[2]);
    fprintf(stderr,
            "usage:\n"
            "  %s\n"
            "  %s info <in.webp>\n"
            "  %s decode <in.webp> <out.rgba>\n"
            "  %s encode <in.rgba> <width> <height> <out.webp>\n"
            "  %s anim <in.webp>\n",
            argv[0], argv[0], argv[0], argv[0], argv[0]);
    return 2;
}
