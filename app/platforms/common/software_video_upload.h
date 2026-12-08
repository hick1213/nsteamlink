#pragma once
#include <libavutil/frame.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

/* FFmpeg's legacy YUVJ420P is the same planar layout as YUV420P but always
 * full-range, even if a provider omits separate color-range metadata. */
static inline bool sl_sw_video_planar(const AVFrame *f) {
    return f->format == AV_PIX_FMT_YUV420P || f->format == AV_PIX_FMT_YUVJ420P;
}

static inline bool sl_sw_video_full_range(const AVFrame *f) {
    return f->format == AV_PIX_FMT_YUVJ420P || f->color_range == AVCOL_RANGE_JPEG;
}

static inline bool sl_sw_video_valid(const AVFrame *f) {
    if (!f || f->width <= 0 || f->height <= 0 || f->width > 1920 || f->height > 1080 ||
        (f->width & 1) || (f->height & 1) || !f->data[0] || !f->data[1] ||
        f->linesize[0] < f->width)
        return false;
    if (sl_sw_video_planar(f))
        return f->data[2] && f->linesize[1] >= f->width / 2 && f->linesize[2] >= f->width / 2;
    return f->format == AV_PIX_FMT_NV12 && f->linesize[1] >= f->width;
}

/* Each iteration converts 16 chroma samples into 32 contiguous NV12 bytes.
 * No overreads or writes into pitch padding. Switch AArch64 has NEON. */
static inline void sl_sw_video_zip_uv(uint8_t *dst, const uint8_t *u, const uint8_t *v,
                                      unsigned samples) {
    unsigned x = 0;
#if defined(__aarch64__) && defined(__ARM_NEON)
    for (; x + 16 <= samples; x += 16) {
        uint8x16_t a = vld1q_u8(u + x), b = vld1q_u8(v + x);
        vst1q_u8(dst + 2 * x, vzip1q_u8(a, b));
        vst1q_u8(dst + 2 * x + 16, vzip2q_u8(a, b));
    }
#endif
    for (; x < samples; ++x) {
        dst[2 * x] = u[x];
        dst[2 * x + 1] = v[x];
    }
}

/* Caller has validated frame geometry and owns a matching, writable image
 * version. GPU fence/reference checks remain in the renderer. */
static inline void sl_sw_video_upload_plane(const AVFrame *f, unsigned plane, uint8_t *dst,
                                            unsigned pitch) {
    unsigned rows = (unsigned)f->height / (plane ? 2 : 1);
    unsigned bytes = (unsigned)f->width;
    if (plane && sl_sw_video_planar(f)) {
        for (unsigned y = 0; y < rows; ++y)
            sl_sw_video_zip_uv(dst + (size_t)y * pitch,
                               f->data[1] + (size_t)y * f->linesize[1],
                               f->data[2] + (size_t)y * f->linesize[2], bytes / 2);
    } else if (pitch == bytes && f->linesize[plane] == (int)bytes) {
        memcpy(dst, f->data[plane], (size_t)rows * bytes);
    } else {
        for (unsigned y = 0; y < rows; ++y)
            memcpy(dst + (size_t)y * pitch, f->data[plane] + (size_t)y * f->linesize[plane], bytes);
    }
}
