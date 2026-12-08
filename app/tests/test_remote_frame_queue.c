/* Actual WebSocket encoder, decoder, queue and bounded drain. The crypto RNG
 * and protocol delivery are explicit providers, not a live Steam session. */
#define IHS_CryptoRandomBytes fixture_random_bytes
#define sl_remote_receive fixture_remote_receive
#include "../platforms/common/remote_connection.c"
#undef IHS_CryptoRandomBytes
#undef sl_remote_receive
#include <assert.h>

static unsigned delivered;
static uint8_t last_message[16];
static size_t last_size;

int fixture_random_bytes(uint8_t *out, size_t n) {
    for (size_t i = 0; i < n; ++i) out[i] = (uint8_t)(i + 1);
    return 0;
}

bool fixture_remote_receive(sl_remote *p, const uint8_t *bytes, size_t n) {
    (void)p;
    assert(n <= sizeof(last_message));
    memcpy(last_message, bytes, n);
    last_size = n;
    ++delivered;
    return true;
}

static void check_client_frame(struct outgoing *q, unsigned op, const uint8_t *data, size_t size) {
    assert(q->data && !q->sent && q->data[0] == (128u | op) && (q->data[1] & 128));
    size_t head = size < 126 ? 2 : size < 65536 ? 4 : 10;
    assert(q->size == head + 4 + size);
    uint64_t length = q->data[1] & 127;
    if (length >= 126) {
        length = 0;
        for (size_t i = 2; i < head; ++i) length = length * 256 + q->data[i];
    }
    assert(length == size);
    for (size_t i = 0; i < size; ++i)
        assert((q->data[head + 4 + i] ^ q->data[head + i % 4]) == data[i]);
}

static void clear_queue(sl_remote_connection *c) {
    while (c->count) {
        struct outgoing *q = &c->fifo[c->head];
        erase_free(q->data, q->size);
        *q = (struct outgoing){0};
        c->head = (c->head + 1) % FIFO_LIMIT;
        --c->count;
    }
}

static void server_frame(sl_remote_connection *c, unsigned op, bool final,
                         const uint8_t *data, size_t size) {
    assert(size < 126 && c->received + 2 + size <= SL_REMOTE_FRAME_MAX + 16384);
    c->receive[c->received++] = (uint8_t)(op | (final ? 128 : 0));
    c->receive[c->received++] = (uint8_t)size;
    if (size) memcpy(c->receive + c->received, data, size);
    c->received += size;
}

int main(void) {
    sl_remote_connection c = {.state = NET_WEBSOCKET, .head = FIFO_LIMIT - 1};
    c.receive = malloc(SL_REMOTE_FRAME_MAX + 16384);
    c.message = malloc(SL_REMOTE_FRAME_MAX);
    uint8_t *payload = malloc(SL_REMOTE_FRAME_MAX);
    assert(c.receive && c.message && payload);
    for (size_t i = 0; i < SL_REMOTE_FRAME_MAX; ++i) payload[i] = (uint8_t)i;
    const size_t sizes[] = {0, 125, 126, 65535, 65536};
    for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        assert(queue_frame(&c, 2, payload, sizes[i]));
        check_client_frame(&c.fifo[(c.head + c.count - 1) % FIFO_LIMIT], 2, payload, sizes[i]);
    }
    assert(!queue_frame(&c, 2, payload, SIZE_MAX));
    assert(!queue_frame(&c, 2, NULL, 1));
    assert(!queue_frame(&c, 9, payload, 126));
    while (c.count < FIFO_LIMIT) assert(queue_frame(&c, 2, NULL, 0));
    assert(!queue_frame(&c, 2, NULL, 0));
    clear_queue(&c);

    // A 32-frame drain must retain all remaining frames and partial bytes.
    for (uint8_t i = 0; i < 35; ++i) server_frame(&c, 2, true, &i, 1);
    c.receive[c.received++] = 0x82;
    assert(consume_frames(&c));
    assert(delivered == 32 && last_size == 1 && last_message[0] == 31 && c.received == 10);
    assert(consume_frames(&c));
    assert(delivered == 35 && last_message[0] == 34 && c.received == 1 && c.receive[0] == 0x82);
    c.receive[c.received++] = 1;
    c.receive[c.received++] = 35;
    assert(consume_frames(&c) && delivered == 36 && last_message[0] == 35 && !c.received);

    // Fragment state persists across drains; ping is handled independently.
    server_frame(&c, 2, false, (const uint8_t *)"ab", 2);
    server_frame(&c, 9, true, (const uint8_t *)"!", 1);
    assert(consume_frames(&c) && c.fragmented && delivered == 36 && c.count == 1);
    check_client_frame(&c.fifo[c.head], 10, (const uint8_t *)"!", 1);
    server_frame(&c, 0, true, (const uint8_t *)"cd", 2);
    assert(consume_frames(&c) && !c.fragmented && delivered == 37 && last_size == 4);
    assert(!memcmp(last_message, "abcd", 4) && !c.received);
    clear_queue(&c);

    // Preserve the invalid suffix on failure while retiring the valid prefix.
    server_frame(&c, 2, true, (const uint8_t *)"x", 1);
    c.receive[c.received++] = 0x81; // unsupported text frame
    c.receive[c.received++] = 0;
    assert(!consume_frames(&c) && delivered == 38 && c.received == 2 && c.receive[0] == 0x81);
    free(payload);
    erase_free(c.receive, SL_REMOTE_FRAME_MAX + 16384);
    erase_free(c.message, SL_REMOTE_FRAME_MAX);
    puts("PASS WebSocket FIFO, frame size bounds, 32-frame budget, fragments and invalid suffix");
}
