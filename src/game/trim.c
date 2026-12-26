// See trim.h.
#include "trim.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <stdbool.h>
#include <stdlib.h>

#define WORTH (128u * 1024)                      // bytes that are saved, at least
static size_t (*g_width)(const void *), (*g_height)(const void *);
static bool g_plain;                             // a picture without smaller copies of itself is being made: those copies do need powers of two
static unsigned g_saved_kb, g_count;

static void *(*g_init)(void *, void *, void *, int, int, int, int);
static void *init(void *self, void *cmd, void *image, int turned, int fit, int format, int copies) {       // -[CPTexture2D initWithCGImage:orientation:sizeToFit:pixelFormat:mipmap:]
    g_plain = !(copies & 0xff) && !(fit & 0xff);
    self = g_init(self, cmd, image, turned, fit, format, copies);
    g_plain = false;
    return self;
}
static unsigned round_up(unsigned n) { unsigned p = 1; while (p < n) p *= 2; return p; }
static void *(*g_load)(void *, void *, void *, int, int, int, void *, void *, void *, void *, void *, int);
static void *load(void *self, void *cmd, void *image, int turned, int fit, int format, void *context, void *width, void *height, void *size, void *kind, int powers) {     // +loadDataFromImage: ...
    if (g_plain && image && powers) {
        const unsigned w = (unsigned)g_width(image), h = (unsigned)g_height(image), all = round_up(w) * round_up(h);
        if (w <= 2048 && h <= 2048 && all > w * h && (all - w * h) * 4 >= WORTH) {
            powers = 0;
            g_saved_kb += (all - w * h) / 256;
            LOGD("trim", "%u x %u stays that size; %u KB less for %u pictures so far", w, h, g_saved_kb, ++g_count);
        }
    }
    return g_load(self, cmd, image, turned, fit, format, context, width, height, size, kind, powers);
}
bool g_trim_off;
void trim_setup(uintptr_t app) {
    if (g_trim_off) { LOGI("trim", "off, by settings.txt"); return; }
    if (plat_is_bench() && getenv("BH_NOTRIM")) return;
    static const struct { uint32_t at, is; } know[] = { { 0x9ac91c, 0xe92d4df0u }, { 0x9ac950, 0xe3a00000u }, { 0x9ac988, 0xe585601cu }, { 0x9ab464, 0xe92d4df0u }, { 0x9abd0c, 0xe15b04ddu } };
    int missing = 0;
    for (unsigned i = 0; i < sizeof know / sizeof *know; i++) if (*(const uint32_t *)(app + know[i].at) != know[i].is) { missing++; LOGW("trim", "%#x is %08x", (unsigned)know[i].at, (unsigned)*(const uint32_t *)(app + know[i].at)); }
    *(void **)&g_width = so_symbol_any("CGImageGetWidth"); *(void **)&g_height = so_symbol_any("CGImageGetHeight");
    if (missing || !g_width || !g_height) { LOGW("trim", "not the code expected; pictures stay as large as they were"); return; }
    *(void **)&g_init = so_hook_arm_keep(app + 0x9ac91c, (void *)init);
    *(void **)&g_load = so_hook_arm_keep(app + 0x9ab464, (void *)load);
}
