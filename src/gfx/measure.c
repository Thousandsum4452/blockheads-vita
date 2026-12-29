// See measure.h.
#include "measure.h"
#include "effects.h"
#include "lean.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __vita__
#include <vitaGL.h>
#else
#include <GLES2/gl2.h>
#endif
#define VERSION "2"                              // another number: measured anew
#define W 960
#define H 544
#define SQUARE 32                                // pixels, as the ground is at a usual distance
#define LAYERS(n) ((n) > 6000 ? 6 : 24)            // many small squares: fewer, the chip keeps a list of all of a picture's triangles
typedef struct { float at[4], look[4], other[4], paint[4]; } Corner;      // as the game's ground has it

static uint32_t *a_picture(int side, uint32_t seed) {                      // soft hills with some grain: like the game's, and every place is different
    uint32_t *px = malloc((size_t)side * (size_t)side * 4);
    for (int y = 0; px && y < side; y++) for (int x = 0; x < side; x++) {
        seed = seed * 1664525u + 1013904223u;
        const uint32_t grain = seed >> 28;
        px[y * side + x] = ((uint32_t)(x * 200 / side) + grain) | ((uint32_t)(y * 200 / side) + grain) << 8 | (uint32_t)((x ^ y) >> 3 & 127) << 16 | (uint32_t)((x + y) >> 4 & 127) << 24;
    }
    return px;
}
static unsigned a_texture(const uint32_t *px, int side, bool (*put)(const uint32_t *, int, int)) {
    unsigned t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (!put(px, side, side)) { glDeleteTextures(1, &t); t = 0; }
    return t;
}
static int squares(Corner *c, int size) {        // the whole screen in squares, each with another block of the large picture
    int n = 0;
    uint32_t seed = 7;
    for (int y = 0; y < H; y += size) for (int x = 0; x < W; x += size) {
        seed = seed * 1664525u + 1013904223u;
        const float tx = (float)(seed >> 20 & 31), ty = (float)(seed >> 26 & 31);
        static const float q[6][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 0 }, { 1, 1 }, { 0, 1 } };
        for (int i = 0; i < 6; i++) {
            const float px = (float)x + q[i][0] * (float)size, py = (float)y + q[i][1] * (float)size;
            c[n++] = (Corner){ { px / W * 2 - 1, 1 - py / H * 2, 0.5f, tx }, { q[i][0] * 255, q[i][1] * 255, 40, 0 }, { px / W * 256, py / H * 256, ty, 255 }, { 1, 0.9f, 0.8f, 0.1f } };
        }
    }
    return n;
}
static void pointers(unsigned p, const Corner *base) {
    static const char *const name[4] = { "position", "texCoord", "other", "paintColor" };
    for (int i = 0; i < 4; i++) {
        const int at = glGetAttribLocation(p, name[i]);
        if (at < 0) continue;
        glEnableVertexAttribArray((unsigned)at);
        glVertexAttribPointer((unsigned)at, 4, GL_FLOAT, GL_FALSE, sizeof(Corner), (const char *)base + 16 * i);
    }
}
static const float g_plain[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
static void use(unsigned p) {
    glUseProgram(p);
    glUniformMatrix4fv(glGetUniformLocation(p, "mvp_matrix"), 1, GL_FALSE, g_plain);
    glUniform4f(glGetUniformLocation(p, "lightPosition"), 0, 5, 20, 1);
    glUniform4f(glGetUniformLocation(p, "daylight"), 0.5f, 0.45f, 0.4f, 0.6f);
    glUniform1i(glGetUniformLocation(p, "texture"), 0);
    glUniform1i(glGetUniformLocation(p, "destruct_texture"), 1);
    glUniform1i(glGetUniformLocation(p, "light_texture"), 2);
    pointers(p, NULL);
}
static void pictures(unsigned a, unsigned b, unsigned light) {
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, light);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, b);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, a);
}
static float layers(int first, int n) {          // milliseconds for one full screen; everything is see-through, or the chip would only paint the last one
    uint64_t t = 0;
    for (int round = 0; round < 2; round++) {    // the first one only to wake everything up
        glFinish();
        t = plat_us();
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        for (int i = 0; i < (round ? LAYERS(n) : 2); i++) glDrawArrays(GL_TRIANGLES, first, n);
        glFinish();
        t = plat_us() - t;
    }
    return (float)t / 1000.0f / LAYERS(n);
}
static uint32_t *seen(int first, int n) {        // one layer, read back
    uint32_t *px = malloc(W * H * 4);
    if (!px) return NULL;
    glDisable(GL_BLEND);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, first, n);
    glFinish();
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glEnable(GL_BLEND);
    return px;
}
static float unlike(const uint32_t *a, const uint32_t *b, float *plain) {  // parts in a hundred that differ visibly; plain: how much of the picture is one colour
    unsigned bad = 0, same = 0;
    for (int i = 0; a && b && i < W * H; i++) {
        for (int c = 0; c < 24; c += 8) { const int d = (int)(a[i] >> c & 255) - (int)(b[i] >> c & 255); if (d > 6 || d < -6) { bad++; break; } }
        same += a[i] == a[0];
    }
    *plain = (float)same * 100.0f / (W * H);
    return a && b ? (float)bad * 100.0f / (W * H) : 100;
}

// ---- what one draw costs the processor ---------------------------------------------------------------------------------
enum { NOTHING, MATRIX, PLACE, PICTURE, BLEND, PROGRAM, MEMORY, KINDS };
static float draws(int kind, unsigned p, unsigned other, unsigned buffer, const Corner *c, unsigned ta, unsigned tb) {       // microseconds for one
    enum { N = 400 };
    const int m = glGetUniformLocation(p, "mvp_matrix");
    uint64_t t = 0;
    for (int round = 0; round < 2; round++) {
        glFinish();
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        t = plat_us();
        for (int i = 0; i < N; i++) {
            if (kind == MATRIX) glUniformMatrix4fv(m, 1, GL_FALSE, g_plain);
            if (kind == PLACE) pointers(p, (const Corner *)0 + 6 * (i & 63));
            if (kind == MEMORY) { glBindBuffer(GL_ARRAY_BUFFER, 0); pointers(p, c + 6 * (i & 63)); }
            if (kind == PICTURE) glBindTexture(GL_TEXTURE_2D, i & 1 ? ta : tb);
            if (kind == BLEND) { if (i & 1) glEnable(GL_BLEND); else glDisable(GL_BLEND); }
            if (kind == PROGRAM) glUseProgram(i & 1 ? p : other);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        }
        t = plat_us() - t;
    }
    glUseProgram(p); glEnable(GL_BLEND); glBindTexture(GL_TEXTURE_2D, ta); glBindBuffer(GL_ARRAY_BUFFER, buffer); pointers(p, NULL);
    glFinish();
    return (float)t / N;
}
static float copying(void *to, const void *from, size_t n) {               // MB a second
    const uint64_t t = plat_us();
    for (int i = 0; i < 4; i++) { memcpy(to, from, n); __asm__ volatile("" ::: "memory"); }
    const uint64_t d = plat_us() - t;
    return d ? (float)n * 4.0f / (float)d : 0;
}

static bool measure(const Measure *m) {
    char *v = effects_file("Block", ".vsh"), *f = effects_file("Block", ".fsh");
    const int which = lean_find("Block");
    char *lv = v && which >= 0 ? lean_text(which, v, false) : NULL, *lf = f && which >= 0 ? lean_text(which, f, true) : NULL;
    const unsigned was = v && f ? m->link(v, f) : 0, ours = lv && lf ? m->link(lv, lf) : 0;
    char *sv = v && which >= 0 && lean_simple_allowed(which) ? lean_simple(which, v, false) : NULL, *sf = f && sv ? lean_simple(which, f, true) : NULL;
    const unsigned smooth = sv && sf ? m->link(sv, sf) : 0;
    free(sv); free(sf);
    free(v); free(f); free(lv); free(lf);
    uint32_t *px = a_picture(2048, 1), *small = a_picture(256, 2);
    Corner *c = malloc(sizeof(Corner) * 6 * (60 * 34 + 120 * 68));
    bool good = false;
    if (px && small && c && ours) {
        unsigned buffer, t[5] = { a_texture(px, 2048, m->plain), 0, a_texture(small, 256, m->plain) };
        const int n = squares(c, SQUARE), far = squares(c + n, SQUARE / 4);                     // far: the smaller sizes are used
        t[1] = a_texture(px, 1024, m->plain);          // smaller, or there is no room for all four
        glGenBuffers(1, &buffer);
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glBufferData(GL_ARRAY_BUFFER, (long)sizeof(Corner) * (n + far), c, GL_STATIC_DRAW);
        glViewport(0, 0, W, H);
        glClearColor(0, 0, 0, 1);
        glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST);
        glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        pictures(t[0], t[1], t[2]);
        float a = 0;
        if (was) { use(was); a = layers(0, n); }
        use(ours);
        const float b = layers(0, n), b2 = layers(n, far);
        LOGI("test", "a screen full of ground: %.2f ms as the game does it, %.2f ms our way; far away %.2f", (double)a, (double)b, (double)b2);
        if (smooth) { use(smooth); const float s = layers(0, n); LOGI("test", "a screen full of ground without block detail: %.2f ms", (double)s); use(ours); }
        if (was) {
            use(was); uint32_t *one = seen(0, n);
            use(ours); uint32_t *two = seen(0, n);
            float plain, bad = unlike(one, two, &plain);
            LOGI("test", "ours differs from the game's in %.2f%% of the picture (%.0f%% of it is one colour)", (double)bad, (double)plain);
            free(one); free(two);
        }
        static const char *const what[KINDS] = { "nothing new", "the matrix", "another place in the buffer", "another picture", "see-through or not", "another effect", "corners from memory" };
        for (int k = 0; k < KINDS; k++) if (k != PROGRAM || was) LOGI("test", "a draw, %s: %.1f us", what[k], (double)draws(k, ours, was, buffer, c, t[0], t[1]));
        if (m->turned) {
            uint32_t *one = seen(0, n), *two = seen(n, far);
            const uint64_t t0 = plat_us();
            t[3] = a_texture(px, 2048, m->turned);
            const uint64_t took = plat_us() - t0;
            t[4] = a_texture(px, 1024, m->turned);
            if (t[3] && t[4]) {
                pictures(t[3], t[4], t[2]);
                const float d = layers(0, n), d2 = layers(n, far);
                uint32_t *three = seen(0, n), *four = seen(n, far);
                float plain, plain2;
                const float bad = unlike(one, three, &plain), bad2 = unlike(two, four, &plain2);
                good = bad < 0.05f && bad2 < 1 && plain < 50 && plain2 < 50 && d + d2 < (b + b2) * 0.98f;
                LOGI("test", "pictures in the chip's own order: %.2f ms, far away %.2f; %.3f%% and %.3f%% look different; made in %u ms: %s", (double)d, (double)d2, (double)bad, (double)bad2, (unsigned)(took / 1000), good ? "used from now on" : "not used");
                free(three); free(four);
            } else LOGI("test", "no room for pictures in the chip's own order");
            free(one); free(two);
        }
        char *copy = malloc(1 << 22);
        if (copy) LOGI("test", "copying: %.0f MB a second", (double)copying(copy, px, 1 << 22));
        free(copy);
        uint64_t t0 = plat_us();
        for (int i = 0; i < 1000; i++) plat_us();
        LOGI("test", "asking for the time: %.2f us", (double)(plat_us() - t0) / 1000);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glDeleteBuffers(1, &buffer);
        for (int i = 0; i < 5; i++) if (t[i]) glDeleteTextures(1, &t[i]);
        glDisable(GL_BLEND); glBlendFunc(GL_ONE, GL_ZERO); glClearColor(0, 0, 0, 0);                    // as it was
        for (unsigned i = 0; i < 8; i++) glDisableVertexAttribArray(i);
        glUseProgram(0);
        for (int i = 2; i >= 0; i--) { glActiveTexture(GL_TEXTURE0 + (unsigned)i); glBindTexture(GL_TEXTURE_2D, 0); }
        unsigned e = glGetError();
        if (e) LOGW("test", "OpenGL says %#x", e);
    } else LOGW("test", "not enough for the test: %s%s%s", px && small && c ? "" : "memory ", ours ? "" : "our effect ", was ? "" : "the game's effect");
    if (was) glDeleteProgram(was);
    if (ours) glDeleteProgram(ours);
    if (smooth) glDeleteProgram(smooth);
    free(px); free(small); free(c);
    return good;
}
// ---- the sky behind the ground (src/game/behind.c) -----------------------------------------------------------------------
// Ground on the left half; then, with a depth range that has no depth, a sky over all of it and half a cloud over that; then something in front.
// All of it in one go, as a picture of the game: at glFinish() a Vita forgets the depths of what was drawn (vitaGL keeps them for the length of one
// picture only). In 0.11.4 there was one after each of these, so the test failed on every real Vita, and the sky was painted the old way.
static void full(int n, float x0, float x1, float z) {
    static float at[4][4][4];                    // each has its own, as long as the picture is not finished
    const float c[4][4] = { { x0, -1, z, 1 }, { x1, -1, z, 1 }, { x0, 1, z, 1 }, { x1, 1, z, 1 } };
    memcpy(at[n], c, sizeof c);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, at[n]);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
static bool near_to(const uint8_t *p, int r, int g, int b) { return abs(p[0] - r) < 12 && abs(p[1] - g) < 12 && abs(p[2] - b) < 12; }
static bool sky(const Measure *m) {
    const unsigned p = m->link("attribute vec4 position;\nuniform mat4 mvp_matrix;\nvoid main() { gl_Position = mvp_matrix * position; }\n", "precision mediump float;\nuniform vec4 tint;\nvoid main() { gl_FragColor = tint; }\n");
    if (!p) { LOGW("test", "no effect for the sky test"); return false; }
    glUseProgram(p);
    glUniformMatrix4fv(glGetUniformLocation(p, "mvp_matrix"), 1, GL_FALSE, g_plain);
    const int tint = glGetUniformLocation(p, "tint");
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glViewport(0, 0, W, H);
    glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDepthFunc(GL_LESS);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glClearColor(1, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUniform4f(tint, 0.8f, 0, 0, 1); full(0, -1, 0, 0.997f);
    glDepthRangef(MEASURE_FAR, MEASURE_FAR); glDepthFunc(GL_LEQUAL);
    glUniform4f(tint, 0, 0.8f, 0, 1); full(1, -1, 1, 0.5f);
    glEnable(GL_BLEND);
    glUniform4f(tint, 0, 0, 0.4f, 0.5f); full(2, -1, 1, -0.5f);
    glDisable(GL_BLEND);
    glDepthRangef(0, 1); glDepthFunc(GL_LESS);
    glUniform4f(tint, 0.8f, 0.8f, 0.8f, 1); full(3, 0.5f, 1, 0.998f);
    glFinish();
    uint8_t px[3][4];
    for (int i = 0; i < 3; i++) glReadPixels(i == 0 ? 200 : i == 1 ? 600 : 850, 272, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[i]);
    const bool good = near_to(px[0], 204, 0, 0) && near_to(px[1], 0, 102, 102) && near_to(px[2], 204, 204, 204);
    glDisable(GL_DEPTH_TEST); glBlendFunc(GL_ONE, GL_ZERO); glClearColor(0, 0, 0, 0);
    glDisableVertexAttribArray(0);
    glUseProgram(0);
    glDeleteProgram(p);
    LOGI("test", "sky behind the ground: %d,%d,%d | %d,%d,%d | %d,%d,%d: %s", px[0][0], px[0][1], px[0][2], px[1][0], px[1][1], px[1][2], px[2][0], px[2][1], px[2][2], good ? "right" : "WRONG, the sky is painted first");
    return good;
}
bool gfx_measure_sky(const Measure *m) { return sky(m); }

bool gfx_measure(const char *folder, const Measure *m) {
    char path[300], line[80] = "";
    snprintf(path, sizeof path, "%s/measured.txt", folder);
    FILE *f = fopen(path, "rb");
    if (f) { if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f); }
    line[strcspn(line, "\r\n")] = 0;
    if (!strcmp(line, VERSION " turned")) { LOGI("test", "measured before: pictures in the chip's own order"); return true; }
    if (!strncmp(line, VERSION " ", 2)) { LOGI("test", "measured before: %s", line + 2); return false; }
    f = fopen(path, "wb");                       // first the bad news: if the app stops in the middle of it, the test is not done again
    if (!f || fputs(VERSION " stopped\r\n", f) < 0) { if (f) fclose(f); return false; }
    fclose(f);
    const uint64_t t = plat_ms();
    const bool turned = measure(m);
    f = fopen(path, "wb");
    if (f) { fputs(turned ? VERSION " turned\r\n" : VERSION " as they are\r\n", f); fclose(f); }
    LOGI("test", "that took %u ms, only once", (unsigned)(plat_ms() - t));
    return turned;
}
