// See photo.h.
#include "photo.h"
#include "camera.h"
#include "objc.h"
#include "../../libs/libdeflate/libdeflate.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

void glReadPixels(int, int, int, int, int, int, void *);
static struct { const uint8_t *px; int w, h; } g_last;                     // what the game read last; only good while it is at it
static char g_name[24];
static void read_pixels(int x, int y, int w, int h, int format, int type, void *to) {
    glReadPixels(x, y, w, h, format, type, to);
    if (plat_is_bench() && getenv("BH_READ")) { FILE *f = fopen(getenv("BH_READ"), "wb"); if (f) { fprintf(f, "%d %d\n", w, h); fwrite(to, 4, (size_t)w * (size_t)h, f); fclose(f); } }
    g_last.px = !x && !y && w >= 480 && format == 0x1908 && type == 0x1401 ? to : NULL;
    g_last.w = w; g_last.h = h;
}
const SymEntry g_photo_syms[] = { SYM_AS("glReadPixels", read_pixels), SYM_END };

typedef struct { uint8_t *rgb; int w, h; char path[256]; } Job;            // lines from the top, each with the byte for its filter in front
static void chunk(FILE *f, const char *kind, const uint8_t *data, uint32_t n) {
    uint8_t b[8] = { (uint8_t)(n >> 24), (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n, (uint8_t)kind[0], (uint8_t)kind[1], (uint8_t)kind[2], (uint8_t)kind[3] };
    uint32_t c = libdeflate_crc32(libdeflate_crc32(0, b + 4, 4), data, n);
    fwrite(b, 1, 8, f);
    if (n) fwrite(data, 1, n, f);
    const uint8_t e[4] = { (uint8_t)(c >> 24), (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c };
    fwrite(e, 1, 4, f);
}
static uint32_t adler(const uint8_t *p, size_t n) {
    uint32_t a = 1, b = 0;
    while (n) { size_t k = n < 5552 ? n : 5552; n -= k; while (k--) { a += *p++; b += a; } a %= 65521; b %= 65521; }
    return b << 16 | a;
}
static void *write_png(void *arg) {
    Job *j = arg;
    const size_t line = (size_t)j->w * 3 + 1, all = line * (size_t)j->h, room = libdeflate_deflate_compress_bound(NULL, all) + 16;
    struct libdeflate_compressor *c = libdeflate_alloc_compressor(4);
    uint8_t *out = malloc(room);
    FILE *f = c && out ? fopen(j->path, "wb") : NULL;
    if (f) {
        const uint32_t sum = adler(j->rgb, all);
        out[0] = 0x78; out[1] = 0x01;
        const size_t n = libdeflate_deflate_compress(c, j->rgb, all, out + 2, room - 6);
        uint8_t *e = out + 2 + n;
        e[0] = (uint8_t)(sum >> 24); e[1] = (uint8_t)(sum >> 16); e[2] = (uint8_t)(sum >> 8); e[3] = (uint8_t)sum;
        const uint8_t head[13] = { 0, 0, (uint8_t)(j->w >> 8), (uint8_t)j->w, 0, 0, (uint8_t)(j->h >> 8), (uint8_t)j->h, 8, 2, 0, 0, 0 };
        fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
        chunk(f, "IHDR", head, 13); chunk(f, "IDAT", out, (uint32_t)n + 6); chunk(f, "IEND", head, 0);
        const bool ok = !ferror(f);
        if (fclose(f) || !ok || !n) { LOGW("photo", "%s could not be written", j->path); remove(j->path); } else LOGI("photo", "%s: %dx%d, %u KB", j->path, j->w, j->h, (unsigned)(n >> 10));
    } else LOGW("photo", "%s could not be made", j->path);
    free(out); libdeflate_free_compressor(c); free(j->rgb); free(j);
    return NULL;
}
static void keep_photo(void *image, void *target, void *selector, void *context) {              // UIImageWriteToSavedPhotosAlbum
    (void)image; (void)target; (void)selector; (void)context;
    g_name[0] = 0;
    int w = 960, h = 544;
    camera_picture_size(&w, &h);                      // smaller while the graphics chip cannot keep up: then it is the top left corner that counts
    if (!g_last.px || g_last.w < w || g_last.h < h) { LOGW("photo", "nothing to keep"); return; }
    Job *j = calloc(1, sizeof *j);
    if (!j || !(j->rgb = malloc(((size_t)w * 3 + 1) * (size_t)h))) { free(j); return; }
    j->w = w; j->h = h;
    for (int y = 0; y < h; y++) {                // OpenGL counts lines from below
        const uint8_t *from = g_last.px + (size_t)(g_last.h - 1 - y) * (size_t)g_last.w * 4;
        uint8_t *to = j->rgb + ((size_t)w * 3 + 1) * (size_t)y, was[3] = { 0, 0, 0 };
        *to++ = 1;                               // each point as the difference to the one before
        for (int x = 0; x < w; x++, from += 4) for (int k = 0; k < 3; k++) { *to++ = (uint8_t)(from[k] - was[k]); was[k] = from[k]; }
    }
    g_last.px = NULL;
    snprintf(j->path, sizeof j->path, "%s/photos", plat_data_dir());
    mkdir(j->path, 0777);
    struct stat st;
    static int nr;
    do {
        snprintf(g_name, sizeof g_name, "photo-%04d.png", ++nr);
        snprintf(j->path, sizeof j->path, "%s/photos/%s", plat_data_dir(), g_name);
    } while (nr < 9999 && stat(j->path, &st) == 0);
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 128 * 1024);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &a, write_png, j)) write_png(j);
    pthread_attr_destroy(&a);
}
const char *photo_words(const char *message) {
    static char words[160];
    if (!message || !g_name[0] || strncmp(message, "The photo has been saved", 24)) return message;
    snprintf(words, sizeof words, "It is in the folder ux0:data/blockheads/photos and is called %s.", g_name);
    g_name[0] = 0;
    return words;
}
// A mistake of the game's own: after OK on any of its messages, "Photo taken!" among them, it says that a privacy setting was changed. Only
// the question about that setting goes on to there now.
#define CLICKED 0x944558                         // -[GameView alertView:clickedButtonAtIndex:]
static void (*g_clicked)(void *, void *, void *, int);
static void clicked(void *self, void *cmd, void *alert, int button) {
    static int prompt = -1;
    if (prompt < 0) prompt = objc_offset("GameView", "gdprPrompt");
    if (!prompt || *(void **)(void *)((char *)self + prompt) == alert) g_clicked(self, cmd, alert, button);
}
void photo_setup(uintptr_t app) {
    if (*(const uint32_t *)(app + CLICKED) == 0xe92d4df0u) g_clicked = (void (*)(void *, void *, void *, int))so_hook_arm_keep(app + CLICKED, (void *)clicked);
    const uintptr_t at = (uintptr_t)so_symbol_any("UIImageWriteToSavedPhotosAlbum");
    if (at && !(at & 3)) so_hook_arm(at, (void *)keep_photo); else LOGW("photo", "photos cannot be kept");
}
