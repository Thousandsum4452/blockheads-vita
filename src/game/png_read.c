// See png_read.h.
#include "png_read.h"
#include "../../libs/libdeflate/libdeflate.h"
#include <arm_neon.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

static uint32_t big(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint8x8_t pixel(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return vreinterpret_u8_u32(vdup_n_u32(v)); }
static void put(uint8_t *p, uint8x8_t v) { uint32_t u = vget_lane_u32(vreinterpret_u32_u8(v), 0); memcpy(p, &u, 4); }

// ---- lines: each byte was stored as the difference to a guess from its neighbours -------------------------------------------
// to: one byte or more before in, so that nothing is written over before it has been read. up: the line above, finished.
static void line_sub(uint8_t *to, const uint8_t *in, size_t n) {           // guess: the pixel on the left
    uint8x8_t a = vdup_n_u8(0);
    for (size_t i = 0; i < n; i += 4) { a = vadd_u8(a, pixel(in + i)); put(to + i, a); }
}
static void line_up(uint8_t *to, const uint8_t *in, const uint8_t *up, size_t n) {
    size_t i = 0;
    for (; i + 16 <= n; i += 16) vst1q_u8(to + i, vaddq_u8(vld1q_u8(in + i), vld1q_u8(up + i)));
    for (; i < n; i++) to[i] = (uint8_t)(in[i] + up[i]);
}
static void line_average(uint8_t *to, const uint8_t *in, const uint8_t *up, size_t n) {                       // of the left and the upper one
    uint8x8_t a = vdup_n_u8(0);
    for (size_t i = 0; i < n; i += 4) { a = vadd_u8(vhadd_u8(a, pixel(up + i)), pixel(in + i)); put(to + i, a); }
}
static void line_paeth(uint8_t *to, const uint8_t *in, const uint8_t *up, size_t n) {                         // left, up or both, whichever is nearest to left + up - upper left
    uint8x8_t a = vdup_n_u8(0), c = vdup_n_u8(0);
    for (size_t i = 0; i < n; i += 4) {
        const uint8x8_t b = pixel(up + i);
        const uint16x8_t pa = vabdl_u8(b, c), pb = vabdl_u8(a, c), pc = vabdq_u16(vaddl_u8(a, b), vshll_n_u8(c, 1));
        const uint16x8_t left = vandq_u16(vcleq_u16(pa, pb), vcleq_u16(pa, pc)), upper = vcleq_u16(pb, pc);
        const uint8x8_t guess = vbsl_u8(vmovn_u16(left), a, vbsl_u8(vmovn_u16(upper), b, c));
        a = vadd_u8(guess, pixel(in + i));
        c = b;
        put(to + i, a);
    }
}
static void premultiply(uint32_t *p, int n) {    // rounds as the original does
    int i = 0;
    for (; i + 8 <= n; i += 8) {
        uint8x8x4_t v = vld4_u8((const uint8_t *)(p + i));
        const uint64_t alpha = vget_lane_u64(vreinterpret_u64_u8(v.val[3]), 0);
        if (alpha == ~0ull) continue;
        for (int k = 0; k < 3; k++) {            // (c * a + 128) / 255
            const uint16x8_t m = vmull_u8(v.val[k], v.val[3]);
            v.val[k] = vshrn_n_u16(vaddq_u16(vaddq_u16(m, vdupq_n_u16(128)), vshrq_n_u16(vaddq_u16(m, vdupq_n_u16(128)), 8)), 8);
        }
        vst4_u8((uint8_t *)(p + i), v);
    }
    for (; i < n; i++) {
        const uint32_t s = p[i], a = s >> 24;
        if (a == 255) continue;
        uint32_t rb = (s & 0xff00ffu) * a + 0x800080u, g = (s >> 8 & 0xffu) * a + 0x80u;
        rb = ((rb + (rb >> 8 & 0xff00ffu)) >> 8) & 0xff00ffu;
        g = (g + (g >> 8)) & 0xff00u;
        p[i] = a << 24 | rb | g;
    }
}

uint8_t *png_read(uint8_t *file, size_t bytes, int *w, int *h) { return png_read_to(file, bytes, w, h, malloc, free); }
uint8_t *png_read_to(uint8_t *file, size_t bytes, int *pw, int *ph, void *(*get)(size_t), void (*give)(void *)) {
    static const uint8_t mark[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    if (bytes < 57 || memcmp(file, mark, 8) || big(file + 8) != 13 || memcmp(file + 12, "IHDR", 4)) return NULL;             // (Apple's own kind has another part first)
    const uint32_t w = big(file + 16), h = big(file + 20);
    if (w < 1 || h < 1 || w > 4096 || h > 4096 || file[24] != 8 || file[25] != 6 || file[26] || file[27] || file[28]) return NULL;
    size_t packed = 0;                           // the pieces of the packed picture are moved together
    for (size_t at = 33; at + 12 <= bytes;) {
        const uint32_t n = big(file + at);
        if (n > bytes - at - 12) return NULL;
        if (!memcmp(file + at + 4, "IDAT", 4)) { memmove(file + packed, file + at + 8, n); packed += n; }
        else if (!memcmp(file + at + 4, "IEND", 4)) break;
        else if (!memcmp(file + at + 4, "tRNS", 4)) return NULL;
        at += 12 + (size_t)n;
    }
    const size_t row = (size_t)w * 4, all = (row + 1) * h;
    uint8_t *px = packed > 6 && (file[0] & 15) == 8 && !(file[1] & 32) ? get(all) : NULL;
    struct libdeflate_decompressor *d = px ? libdeflate_alloc_decompressor() : NULL;
    size_t got = 0;
    bool ok = d && libdeflate_deflate_decompress(d, file + 2, packed - 2, px, all, &got) == LIBDEFLATE_SUCCESS && got == all;               // 2: zlib's own header
    if (d) libdeflate_free_decompressor(d);
    for (uint32_t y = 0; ok && y < h; y++) {
        const uint8_t *in = px + y * (row + 1), how = *in++;
        uint8_t *to = px + y * row;
        const uint8_t *up = to - row;
        static const uint8_t none[4096 * 4];     // above the first line
        if (!y) up = none;
        switch (how) {
        case 0: memmove(to, in, row); break;
        case 1: line_sub(to, in, row); break;
        case 2: line_up(to, in, up, row); break;
        case 3: line_average(to, in, up, row); break;
        case 4: line_paeth(to, in, up, row); break;
        default: ok = false;
        }
        if (y) premultiply((uint32_t *)(void *)(to - row), (int)w);         // only now: the next line needed it as it was
    }
    if (!ok) { if (px) give(px); return NULL; }
    premultiply((uint32_t *)(void *)(px + (h - 1) * row), (int)w);
    *pw = (int)w; *ph = (int)h;
    return px;
}
