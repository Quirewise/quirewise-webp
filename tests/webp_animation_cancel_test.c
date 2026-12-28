/* M7: cooperative cancellation for animated WebP rendering.  A jump to the
 * last frame must be interruptible between frames and inside long
 * fill/composite/snapshot loops, leave no output buffer, and leave the
 * animation reusable for the next request. */
#include "webp_test_support.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct CancelCtx {
    int polls;
    int cancel_at; /* first poll number that returns non-zero; 0 = never */
} CancelCtx;

static int cancel_cb(void *user)
{
    CancelCtx *ctx = (CancelCtx *)user;
    ctx->polls++;
    return ctx->cancel_at > 0 && ctx->polls >= ctx->cancel_at;
}

static int check_animation(const char *name)
{
    uint8_t *bytes = NULL;
    size_t size = 0u;
    QwWebPAnimation *anim = NULL;
    QwWebPStatus st;
    uint8_t *reference = NULL, *frame = NULL;
    uint32_t rw = 0u, rh = 0u, w = 0u, h = 0u;
    size_t frames, last;

    if (!read_fixture(name, &bytes, &size)) {
        fprintf(stderr, "missing fixture %s\n", name);
        return 0;
    }
    st = qwwebp_animation_create(bytes, size, &anim);
    if (st != QW_WEBP_OK || anim == NULL) {
        fprintf(stderr, "%s: create failed %d\n", name, (int)st);
        free(bytes);
        return 0;
    }
    frames = qwwebp_animation_frame_count(anim);
    last = frames > 0u ? frames - 1u : 0u;
    st = qwwebp_animation_render_rgba(anim, last, &reference, &rw, &rh);
    if (st != QW_WEBP_OK || reference == NULL || rw == 0u || rh == 0u) {
        fprintf(stderr, "%s: baseline render failed %d\n", name, (int)st);
        qwwebp_animation_free(anim);
        free(bytes);
        return 0;
    }
    qwwebp_animation_free(anim);
    anim = NULL;

    /* 1. Cancel on the very first poll (jump to last frame). */
    {
        CancelCtx ctx = {0, 1};
        st = qwwebp_animation_create(bytes, size, &anim);
        if (st != QW_WEBP_OK || anim == NULL) return 0;
        qwwebp_animation_set_cancel(anim, cancel_cb, &ctx);
        st = qwwebp_animation_render_rgba(anim, last, &frame, &w, &h);
        if (st != QW_WEBP_ERR_CANCELLED || frame != NULL || ctx.polls < 1) {
            fprintf(stderr, "%s: first-poll cancel failed st=%d frame=%p "
                            "polls=%d\n", name, (int)st, (void *)frame,
                    ctx.polls);
            qwwebp_animation_free(anim);
            free(bytes);
            free(reference);
            return 0;
        }
        /* The same object must remain usable after cancellation. */
        qwwebp_animation_set_cancel(anim, NULL, NULL);
        st = qwwebp_animation_render_rgba(anim, last, &frame, &w, &h);
        if (st != QW_WEBP_OK || frame == NULL || w != rw || h != rh ||
            memcmp(frame, reference, (size_t)rw * rh * 4u) != 0) {
            fprintf(stderr, "%s: render after cancel mismatch st=%d\n", name,
                    (int)st);
            qwwebp_free(frame);
            qwwebp_animation_free(anim);
            free(bytes);
            free(reference);
            return 0;
        }
        qwwebp_free(frame);
        frame = NULL;
        qwwebp_animation_free(anim);
        anim = NULL;
    }

    /* 2. Render frame 0, then cancel while advancing to the last frame.
     *    The callback fires after several polls, so cancellation happens
     *    inside the frame/loop work rather than only at the entry check. */
    {
        CancelCtx ctx = {0, 6};
        st = qwwebp_animation_create(bytes, size, &anim);
        if (st != QW_WEBP_OK || anim == NULL) return 0;
        st = qwwebp_animation_render_rgba(anim, 0u, &frame, &w, &h);
        if (st != QW_WEBP_OK || frame == NULL) {
            fprintf(stderr, "%s: frame0 render failed %d\n", name, (int)st);
            qwwebp_free(frame);
            qwwebp_animation_free(anim);
            free(bytes);
            free(reference);
            return 0;
        }
        qwwebp_free(frame);
        frame = NULL;
        qwwebp_animation_set_cancel(anim, cancel_cb, &ctx);
        st = qwwebp_animation_render_rgba(anim, last, &frame, &w, &h);
        if (st != QW_WEBP_ERR_CANCELLED || frame != NULL || ctx.polls < 6) {
            fprintf(stderr, "%s: mid-jump cancel failed st=%d frame=%p "
                            "polls=%d\n", name, (int)st, (void *)frame,
                    ctx.polls);
            qwwebp_animation_free(anim);
            free(bytes);
            free(reference);
            return 0;
        }
        qwwebp_animation_set_cancel(anim, NULL, NULL);
        st = qwwebp_animation_render_rgba(anim, last, &frame, &w, &h);
        if (st != QW_WEBP_OK || frame == NULL ||
            memcmp(frame, reference, (size_t)rw * rh * 4u) != 0) {
            fprintf(stderr, "%s: resume after mid-jump cancel mismatch %d\n",
                    name, (int)st);
            qwwebp_free(frame);
            qwwebp_animation_free(anim);
            free(bytes);
            free(reference);
            return 0;
        }
        qwwebp_free(frame);
        frame = NULL;
        qwwebp_animation_free(anim);
        anim = NULL;
    }

    /* 3. RGB24 conversion path observes cancellation too. */
    {
        CancelCtx ctx = {0, 1};
        uint8_t *rgb = NULL;
        st = qwwebp_animation_create(bytes, size, &anim);
        if (st != QW_WEBP_OK || anim == NULL) return 0;
        qwwebp_animation_set_cancel(anim, cancel_cb, &ctx);
        st = qwwebp_animation_render_rgb24(anim, last, &rgb, &w, &h);
        if (st != QW_WEBP_ERR_CANCELLED || rgb != NULL) {
            fprintf(stderr, "%s: rgb24 cancel failed st=%d\n", name, (int)st);
            qwwebp_free(rgb);
            qwwebp_animation_free(anim);
            free(bytes);
            free(reference);
            return 0;
        }
        qwwebp_animation_set_cancel(anim, NULL, NULL);
        st = qwwebp_animation_render_rgb24(anim, last, &rgb, &w, &h);
        if (st != QW_WEBP_OK || rgb == NULL || w != rw || h != rh) {
            fprintf(stderr, "%s: rgb24 after cancel failed %d\n", name,
                    (int)st);
            qwwebp_free(rgb);
            qwwebp_animation_free(anim);
            free(bytes);
            free(reference);
            return 0;
        }
        qwwebp_free(rgb);
        qwwebp_animation_free(anim);
    }

    free(reference);
    free(bytes);
    printf("%s: cancel tests passed (frames=%zu)\n", name, frames);
    return 1;
}

int main(void)
{
    int ok = 1;
    /* NULL animation and NULL callback are accepted/ignored. */
    qwwebp_animation_set_cancel(NULL, cancel_cb, NULL);
    ok = ok && check_animation("vp8_context_animation.webp");
    ok = ok && check_animation("anim_blend_dispose.webp");
    ok = ok && check_animation("anim_vp8_alpha.webp");
    if (!ok) {
        fprintf(stderr, "webp_animation_cancel_test failed\n");
        return 1;
    }
    printf("webp_animation_cancel_test passed\n");
    return 0;
}
