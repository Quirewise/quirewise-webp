#include "webp_test_support.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef QW_WEBP_DATA_DIR
#define QW_WEBP_DATA_DIR "tests/data/webp"
#endif

int read_fixture(const char *name, uint8_t **out_bytes, size_t *out_size)
{
    char path[1024];
    FILE *file;
    long length;
    uint8_t *bytes;
    const char *directory;
    int written;

    if (!name || !out_bytes || !out_size) return 0;
    directory = getenv("QW_WEBP_DATA_DIR");
    if (!directory || !*directory) directory = QW_WEBP_DATA_DIR;
    written = snprintf(path, sizeof(path), "%s/%s", directory, name);
    if (written < 0 || (size_t)written >= sizeof(path)) return 0;
    file = fopen(path, "rb");
    if (!file) {
        fprintf(stderr, "cannot open fixture %s\n", path);
        return 0;
    }
    if (fseek(file, 0, SEEK_END) != 0 || (length = ftell(file)) <= 0 ||
        fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return 0;
    }
    bytes = (uint8_t *)malloc((size_t)length);
    if (!bytes) {
        fclose(file);
        return 0;
    }
    if (fread(bytes, 1u, (size_t)length, file) != (size_t)length) {
        free(bytes);
        fclose(file);
        return 0;
    }
    fclose(file);
    *out_bytes = bytes;
    *out_size = (size_t)length;
    return 1;
}

uint64_t checksum(const uint8_t *bytes, size_t size)
{
    uint64_t value = UINT64_C(1469598103934665603);
    for (size_t i = 0u; i < size; ++i) {
        value ^= bytes[i];
        value *= UINT64_C(1099511628211);
    }
    return value;
}

int test_image_decode(const void *data, size_t size, TestImage *out)
{
    uint8_t *pixels = NULL;
    uint32_t width = 0u;
    uint32_t height = 0u;
    QwWebPStatus status;

    if (!out) return QW_WEBP_ERR_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    status = qwwebp_decode_rgb24(data, size, &pixels, &width, &height);
    if (status != QW_WEBP_OK) return (int)status;
    out->pixels = pixels;
    out->width = width;
    out->height = height;
    out->stride = width * 3u;
    out->size = (size_t)width * (size_t)height * 3u;
    out->format = QWIMAGE_PIXEL_RGB24;
    return QW_WEBP_OK;
}

void test_image_free(TestImage *image)
{
    if (!image) return;
    qwwebp_free(image->pixels);
    memset(image, 0, sizeof(*image));
}
