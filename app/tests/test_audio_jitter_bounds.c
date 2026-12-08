#include "audio_jitter.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void recovery_tail(int channels, int write) {
    sl_audio_jitter j;
    assert(sl_audio_jitter_init(&j, 48000, channels));
    const int capacity = SL_AUDIO_JITTER_CAPACITY;
    const int queued = 600, count = 1000, blend = queued - j.params[4];
    assert(blend == 120);
    j.read = (write + capacity - queued) % capacity;
    j.write = write;
    j.overrun = true;
    j.adjustment = 29;
    j.interval = 777;
    float *input = malloc((size_t)count * channels * sizeof(float));
    assert(input);
    for (int i = 0; i < capacity * channels; ++i) j.ring[i] = .25f;
    for (int i = 0; i < count * channels; ++i) input[i] = (float)((i % 255) - 127) / 256;
    assert(sl_audio_jitter_push(&j, input, count) == count);
    int start = (write + capacity - blend) % capacity;
    for (int ch = 0; ch < channels; ++ch) {
        assert(j.ring[start * channels + ch] == .25f);
        int last = (start + blend - 1) % capacity;
        assert(j.ring[last * channels + ch] == input[(blend - 1) * channels + ch]);
    }
    for (int i = blend; i < count; ++i)
        assert(!memcmp(j.ring + ((start + i) % capacity) * channels,
                       input + i * channels, (size_t)channels * sizeof(float)));
    assert(j.write == (start + count) % capacity && !j.overrun && !j.adjustment && !j.interval);
    assert(sl_audio_jitter_queued(&j) == queued + count - blend && j.dropped == 0);
    sl_audio_jitter_destroy(&j);
    free(input);
}

int main(void) {
    for (int ch = 1; ch <= 8; ++ch) {
        recovery_tail(ch, SL_AUDIO_JITTER_CAPACITY - 14); /* copy tail wraps */
        recovery_tail(ch, 50); /* blend itself wraps */
        recovery_tail(ch, 1000); /* neither wraps */
    }
    sl_audio_jitter j;
    assert(sl_audio_jitter_init(&j, 48000, 2));
    float output[2] = {17, -17};
    sl_audio_jitter before = j;
    assert(sl_audio_jitter_pop(&j, output, -1) == 0);
    assert(sl_audio_jitter_pop(&j, output, SL_AUDIO_JITTER_CAPACITY + 1) == 0);
    assert(sl_audio_jitter_pop(&j, output, 32768) == 0);
    assert(output[0] == 17 && output[1] == -17);
    assert(!memcmp(&j, &before, sizeof(j)));
    sl_audio_jitter_destroy(&j);
    puts("PASS jitter overrun tail: 24 wrap/channel cases and invalid output requests");
}
