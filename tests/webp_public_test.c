/* Public-API acceptance tests for quirewise-webp.
 *
 * Only <quirewise/webp/webp.h> is included.  Covers probe/parse, static
 * RGBA/RGB24 decode, low-level VP8/VP8L/ALPH decode, lossless encode
 * round-trips, animated WebP metadata/order/duration/blend/dispose and
 * spec-composited frame access, random access, ownership, malformed and
 * truncated inputs, unsupported inputs and resource limits.
 */

#include "quirewise/webp/webp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "webp_test_support.h"

#define CHECK(condition)                                                      \
    do {                                                                      \
        if (!(condition)) {                                                   \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__,           \
                    #condition);                                              \
            return 0;                                                         \
        }                                                                     \
    } while (0)

static uint32_t read_u32_le(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static void write_u32_le(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
    data[2] = (uint8_t)(value >> 16);
    data[3] = (uint8_t)(value >> 24);
}

/* Finds a RIFF chunk in a complete WebP buffer. */
static int find_chunk(const uint8_t *bytes, size_t size, const char fourcc[4],
                      const uint8_t **out_data, size_t *out_size)
{
    uint32_t riff_size;
    size_t riff_end;
    size_t position = 12u;

    if (!bytes || size < 12u || memcmp(bytes, "RIFF", 4u) != 0 ||
        memcmp(bytes + 8u, "WEBP", 4u) != 0) {
        return 0;
    }
    riff_size = read_u32_le(bytes + 4u);
    if ((uint64_t)riff_size + 8u > (uint64_t)size) return 0;
    riff_end = (size_t)riff_size + 8u;
    while (position + 8u <= riff_end) {
        uint32_t chunk_size = read_u32_le(bytes + position + 4u);
        size_t payload = position + 8u;
        size_t padded;
        if ((size_t)chunk_size > riff_end - payload) return 0;
        padded = (size_t)chunk_size + ((size_t)chunk_size & 1u);
        if (memcmp(bytes + position, fourcc, 4u) == 0) {
            if (out_data) *out_data = bytes + payload;
            if (out_size) *out_size = chunk_size;
            return 1;
        }
        if (padded > riff_end - payload) return 0;
        position = payload + padded;
    }
    return 0;
}

static uint8_t expected_over_white(uint32_t color, uint32_t alpha)
{
    return (uint8_t)((color * alpha + 255u * (255u - alpha) + 127u) / 255u);
}

static int test_version_status_and_helpers(void)
{
    CHECK(qwwebp_abi_version() == QUIREWISE_WEBP_ABI_VERSION);
    CHECK(strcmp(qwwebp_version_string(), QUIREWISE_WEBP_VERSION_STRING) == 0);
    CHECK(strcmp(qwwebp_status_name(QW_WEBP_OK), "ok") == 0);
    CHECK(strcmp(qwwebp_status_name(QW_WEBP_ERR_FORMAT), "format") == 0);
    CHECK(strcmp(qwwebp_status_name(QW_WEBP_ERR_UNSUPPORTED), "unsupported") == 0);
    CHECK(strcmp(qwwebp_status_name(QW_WEBP_ERR_RESOURCE_LIMIT),
                 "resource_limit") == 0);
    CHECK(strcmp(qwwebp_status_name((QwWebPStatus)-999), "unknown") == 0);
    qwwebp_free(NULL);

    {
        static const uint8_t rgba[8] = {
            255u, 0u, 0u, 255u,
            255u, 0u, 0u, 128u
        };
        uint8_t rgb[6] = {0};
        CHECK(qwwebp_rgba_to_rgb24_over_white(rgba, 2u, 1u, rgb) == QW_WEBP_OK);
        CHECK(rgb[0] == 255u && rgb[1] == 0u && rgb[2] == 0u);
        CHECK(rgb[3] == 255u && rgb[4] == 127u && rgb[5] == 127u);
        CHECK(qwwebp_rgba_to_rgb24_over_white(NULL, 2u, 1u, rgb) ==
              QW_WEBP_ERR_INVALID_ARGUMENT);
        CHECK(qwwebp_rgba_to_rgb24_over_white(rgba, 0u, 1u, rgb) ==
              QW_WEBP_ERR_INVALID_ARGUMENT);
        CHECK(qwwebp_rgba_to_rgb24_over_white(rgba, 2u, 1u, NULL) ==
              QW_WEBP_ERR_INVALID_ARGUMENT);
    }
    return 1;
}

static int test_probe_and_parse(void)
{
    uint8_t *bytes = NULL;
    size_t size = 0u;
    QwWebPInfo info;

    CHECK(qwwebp_probe(NULL, 0u) == 0);
    CHECK(qwwebp_probe("RIFF", 4u) == 0);
    CHECK(qwwebp_parse(NULL, 0u, NULL) == QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(qwwebp_parse(NULL, 0u, &info) == QW_WEBP_ERR_FORMAT);
    CHECK(info.width == 0u && info.height == 0u && info.frame_count == 0u);
    {
        static const uint8_t junk[16] = "not a webp file";
        memset(&info, 0xff, sizeof(info));
        CHECK(qwwebp_parse(junk, sizeof(junk), &info) == QW_WEBP_ERR_FORMAT);
        CHECK(info.width == 0u && info.frame_count == 0u &&
              info.has_animation == 0u && info.has_alpha == 0u);
    }

    CHECK(read_fixture("rgb_u1.webp", &bytes, &size));
    CHECK(qwwebp_probe(bytes, size) == 1);
    memset(&info, 0xff, sizeof(info));
    CHECK(qwwebp_parse(bytes, size, &info) == QW_WEBP_OK);
    CHECK(info.width == 31u && info.height == 32u);
    CHECK(info.frame_count == 1u && info.has_animation == 0u);
    CHECK(info.has_alpha == 0u && info.loop_count == 0u);
    CHECK(info.background_argb == 0u);
    CHECK(info.has_iccp == 0u && info.has_exif == 0u && info.has_xmp == 0u);
    CHECK(info.reserved[0] == 0u && info.reserved[1] == 0u &&
          info.reserved[2] == 0u);
    free(bytes);

    CHECK(read_fixture("rgba_lossless.webp", &bytes, &size));
    CHECK(qwwebp_parse(bytes, size, &info) == QW_WEBP_OK);
    CHECK(info.width == 8u && info.height == 4u && info.frame_count == 1u);
    CHECK(info.has_alpha == 1u && info.has_animation == 0u);
    free(bytes);

    CHECK(read_fixture("rgba_alpha.webp", &bytes, &size));
    CHECK(qwwebp_parse(bytes, size, &info) == QW_WEBP_OK);
    CHECK(info.width == 8u && info.height == 4u && info.has_alpha == 1u);
    free(bytes);

    CHECK(read_fixture("rgb_frames_u1.webp", &bytes, &size));
    CHECK(qwwebp_parse(bytes, size, &info) == QW_WEBP_OK);
    CHECK(info.width == 31u && info.height == 32u && info.frame_count == 11u);
    CHECK(info.has_animation == 1u && info.loop_count == 0u);
    CHECK(info.background_argb == 0xFFFFFFFFu && info.has_alpha == 0u);
    free(bytes);

    CHECK(read_fixture("vp8_context_animation.webp", &bytes, &size));
    CHECK(qwwebp_parse(bytes, size, &info) == QW_WEBP_OK);
    CHECK(info.width == 64u && info.height == 64u && info.frame_count == 3u);
    CHECK(info.has_animation == 1u && info.loop_count == 2u);
    CHECK(info.background_argb == 0u && info.has_alpha == 0u);
    free(bytes);

    CHECK(read_fixture("anim_blend_dispose.webp", &bytes, &size));
    CHECK(qwwebp_parse(bytes, size, &info) == QW_WEBP_OK);
    CHECK(info.width == 6u && info.height == 4u && info.frame_count == 4u);
    CHECK(info.has_animation == 1u && info.loop_count == 3u);
    CHECK(info.background_argb == 0u && info.has_alpha == 1u);
    free(bytes);

    CHECK(read_fixture("anim_background.webp", &bytes, &size));
    CHECK(qwwebp_parse(bytes, size, &info) == QW_WEBP_OK);
    CHECK(info.width == 4u && info.height == 2u && info.frame_count == 3u);
    CHECK(info.has_animation == 1u && info.loop_count == 2u);
    CHECK(info.background_argb == 0x0A141E28u && info.has_alpha == 1u);
    free(bytes);

    return 1;
}

static int test_static_decode(void)
{
    uint8_t *bytes = NULL;
    size_t size = 0u;
    uint8_t *rgb = NULL;
    uint8_t *rgba = NULL;
    uint8_t *rgb_from_rgba = NULL;
    uint32_t width = 0u;
    uint32_t height = 0u;

    /* Lossless still image: RGB24 golden, RGBA exact, alpha=255. */
    CHECK(read_fixture("rgb_u1.webp", &bytes, &size));
    CHECK(qwwebp_decode_rgb24(bytes, size, &rgb, &width, &height) ==
          QW_WEBP_OK);
    CHECK(width == 31u && height == 32u && rgb != NULL);
    CHECK(checksum(rgb, (size_t)width * height * 3u) ==
          UINT64_C(5470596801655083028));
    CHECK(qwwebp_decode_rgba(bytes, size, &rgba, &width, &height) ==
          QW_WEBP_OK);
    CHECK(width == 31u && height == 32u && rgba != NULL);
    for (size_t i = 0u; i < (size_t)width * height; ++i)
        CHECK(rgba[i * 4u + 3u] == 255u);
    rgb_from_rgba = (uint8_t *)malloc((size_t)width * height * 3u);
    CHECK(rgb_from_rgba != NULL);
    CHECK(qwwebp_rgba_to_rgb24_over_white(rgba, width, height,
                                          rgb_from_rgba) == QW_WEBP_OK);
    CHECK(memcmp(rgb, rgb_from_rgba, (size_t)width * height * 3u) == 0);
    free(rgb_from_rgba);
    qwwebp_free(rgb);
    qwwebp_free(rgba);
    free(bytes);

    /* Lossless VP8L with alpha: exact expected RGBA pattern. */
    CHECK(read_fixture("rgba_lossless.webp", &bytes, &size));
    CHECK(qwwebp_decode_rgba(bytes, size, &rgba, &width, &height) ==
          QW_WEBP_OK);
    CHECK(width == 8u && height == 4u && rgba != NULL);
    CHECK(checksum(rgba, 8u * 4u * 4u) == UINT64_C(9196594025185228323));
    for (uint32_t y = 0u; y < 4u; ++y) {
        for (uint32_t x = 0u; x < 8u; ++x) {
            size_t index = ((size_t)y * 8u + x) * 4u;
            uint8_t source[4] = {
                (uint8_t)(x * 31u + y * 7u),
                (uint8_t)(y * 61u + x * 9u),
                (uint8_t)(x * 17u + y * 43u),
                (uint8_t)(x * 29u + y * 47u)
            };
            CHECK(memcmp(rgba + index, source, 4u) == 0);
        }
    }
    CHECK(qwwebp_decode_rgb24(bytes, size, &rgb, &width, &height) ==
          QW_WEBP_OK);
    CHECK(width == 8u && height == 4u);
    CHECK(checksum(rgb, 8u * 4u * 3u) == UINT64_C(3875992943014453876));
    for (uint32_t y = 0u; y < 4u; ++y) {
        for (uint32_t x = 0u; x < 8u; ++x) {
            size_t index = (size_t)y * 8u + x;
            uint32_t alpha = rgba[index * 4u + 3u];
            for (size_t channel = 0u; channel < 3u; ++channel) {
                CHECK(rgb[index * 3u + channel] ==
                      expected_over_white(rgba[index * 4u + channel], alpha));
            }
        }
    }
    qwwebp_free(rgb);
    qwwebp_free(rgba);
    free(bytes);

    /* Lossy VP8 + ALPH: alpha plane golden and RGB over white golden. */
    CHECK(read_fixture("rgba_alpha.webp", &bytes, &size));
    {
        static const uint8_t expected_alpha[32] = {
            0u, 29u, 58u, 87u, 116u, 145u, 174u, 203u,
            47u, 76u, 105u, 134u, 163u, 192u, 221u, 250u,
            94u, 123u, 152u, 181u, 210u, 239u, 12u, 41u,
            141u, 170u, 199u, 228u, 1u, 30u, 59u, 88u
        };
        CHECK(qwwebp_decode_rgba(bytes, size, &rgba, &width, &height) ==
              QW_WEBP_OK);
        CHECK(width == 8u && height == 4u);
        for (size_t i = 0u; i < 32u; ++i)
            CHECK(rgba[i * 4u + 3u] == expected_alpha[i]);
        CHECK(qwwebp_decode_rgb24(bytes, size, &rgb, &width, &height) ==
              QW_WEBP_OK);
        CHECK(width == 8u && height == 4u);
        CHECK(checksum(rgb, 8u * 4u * 3u) ==
              UINT64_C(16152885979878361395));
        rgb_from_rgba = (uint8_t *)malloc(8u * 4u * 3u);
        CHECK(rgb_from_rgba != NULL);
        CHECK(qwwebp_rgba_to_rgb24_over_white(rgba, 8u, 4u, rgb_from_rgba) ==
              QW_WEBP_OK);
        CHECK(memcmp(rgb, rgb_from_rgba, 8u * 4u * 3u) == 0);
        free(rgb_from_rgba);
    }
    qwwebp_free(rgb);
    qwwebp_free(rgba);
    free(bytes);

    /* Static decode rejects animated input instead of dropping frames. */
    CHECK(read_fixture("vp8_context_animation.webp", &bytes, &size));
    rgba = (uint8_t *)0x1;
    rgb = (uint8_t *)0x1;
    CHECK(qwwebp_decode_rgba(bytes, size, &rgba, &width, &height) ==
          QW_WEBP_ERR_UNSUPPORTED);
    CHECK(rgba == NULL);
    CHECK(qwwebp_decode_rgb24(bytes, size, &rgb, &width, &height) ==
          QW_WEBP_ERR_UNSUPPORTED);
    CHECK(rgb == NULL);
    free(bytes);

    /* Argument validation. */
    CHECK(qwwebp_decode_rgba(NULL, 0u, NULL, NULL, NULL) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(qwwebp_decode_rgb24(NULL, 0u, NULL, NULL, NULL) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    return 1;
}

static int test_low_level_chunks(void)
{
    uint8_t *bytes = NULL;
    size_t size = 0u;
    const uint8_t *chunk = NULL;
    size_t chunk_size = 0u;
    uint8_t *low = NULL;
    uint8_t *full = NULL;
    uint32_t width = 0u;
    uint32_t height = 0u;

    /* Raw VP8L chunk payload matches the container decode. */
    CHECK(read_fixture("rgb_u1.webp", &bytes, &size));
    CHECK(find_chunk(bytes, size, "VP8L", &chunk, &chunk_size));
    CHECK(qwwebp_vp8l_decode_rgba(chunk, chunk_size, 31u, 32u, &low) ==
          QW_WEBP_OK);
    CHECK(low != NULL);
    CHECK(qwwebp_decode_rgba(bytes, size, &full, NULL, NULL) == QW_WEBP_OK);
    CHECK(memcmp(low, full, 31u * 32u * 4u) == 0);
    qwwebp_free(low);
    qwwebp_free(full);
    low = NULL;
    full = NULL;
    CHECK(qwwebp_vp8l_decode_rgba(chunk, chunk_size, 32u, 32u, &low) ==
          QW_WEBP_ERR_FORMAT);
    CHECK(low == NULL);
    CHECK(qwwebp_vp8l_decode_rgba(chunk, 4u, 31u, 32u, &low) ==
          QW_WEBP_ERR_FORMAT);
    CHECK(qwwebp_vp8l_decode_rgba(chunk, chunk_size, 31u, 32u, NULL) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    free(bytes);

    /* Raw VP8 chunk payload matches the container decode. */
    CHECK(read_fixture("vp8_quantizer_q5_31x17.webp", &bytes, &size));
    CHECK(find_chunk(bytes, size, "VP8 ", &chunk, &chunk_size));
    CHECK(qwwebp_vp8_decode_rgba(chunk, chunk_size, 31u, 17u, &low) ==
          QW_WEBP_OK);
    CHECK(low != NULL);
    CHECK(qwwebp_decode_rgba(bytes, size, &full, NULL, NULL) == QW_WEBP_OK);
    CHECK(memcmp(low, full, 31u * 17u * 4u) == 0);
    for (size_t i = 0u; i < 31u * 17u; ++i)
        CHECK(low[i * 4u + 3u] == 255u);
    qwwebp_free(low);
    qwwebp_free(full);
    low = NULL;
    full = NULL;
    CHECK(qwwebp_vp8_decode_rgba(chunk, chunk_size, 30u, 17u, &low) ==
          QW_WEBP_ERR_FORMAT);
    CHECK(qwwebp_vp8_decode_rgba(NULL, 0u, 31u, 17u, &low) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(qwwebp_vp8_decode_rgba(chunk, chunk_size, 31u, 17u, NULL) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    free(bytes);

    /* Raw ALPH chunk payload matches the expected alpha plane. */
    CHECK(read_fixture("rgba_alpha.webp", &bytes, &size));
    CHECK(find_chunk(bytes, size, "ALPH", &chunk, &chunk_size));
    {
        static const uint8_t expected_alpha[32] = {
            0u, 29u, 58u, 87u, 116u, 145u, 174u, 203u,
            47u, 76u, 105u, 134u, 163u, 192u, 221u, 250u,
            94u, 123u, 152u, 181u, 210u, 239u, 12u, 41u,
            141u, 170u, 199u, 228u, 1u, 30u, 59u, 88u
        };
        uint8_t *alpha = NULL;
        CHECK(qwwebp_alpha_decode(chunk, chunk_size, 8u, 4u, &alpha) ==
              QW_WEBP_OK);
        CHECK(alpha != NULL && memcmp(alpha, expected_alpha, 32u) == 0);
        qwwebp_free(alpha);
        CHECK(qwwebp_alpha_decode(chunk, 0u, 8u, 4u, &alpha) ==
              QW_WEBP_ERR_FORMAT);
        CHECK(qwwebp_alpha_decode(chunk, chunk_size, 8u, 4u, NULL) ==
              QW_WEBP_ERR_INVALID_ARGUMENT);
    }
    free(bytes);

    (void)width;
    (void)height;
    return 1;
}

static int test_encode_roundtrip(void)
{
    enum { W = 7, H = 3 };
    uint8_t rgba[W * H * 4];
    uint8_t rgb[W * H * 3];
    uint8_t gray[W * H];
    uint8_t expected_rgba[W * H * 4];
    static const uint8_t alphas[7] = {0u, 1u, 64u, 127u, 128u, 200u, 255u};
    uint8_t *encoded = NULL;
    uint8_t *encoded2 = NULL;
    uint8_t *decoded = NULL;
    uint8_t *decoded_rgb = NULL;
    uint8_t *payload = NULL;
    size_t encoded_size = 0u;
    size_t encoded2_size = 0u;
    size_t payload_size = 0u;
    uint32_t width = 0u;
    uint32_t height = 0u;
    QwWebPInfo info;

    for (size_t i = 0u; i < (size_t)W * H; ++i) {
        uint32_t x = (uint32_t)(i % W);
        uint32_t y = (uint32_t)(i / W);
        uint8_t red = (uint8_t)(x * 37u + y * 11u);
        uint8_t green = (uint8_t)(x * 53u + y * 29u);
        uint8_t blue = (uint8_t)(x * 97u + y * 17u);
        uint8_t alpha = alphas[i % 7u];
        rgba[i * 4u] = red;
        rgba[i * 4u + 1u] = green;
        rgba[i * 4u + 2u] = blue;
        rgba[i * 4u + 3u] = alpha;
        rgb[i * 3u] = red;
        rgb[i * 3u + 1u] = green;
        rgb[i * 3u + 2u] = blue;
        gray[i] = (uint8_t)(x * 31u + y * 47u);
    }

    /* RGBA8: lossless round-trip, alpha preserved, deterministic output. */
    CHECK(qwwebp_encode_lossless(rgba, W, H, QW_WEBP_PIXEL_RGBA8, &encoded,
                                 &encoded_size) == QW_WEBP_OK);
    CHECK(encoded != NULL && encoded_size > 20u);
    CHECK(memcmp(encoded, "RIFF", 4u) == 0 && memcmp(encoded + 8u, "WEBP", 4u) == 0);
    CHECK(memcmp(encoded + 12u, "VP8L", 4u) == 0);
    CHECK(qwwebp_parse(encoded, encoded_size, &info) == QW_WEBP_OK);
    CHECK(info.width == W && info.height == H && info.frame_count == 1u);
    CHECK(info.has_animation == 0u && info.has_alpha == 1u);
    CHECK(qwwebp_decode_rgba(encoded, encoded_size, &decoded, &width,
                             &height) == QW_WEBP_OK);
    CHECK(width == W && height == H && decoded != NULL);
    CHECK(memcmp(decoded, rgba, sizeof(rgba)) == 0);
    CHECK(qwwebp_decode_rgb24(encoded, encoded_size, &decoded_rgb, &width,
                              &height) == QW_WEBP_OK);
    for (size_t i = 0u; i < (size_t)W * H; ++i) {
        for (size_t channel = 0u; channel < 3u; ++channel) {
            CHECK(decoded_rgb[i * 3u + channel] ==
                  expected_over_white(rgba[i * 4u + channel],
                                      rgba[i * 4u + 3u]));
        }
    }
    qwwebp_free(decoded);
    qwwebp_free(decoded_rgb);
    decoded = NULL;
    decoded_rgb = NULL;
    CHECK(qwwebp_encode_lossless(rgba, W, H, QW_WEBP_PIXEL_RGBA8, &encoded2,
                                 &encoded2_size) == QW_WEBP_OK);
    CHECK(encoded2_size == encoded_size &&
          memcmp(encoded2, encoded, encoded_size) == 0);
    qwwebp_free(encoded2);
    encoded2 = NULL;
    qwwebp_free(encoded);
    encoded = NULL;

    /* Raw VP8L payload encodes the same RGBA and decodes directly. */
    CHECK(qwwebp_vp8l_encode_rgba(rgba, W, H, &payload, &payload_size) ==
          QW_WEBP_OK);
    CHECK(payload != NULL && payload_size > 5u && payload[0] == 0x2fu);
    CHECK(qwwebp_vp8l_decode_rgba(payload, payload_size, W, H, &decoded) ==
          QW_WEBP_OK);
    CHECK(decoded != NULL && memcmp(decoded, rgba, sizeof(rgba)) == 0);
    qwwebp_free(decoded);
    decoded = NULL;
    qwwebp_free(payload);
    payload = NULL;

    /* RGB24: decodes to RGBA with alpha 255 and exact RGB. */
    CHECK(qwwebp_encode_lossless(rgb, W, H, QW_WEBP_PIXEL_RGB24, &encoded,
                                 &encoded_size) == QW_WEBP_OK);
    CHECK(qwwebp_parse(encoded, encoded_size, &info) == QW_WEBP_OK);
    CHECK(info.has_alpha == 0u && info.width == W && info.height == H);
    CHECK(qwwebp_decode_rgba(encoded, encoded_size, &decoded, &width,
                             &height) == QW_WEBP_OK);
    for (size_t i = 0u; i < (size_t)W * H; ++i) {
        CHECK(decoded[i * 4u] == rgb[i * 3u]);
        CHECK(decoded[i * 4u + 1u] == rgb[i * 3u + 1u]);
        CHECK(decoded[i * 4u + 2u] == rgb[i * 3u + 2u]);
        CHECK(decoded[i * 4u + 3u] == 255u);
    }
    qwwebp_free(decoded);
    decoded = NULL;
    qwwebp_free(encoded);
    encoded = NULL;

    /* Gray8: stored as R=G=B, alpha 255. */
    CHECK(qwwebp_encode_lossless(gray, W, H, QW_WEBP_PIXEL_GRAY8, &encoded,
                                 &encoded_size) == QW_WEBP_OK);
    CHECK(qwwebp_parse(encoded, encoded_size, &info) == QW_WEBP_OK);
    CHECK(info.has_alpha == 0u && info.has_animation == 0u);
    CHECK(qwwebp_decode_rgba(encoded, encoded_size, &decoded, &width,
                             &height) == QW_WEBP_OK);
    for (size_t i = 0u; i < (size_t)W * H; ++i) {
        CHECK(decoded[i * 4u] == gray[i]);
        CHECK(decoded[i * 4u + 1u] == gray[i]);
        CHECK(decoded[i * 4u + 2u] == gray[i]);
        CHECK(decoded[i * 4u + 3u] == 255u);
    }
    qwwebp_free(decoded);
    decoded = NULL;
    qwwebp_free(encoded);
    encoded = NULL;

    /* All-opaque RGBA is flagged as having no alpha but still round-trips. */
    memset(expected_rgba, 0x5a, sizeof(expected_rgba));
    for (size_t i = 0u; i < (size_t)W * H; ++i)
        expected_rgba[i * 4u + 3u] = 255u;
    CHECK(qwwebp_encode_lossless(expected_rgba, W, H, QW_WEBP_PIXEL_RGBA8,
                                 &encoded, &encoded_size) == QW_WEBP_OK);
    CHECK(qwwebp_parse(encoded, encoded_size, &info) == QW_WEBP_OK);
    CHECK(info.has_alpha == 0u);
    CHECK(qwwebp_decode_rgba(encoded, encoded_size, &decoded, NULL, NULL) ==
          QW_WEBP_OK);
    CHECK(memcmp(decoded, expected_rgba, sizeof(expected_rgba)) == 0);
    qwwebp_free(decoded);
    decoded = NULL;
    qwwebp_free(encoded);
    encoded = NULL;

    /* Encoder argument and limit errors. */
    CHECK(qwwebp_encode_lossless(NULL, W, H, QW_WEBP_PIXEL_RGBA8, &encoded,
                                 &encoded_size) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(qwwebp_encode_lossless(rgba, 0u, H, QW_WEBP_PIXEL_RGBA8, &encoded,
                                 &encoded_size) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(qwwebp_encode_lossless(rgba, W, H, (QwWebPPixelFormat)99, &encoded,
                                 &encoded_size) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(qwwebp_encode_lossless(rgba, W, H, QW_WEBP_PIXEL_RGBA8, NULL,
                                 &encoded_size) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    encoded = (uint8_t *)0x1;
    encoded_size = 99u;
    CHECK(qwwebp_encode_lossless(rgba, 16384u, 1u, QW_WEBP_PIXEL_RGBA8,
                                 &encoded, &encoded_size) ==
          QW_WEBP_ERR_RESOURCE_LIMIT);
    CHECK(encoded == NULL && encoded_size == 0u);
    CHECK(qwwebp_encode_lossless(rgba, 16383u, 16383u, QW_WEBP_PIXEL_RGBA8,
                                 &encoded, &encoded_size) ==
          QW_WEBP_ERR_RESOURCE_LIMIT);
    CHECK(encoded == NULL);
    CHECK(qwwebp_vp8l_encode_rgba(rgba, W, H, NULL, &payload_size) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    return 1;
}

static int check_expected_rgba(const char *fixture_name, const uint8_t *rgba,
                               uint32_t width, uint32_t height, size_t frame)
{
    char name[128];
    uint8_t *expected = NULL;
    size_t expected_size = 0u;
    int written = snprintf(name, sizeof(name), "expected/%s.frame%zu.rgba",
                           fixture_name, frame);
    if (written < 0 || (size_t)written >= sizeof(name)) return 0;
    if (!read_fixture(name, &expected, &expected_size)) return 0;
    if (expected_size != (size_t)width * height * 4u ||
        memcmp(expected, rgba, expected_size) != 0) {
        fprintf(stderr, "expected rgba mismatch for %s frame %zu\n",
                fixture_name, frame);
        free(expected);
        return 0;
    }
    free(expected);
    return 1;
}

static int test_metadata_presence(void)
{
    uint8_t *bytes = NULL;
    size_t size = 0u;
    uint8_t *rgba = NULL;
    uint8_t *rgb = NULL;
    uint32_t width = 0u;
    uint32_t height = 0u;
    QwWebPInfo info;
    QwWebPAnimation *animation = NULL;

    /* Still VP8L with ICCP, EXIF and XMP chunks. Payloads are dummy data: the
     * API reports presence and validates chunk order; it does not decode
     * metadata payloads. */
    CHECK(read_fixture("still_metadata.webp", &bytes, &size));
    CHECK(qwwebp_probe(bytes, size) == 1);
    CHECK(qwwebp_parse(bytes, size, &info) == QW_WEBP_OK);
    CHECK(info.width == 31u && info.height == 32u && info.frame_count == 1u);
    CHECK(info.has_animation == 0u && info.has_alpha == 0u);
    CHECK(info.loop_count == 0u && info.background_argb == 0u);
    CHECK(info.has_iccp == 1u && info.has_exif == 1u && info.has_xmp == 1u);
    CHECK(qwwebp_decode_rgb24(bytes, size, &rgb, &width, &height) ==
          QW_WEBP_OK);
    CHECK(width == 31u && height == 32u);
    CHECK(checksum(rgb, 31u * 32u * 3u) == UINT64_C(5470596801655083028));
    CHECK(qwwebp_decode_rgba(bytes, size, &rgba, &width, &height) ==
          QW_WEBP_OK);
    CHECK(width == 31u && height == 32u && rgba != NULL);
    for (size_t i = 0u; i < 31u * 32u; ++i)
        CHECK(rgba[i * 4u + 3u] == 255u);
    CHECK(qwwebp_animation_create(bytes, size, &animation) ==
          QW_WEBP_ERR_UNSUPPORTED);
    CHECK(animation == NULL);
    qwwebp_free(rgb);
    qwwebp_free(rgba);
    free(bytes);
    return 1;
}

static int test_animation_selfmade(void)
{
    uint8_t *bytes = NULL;
    size_t size = 0u;
    uint8_t *copy = NULL;
    QwWebPAnimation *animation = NULL;
    QwWebPAnimation *borrowed = NULL;
    uint32_t canvas_w = 0u;
    uint32_t canvas_h = 0u;
    QwWebPFrameInfo info;

    /* ---- anim_blend_dispose: partial frames, blend, no-blend, dispose ---- */
    CHECK(read_fixture("anim_blend_dispose.webp", &bytes, &size));
    CHECK(qwwebp_animation_create(bytes, size, &animation) == QW_WEBP_OK);
    CHECK(animation != NULL);
    CHECK(qwwebp_animation_canvas(animation, &canvas_w, &canvas_h) ==
          QW_WEBP_OK);
    CHECK(canvas_w == 6u && canvas_h == 4u);
    CHECK(qwwebp_animation_frame_count(animation) == 4u);
    CHECK(qwwebp_animation_loop_count(animation) == 3u);
    CHECK(qwwebp_animation_background(animation) == 0u);
    {
        static const uint32_t expected_x[4] = {0u, 0u, 4u, 2u};
        static const uint32_t expected_y[4] = {0u, 0u, 2u, 2u};
        static const uint32_t expected_duration[4] = {100u, 200u, 300u, 400u};
        static const QwWebPBlend expected_blend[4] = {
            QW_WEBP_BLEND_ALPHA, QW_WEBP_BLEND_ALPHA,
            QW_WEBP_BLEND_NONE, QW_WEBP_BLEND_NONE
        };
        static const QwWebPDispose expected_dispose[4] = {
            QW_WEBP_DISPOSE_NONE, QW_WEBP_DISPOSE_NONE,
            QW_WEBP_DISPOSE_BACKGROUND, QW_WEBP_DISPOSE_NONE
        };
        static const uint32_t expected_flags[4] = {0x0u, 0x0u, 0x3u, 0x2u};
        static const uint8_t expected_has_alpha[4] = {0u, 1u, 0u, 0u};
        for (size_t i = 0u; i < 4u; ++i) {
            uint32_t duration = 0u;
            CHECK(qwwebp_animation_frame_duration(animation, i, &duration) ==
                  QW_WEBP_OK);
            CHECK(duration == expected_duration[i]);
            CHECK(qwwebp_animation_frame_info(animation, i, &info) ==
                  QW_WEBP_OK);
            CHECK(info.x == expected_x[i] && info.y == expected_y[i]);
            CHECK(info.width == 2u && info.height == 2u);
            CHECK(info.duration_ms == expected_duration[i]);
            CHECK(info.codec == QW_WEBP_CODEC_VP8L);
            CHECK(info.blend == expected_blend[i]);
            CHECK(info.dispose == expected_dispose[i]);
            CHECK(info.flags == expected_flags[i]);
            CHECK(info.has_alpha == expected_has_alpha[i]);
            CHECK(info.reserved[0] == 0u && info.reserved[1] == 0u &&
                  info.reserved[2] == 0u);
        }
    }
    /* Sequential render, then random access (backwards resets and replays). */
    {
        static const size_t order[] = {0u, 1u, 2u, 3u, 1u, 3u, 0u, 2u};
        for (size_t step = 0u; step < sizeof(order) / sizeof(order[0]);
             ++step) {
            size_t index = order[step];
            uint8_t *rgba = NULL;
            uint8_t *rgb = NULL;
            uint32_t width = 0u;
            uint32_t height = 0u;
            CHECK(qwwebp_animation_render_rgba(animation, index, &rgba,
                                               &width, &height) == QW_WEBP_OK);
            CHECK(width == 6u && height == 4u && rgba != NULL);
            CHECK(check_expected_rgba("anim_blend_dispose", rgba, width,
                                      height, index));
            CHECK(qwwebp_animation_render_rgb24(animation, index, &rgb,
                                                &width, &height) ==
                  QW_WEBP_OK);
            CHECK(width == 6u && height == 4u && rgb != NULL);
            for (size_t i = 0u; i < (size_t)width * height; ++i) {
                for (size_t channel = 0u; channel < 3u; ++channel) {
                    CHECK(rgb[i * 3u + channel] ==
                          expected_over_white(rgba[i * 4u + channel],
                                              rgba[i * 4u + 3u]));
                }
            }
            qwwebp_free(rgba);
            qwwebp_free(rgb);
        }
    }
    /* Spot-check readable values: alpha blend, dispose, overwrite. */
    {
        uint8_t *frame1 = NULL;
        uint8_t *frame3 = NULL;
        CHECK(qwwebp_animation_render_rgba(animation, 1u, &frame1, NULL,
                                           NULL) == QW_WEBP_OK);
        CHECK(frame1[0] == 127u && frame1[1] == 0u && frame1[2] == 128u &&
              frame1[3] == 255u);
        CHECK(qwwebp_animation_render_rgba(animation, 3u, &frame3, NULL,
                                           NULL) == QW_WEBP_OK);
        /* Frame 2 (green at 4,2, dispose=background) was cleared to the
         * transparent background before frame 3. */
        CHECK(frame3[(2u * 6u + 4u) * 4u + 3u] == 0u);
        /* Frame 3 overwrote its 2x2 rectangle with opaque magenta. */
        CHECK(frame3[(2u * 6u + 2u) * 4u + 0u] == 255u &&
              frame3[(2u * 6u + 2u) * 4u + 2u] == 255u &&
              frame3[(3u * 6u + 3u) * 4u + 3u] == 255u);
        /* Earlier alpha-blended rectangle persists. */
        CHECK(frame3[0] == 127u && frame3[2] == 128u && frame3[3] == 255u);
        qwwebp_free(frame1);
        qwwebp_free(frame3);
    }
    /* Ownership: copied create survives input free; borrowed requires it. */
    copy = (uint8_t *)malloc(size);
    CHECK(copy != NULL);
    memcpy(copy, bytes, size);
    CHECK(qwwebp_animation_create_borrowed(copy, size, &borrowed) ==
          QW_WEBP_OK);
    {
        uint8_t *rgba = NULL;
        CHECK(qwwebp_animation_render_rgba(borrowed, 2u, &rgba, NULL, NULL) ==
              QW_WEBP_OK);
        CHECK(check_expected_rgba("anim_blend_dispose", rgba, 6u, 4u, 2u));
        qwwebp_free(rgba);
    }
    qwwebp_animation_free(borrowed);
    borrowed = NULL;
    free(copy);
    copy = NULL;
    free(bytes);
    bytes = NULL;
    {
        uint8_t *rgba = NULL;
        CHECK(qwwebp_animation_render_rgba(animation, 3u, &rgba, NULL, NULL) ==
              QW_WEBP_OK);
        CHECK(check_expected_rgba("anim_blend_dispose", rgba, 6u, 4u, 3u));
        qwwebp_free(rgba);
    }
    qwwebp_animation_free(animation);
    animation = NULL;

    /* ---- anim_background: non-opaque non-zero background + dispose ---- */
    CHECK(read_fixture("anim_background.webp", &bytes, &size));
    CHECK(qwwebp_animation_create(bytes, size, &animation) == QW_WEBP_OK);
    CHECK(qwwebp_animation_frame_count(animation) == 3u);
    CHECK(qwwebp_animation_loop_count(animation) == 2u);
    CHECK(qwwebp_animation_background(animation) == 0x0A141E28u);
    CHECK(qwwebp_animation_canvas(animation, &canvas_w, &canvas_h) ==
          QW_WEBP_OK);
    CHECK(canvas_w == 4u && canvas_h == 2u);
    {
        static const uint32_t durations[3] = {100u, 200u, 300u};
        static const QwWebPBlend blends[3] = {
            QW_WEBP_BLEND_ALPHA, QW_WEBP_BLEND_ALPHA, QW_WEBP_BLEND_NONE
        };
        static const QwWebPDispose disposals[3] = {
            QW_WEBP_DISPOSE_NONE, QW_WEBP_DISPOSE_BACKGROUND,
            QW_WEBP_DISPOSE_NONE
        };
        static const uint32_t flags[3] = {0x0u, 0x1u, 0x2u};
        static const uint8_t has_alpha[3] = {0u, 1u, 0u};
        for (size_t i = 0u; i < 3u; ++i) {
            CHECK(qwwebp_animation_frame_info(animation, i, &info) ==
                  QW_WEBP_OK);
            CHECK(info.duration_ms == durations[i]);
            CHECK(info.blend == blends[i]);
            CHECK(info.dispose == disposals[i]);
            CHECK(info.flags == flags[i]);
            CHECK(info.has_alpha == has_alpha[i]);
            {
                uint8_t *rgba = NULL;
                uint32_t width = 0u;
                uint32_t height = 0u;
                CHECK(qwwebp_animation_render_rgba(animation, i, &rgba,
                                                   &width, &height) ==
                      QW_WEBP_OK);
                CHECK(width == 4u && height == 2u);
                CHECK(check_expected_rgba("anim_background", rgba, width,
                                          height, i));
                qwwebp_free(rgba);
            }
        }
    }
    {
        uint8_t *rgba = NULL;
        uint8_t *rgb = NULL;
        uint32_t width = 0u;
        uint32_t height = 0u;
        CHECK(qwwebp_animation_render_rgba(animation, 2u, &rgba, &width,
                                           &height) == QW_WEBP_OK);
        /* Frame 1 was disposed to the ANIM background (ARGB 0A141E28). */
        CHECK(rgba[0] == 20u && rgba[1] == 30u && rgba[2] == 40u &&
              rgba[3] == 10u);
        CHECK(qwwebp_animation_render_rgb24(animation, 2u, &rgb, &width,
                                            &height) == QW_WEBP_OK);
        CHECK(rgb[0] == expected_over_white(20u, 10u) &&
              rgb[1] == expected_over_white(30u, 10u) &&
              rgb[2] == expected_over_white(40u, 10u));
        qwwebp_free(rgba);
        qwwebp_free(rgb);
    }
    qwwebp_animation_free(animation);
    animation = NULL;
    free(bytes);
    return 1;
}

static int test_animation_existing_fixtures(void)
{
    static const uint64_t rgb_frames_goldens[11] = {
        UINT64_C(5470596801655083028), UINT64_C(271011114156094671),
        UINT64_C(2682042060637973892), UINT64_C(5051291675727940161),
        UINT64_C(8892731812114302595), UINT64_C(12391003480602562399),
        UINT64_C(5815960801826482567), UINT64_C(15813960959045415402),
        UINT64_C(11722307100702831672), UINT64_C(2998413612456744324),
        UINT64_C(10866955581310141172)
    };
    static const uint64_t vp8_anim_goldens[3] = {
        UINT64_C(12616517728337661522),
        UINT64_C(12738557293009468166),
        UINT64_C(10601102309909307404)
    };
    uint8_t *bytes = NULL;
    size_t size = 0u;
    QwWebPAnimation *animation = NULL;
    QwWebPFrameInfo info;

    /* 11-frame VP8L animation: order, durations, flags, RGB goldens. */
    CHECK(read_fixture("rgb_frames_u1.webp", &bytes, &size));
    CHECK(qwwebp_animation_create(bytes, size, &animation) == QW_WEBP_OK);
    CHECK(qwwebp_animation_frame_count(animation) == 11u);
    CHECK(qwwebp_animation_loop_count(animation) == 0u);
    CHECK(qwwebp_animation_background(animation) == 0xFFFFFFFFu);
    {
        static const size_t order[] = {0u, 1u, 10u, 5u, 2u, 0u};
        for (size_t step = 0u; step < sizeof(order) / sizeof(order[0]);
             ++step) {
            size_t index = order[step];
            uint32_t duration = 0u;
            uint8_t *rgba = NULL;
            uint8_t *rgb = NULL;
            uint32_t width = 0u;
            uint32_t height = 0u;
            CHECK(qwwebp_animation_frame_duration(animation, index,
                                                  &duration) == QW_WEBP_OK);
            CHECK(duration == 100u);
            CHECK(qwwebp_animation_frame_info(animation, index, &info) ==
                  QW_WEBP_OK);
            CHECK(info.x == 0u && info.y == 0u);
            CHECK(info.width == 31u && info.height == 32u);
            CHECK(info.duration_ms == 100u);
            CHECK(info.codec == QW_WEBP_CODEC_VP8L);
            CHECK(info.blend == (index == 0u ? QW_WEBP_BLEND_NONE
                                             : QW_WEBP_BLEND_ALPHA));
            CHECK(info.dispose == QW_WEBP_DISPOSE_NONE);
            CHECK(info.flags == (index == 0u ? 0x2u : 0x0u));
            CHECK(info.has_alpha == 0u);
            CHECK(qwwebp_animation_render_rgba(animation, index, &rgba,
                                               &width, &height) ==
                  QW_WEBP_OK);
            CHECK(width == 31u && height == 32u && rgba != NULL);
            for (size_t i = 0u; i < 31u * 32u; ++i)
                CHECK(rgba[i * 4u + 3u] == 255u);
            CHECK(qwwebp_animation_render_rgb24(animation, index, &rgb,
                                                &width, &height) ==
                  QW_WEBP_OK);
            CHECK(width == 31u && height == 32u && rgb != NULL);
            CHECK(checksum(rgb, 31u * 32u * 3u) ==
                  rgb_frames_goldens[index]);
            for (size_t i = 0u; i < 31u * 32u; ++i) {
                for (size_t channel = 0u; channel < 3u; ++channel) {
                    CHECK(rgb[i * 3u + channel] ==
                          expected_over_white(rgba[i * 4u + channel],
                                              rgba[i * 4u + 3u]));
                }
            }
            qwwebp_free(rgba);
            qwwebp_free(rgb);
        }
    }
    qwwebp_animation_free(animation);
    animation = NULL;
    free(bytes);

    /* 3-frame VP8 animation: durations, order, RGB goldens. */
    CHECK(read_fixture("vp8_context_animation.webp", &bytes, &size));
    CHECK(qwwebp_animation_create(bytes, size, &animation) == QW_WEBP_OK);
    CHECK(qwwebp_animation_frame_count(animation) == 3u);
    CHECK(qwwebp_animation_loop_count(animation) == 2u);
    CHECK(qwwebp_animation_background(animation) == 0u);
    {
        static const uint32_t durations[3] = {100u, 120u, 140u};
        static const size_t order[] = {0u, 1u, 2u, 0u, 2u};
        for (size_t step = 0u; step < sizeof(order) / sizeof(order[0]);
             ++step) {
            size_t index = order[step];
            uint8_t *rgba = NULL;
            uint8_t *rgb = NULL;
            uint32_t width = 0u;
            uint32_t height = 0u;
            CHECK(qwwebp_animation_frame_info(animation, index, &info) ==
                  QW_WEBP_OK);
            CHECK(info.x == 0u && info.y == 0u);
            CHECK(info.width == 64u && info.height == 64u);
            CHECK(info.duration_ms == durations[index]);
            CHECK(info.codec == QW_WEBP_CODEC_VP8);
            CHECK(info.blend == QW_WEBP_BLEND_ALPHA);
            CHECK(info.dispose == QW_WEBP_DISPOSE_NONE);
            CHECK(info.flags == 0u && info.has_alpha == 0u);
            CHECK(qwwebp_animation_render_rgba(animation, index, &rgba,
                                               &width, &height) ==
                  QW_WEBP_OK);
            CHECK(width == 64u && height == 64u);
            for (size_t i = 0u; i < 64u * 64u; ++i)
                CHECK(rgba[i * 4u + 3u] == 255u);
            CHECK(qwwebp_animation_render_rgb24(animation, index, &rgb,
                                                &width, &height) ==
                  QW_WEBP_OK);
            CHECK(checksum(rgb, 64u * 64u * 3u) == vp8_anim_goldens[index]);
            qwwebp_free(rgba);
            qwwebp_free(rgb);
        }
    }
    qwwebp_animation_free(animation);
    animation = NULL;
    free(bytes);
    return 1;
}

static int test_animation_vp8_alpha(void)
{
    uint8_t *bytes = NULL;
    size_t size = 0u;
    QwWebPAnimation *animation = NULL;
    QwWebPFrameInfo info;
    QwWebPInfo parsed;

    /* Lossy VP8 frames carrying ALPH inside ANMF, with no-blend frames. The
     * expected RGBA canvases were produced independently by libwebp dwebp. */
    CHECK(read_fixture("anim_vp8_alpha.webp", &bytes, &size));
    CHECK(qwwebp_parse(bytes, size, &parsed) == QW_WEBP_OK);
    CHECK(parsed.width == 2u && parsed.height == 2u);
    CHECK(parsed.frame_count == 2u && parsed.has_animation == 1u);
    CHECK(parsed.has_alpha == 1u && parsed.loop_count == 2u);
    CHECK(parsed.background_argb == 0u);
    CHECK(qwwebp_animation_create(bytes, size, &animation) == QW_WEBP_OK);
    CHECK(qwwebp_animation_frame_count(animation) == 2u);
    CHECK(qwwebp_animation_loop_count(animation) == 2u);
    CHECK(qwwebp_animation_background(animation) == 0u);
    {
        static const uint32_t durations[2] = {100u, 200u};
        for (size_t i = 0u; i < 2u; ++i) {
            uint8_t *rgba = NULL;
            uint8_t *rgb = NULL;
            uint32_t width = 0u;
            uint32_t height = 0u;
            CHECK(qwwebp_animation_frame_info(animation, i, &info) ==
                  QW_WEBP_OK);
            CHECK(info.x == 0u && info.y == 0u);
            CHECK(info.width == 2u && info.height == 2u);
            CHECK(info.duration_ms == durations[i]);
            CHECK(info.codec == QW_WEBP_CODEC_VP8);
            CHECK(info.blend == QW_WEBP_BLEND_NONE);
            CHECK(info.dispose == QW_WEBP_DISPOSE_NONE);
            CHECK(info.flags == 0x2u && info.has_alpha == 1u);
            CHECK(qwwebp_animation_render_rgba(animation, i, &rgba, &width,
                                               &height) == QW_WEBP_OK);
            CHECK(width == 2u && height == 2u && rgba != NULL);
            CHECK(check_expected_rgba("anim_vp8_alpha", rgba, width, height,
                                      i));
            CHECK(qwwebp_animation_render_rgb24(animation, i, &rgb, &width,
                                                &height) == QW_WEBP_OK);
            for (size_t pixel = 0u; pixel < 4u; ++pixel) {
                for (size_t channel = 0u; channel < 3u; ++channel) {
                    CHECK(rgb[pixel * 3u + channel] ==
                          expected_over_white(rgba[pixel * 4u + channel],
                                              rgba[pixel * 4u + 3u]));
                }
            }
            qwwebp_free(rgba);
            qwwebp_free(rgb);
        }
    }
    qwwebp_animation_free(animation);
    free(bytes);
    return 1;
}

static int test_errors_and_limits(void)
{
    uint8_t *bytes = NULL;
    size_t size = 0u;
    uint8_t *mutated = NULL;
    uint8_t *out = NULL;
    uint32_t width = 0u;
    uint32_t height = 0u;
    QwWebPInfo info;
    QwWebPFrameInfo frame_info;
    QwWebPAnimation *animation = NULL;

    /* Invalid arguments on animation APIs. */
    CHECK(qwwebp_animation_create(NULL, 0u, &animation) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(animation == NULL);
    CHECK(qwwebp_animation_create(NULL, 0u, NULL) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(qwwebp_animation_canvas(NULL, &width, &height) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(qwwebp_animation_frame_count(NULL) == 0u);
    CHECK(qwwebp_animation_loop_count(NULL) == 0u);
    CHECK(qwwebp_animation_background(NULL) == 0u);
    qwwebp_animation_free(NULL);

    /* Still images are rejected by the animation API. */
    CHECK(read_fixture("rgb_u1.webp", &bytes, &size));
    CHECK(qwwebp_animation_create(bytes, size, &animation) ==
          QW_WEBP_ERR_UNSUPPORTED);
    CHECK(animation == NULL);
    free(bytes);

    /* Non-WebP data is malformed for create, like parse/decode. */
    {
        static const uint8_t junk[16] = "not a webp file";
        CHECK(qwwebp_animation_create(junk, sizeof(junk), &animation) ==
              QW_WEBP_ERR_FORMAT);
        CHECK(animation == NULL);
    }

    /* Animation index/argument validation. */
    CHECK(read_fixture("anim_blend_dispose.webp", &bytes, &size));
    CHECK(qwwebp_animation_create(bytes, size, &animation) == QW_WEBP_OK);
    CHECK(qwwebp_animation_frame_info(animation, 4u, &frame_info) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(qwwebp_animation_frame_info(animation, 0u, NULL) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(qwwebp_animation_frame_duration(animation, 4u, &width) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(qwwebp_animation_frame_duration(animation, 0u, NULL) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    out = (uint8_t *)0x1;
    CHECK(qwwebp_animation_render_rgba(animation, 4u, &out, NULL, NULL) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    CHECK(out == NULL);
    CHECK(qwwebp_animation_render_rgb24(animation, 0u, NULL, NULL, NULL) ==
          QW_WEBP_ERR_INVALID_ARGUMENT);
    qwwebp_animation_free(animation);
    animation = NULL;

    /* Truncations of an animated file must fail cleanly. */
    for (size_t cut = 0u; cut < size; ++cut) {
        memset(&info, 0xff, sizeof(info));
        if (qwwebp_parse(bytes, cut, &info) == QW_WEBP_OK) {
            /* A prefix could only parse if the RIFF size matched; it does
             * not, since the RIFF size field is unchanged. */
            fprintf(stderr, "truncated animation at %zu parsed as OK\n", cut);
            free(bytes);
            return 0;
        }
        CHECK(info.width == 0u && info.frame_count == 0u);
        CHECK(qwwebp_animation_create(bytes, cut, &animation) != QW_WEBP_OK);
        CHECK(animation == NULL);
    }

    /* Corruptions: signatures, sizes, reserved bits, frame bounds, canvas. */
    mutated = (uint8_t *)malloc(size);
    CHECK(mutated != NULL);

    memcpy(mutated, bytes, size);
    mutated[0] ^= 1u;
    CHECK(qwwebp_parse(mutated, size, &info) == QW_WEBP_ERR_FORMAT);
    CHECK(qwwebp_animation_create(mutated, size, &animation) ==
          QW_WEBP_ERR_FORMAT);

    memcpy(mutated, bytes, size);
    mutated[8] ^= 1u;
    CHECK(qwwebp_parse(mutated, size, &info) == QW_WEBP_ERR_FORMAT);

    memcpy(mutated, bytes, size);
    write_u32_le(mutated + 4u, UINT32_MAX);
    CHECK(qwwebp_parse(mutated, size, &info) == QW_WEBP_ERR_FORMAT);
    CHECK(qwwebp_decode_rgba(mutated, size, &out, NULL, NULL) ==
          QW_WEBP_ERR_FORMAT);
    CHECK(out == NULL);

    /* VP8X canvas width bytes live at offset 24..26 for this fixture. */
    memcpy(mutated, bytes, size);
    mutated[24] = 0xffu;
    mutated[25] = 0xffu;
    mutated[26] = 0xffu;
    CHECK(qwwebp_parse(mutated, size, &info) == QW_WEBP_ERR_RESOURCE_LIMIT);
    CHECK(qwwebp_animation_create(mutated, size, &animation) ==
          QW_WEBP_ERR_RESOURCE_LIMIT);
    CHECK(animation == NULL);

    /* ANMF frame X bytes start at the first ANMF payload (offset 52 for this
     * 236-byte sample: RIFF 12 + VP8X 18 + ANIM 14 + ANMF header 8). */
    {
        size_t anmf = 0u;
        for (size_t pos = 12u; pos + 8u <= size;) {
            uint32_t chunk_size = read_u32_le(bytes + pos + 4u);
            if (memcmp(bytes + pos, "ANMF", 4u) == 0) {
                anmf = pos;
                break;
            }
            pos += 8u + (size_t)chunk_size + ((size_t)chunk_size & 1u);
        }
        CHECK(anmf != 0u);
        /* Out-of-canvas frame X (all ones). */
        memcpy(mutated, bytes, size);
        memset(mutated + anmf + 8u, 0xff, 3u);
        CHECK(qwwebp_parse(mutated, size, &info) == QW_WEBP_ERR_FORMAT);
        CHECK(qwwebp_animation_create(mutated, size, &animation) ==
              QW_WEBP_ERR_FORMAT);
        CHECK(animation == NULL);
        /* Non-zero reserved ANMF flag bits (bits 2..7 must be zero). */
        memcpy(mutated, bytes, size);
        mutated[anmf + 8u + 15u] |= 0x04u;
        CHECK(qwwebp_parse(mutated, size, &info) == QW_WEBP_ERR_FORMAT);
        /* Non-zero reserved VP8X flag bits (0xc1 mask). */
        memcpy(mutated, bytes, size);
        mutated[20] |= 0x01u;
        CHECK(qwwebp_parse(mutated, size, &info) == QW_WEBP_ERR_FORMAT);
        /* Frame width larger than the canvas (width field all ones). */
        memcpy(mutated, bytes, size);
        memset(mutated + anmf + 8u + 6u, 0xff, 3u);
        CHECK(qwwebp_parse(mutated, size, &info) == QW_WEBP_ERR_FORMAT);
    }
    free(mutated);
    mutated = NULL;
    free(bytes);
    bytes = NULL;

    /* Truncations of a still image. */
    CHECK(read_fixture("rgb_u1.webp", &bytes, &size));
    {
        size_t cuts[10];
        cuts[0] = 0u;
        cuts[1] = 1u;
        cuts[2] = 11u;
        cuts[3] = 12u;
        cuts[4] = 19u;
        cuts[5] = 20u;
        cuts[6] = 25u;
        cuts[7] = size / 2u;
        cuts[8] = size - 2u;
        cuts[9] = size - 1u;
        for (size_t i = 0u; i < sizeof(cuts) / sizeof(cuts[0]); ++i) {
            CHECK(cuts[i] < size);
            CHECK(qwwebp_parse(bytes, cuts[i], &info) == QW_WEBP_ERR_FORMAT);
            out = (uint8_t *)0x1;
            CHECK(qwwebp_decode_rgba(bytes, cuts[i], &out, NULL, NULL) ==
                  QW_WEBP_ERR_FORMAT);
            CHECK(out == NULL);
        }
    }
    free(bytes);
    return 1;
}

int main(void)
{
    if (!test_version_status_and_helpers()) return 1;
    if (!test_probe_and_parse()) return 1;
    if (!test_static_decode()) return 1;
    if (!test_low_level_chunks()) return 1;
    if (!test_encode_roundtrip()) return 1;
    if (!test_metadata_presence()) return 1;
    if (!test_animation_selfmade()) return 1;
    if (!test_animation_existing_fixtures()) return 1;
    if (!test_animation_vp8_alpha()) return 1;
    if (!test_errors_and_limits()) return 1;
    printf("quirewise-webp public tests: all passed\n");
    return 0;
}
