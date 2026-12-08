#pragma once
#include <stddef.h>
#include <stdint.h>
#include <math.h>
#include <string.h>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#include <fenv.h>
#endif

static inline int16_t sl_audio_sample_s16(float sample) {
    float v = sample * 32768.0f;
    return v >= 32767.0f ? 32767 : v <= -32768.0f ? -32768 : (int16_t)lrintf(v);
}

/* Use the same scale, saturation and ties-to-even rounding as the scalar
 * SDL boundary. Non-default rounding modes and unordered samples retain
 * the scalar path rather than imposing a different conversion policy. */
static inline void sl_audio_convert_s16(int16_t *out, const float *in, size_t count) {
    size_t i = 0;
#if defined(__aarch64__) && defined(__ARM_NEON)
    if (count >= 8 && fegetround() == FE_TONEAREST) {
        const float32x4_t low = vdupq_n_f32(-32768.0f), high = vdupq_n_f32(32767.0f);
        for (; count - i >= 8; i += 8) {
            float32x4_t a = vld1q_f32(in + i), b = vld1q_f32(in + i + 4);
            if (vminvq_u32(vandq_u32(vceqq_f32(a, a), vceqq_f32(b, b))) != UINT32_MAX) {
                for (size_t n = 0; n < 8; ++n)
                    out[i + n] = sl_audio_sample_s16(in[i + n]);
                continue;
            }
            a = vmaxq_f32(low, vminq_f32(high, vmulq_n_f32(a, 32768.0f)));
            b = vmaxq_f32(low, vminq_f32(high, vmulq_n_f32(b, 32768.0f)));
            vst1q_s16(out + i, vcombine_s16(vqmovn_s32(vcvtnq_s32_f32(a)),
                                           vqmovn_s32(vcvtnq_s32_f32(b))));
        }
    }
#endif
    for (; i < count; ++i)
        out[i] = sl_audio_sample_s16(in[i]);
}

/* Only silence the missing tail (or the whole muted block), including any
 * trailing bytes. The caller supplies aligned SDL S16 output storage. */
static inline void sl_audio_write_s16(uint8_t *out, size_t bytes, const float *in, size_t count) {
    if (count > bytes / sizeof(int16_t))
        count = 0;
    if (count)
        sl_audio_convert_s16((int16_t *)out, in, count);
    size_t written = count * sizeof(int16_t);
    if (written < bytes)
        memset(out + written, 0, bytes - written);
}
