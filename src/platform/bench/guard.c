// Bench memory checker (tests/run_bench.sh with BH_GUARD=1): every block the game or our code gets has a mark after it.
// All live blocks are checked every BH_GUARD-th call and at free, and the first broken one is reported with who made it.
#include "../../core/log.h"
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
void *__real_malloc(size_t); void __real_free(void *); void *__real_memalign(size_t, size_t);
#define MAGIC 0x6a7d11e5u
#define TAIL 16
typedef struct Head { struct Head *next, *prev; void *base; uint32_t size; void *who, *who2; uint32_t serial, magic; } Head;   // 32 bytes
static Head g_all = { &g_all, &g_all, NULL, 0, NULL, NULL, 0, 0 };
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_n, g_every;
extern void crash_where(uint32_t a, const char *what);

static void bad(const Head *h, const char *when) {
    const uint8_t *t = (const uint8_t *)(h + 1) + h->size;
    pthread_mutex_unlock(&g_m);
    LOGE("guard", "%s: block %p of %u bytes (nr %u) was written past its end: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x", when, (const void *)(h + 1), h->size, h->serial, t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[8], t[9], t[10], t[11], t[12], t[13], t[14], t[15]);
    crash_where((uint32_t)(uintptr_t)h->who, "  it was made by");
    crash_where((uint32_t)(uintptr_t)h->who2, "  called from");
    log_flush();
    abort();
}
static int broken(const Head *h) {
    const uint8_t *t = (const uint8_t *)(h + 1) + h->size;
    for (int i = 0; i < TAIL; i++) if (t[i] != 0xb7) return 1;
    return 0;
}
static void *make(size_t align, size_t n, void *who, void *who2) {
    if (align < 32) align = 32;
    char *b = __real_memalign(align, n + align + TAIL);
    if (!b) return NULL;
    Head *h = (Head *)(void *)(b + align) - 1;
    pthread_mutex_lock(&g_m);
    if (!g_every) { const char *e = getenv("BH_GUARD"); g_every = e && atoi(e) > 0 ? (uint32_t)atoi(e) : 1000; }
    *h = (Head){ g_all.next, &g_all, b, (uint32_t)n, who, who2, ++g_n, MAGIC };
    g_all.next->prev = h;
    g_all.next = h;
    memset((char *)(h + 1) + n, 0xb7, TAIL);
    if (g_n % g_every == 0) for (Head *k = g_all.next; k != &g_all; k = k->next) if (broken(k)) bad(k, "check");
    pthread_mutex_unlock(&g_m);
    return h + 1;
}
static Head *head(void *p) { Head *h = (Head *)p - 1; return ((uintptr_t)p & 31) == 0 && h->magic == MAGIC ? h : NULL; }
#define WHO __builtin_return_address(0)
#define WHO2 ((void *)(uintptr_t)0)
void *__wrap_malloc(size_t n) { return make(0, n, WHO, WHO2); }
void *__wrap_calloc(size_t a, size_t b) { void *p = make(0, a * b, WHO, WHO2); if (p) memset(p, 0, a * b); return p; }
void *__wrap_memalign(size_t al, size_t n) { return make(al, n, WHO, WHO2); }
void __wrap_free(void *p) {
    if (!p) return;
    Head *h = head(p);
    if (!h) { __real_free(p); return; }          // made inside the C library
    pthread_mutex_lock(&g_m);
    if (broken(h)) bad(h, "free");
    h->next->prev = h->prev;
    h->prev->next = h->next;
    h->magic = 0;
    pthread_mutex_unlock(&g_m);
    __real_free(h->base);
}
extern size_t __real_malloc_usable_size(void *);
size_t __wrap_malloc_usable_size(void *p) { Head *h = p ? head(p) : NULL; return !p ? 0 : h ? h->size : __real_malloc_usable_size(p); }
void *__wrap_realloc(void *p, size_t n) {
    void *q = make(0, n, WHO, WHO2);
    if (p && q) { size_t o = __wrap_malloc_usable_size(p); memcpy(q, p, o < n ? o : n); __wrap_free(p); }
    return q;
}
