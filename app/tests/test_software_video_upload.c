#include "software_video_upload.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void upload(enum AVPixelFormat format, int width, int height, bool padded) {
    AVFrame f = {.format = format, .width = width, .height = height};
    bool planar = format != AV_PIX_FMT_NV12;
    unsigned pitch = (unsigned)width + (padded ? 19 : 0);
    for (unsigned p = 0; p < (planar ? 3u : 2u); ++p) {
        unsigned row_bytes = p && planar ? (unsigned)width / 2 : (unsigned)width;
        unsigned rows = (unsigned)height / (p ? 2 : 1);
        f.linesize[p] = (int)row_bytes + (padded ? 7 + (int)p : 0);
        size_t size = (size_t)f.linesize[p] * rows;
        f.data[p] = malloc(size);
        assert(f.data[p]);
        memset(f.data[p], 0xCC, size);
        for (unsigned y = 0; y < rows; ++y)
            for (unsigned x = 0; x < row_bytes; ++x)
                f.data[p][(size_t)y * f.linesize[p] + x] = (uint8_t)(p * 83 + y * 37 + x * 13);
    }
    assert(sl_sw_video_valid(&f));
    assert(sl_sw_video_planar(&f) == planar);
    assert(sl_sw_video_full_range(&f) == (format == AV_PIX_FMT_YUVJ420P));
    f.color_range = AVCOL_RANGE_JPEG;
    assert(sl_sw_video_full_range(&f));

    for (unsigned p = 0; p < 2; ++p) {
        unsigned rows = (unsigned)height / (p ? 2 : 1);
        size_t size = (size_t)pitch * rows;
        uint8_t *out = malloc(size + 32);
        assert(out);
        memset(out, 0xA5, size + 32);
        sl_sw_video_upload_plane(&f, p, out, pitch);
        for (unsigned y = 0; y < rows; ++y) {
            for (unsigned x = 0; x < (unsigned)width; ++x) {
                uint8_t expected = p && planar ?
                    f.data[1 + x % 2][(size_t)y * f.linesize[1 + x % 2] + x / 2] :
                    f.data[p][(size_t)y * f.linesize[p] + x];
                assert(out[(size_t)y * pitch + x] == expected);
            }
            for (unsigned x = (unsigned)width; x < pitch; ++x)
                assert(out[(size_t)y * pitch + x] == 0xA5);
        }
        for (size_t x = size; x < size + 32; ++x) assert(out[x] == 0xA5);
        free(out);
    }

    uint8_t *chroma = f.data[1];
    f.data[1] = NULL;
    assert(!sl_sw_video_valid(&f));
    f.data[1] = chroma;
    int stride = f.linesize[1];
    f.linesize[1] = (planar ? width / 2 : width) - 1;
    assert(!sl_sw_video_valid(&f));
    f.linesize[1] = stride;
    if (planar) {
        uint8_t *v = f.data[2];
        f.data[2] = NULL;
        assert(!sl_sw_video_valid(&f));
        f.data[2] = v;
    }
    f.width = width - 1;
    assert(!sl_sw_video_valid(&f));
    f.width = width;
    f.format = AV_PIX_FMT_RGB24;
    assert(!sl_sw_video_valid(&f));
    for (unsigned p = 0; p < 3; ++p) free(f.data[p]);
}

int main(void) {
    const enum AVPixelFormat formats[] = {AV_PIX_FMT_NV12, AV_PIX_FMT_YUV420P, AV_PIX_FMT_YUVJ420P};
    const int widths[] = {2, 30, 32, 34, 62, 64, 66, 1280, 1920};
    for (unsigned f = 0; f < sizeof(formats) / sizeof(formats[0]); ++f)
        for (unsigned i = 0; i < sizeof(widths) / sizeof(widths[0]); ++i)
            for (unsigned padding = 0; padding < 2; ++padding)
                upload(formats[f], widths[i], widths[i] == 1920 ? 1080 : widths[i] == 1280 ? 720 : 6,
                       padding != 0);
    assert(!sl_sw_video_valid(NULL));
    puts("PASS software upload: 54 format/stride/size cases, UV ordering, padding and invalid frames");
}
