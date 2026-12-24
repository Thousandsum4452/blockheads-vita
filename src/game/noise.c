// The noise a world's hills, caves and climate are made of (Perlin's). When a world opens, the game works out the ground of every
// column of it, a quarter of a million of these numbers of five octaves each, with code that was built without optimisation, a large part of
// the wait on a Vita. This gives the same numbers, to the last bit: they decide what the world looks like, so the order of every sum is kept.
#include "noise.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

typedef struct {                                 // the game's NoiseFunctionStruct
    int32_t mix[2050];
    double g3[2050][3], g2[2050][2];
    int32_t fx, fy, fz, pad;                     // frequencies, as powers of two
    double loud, fade;                           // of the first octave; and of each next one compared to the one before
    char ring_x, ring_y, ring_z;                 // it repeats itself in that direction
} Noise;
_Static_assert(__builtin_offsetof(Noise, g3) == 0x2008 && __builtin_offsetof(Noise, g2) == 0xe038 && __builtin_offsetof(Noise, fx) == 0x16058 &&
               __builtin_offsetof(Noise, loud) == 0x16068 && __builtin_offsetof(Noise, ring_x) == 0x16078, "as in the game");
#define FX 0xa63320                              // two directions, all octaves
#define F3 0xa645e8                              // three directions, one octave
#define FIRST_FX 0xe92d4830u
#define FIRST_F3 0xe92d4800u

typedef struct { int a, b; double r, l; } Place; // the two corners beside it, and how far from each
static inline Place place(double v, bool ring, int size) {                 // size is a power of two
    const double t = v + 4096.0;
    const int i = (int)t;
    const int most = ring ? 1023 & (size - 1) : 1023;                      // (n & 1023) % size
    const double r = t - (double)i;
    return (Place){ i & most, ((i & most) + 1) & most, r, r - 1.0 };
}
static inline double soft(double r) { const double q = r * r, s = 3.0 - (r + r); return q * s; }
static inline double between(double a, double b, double by) { const double d = b - a, m = by * d; return a + m; }
static inline double dot2(const double *g, double x, double y) { const double a = x * g[0], b = y * g[1]; return a + b; }
static inline double dot3(const double *g, double x, double y, double z) { const double a = x * g[0], b = y * g[1], c = z * g[2]; const double ab = a + b; return ab + c; }
static uint64_t as_bits(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }              // the game's functions answer in r0 and r1

static uint64_t octaves2(double *at, const Noise *n, unsigned octaves) {
    double sum = 0, loud = n->loud, x = at[0] * (double)(1u << (n->fx & 31)), y = at[1] * (double)(1u << (n->fy & 31));
    const int fx = 1 << (n->fx & 31), fy = 1 << (n->fy & 31);
    for (unsigned k = 0; k < octaves; k++) {
        int w = k < 32 ? fx << k : 0, h = k < 32 ? fy << k : 0;
        const Place px = place(x, n->ring_x, w < 1 ? 1 : w), py = place(y, n->ring_y, h < 1 ? 1 : h);
        const int i = n->mix[px.a], j = n->mix[px.b];
        const double sx = soft(px.r), sy = soft(py.r);
        const double a = between(dot2(n->g2[n->mix[i + py.a]], px.r, py.r), dot2(n->g2[n->mix[j + py.a]], px.l, py.r), sx);
        const double b = between(dot2(n->g2[n->mix[i + py.b]], px.r, py.l), dot2(n->g2[n->mix[j + py.b]], px.l, py.l), sx);
        const double one = between(a, b, sy) * loud;
        sum += one;
        x *= 2.0; y *= 2.0;
        loud *= n->fade;
    }
    at[0] = x; at[1] = y;
    return as_bits(sum);
}
static uint64_t octave3(const double *at, const Noise *n, int w, int h, int d) {
    const Place px = place(at[0], n->ring_x, w), py = place(at[1], n->ring_y, h), pz = place(at[2], n->ring_z, d);
    const int i = n->mix[px.a], j = n->mix[px.b];
    const int b00 = n->mix[i + py.a], b10 = n->mix[j + py.a], b01 = n->mix[i + py.b], b11 = n->mix[j + py.b];
    const double sx = soft(px.r), sy = soft(py.r), sz = soft(pz.r);
    double layer[2];
    for (int k = 0; k < 2; k++) {
        const int z = k ? pz.b : pz.a;
        const double r = k ? pz.l : pz.r;
        const double a = between(dot3(n->g3[b00 + z], px.r, py.r, r), dot3(n->g3[b10 + z], px.l, py.r, r), sx);
        const double b = between(dot3(n->g3[b01 + z], px.r, py.l, r), dot3(n->g3[b11 + z], px.l, py.l, r), sx);
        layer[k] = between(a, b, sy);
    }
    return as_bits(between(layer[0], layer[1], sz));
}

static uint64_t (*g_octaves2)(double *, const Noise *, unsigned), (*g_octave3)(const double *, const Noise *, int, int, int);          // the game's own
void noise_setup(uintptr_t app) {
    if (*(const uint32_t *)(app + FX) != FIRST_FX || *(const uint32_t *)(app + F3) != FIRST_F3) { LOGW("noise", "not the code expected; worlds load as slowly as before"); return; }
    *(void **)&g_octaves2 = so_hook_arm_keep(app + FX, (void *)octaves2);
    *(void **)&g_octave3 = so_hook_arm_keep(app + F3, (void *)octave3);
}

int noise_check(int times) {
    Noise *n = calloc(1, sizeof *n);
    int bad = 0;
    uint64_t us[2] = { 0, 0 };
    if (!n || !g_octaves2 || !g_octave3) { free(n); return -1; }
    srand(5);
    for (int t = 0; t < times; t++) {
        if (t % 2000 == 0) {                     // another one
            for (int i = 0; i < 1026; i++) n->mix[i] = rand() & 1023;
            for (int i = 0; i < 1024; i++) n->mix[1026 + i - 2] = n->mix[i];
            for (int i = 0; i < 2050; i++) for (int k = 0; k < 3; k++) { n->g3[i][k] = rand() / (double)RAND_MAX * 2 - 1; if (k < 2) n->g2[i][k] = rand() / (double)RAND_MAX * 2 - 1; }
            n->fx = 1 + rand() % 9; n->fy = 1 + rand() % 9; n->fz = 1 + rand() % 9;
            n->loud = rand() / (double)RAND_MAX * 40; n->fade = rand() / (double)RAND_MAX;
            n->ring_x = (char)(rand() & 1); n->ring_y = (char)(rand() & 1); n->ring_z = (char)(rand() & 1);
        }
        double at[3], old[3];
        for (int k = 0; k < 3; k++) at[k] = old[k] = rand() / (double)RAND_MAX * (t & 1 ? 3 : 1) - (t & 2 ? 1 : 0);
        unsigned octaves = 1 + (unsigned)rand() % 12;
        uint64_t t0 = plat_us(), a = octaves2(at, n, octaves), t1 = plat_us(), b = g_octaves2(old, n, octaves);
        us[0] += t1 - t0; us[1] += plat_us() - t1;
        if (a != b || memcmp(at, old, 16)) bad++;
        int w = 1 << rand() % 10, h = 1 << rand() % 10, d = 1 << rand() % 10;
        for (int k = 0; k < 3; k++) at[k] *= 1 << rand() % 9;
        if (octave3(at, n, w, h, d) != g_octave3(at, n, w, h, d)) bad++;
    }
    LOGI("noise", "%d questions: %d answers differ; %u ms instead of %u", times, bad, (unsigned)(us[0] / 1000), (unsigned)(us[1] / 1000));
    free(n);
    return bad;
}
