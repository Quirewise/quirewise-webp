#ifndef QUIREWISE_WEBP_TEST_SUPPORT_H
#define QUIREWISE_WEBP_TEST_SUPPORT_H

/* Shared helpers for the in-tree WebP tests (not installed). */

#include "quirewise/webp/webp.h"

#include <stddef.h>
#include <stdint.h>

int read_fixture(const char *name, uint8_t **out_bytes, size_t *out_size);
uint64_t checksum(const uint8_t *bytes, size_t size);

/* Minimal compatibility view used by the migrated VP8 coverage/recon tests,
 * which were written against the Image internal pixel buffer. It decodes via
 * the public qwwebp_decode_rgb24() entry point only. */
typedef struct TestImage {
    uint8_t *pixels;
    size_t size;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    int format;
} TestImage;

#define QwImage TestImage
#define QWIMAGE_OK QW_WEBP_OK
#define QWIMAGE_ERR_FORMAT QW_WEBP_ERR_FORMAT
#define QWIMAGE_ERR_INVALID_ARGUMENT QW_WEBP_ERR_INVALID_ARGUMENT
#define QWIMAGE_PIXEL_RGB24 1

int test_image_decode(const void *data, size_t size, TestImage *out);
void test_image_free(TestImage *image);

/* VP8 coverage/reconstruction tests (defined in the other test translation
 * units linked into quirewise_webp_codec_test). */
int test_vp8_keyframe_header(void);
int test_vp8_bpred_above_right(void);
int test_vp8_probability_context_coverage(void);
int test_vp8_multimb_bpred_fixture(void);
int test_vp8_odd_dimensions(void);
int test_vp8_nonzero_loop_filter(void);
int test_vp8_coverage_vectors(void);
int test_vp8_multipartition_fixture(void);
int test_vp8_additional_partition_counts(void);
int test_vp8_tm_prediction_saturation(void);
int test_vp8_tm_prediction_vector(void);

#endif /* QUIREWISE_WEBP_TEST_SUPPORT_H */
