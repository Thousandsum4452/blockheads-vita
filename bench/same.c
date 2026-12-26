// Bench only, BH_SAME=1 and with it BH_ITEMS=1 and the like: does a function of ours draw what the game's own one draws? Everything a draw
// depends on (shader and what it was given, pictures, arrays, switches) is kept in mind between the game and the graphics library, and
// becomes one number for each draw. same_start() begins a list of them; same_stop() gives it, with one more number for how it all was left.
#include "../src/android/bionic.h"
#include "../src/loader/symbols.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "same.h"
#include "../src/gfx/still.h"
#define NPROG 256
#define NPLACE 64
static struct { uint32_t uniform[NPROG][NPLACE][17], program, unit, texture[8], blend[2], depth, mask, buffer[2], view[4]; struct { uint32_t cap, on; } caps[16]; } g;
static uint32_t *g_list;
static int g_n;
static bool g_on;
static uint32_t g_parts[2][4001][6];              // the same in pieces, to see what is different
static int g_which;
static uint32_t mix(uint32_t h, const void *p, size_t n) { const uint32_t *w = p; for (size_t i = 0; i < n / 4; i++) h = (h ^ w[i]) * 0x01000193u ^ h >> 15; return h; }
static uint32_t all(int corners) {               // arrays that are off do not matter; of small ones it is what is in them that counts, as they may lie on the stack; 0: the end
    uint32_t h = mix(1, &g.program, 4);
    h = mix(h, g.uniform[g.program % NPROG], sizeof g.uniform[0]);
    h = mix(h, g.texture, sizeof g.texture); h = mix(h, &g.unit, 4); h = mix(h, g.blend, sizeof g.blend + 16); h = mix(h, g.caps, sizeof g.caps); h = mix(h, g.view, 16);
    for (unsigned i = 0; i < 16; i++) {
        StillArray a;
        if (!still_given(i, &a)) continue;
        h = mix(h, &i, 4);
        if (!corners || !(still_reading() & 1u << i)) continue;
        h = mix(h, &a, 24);
        if (corners > 0 && corners <= 600 && !a.buffer) h = mix(h, a.p, (uint32_t)a.step * (uint32_t)corners); else h = mix(h, &a.p, 4);
    }
    return h;
}
static void draw(int corners, const uint32_t *v, size_t n) { if (corners <= 0) return; if (g_on && g_n < 4000) { uint32_t *w = g_parts[g_which][g_n]; w[0] = g.program; w[1] = mix(1, g.uniform[g.program % NPROG], sizeof g.uniform[0]); w[2] = mix(1, g.texture, 36); w[3] = mix(1, g.blend, 16); w[4] = mix(1, g.caps, sizeof g.caps); w[5] = all(corners); g_list[g_n++] = mix(w[5], v, n); } }
void same_start(void) { g_which ^= 1; if (!g_list) g_list = malloc(4001 * 4); g_n = 0; g_on = true; }
int same_stop(uint32_t *list) { g_on = false; g_list[g_n] = all(0); memcpy(list, g_list, (size_t)(g_n + 1) * 4); return g_n; }
bool same_on(void) { static int on = -1; if (on < 0) on = getenv("BH_SAME") != NULL; return on; }

static void put(int at, const void *v, size_t n, uint32_t kind) { if ((unsigned)at < NPLACE) { uint32_t *u = g.uniform[g.program % NPROG][at]; memset(u, 0, 68); u[16] = kind; memcpy(u, v, n > 64 ? 64 : n); for (int i = 0; i < 16; i++) if (u[i] == 0x80000000u) u[i] = 0; } }              // -0 is 0
#define NEXT(name, ret, ...) static ret (*n_##name)(__VA_ARGS__)
NEXT(glUseProgram, void, unsigned); static void s_glUseProgram(unsigned p) { g.program = p; n_glUseProgram(p); }
NEXT(glUniform1i, void, int, int); static void s_glUniform1i(int l, int v) { put(l, &v, 4, 1); n_glUniform1i(l, v); }
NEXT(glUniform4fv, void, int, int, const float *); static void s_glUniform4fv(int l, int n, const float *v) { put(l, v, (size_t)n * 16, 4); n_glUniform4fv(l, n, v); }
NEXT(glUniformMatrix4fv, void, int, int, int, const float *); static void s_glUniformMatrix4fv(int l, int n, int t, const float *v) { put(l, v, 64, 16); n_glUniformMatrix4fv(l, n, t, v); }
NEXT(glBindTexture, void, unsigned, unsigned); static void s_glBindTexture(unsigned t, unsigned x) { g.texture[g.unit & 7] = x; n_glBindTexture(t, x); }
NEXT(glActiveTexture, void, unsigned); static void s_glActiveTexture(unsigned t) { g.unit = t - 0x84C0; n_glActiveTexture(t); }
static void cap(unsigned c, unsigned on) { for (int i = 0; i < 16; i++) if (g.caps[i].cap == c || !g.caps[i].cap) { g.caps[i].cap = c; g.caps[i].on = on; return; } }
NEXT(glEnable, void, unsigned); static void s_glEnable(unsigned c) { cap(c, 1); n_glEnable(c); }
NEXT(glDisable, void, unsigned); static void s_glDisable(unsigned c) { cap(c, 0); n_glDisable(c); }
NEXT(glDepthMask, void, unsigned); static void s_glDepthMask(unsigned c) { g.mask = c & 255; n_glDepthMask(c); }
NEXT(glDepthFunc, void, unsigned); static void s_glDepthFunc(unsigned c) { g.depth = c; n_glDepthFunc(c); }
NEXT(glBlendFunc, void, unsigned, unsigned); static void s_glBlendFunc(unsigned a, unsigned b) { g.blend[0] = a; g.blend[1] = b; n_glBlendFunc(a, b); }
NEXT(glViewport, void, int, int, int, int); static void s_glViewport(int x, int y, int w, int h) { g.view[0] = (uint32_t)x; g.view[1] = (uint32_t)y; g.view[2] = (uint32_t)w; g.view[3] = (uint32_t)h; n_glViewport(x, y, w, h); }
NEXT(glBindBuffer, void, unsigned, unsigned); static void s_glBindBuffer(unsigned t, unsigned b) { g.buffer[t & 1] = b; n_glBindBuffer(t, b); }
NEXT(glDrawArrays, void, unsigned, int, int); static void s_glDrawArrays(unsigned m, int f, int c) { draw(f + c, (uint32_t[]){ m, (uint32_t)f, (uint32_t)c }, 12); n_glDrawArrays(m, f, c); }
NEXT(glDrawElements, void, unsigned, int, unsigned, const void *); static void s_glDrawElements(unsigned m, int c, unsigned t, const void *i) {
    const uint16_t *x = i;
    uint32_t top = 0, h = (uint32_t)(uintptr_t)i;
    if (c > 0 && c <= 1200 && t == 0x1403 && !g.buffer[1]) for (int k = h = 0; k < c; k++) { if (x[k] > top) top = x[k]; h = (h ^ x[k]) * 0x01000193u; } else top = 1000000;                       // short ones by what is in them
    draw(c > 0 ? (int)top + 1 : 0, (uint32_t[]){ m, (uint32_t)c, t, h }, 16);
    n_glDrawElements(m, c, t, i);
}
#define NEXT_F(name, ...) static SFP void (*n_##name)(__VA_ARGS__)
NEXT_F(glUniform1f, int, float); SFP static void s_glUniform1f(int l, float a) { put(l, &a, 4, 2); n_glUniform1f(l, a); }
NEXT_F(glUniform2f, int, float, float); SFP static void s_glUniform2f(int l, float a, float b) { put(l, (float[]){ a, b }, 8, 2); n_glUniform2f(l, a, b); }
NEXT_F(glUniform3f, int, float, float, float); SFP static void s_glUniform3f(int l, float a, float b, float c) { put(l, (float[]){ a, b, c }, 12, 3); n_glUniform3f(l, a, b, c); }
NEXT_F(glUniform4f, int, float, float, float, float); SFP static void s_glUniform4f(int l, float a, float b, float c, float d) { put(l, (float[]){ a, b, c, d }, 16, 4); n_glUniform4f(l, a, b, c, d); }
#define ALL(F) F(glViewport) F(glUseProgram) F(glUniform1i) F(glUniform4fv) F(glUniformMatrix4fv) F(glBindTexture) F(glActiveTexture) F(glEnable) F(glDisable) F(glDepthMask) F(glDepthFunc) F(glBlendFunc) F(glBindBuffer) \
    F(glDrawArrays) F(glDrawElements) F(glUniform1f) F(glUniform2f) F(glUniform3f) F(glUniform4f)
void same_setup(void) {                          // after the other tables
    if (!same_on()) return;
    #define FIND(n) if (!(*(void **)&n_##n = sym_lookup(#n))) printf("SAME: no %s\n", #n);
    ALL(FIND)
    #define ENTRY(n) SYM_AS(#n, s_##n),
    static const SymEntry t[] = { ALL(ENTRY) SYM_END };
    sym_override_table(t);
}
// One picture both ways: "a" and "b" of so many draws. Says what is different, and now and then that nothing was.
void same_compare(const char *what, const uint32_t *a, int na, const uint32_t *b, int nb) {
    static unsigned long times, draws, wrong;
    int bad = na != nb, first = -1;
    for (int i = 0; i <= na && i <= nb; i++) if (a[i] != b[i]) { if (first < 0) first = i; bad++; }
    times++; draws += (unsigned long)na; wrong += bad != 0;
    if (bad && wrong < 30) printf("SAME: %s: the game made %d draws, we %d; %d differ, the first is %d\n", what, na, nb, bad, first);
    if (bad && wrong < 6 && first >= 0 && first < na) for (int k = 0; k < 2; k++) { const uint32_t *w = g_parts[g_which ^ 1 ^ k][first]; printf("SAME:   shader %u, given %08x, pictures %08x, blend and depth %08x, switches %08x, all %08x\n", w[0], w[1], w[2], w[3], w[4], w[5]); }
    if (times % 200 == 0) printf("SAME: %s: %lu pictures, %lu draws, %lu pictures not the same\n", what, times, draws, wrong);
}
