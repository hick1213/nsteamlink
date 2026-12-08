/* Production pipeline with explicit packet-allocation/parser fault providers.
 * All successful sends/receives still use the real FFmpeg H264 decoder. */
#include <libavcodec/avcodec.h>
#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

static unsigned shell_allocations, shell_frees, payload_calls;
static unsigned fail_shell, fail_payload;
static bool alternate_output, reject_parse, invalid_output;
static uint8_t *alternate;
static size_t alternate_capacity;

static AVPacket *counted_alloc(void) {
    if (fail_shell && --fail_shell == 0)
        return NULL;
    AVPacket *packet = av_packet_alloc();
    if (packet) ++shell_allocations;
    return packet;
}

static void counted_free(AVPacket **packet) {
    if (*packet) ++shell_frees;
    av_packet_free(packet);
}

static bool empty_packet(const AVPacket *packet) {
    return !packet->buf && !packet->opaque_ref && !packet->data && !packet->size &&
           !packet->side_data_elems && packet->pts == AV_NOPTS_VALUE &&
           packet->dts == AV_NOPTS_VALUE;
}

static int counted_new(AVPacket *packet, int size) {
    assert(empty_packet(packet));
    ++payload_calls;
    if (fail_payload && --fail_payload == 0)
        return AVERROR(ENOMEM);
    return av_new_packet(packet, size);
}

static int controlled_parse(AVCodecParserContext *parser, AVCodecContext *codec,
                            uint8_t **out, int *size, const uint8_t *in, int count,
                            int64_t pts, int64_t dts, int64_t pos) {
    int consumed = av_parser_parse2(parser, codec, out, size, in, count, pts, dts, pos);
    if (reject_parse) return count - 1;
    if (invalid_output) {
        *size = -1;
        return count;
    }
    if (alternate_output && *size > 0) {
        assert((size_t)*size <= alternate_capacity);
        memcpy(alternate, *out, *size);
        *out = alternate;
    }
    return consumed;
}

#define av_packet_alloc counted_alloc
#define av_packet_free counted_free
#define av_new_packet counted_new
#define av_parser_parse2 controlled_parse
#include "../platforms/common/video_pipeline.c"
#undef av_packet_alloc
#undef av_packet_free
#undef av_new_packet
#undef av_parser_parse2
#include "session/frame_tracker.h"

static void submit(sl_video_pipeline *p, IHS_FrameTracker *tracker, sl_video_key key,
                   unsigned id, const uint8_t *data, size_t size,
                   sl_video_submit_result expected, bool accepted) {
    IHS_FrameTicket *ticket;
    IHS_FrameReceive received = {.firstReceiveUs = 1, .lastReceiveUs = 1};
    assert(IHS_FrameTrackerBeginInput(tracker, key.epoch, id, &received, &ticket) == IHS_FrameBeginOK);
    bool taken = !accepted;
    assert(sl_video_submit(p, key, data, size, ticket, &taken, true, NULL, NULL, NULL) == expected);
    assert(taken == accepted);
    assert(empty_packet(p->packet) && empty_packet(p->parsed_packet));
    IHS_FrameTicketRelease(ticket);
    if (accepted) {
        sl_video_selection selection;
        assert(sl_video_select(p, &selection) && selection.frame);
        assert(IHS_FrameTicketIdentity(selection.ticket).frameId == id);
        assert(IHS_FrameTicketIdentity(selection.frame->ticket).frameId == id);
        assert(selection.frame->pixels->width == 128 && selection.frame->pixels->height == 72);
        IHS_FrameOutcome shown = {.result = IHS_VideoFrameResultDisplayed,
                                  .completionUs = selection.frame->decode_end_us,
                                  .presentationSerial = id};
        sl_video_selection_complete(&selection, &shown);
        sl_video_selection_release(&selection);
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    fail_shell = 1;
    assert(!sl_video_create() && !shell_allocations && !shell_frees);
    fail_shell = 2;
    assert(!sl_video_create() && shell_allocations == 1 && shell_frees == 1);
    sl_video_pipeline *p = sl_video_create();
    assert(p && shell_allocations == 3 && shell_frees == 1);
    AVPacket *input_shell = p->packet, *parsed_shell = p->parsed_packet;

    FILE *f = fopen(argv[1], "rb");
    assert(f && !fseek(f, 0, SEEK_END));
    long length = ftell(f);
    assert(length > 0 && length < 1024 * 1024);
    rewind(f);
    uint8_t *input = calloc(1, (size_t)length + AV_INPUT_BUFFER_PADDING_SIZE);
    assert(input && fread(input, 1, (size_t)length, f) == (size_t)length);
    fclose(f);
    AVCodecParserContext *parser = av_parser_init(AV_CODEC_ID_H264);
    AVCodecContext *codec = avcodec_alloc_context3(NULL);
    assert(parser && codec);
    uint8_t *first;
    int size;
    assert(av_parser_parse2(parser, codec, &first, &size, input, (int)length,
                            AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0) > 0 && size > 0);
    alternate_capacity = (size_t)size;
    alternate = malloc(alternate_capacity);
    assert(alternate);

    sl_video_config cfg = {.width = 128, .height = 72};
    sl_video_key key = {1, 1};
    IHS_FrameTracker *tracker = IHS_FrameTrackerCreate(key.session);
    assert(tracker && IHS_FrameTrackerOpenEpoch(tracker, key.epoch));
    assert(sl_video_open(p, key, &cfg));
    unsigned id = 0;
    fail_payload = 1;
    submit(p, tracker, key, ++id, first, size, SL_VIDEO_SUBMIT_ERROR, false);
    alternate_output = true;
    fail_payload = 2;
    submit(p, tracker, key, ++id, first, size, SL_VIDEO_SUBMIT_ERROR, false);
    alternate_output = false;
    reject_parse = true;
    submit(p, tracker, key, ++id, first, size, SL_VIDEO_SUBMIT_OK, false);
    reject_parse = false;
    invalid_output = true;
    submit(p, tracker, key, ++id, first, size, SL_VIDEO_SUBMIT_ERROR, false);
    invalid_output = false;
    unsigned before = payload_calls;
    for (unsigned i = 0; i < 200; ++i) {
        alternate_output = i % 2 != 0;
        submit(p, tracker, key, ++id, first, size, SL_VIDEO_SUBMIT_OK, true);
        assert(p->packet == input_shell && p->parsed_packet == parsed_shell);
        assert(shell_allocations == 3 && shell_frees == 1);
    }
    assert(payload_calls - before == 300);
    sl_video_stop(p, key);
    sl_video_reap(p);
    assert(sl_video_clean(p));
    IHS_FrameTrackerClose(tracker);
    /* Reset across a fresh decoder epoch, not just repeated IDR packets. */
    key = (sl_video_key){2, 1};
    tracker = IHS_FrameTrackerCreate(key.session);
    assert(tracker && IHS_FrameTrackerOpenEpoch(tracker, key.epoch));
    assert(sl_video_open(p, key, &cfg));
    alternate_output = false;
    submit(p, tracker, key, 1, first, size, SL_VIDEO_SUBMIT_OK, true);
    sl_video_stop(p, key);
    sl_video_reap(p);
    IHS_FrameTrackerClose(tracker);
    assert(sl_video_destroy(p) && shell_allocations == shell_frees);
    free(alternate);
    av_parser_close(parser);
    avcodec_free_context(&codec);
    free(input);
    puts("PASS packet reuse: 201 real decoded frames, both parser paths, allocation failures and restart");
}
