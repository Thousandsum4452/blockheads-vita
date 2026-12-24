// Android-only libraries other than libc: libjnigraphics (AndroidBitmap_*) and zlib (libz.so).
// Bitmaps are Java objects, so the fake Java side (src/jni) answers for them through a hook.
#include "bionic.h"
#include "../core/log.h"
#include <zlib.h>

BionicBitmapHook g_bionic_bitmap_hook;

typedef struct { uint32_t width, height, stride; int32_t format; uint32_t flags; } BBitmapInfo;

static int bm_get_info(void *env, void *jbitmap, BBitmapInfo *info) {
    (void)env;
    void *pixels;
    uint32_t w, h, stride;
    if (!g_bionic_bitmap_hook || !g_bionic_bitmap_hook(jbitmap, &w, &h, &stride, &pixels)) {
        LOGW("bitmap", "AndroidBitmap_getInfo on an unknown bitmap");
        return -1;                               // ANDROID_BITMAP_RESULT_BAD_PARAMETER
    }
    info->width = w;
    info->height = h;
    info->stride = stride;
    info->format = 1;                            // ANDROID_BITMAP_FORMAT_RGBA_8888
    info->flags = 0;
    return 0;
}
static int bm_lock(void *env, void *jbitmap, void **out) {
    (void)env;
    uint32_t w, h, stride;
    if (!g_bionic_bitmap_hook || !g_bionic_bitmap_hook(jbitmap, &w, &h, &stride, out)) return -1;
    return 0;
}
static int bm_unlock(void *env, void *jbitmap) { (void)env; (void)jbitmap; return 0; }

const SymEntry g_android_misc_syms[] = {
    SYM_AS("AndroidBitmap_getInfo", bm_get_info), SYM_AS("AndroidBitmap_lockPixels", bm_lock),
    SYM_AS("AndroidBitmap_unlockPixels", bm_unlock),
    SYM_END
};

const SymEntry g_zlib_syms[] = {
    SYM(crc32), SYM(deflate), SYM(deflateEnd), SYM(deflateInit2_), SYM(deflateInit_), SYM(deflateReset),
    SYM(inflate), SYM(inflateEnd), SYM(inflateInit2_), SYM(inflateInit_), SYM(inflateReset), SYM(zlibVersion),
    SYM_END
};
