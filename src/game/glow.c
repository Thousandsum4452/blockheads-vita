// The glow around a lamp is a see-through square of 8 x 8 blocks, and a room full of lamps has dozens of them on top of each other: five
// screens full of pixels with every picture, a third of all the graphics chip's work in a big house. But the light in that picture is a round spot in
// the middle: three quarters to nine tenths of it are empty. So each square is cut down to the part with light in it. What is
// seen stays the same, to the last pixel: the bench compares pictures with and without (BH_GLOW_WHOLE=1).
#include "glow.h"
#include "fast_png.h"
#include "png_read.h"
#include "../android/vfs.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define FLOATS 16                                // of a corner: place (4), place in the picture (4), 4 unknown, colour (4)
#define EDGE 4                                   // points of the picture that stay around the light, for the smaller copies the chip draws from when it is far away
typedef struct { float u0, v0, u1, v1; } Box;
static Box g_box[2];                             // the picture has two of them side by side: lamps, and what shines by itself

static bool find_light(void) {
    int fd = vfs_open(GAME_PICTURES "light.png"), w = 0, h = 0;
    VfsStat st;
    uint8_t *file = NULL, *px = NULL;
    if (fd < 0) return false;
    if (vfs_fstat(fd, &st) && st.size > 60 && st.size < 1u << 20 && (file = malloc(st.size)) && vfs_read(fd, file, st.size) == (int)st.size) px = png_read(file, st.size, &w, &h);
    vfs_close(fd);
    free(file);
    bool ok = px && w >= 64 && h >= 64 && !(w % (2 * EDGE)) && !(h % EDGE);
    for (int k = 0; ok && k < 2; k++) {
        const int left = k * w / 2, right = left + w / 2;
        int x0 = right, x1 = left, y0 = h, y1 = 0;
        for (int y = 0; y < h; y++) for (int x = left; x < right; x++) if (px[(y * w + x) * 4 + 3]) {
            if (x < x0) x0 = x;
            if (x >= x1) x1 = x + 1;
            if (y < y0) y0 = y;
            if (y >= y1) y1 = y + 1;
        }
        if (x0 >= x1) { ok = false; break; }
        x0 = x0 / EDGE * EDGE - EDGE; x1 = (x1 + EDGE - 1) / EDGE * EDGE + EDGE; y0 = y0 / EDGE * EDGE - EDGE; y1 = (y1 + EDGE - 1) / EDGE * EDGE + EDGE;
        g_box[k] = (Box){ (float)(x0 > left ? x0 : left) / (float)w, (float)(y0 > 0 ? y0 : 0) / (float)h, (float)(x1 < right ? x1 : right) / (float)w, (float)(y1 < h ? y1 : h) / (float)h };
    }
    free(px);
    if (ok) LOGI("glow", "of the light of lamps %.0f%% and %.0f%% are drawn", (double)((g_box[0].u1 - g_box[0].u0) * 2 * (g_box[0].v1 - g_box[0].v0) * 100), (double)((g_box[1].u1 - g_box[1].u0) * 2 * (g_box[1].v1 - g_box[1].v0) * 100));
    else LOGW("glow", "the light of lamps is drawn as before");
    return ok;
}
static float within(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static void trim(float *q) {                     // six corners, two triangles
    enum { U = 4, V = 5 };
    float u0 = q[U], u1 = u0, v0 = q[V], v1 = v0;
    for (int c = 1; c < 6; c++) { const float u = q[c * FLOATS + U], v = q[c * FLOATS + V]; u0 = fminf(u0, u); u1 = fmaxf(u1, u); v0 = fminf(v0, v); v1 = fmaxf(v1, v); }
    if (!(u1 > u0) || !(v1 > v0) || (u0 < 0.5f && u1 > 0.5f)) return;
    const float *a = NULL, *b = NULL, *d = NULL, *e = NULL;               // where u and v are smallest; u largest; v largest; both
    for (int c = 0; c < 6; c++) {
        const float *p = q + c * FLOATS;
        const bool l = p[U] == u0, r = p[U] == u1, t = p[V] == v0, o = p[V] == v1;
        if (!(l || r) || !(t || o)) return;
        if (l && t) a = p; else if (r && t) b = p; else if (l) d = p; else e = p;
    }
    if (!a || !b || !d || !e) return;
    float from[FLOATS], along[FLOATS], down[FLOATS];
    for (int i = 0; i < FLOATS; i++) {
        from[i] = a[i]; along[i] = b[i] - a[i]; down[i] = d[i] - a[i];
        if (fabsf(a[i] + along[i] + down[i] - e[i]) > 0.001f) return;     // not flat
    }
    const Box *k = &g_box[u0 >= 0.5f];
    for (int c = 0; c < 6; c++) {
        float *p = q + c * FLOATS;
        const float s = (within(p[U], k->u0, k->u1) - u0) / (u1 - u0), t = (within(p[V], k->v0, k->v1) - v0) / (v1 - v0);
        for (int i = 0; i < FLOATS; i++) p[i] = from[i] + along[i] * within(s, 0, 1) + down[i] * within(t, 0, 1);
    }
}
extern void bench_glow_whole(const float *, int) __attribute__((weak));          // the bench keeps them as they were, and compares
void glow_trim(float *corners, int squares) {
    if (bench_glow_whole) bench_glow_whole(corners, squares);
    static int ready = -1;
    if (ready < 0) ready = !(plat_is_bench() && getenv("BH_GLOW_WHOLE")) && find_light();
    for (int i = 0; ready && corners && i < squares; i++) trim(corners + i * 6 * FLOATS);
}
