#include "audio_pcm.h"
#include <assert.h>
#include <fenv.h>
#include <stdio.h>
#include <stdlib.h>

static int16_t reference(float sample) {
    float v = sample * 32768.0f;
    return v >= 32767.0f ? 32767 : v <= -32768.0f ? -32768 : (int16_t)lrintf(v);
}

static void verify(const float *in, size_t count) {
    int16_t *out = malloc((count + 2) * sizeof(*out));
    assert(out);
    out[0] = -1234;
    out[count + 1] = 4321;
    sl_audio_convert_s16(out + 1, in, count);
    for (size_t i = 0; i < count; ++i)
        assert(out[i + 1] == reference(in[i]));
    assert(out[0] == -1234 && out[count + 1] == 4321);
    free(out);
}

int main(void) {
    const size_t count = 131081;
    float *in = malloc(count * sizeof(*in));
    assert(in);
    /* Exhaust every half-step around the S16 quantizer, including clipping. */
    for (size_t i = 0; i < count; ++i)
        in[i] = ((float)i - 65540.0f) / 65536.0f;
    const int modes[] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
    for (size_t mode = 0; mode < sizeof(modes) / sizeof(modes[0]); ++mode) {
        assert(!fesetround(modes[mode]));
        verify(in, count);
        float edges[] = {-INFINITY, INFINITY, -2.0f, 2.0f, -0.0f, 0.0f, -1.0f,
                         1.0f, -0.5f / 32768, 0.5f / 32768, 1.5f / 32768,
                         -1.5f / 32768, 32767.5f / 32768, -32768.5f / 32768,
                         0x1p-149f, -0x1p-149f, 0.25f};
        for (size_t n = 0; n <= sizeof(edges) / sizeof(edges[0]); ++n)
            verify(edges, n);
    }
    assert(!fesetround(FE_TONEAREST));
    uint32_t rng = 0x13579bdf;
    for (size_t i = 0; i < count; ++i) {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        in[i] = (float)(int32_t)rng / 1073741824.0f;
    }
    verify(in, count);
    /* Compare a device callback's entire output, not just decoded samples. */
    int16_t storage[33], expected[33];
    for (size_t bytes = 0; bytes <= 65; ++bytes)
        for (size_t n = 0; n <= bytes / 2 + 1; ++n) {
            memset(storage, 0xA5, sizeof(storage));
            memset(expected, 0xA5, sizeof(expected));
            memset(expected, 0, bytes);
            if (n <= bytes / 2)
                for (size_t i = 0; i < n; ++i) expected[i] = reference(in[i]);
            sl_audio_write_s16((uint8_t *)storage, bytes, in, n);
            assert(!memcmp(storage, expected, sizeof(storage)));
        }
    free(in);
    puts("PASS PCM S16: rounding modes, saturation, vector tails, muted/partial output and guard bytes");
}
