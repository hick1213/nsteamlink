#include "draw_state_cache.h"
#include <assert.h>
#include <stdio.h>

static void rectangles(sl_draw_state_cache *s, bool viewport_changed, bool scissor_changed,
                       float x, float y, float w, float h, uint32_t left, uint32_t top,
                       uint32_t width, uint32_t height) {
    assert(sl_draw_state_viewport(s, x, y, w, h) == viewport_changed);
    assert(sl_draw_state_scissor(s, left, top, width, height) == scissor_changed);
}

static void descriptors(void) {
    sl_draw_descriptor_cache a, b;
    sl_draw_descriptors_reset(&a);
    sl_draw_descriptors_reset(&b);
    sl_draw_descriptor_plan p;
    unsigned writes = 0;
    for (unsigned i = 0; i < 4000; ++i) {
        assert(sl_draw_descriptors_reserve(&a, 8, i % 2, false, &p));
        assert(p.index[0] == i % 2 && p.index[1] == p.index[0]);
        assert(!p.write[1]);
        writes += p.write[0];
    }
    assert(writes == 2 && a.count == 2);
    /* A normal texture is not cached across draws. Both slots may reference
     * the same descriptor, whereas two video planes must remain distinct. */
    assert(sl_draw_descriptors_reserve(&a, 8, 2, false, &p));
    assert(p.index[0] == 2 && p.index[1] == 2 && p.write[0] && !p.write[1]);
    assert(sl_draw_descriptors_reserve(&a, 8, 2, true, &p));
    assert(p.index[0] == 3 && p.index[1] == 4 && p.write[0] && p.write[1]);
    assert(sl_draw_descriptors_reserve(&a, 8, 2, true, &p));
    assert(p.index[0] == 5 && p.index[1] == 6 && a.count == 7);
    assert(!sl_draw_descriptors_reserve(&a, 8, 2, true, &p) && a.count == 7);
    assert(sl_draw_descriptors_reserve(&a, 8, 2, false, &p) && a.count == 8);
    assert(sl_draw_descriptors_reserve(&a, 8, 0, false, &p));
    assert(p.index[0] == 0 && !p.write[0] && !p.write[1]);
    assert(sl_draw_descriptors_reserve(&b, 8, 1, false, &p));
    assert(p.index[0] == 0 && p.write[0] && b.count == 1);
    /* A recycled command batch owns fresh descriptor storage. */
    sl_draw_descriptors_reset(&a);
    assert(sl_draw_descriptors_reserve(&a, 8, 1, false, &p));
    assert(p.index[0] == 0 && p.write[0] && a.count == 1);
    puts("PASS descriptor cache: 4000 atlas draws, two writes, plane separation and batch bounds");
}

int main(void) {
    sl_draw_state_cache a, b;
    sl_draw_state_reset(&a);
    sl_draw_state_reset(&b);
    unsigned updates = 0;
    for (unsigned i = 0; i < 4000; ++i) {
        updates += sl_draw_state_viewport(&a, 0, 0, 1280, 720);
        updates += sl_draw_state_scissor(&a, 0, 0, 1280, 720);
        updates += sl_draw_state_blend(&a, true);
    }
    assert(updates == 3);
    /* Independent command storage needs its own initial state. */
    rectangles(&b, true, true, 0, 0, 1280, 720, 0, 0, 1280, 720);
    assert(sl_draw_state_blend(&b, true));
    /* Clip and blend transitions are independent of viewport. */
    rectangles(&a, false, true, 0, 0, 1280, 720, 12, 20, 100, 40);
    assert(sl_draw_state_blend(&a, false));
    assert(!sl_draw_state_blend(&a, false));
    assert(sl_draw_state_blend(&a, true));
    /* Clear writes a full-attachment scissor; the next clipped draw must
     * restore its scissor even if its viewport is unchanged. */
    rectangles(&a, false, true, 0, 0, 1280, 720, 0, 0, 1280, 720);
    rectangles(&a, false, true, 0, 0, 1280, 720, 12, 20, 100, 40);
    /* Offscreen pass, then swapchain/dock resolution change. Reset is
     * required even when the attachment has identical dimensions. */
    sl_draw_state_reset(&a);
    rectangles(&a, true, true, 0, 0, 1280, 720, 12, 20, 100, 40);
    assert(sl_draw_state_blend(&a, true));
    sl_draw_state_reset(&a);
    rectangles(&a, true, true, 0, 0, 1920, 1080, 0, 0, 1920, 1080);
    assert(sl_draw_state_blend(&a, false));
    rectangles(&a, true, false, 1.5f, 0, 1920, 1080, 0, 0, 1920, 1080);
    rectangles(&b, false, false, 0, 0, 1280, 720, 0, 0, 1280, 720);
    assert(!sl_draw_state_blend(&b, true));
    puts("PASS draw state cache: 4000 quads, clipping, clear, pass/batch and dock changes");
    descriptors();
}
