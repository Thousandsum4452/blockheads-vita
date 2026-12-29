// The game's 25 libraries are 47 MB, and a memory card gives about 10 MB a second. In the APK they are packed, 16 MB. So one thread reads them
// from there, a few ahead, and the other unpacks them (libdeflate does over 60 MB a second on a Vita) and puts them in place.
#include "libs.h"
#include "../../libs/libdeflate/libdeflate.h"
#include "../android/vfs.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define MOST 32
#define AHEAD (12u << 20)                        // bytes read and not yet unpacked
static VfsMember g_at[MOST];
static uint8_t *g_read[MOST];
static int g_n, g_state[MOST];                   // 0 not read yet, 1 read, -1 it did not work, 2 taken
static uint32_t g_waiting;
static bool g_stop, g_running;
static pthread_t g_thread;
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_c = PTHREAD_COND_INITIALIZER;
static struct libdeflate_decompressor *g_d;
static void *reader(void *arg) {
    int fd = -1;
    (void)arg;
    for (int i = 0; i < g_n; i++) {
        const uint32_t n = g_at[i].csize;
        pthread_mutex_lock(&g_m);
        while (g_waiting && g_waiting + n > AHEAD && !g_stop) pthread_cond_wait(&g_c, &g_m);
        const bool stop = g_stop;
        g_waiting += n;
        pthread_mutex_unlock(&g_m);
        if (stop) break;
        uint8_t *b = n ? malloc(n) : NULL;
        const bool ok = b && vfs_raw(&fd, g_at[i].at, b, n);
        if (!ok) { free(b); b = NULL; }
        pthread_mutex_lock(&g_m);
        g_read[i] = b; g_state[i] = ok ? 1 : -1;
        pthread_cond_broadcast(&g_c);
        pthread_mutex_unlock(&g_m);
    }
    if (fd >= 0) close(fd);
    return NULL;
}
void libs_begin(const char *const *names, int n) {
    char full[MOST][80];
    const char *all[MOST];
    if (n > MOST) return;
    for (int i = 0; i < n; i++) { snprintf(full[i], sizeof full[i], "lib/armeabi-v7a/lib%s.so", names[i]); all[i] = full[i]; }
    if (vfs_members(all, n, g_at) != n || !(g_d = libdeflate_alloc_decompressor())) { LOGW("game", "the libraries are read from their own files"); return; }
    g_n = n;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 128 * 1024);
    g_running = pthread_create(&g_thread, &a, reader, NULL) == 0;
    pthread_attr_destroy(&a);
}
void *libs_take(int i, size_t *size) {
    if (!g_running || i >= g_n) return NULL;
    pthread_mutex_lock(&g_m);
    while (!g_state[i]) pthread_cond_wait(&g_c, &g_m);
    uint8_t *packed = g_read[i];
    const bool ok = g_state[i] == 1;
    g_read[i] = NULL; g_state[i] = 2;
    pthread_mutex_unlock(&g_m);
    const VfsMember *m = &g_at[i];
    uint8_t *made = NULL;
    size_t got = 0;
    if (ok && !m->packed && m->csize == m->size) { made = packed; packed = NULL; }
    else if (ok && (made = malloc(m->size)) && (libdeflate_deflate_decompress(g_d, packed, m->csize, made, m->size, &got) != LIBDEFLATE_SUCCESS || got != m->size)) { free(made); made = NULL; }
    free(packed);
    pthread_mutex_lock(&g_m);
    g_waiting -= m->csize;
    pthread_cond_broadcast(&g_c);
    pthread_mutex_unlock(&g_m);
    *size = made ? m->size : 0;
    return made;
}
// What the game reads next is 8 MB of tables for all languages, in one go (0.6 s). Until then there is time enough: the graphics are started first.
static void *next_file(void *unused) { (void)unused; plat_helper_thread("a file ahead"); vfs_ahead_once("/System/icu/icu.dat"); return NULL; }
void libs_end(void) {
    if (!g_running) return;
    pthread_mutex_lock(&g_m);
    g_stop = true;
    pthread_cond_broadcast(&g_c);
    pthread_mutex_unlock(&g_m);
    pthread_join(g_thread, NULL);
    for (int i = 0; i < g_n; i++) { free(g_read[i]); g_read[i] = NULL; }
    libdeflate_free_decompressor(g_d); g_d = NULL;
    g_running = false;
    pthread_attr_t a;
    pthread_t t;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 128 * 1024);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_create(&t, &a, next_file, NULL);
    pthread_attr_destroy(&a);
}
