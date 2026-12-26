// The box around a message is a picture of 560 x 102 that is stretched to the size it needs. The iOS layer does that in software, point by
// point and twice for each message: half of the half second in which the game stood still whenever the tutorial had something to say.
// All columns of that picture are the same except those at its two edges. So it is drawn 16 columns wide here, by the same function, and
// the column in the middle is repeated. BH_STRETCH=1 on the bench has it drawn the old way as well and compares.
#include "stretch.h"
#include "objc.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DRAW 0x263d8c                            // -[UIStretchableImage drawInRect:blendMode:alpha:]
#define STRIP 16
#define EDGE 6                                   // columns at each side that are taken as they are; the picture's own edge has 2 or 4
#define SFP __attribute__((pcs("aapcs")))
typedef void Draw(void *, void *, uint32_t, uint32_t, uint32_t, uint32_t, int, uint32_t);                   // the numbers are bits of floats
static Draw *g_draw;
static size_t (*g_image_w)(void *), (*g_image_h)(void *), (*g_w)(void *), (*g_h)(void *), (*g_row)(void *);
static void *(*g_data)(void *), *(*g_context)(void);
static SFP void (*g_begin)(float, float);
static void (*g_end)(void);
static const int *g_insets;

// The narrow one at that height; the last few are kept, as every message draws its box twice and there are only some sizes. NULL: something shines through it.
static const uint32_t *strip_of(void *picture, void *cmd, size_t height) {
    static struct { void *picture; size_t height; uint32_t *px; } kept[8];
    static unsigned next;
    for (int i = 0; i < 8; i++) if (kept[i].px && kept[i].picture == picture && kept[i].height == height) return kept[i].px;
    uint32_t *px = malloc(height * STRIP * 4);
    void *before = g_context();
    if (!px) return NULL;
    g_begin(STRIP, (float)height);
    void *strip = g_context();
    const uint8_t *from = strip && strip != before ? g_data(strip) : NULL;
    bool ok = from && g_w(strip) == STRIP && g_h(strip) == height;
    if (ok) {
        g_draw(picture, cmd, 0, 0, bits(STRIP), bits((float)height), 0, bits(1));
        for (size_t r = 0; r < height; r++) {
            memcpy(px + r * STRIP, from + r * g_row(strip), STRIP * 4);
            ok = ok && px[r * STRIP] >> 24 == 255 && px[r * STRIP + STRIP / 2] >> 24 == 255;                 // then what was there before does not matter
        }
    }
    if (strip && strip != before) g_end();
    if (!ok) { free(px); return NULL; }
    const unsigned at = next++ % 8;
    if (kept[at].px) { SEND(kept[at].picture, "release"); free(kept[at].px); }
    kept[at].picture = SEND(picture, "retain"); kept[at].height = height;
    return kept[at].px = px;
}
static bool quickly(void *self, void *cmd, uint32_t x, uint32_t y, uint32_t w, uint32_t h, int blend, uint32_t alpha) {
    void *image = SEND(self, "CGImage"), *to = g_context();
    const float *in = &AT(float, self, g_insets);
    if (!image || !to || g_image_w(image) != 560 || g_image_h(image) != 102 || in[0] != 2 || in[1] != 2 || in[2] != 2 || in[3] != 2 || blend || alpha != bits(1) || x || y) return false;
    const size_t width = g_w(to), height = g_h(to), row = g_row(to);
    uint8_t *px = g_data(to);
    if (!px || w != bits((float)width) || h != bits((float)height) || row < width * 4 || width < 4 * STRIP) return false;                      // it fills a picture of its own
    const uint32_t *from = strip_of(self, cmd, height);
    if (!from) return false;
    for (size_t r = 0; r < height; r++, from += STRIP) {
        uint32_t *q = (uint32_t *)(void *)(px + r * row);
        memcpy(q, from, EDGE * 4);
        for (size_t k = EDGE; k < width - EDGE; k++) q[k] = from[STRIP / 2];
        memcpy(q + width - EDGE, from + STRIP - EDGE, EDGE * 4);
    }
    return true;
}
static void draw(void *self, void *cmd, uint32_t x, uint32_t y, uint32_t w, uint32_t h, int blend, uint32_t alpha) {
    static int check = -1;
    if (check < 0) check = plat_is_bench() && getenv("BH_STRETCH") ? atoi(getenv("BH_STRETCH")) : 0;
    const uint64_t t = plat_us();
    const bool done = check != 2 && quickly(self, cmd, x, y, w, h, blend, alpha);
    if (!done) g_draw(self, cmd, x, y, w, h, blend, alpha);
    if (check != 1) return;
    const unsigned us = (unsigned)(plat_us() - t);
    void *to = g_context();
    const size_t bytes = g_row(to) * g_h(to);
    uint8_t *px = g_data(to), *ours = done ? malloc(bytes) : NULL;
    size_t bad = 0;
    if (ours) {
        memcpy(ours, px, bytes);
        g_draw(self, cmd, x, y, w, h, blend, alpha);
        for (size_t i = 0; i < bytes; i++) bad += ours[i] != px[i];
        free(ours);
    }
    printf("BH_STRETCH: %zu x %zu, %s, %u us; %zu bytes different\n", g_w(to), g_h(to), done ? "quickly" : "the old way", us, bad);
}
void stretch_setup(uintptr_t app) {
    const struct { const char *name; void *at; } wanted[] = { { "CGImageGetWidth", &g_image_w }, { "CGImageGetHeight", &g_image_h }, { "CGBitmapContextGetWidth", &g_w }, { "CGBitmapContextGetHeight", &g_h }, { "CGBitmapContextGetBytesPerRow", &g_row },
        { "CGBitmapContextGetData", &g_data }, { "UIGraphicsGetCurrentContext", &g_context }, { "UIGraphicsBeginImageContext", &g_begin }, { "UIGraphicsEndImageContext", &g_end } };
    bool ok = (g_insets = objc_field("UIStretchableImage", "_edgeInsets")) != NULL && *(const uint32_t *)(app + DRAW) >> 16 == 0xe92d;
    for (size_t i = 0; i < sizeof wanted / sizeof *wanted; i++) ok = (*(void **)wanted[i].at = so_symbol_any(wanted[i].name)) != NULL && ok;
    if (ok) *(void **)&g_draw = so_hook_arm_keep(app + DRAW, (void *)draw); else LOGW("stretch", "messages are drawn as before");
}
