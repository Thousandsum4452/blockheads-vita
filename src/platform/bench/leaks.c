// Bench leak finder (tests/run_bench.sh with BH_LEAKS=1 and BH_REOPEN=SECONDS): every block remembers who asked for it, and in which round.
// After round N it lists what was made in the rounds before and is still there, most memory first.
#include "../../core/log.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void *__real_malloc(size_t); void __real_free(void *); void *__real_memalign(size_t, size_t); size_t __real_malloc_usable_size(void *);
extern void crash_where(uint32_t a, const char *what);
uintptr_t plat_stack_end(uintptr_t sp);
#define MAGIC 0x6a7d11e6u
#define DEEP 16
typedef struct Head { uint32_t stack[DEEP]; struct Head *next, *prev; void *base; uint32_t size, round, seen, pad, magic; } Head;       // 96 bytes
static Head g_all = { .next = &g_all, .prev = &g_all };
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_round;
// The game's functions keep a chain of frames in r11: the r11 of the caller, then the return address.
static void walk(uint32_t *to, uint32_t fp, uint32_t sp, void *who) {
    int n = 0;
    to[n++] = (uint32_t)(uintptr_t)who;
    const uint32_t end = sp + (256 << 10);
    while (n < DEEP && fp > sp && fp < end && !(fp & 3)) {
        const uint32_t *f = (const uint32_t *)(uintptr_t)fp;
        to[n++] = f[1];
        if (f[0] <= fp) break;
        fp = f[0];
    }
}
static void *make(size_t align, size_t n, void *who, uint32_t fp) {
    if (align < 32) align = 32;
    const size_t room = (sizeof(Head) + align - 1) / align * align;
    char *b = __real_memalign(align, n + room);
    if (!b) return NULL;
    Head *h = (Head *)(void *)(b + room) - 1;
    memset(h, 0, sizeof *h);
    walk(h->stack, fp, (uint32_t)(uintptr_t)&align, who);
    h->base = b; h->size = (uint32_t)n; h->magic = MAGIC;
    pthread_mutex_lock(&g_m);
    h->round = g_round; h->prev = &g_all; h->next = g_all.next; g_all.next->prev = h; g_all.next = h;
    pthread_mutex_unlock(&g_m);
    return h + 1;
}
static Head *head(void *p) { Head *h = (Head *)p - 1; return ((uintptr_t)p & 31) == 0 && h->magic == MAGIC ? h : NULL; }
#define WHO __builtin_return_address(0)
#define FP ({ uint32_t f; __asm__ volatile("mov %0, r11" : "=r"(f)); f; })
void *__wrap_malloc(size_t n) { uint32_t fp = FP; return make(0, n, WHO, fp); }
void *__wrap_calloc(size_t a, size_t b) { uint32_t fp = FP; void *p = make(0, a * b, WHO, fp); if (p) memset(p, 0, a * b); return p; }
void *__wrap_memalign(size_t al, size_t n) { uint32_t fp = FP; return make(al, n, WHO, fp); }
void __wrap_free(void *p) {
    if (!p) return;
    Head *h = head(p);
    if (!h) { __real_free(p); return; }          // made inside the C library
    pthread_mutex_lock(&g_m);
    h->next->prev = h->prev; h->prev->next = h->next; h->magic = 0;
    pthread_mutex_unlock(&g_m);
    __real_free(h->base);
}
size_t __wrap_malloc_usable_size(void *p) { Head *h = p ? head(p) : NULL; return !p ? 0 : h ? h->size : __real_malloc_usable_size(p); }
void *__wrap_realloc(void *p, size_t n) {
    uint32_t fp = FP;
    void *q = make(0, n, WHO, fp);
    if (p && q) { size_t o = __wrap_malloc_usable_size(p); memcpy(q, p, o < n ? o : n); __wrap_free(p); }
    return q;
}
typedef struct { uint32_t hash, bytes, n; const Head *one; } Group;
static int by_bytes(const void *a, const void *b) { uint32_t x = ((const Group *)a)->bytes, y = ((const Group *)b)->bytes; return x < y ? 1 : x > y ? -1 : 0; }
void leaks_round(int round) {
    static Group g[20000];
    const int deep = getenv("BH_LEAKS") && atoi(getenv("BH_LEAKS")) > 1 ? atoi(getenv("BH_LEAKS")) : 9;
    int n = 0;
    uint32_t all = 0, per[64] = { 0 };
    pthread_mutex_lock(&g_m);
    for (const Head *h = g_all.next; h != &g_all; h = h->next) {
        all += h->size;
        if (h->round < 64) per[h->round] += h->size;
        if (h->round < 2 || (int)h->round >= round - 1) continue;           // the first ones may be for good; the last may still be on their way out
        uint32_t x = 5381;
        for (int i = 0; i < deep; i++) x = x * 33 + h->stack[i];
        int k = 0;
        while (k < n && g[k].hash != x) k++;
        if (k == n) { if (n == 20000) continue; g[n++] = (Group){ x, 0, 0, h }; }
        g[k].bytes += h->size; g[k].n++;
    }
    qsort(g, (size_t)n, sizeof *g, by_bytes);
    printf("LEAKS after round %d: %u KB in all; by round:", round, all >> 10);
    for (int i = 0; i <= round && i < 64; i++) printf(" %u", per[i] >> 10);
    printf("; %d kinds of what was made in rounds 2 to %d\n", n, round - 2);
    fflush(stdout);
    if (round % 5 == 0) for (int k = 0; k < n && k < 40; k++) {
        LOGE("leak", "%u bytes in %u blocks", g[k].bytes, g[k].n);
        for (int i = 0; i < DEEP && g[k].one->stack[i]; i++) crash_where(g[k].one->stack[i], " ");
    }
    pthread_mutex_unlock(&g_m);
    log_flush();
    g_round = (uint32_t)round + 1;
}
