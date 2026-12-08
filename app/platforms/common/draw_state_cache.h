#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <limits.h>

/* Cache only the state actually recorded in one command batch/pass. No GPU
 * handles, resource references, texture contents or cross-fence state. */
typedef struct sl_draw_state_cache {
    bool viewport_valid, scissor_valid, blend_valid, alpha;
    float viewport[4];
    uint32_t scissor[4];
} sl_draw_state_cache;

static inline void sl_draw_state_reset(sl_draw_state_cache *s) {
    *s = (sl_draw_state_cache){0};
}

static inline bool sl_draw_state_viewport(sl_draw_state_cache *s, float x, float y,
                                          float width, float height) {
    if (s->viewport_valid && s->viewport[0] == x && s->viewport[1] == y &&
        s->viewport[2] == width && s->viewport[3] == height)
        return false;
    s->viewport[0] = x;
    s->viewport[1] = y;
    s->viewport[2] = width;
    s->viewport[3] = height;
    s->viewport_valid = true;
    return true;
}

static inline bool sl_draw_state_scissor(sl_draw_state_cache *s, uint32_t x, uint32_t y,
                                         uint32_t width, uint32_t height) {
    if (s->scissor_valid && s->scissor[0] == x && s->scissor[1] == y &&
        s->scissor[2] == width && s->scissor[3] == height)
        return false;
    s->scissor[0] = x;
    s->scissor[1] = y;
    s->scissor[2] = width;
    s->scissor[3] = height;
    s->scissor_valid = true;
    return true;
}

/* Both blend modes use the same factors. Only enable changes within a pass. */
static inline bool sl_draw_state_blend(sl_draw_state_cache *s, bool alpha) {
    if (s->blend_valid && s->alpha == alpha)
        return false;
    s->alpha = alpha;
    s->blend_valid = true;
    return true;
}

/* Immutable atlas descriptors can be shared for the lifetime of one command
 * batch. Ordinary textures are deliberately not cached by pointer: an image
 * version can be replaced, and each batch must retain its sampled resources. */
typedef struct sl_draw_descriptor_cache {
    unsigned count, atlas[2];
} sl_draw_descriptor_cache;

typedef struct sl_draw_descriptor_plan {
    unsigned index[2];
    bool write[2];
} sl_draw_descriptor_plan;

static inline void sl_draw_descriptors_reset(sl_draw_descriptor_cache *c) {
    *c = (sl_draw_descriptor_cache){.atlas = {UINT_MAX, UINT_MAX}};
}

/* page >= 2 means an ordinary image. Distinct planes always get distinct
 * descriptors; identical bindings need only one initialized descriptor. */
static inline bool sl_draw_descriptors_reserve(sl_draw_descriptor_cache *c, unsigned capacity,
                                              unsigned page, bool distinct,
                                              sl_draw_descriptor_plan *out) {
    if (c->count > capacity)
        return false;
    bool cacheable = page < 2 && !distinct;
    if (cacheable && c->atlas[page] != UINT_MAX) {
        *out = (sl_draw_descriptor_plan){.index = {c->atlas[page], c->atlas[page]}};
        return true;
    }
    unsigned needed = distinct ? 2u : 1u;
    if (needed > capacity - c->count)
        return false;
    unsigned first = c->count;
    *out = (sl_draw_descriptor_plan){.index = {first, first + (distinct ? 1u : 0u)},
                                     .write = {true, distinct}};
    c->count += needed;
    if (cacheable)
        c->atlas[page] = first;
    return true;
}
