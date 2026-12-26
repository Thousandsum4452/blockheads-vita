// See turn.h.
#include "turn.h"
#ifndef __vita__
#pragma GCC target("fpu=neon")                   // the test computer builds without it
#endif
#include <arm_neon.h>
#include <stddef.h>

static uint32_t every_second(uint32_t x) {       // the bits 0, 2, 4, ... of x, together
    x &= 0x55555555;
    x = (x | x >> 1) & 0x33333333;
    x = (x | x >> 2) & 0x0f0f0f0f;
    x = (x | x >> 4) & 0x00ff00ff;
    return (x | x >> 8) & 0xffff;
}
void turn_rgba(uint32_t *to, const uint32_t *from, int w, int h) {
    const int side = w < h ? w : h;              // squares of this side, one after the other along the longer way
    for (int sy = 0; sy < h; sy += side) for (int sx = 0; sx < w; sx += side)
        for (uint32_t i = 0; i < (uint32_t)(side * side) / 16; i++, to += 16) {                // four by four
            const uint32_t *a = from + (size_t)(sy + 4 * (int)every_second(i)) * (size_t)w + sx + 4 * (int)every_second(i >> 1), *b = a + w, *c = b + w, *d = c + w;
            const uint32x4x2_t p = vzipq_u32(vld1q_u32(a), vld1q_u32(b)), q = vzipq_u32(vld1q_u32(c), vld1q_u32(d));
            vst1q_u32(to, p.val[0]);
            vst1q_u32(to + 4, q.val[0]);
            vst1q_u32(to + 8, p.val[1]);
            vst1q_u32(to + 12, q.val[1]);
        }
}
void half_rgba(uint32_t *to_, const uint32_t *from, int w, int h) {
    uint8_t *to = (uint8_t *)to_;
    for (int y = 0; y + 1 < h; y += 2) {
        const uint8_t *a = (const uint8_t *)(from + (size_t)y * (size_t)w), *b = a + (size_t)w * 4;
        for (int x = 0; x + 4 <= w; x += 4, a += 16, b += 16, to += 8) {
            const uint8x16_t p = vld1q_u8(a), q = vld1q_u8(b);
            const uint16x8_t l = vaddl_u8(vget_low_u8(p), vget_low_u8(q)), r = vaddl_u8(vget_high_u8(p), vget_high_u8(q));
            vst1_u8(to, vrshrn_n_u16(vcombine_u16(vadd_u16(vget_low_u16(l), vget_high_u16(l)), vadd_u16(vget_low_u16(r), vget_high_u16(r))), 2));
        }
    }
}
