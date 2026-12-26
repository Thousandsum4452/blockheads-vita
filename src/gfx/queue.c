// See queue.h.
#include "queue.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef RING
#define RING (1u << 20)                          // a power of two: the counters start over after 4 GB. Not larger: it has to stay in the processor's cache (2 MB for all)
#endif
#define AT_ONCE (RING / 4)                       // more than this in one call: no copy, the game waits
#define TELL 24576                               // bytes written before the other thread is woken: waking it costs too
#define WORDS 9
typedef void Call(void);
// One entry: a function and its words, or (fn NULL) only bytes that a later one points to, or the end of the ring is left empty.
typedef struct { uint32_t size; uint16_t n, last; Call *fn; GqWord a[]; } Entry;          // last: what was kept before it is not needed after it

static uint8_t *g_ring;
static uint32_t g_w, g_told, g_done, g_free;     // bytes since the start: written; told to the other thread; done; no longer needed
static pthread_t g_thread;
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_more = PTHREAD_COND_INITIALIZER, g_less = PTHREAD_COND_INITIALIZER;
static bool g_on, g_sleeps;                      // g_sleeps: the other thread
static bool (*g_waits)(uint32_t);                // what the game's thread waits for, or NULL
static uint32_t g_waits_x;
static uint32_t g_shown, g_wanted;               // pictures
static QueueUse g_use;
static unsigned g_busy, g_last_busy;
static uint64_t g_since;                         // the other thread has been working since then
bool gq_on(void) { return g_on; }

static void run(Call *fn, uint32_t n, const GqWord *a) {
    typedef GqWord W;
    switch (n) {
    case 0: fn(); break;
    case 1: ((void (*)(W))fn)(a[0]); break;
    case 2: ((void (*)(W, W))fn)(a[0], a[1]); break;
    case 3: ((void (*)(W, W, W))fn)(a[0], a[1], a[2]); break;
    case 4: ((void (*)(W, W, W, W))fn)(a[0], a[1], a[2], a[3]); break;
    case 5: ((void (*)(W, W, W, W, W))fn)(a[0], a[1], a[2], a[3], a[4]); break;
    case 6: ((void (*)(W, W, W, W, W, W))fn)(a[0], a[1], a[2], a[3], a[4], a[5]); break;
    default: ((void (*)(W, W, W, W, W, W, W, W, W))fn)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8]); break;
    }
}

// ---- the bench, BH_QUEUE_CHECK=1: a sum over every entry when it is written, when it is reached, and for copies once more when they were used --
static int g_check = -1;
static struct { const uint8_t *p; uint32_t n, sum; } g_kept[64];
static int g_nkept;
static unsigned long g_checked, g_wrong, g_foreign;
static pthread_t g_owner;
static uint32_t sum_entry(const Entry *e) { uint32_t h = 2166136261u; const uint8_t *p = (const uint8_t *)e + 8; for (uint32_t i = 8; i < e->size; i += 4, p += 4) { uint32_t w; memcpy(&w, p, 4); h = (h ^ w) * 16777619u; } return h; }
static uint32_t g_sums[4096], g_sum_w, g_sum_r;  // of the entries on the way
static void check_written(const Entry *e) { if (!pthread_equal(pthread_self(), g_owner)) g_foreign++; while (g_sum_w - __atomic_load_n(&g_sum_r, __ATOMIC_ACQUIRE) >= 4096) { __atomic_store_n(&g_told, g_w, __ATOMIC_SEQ_CST); pthread_mutex_lock(&g_m); pthread_cond_signal(&g_more); pthread_mutex_unlock(&g_m); plat_yield(); } g_sums[g_sum_w & 4095] = sum_entry(e); __atomic_store_n(&g_sum_w, g_sum_w + 1, __ATOMIC_RELEASE); }
static void check_reached(const Entry *e) {
    const uint32_t sum = sum_entry(e);
    g_checked++;
    if (sum != g_sums[g_sum_r & 4095]) g_wrong++;
    __atomic_store_n(&g_sum_r, g_sum_r + 1, __ATOMIC_RELEASE);
    if (!e->fn && g_nkept < 64) { g_kept[g_nkept].p = (const uint8_t *)e; g_kept[g_nkept].n = e->size; g_kept[g_nkept++].sum = sum; }
}
static void check_used(void) { for (int i = 0; i < g_nkept; i++) if (sum_entry((const Entry *)(const void *)g_kept[i].p) != g_kept[i].sum) g_wrong++; g_nkept = 0; }
bool gq_inside(const void *p);
bool gq_inside(const void *p) { return (uintptr_t)p - (uintptr_t)g_ring < RING; }

// ---- the other thread -------------------------------------------------------------------------------------------------
// Both sides first write what they did and then look whether the other one sleeps, in one order for all (SEQ_CST): one of the two always sees it.
static void *drawer(void *first) {
    if (first) ((void (*)(void))first)();
    uint32_t r = 0, kept = 0;                    // kept: bytes before r that a later call still points to
    g_since = plat_us();
    for (;;) {
        if (r == __atomic_load_n(&g_told, __ATOMIC_ACQUIRE)) {
            g_busy += (unsigned)(plat_us() - g_since);
            pthread_mutex_lock(&g_m);
            __atomic_store_n(&g_done, r, __ATOMIC_SEQ_CST);
            __atomic_store_n(&g_sleeps, true, __ATOMIC_SEQ_CST);
            if (g_waits) pthread_cond_signal(&g_less);
            while (__atomic_load_n(&g_told, __ATOMIC_SEQ_CST) == r) pthread_cond_wait(&g_more, &g_m);
            __atomic_store_n(&g_sleeps, false, __ATOMIC_SEQ_CST);
            pthread_mutex_unlock(&g_m);
            g_since = plat_us();
            continue;
        }
        const Entry *e = (const Entry *)(const void *)(g_ring + r % RING);
        const uint32_t size = e->size;
        if (g_check > 0) check_reached(e);
        if (e->fn) run(e->fn, e->n, e->a);
        if (g_check > 0 && e->fn && e->last) check_used();
        // Only copies for a draw that is still to come are kept (and what lies after them). Calls alone are free at once: until 0.10.2 they waited for a draw as well,
        // and 60,000 calls without one (a world that is left, many pictures given back) filled the ring: both sides waited for each other for ever.
        kept = e->fn && e->last ? 0 : kept || (!e->fn && e->n) ? kept + size : 0;
        r += size;
        __atomic_store_n(&g_free, r - kept, __ATOMIC_RELEASE);
        __atomic_store_n(&g_done, r, __ATOMIC_SEQ_CST);
        bool (*is)(uint32_t) = __atomic_load_n(&g_waits, __ATOMIC_SEQ_CST);
        if (is) { pthread_mutex_lock(&g_m); if (g_waits && g_waits(g_waits_x)) pthread_cond_signal(&g_less); pthread_mutex_unlock(&g_m); }
    }
    return NULL;
}
static void shown(GqWord show) {                 // an entry like the others
    const uint64_t t = plat_us();
    g_busy += (unsigned)(t - g_since);
    __atomic_store_n(&g_last_busy, g_busy, __ATOMIC_RELAXED);
    g_use.busy_us += g_busy; g_use.pictures++;
    g_busy = 0;
    ((void (*)(void))(uintptr_t)show)();         // nearly all of it is waiting for the screen or the graphics chip
    g_since = plat_us();
    __atomic_add_fetch(&g_shown, 1, __ATOMIC_SEQ_CST);
}

// ---- the game's thread --------------------------------------------------------------------------------------------------
static void tell(void) {
    if (g_told == g_w) return;
    __atomic_store_n(&g_told, g_w, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&g_sleeps, __ATOMIC_SEQ_CST)) { pthread_mutex_lock(&g_m); pthread_cond_signal(&g_more); pthread_mutex_unlock(&g_m); }
}
static uint32_t g_free_seen;                     // what the game's side last read of it: looked at again only when that is not enough
static bool room_for(uint32_t end) { return end - (g_free_seen = __atomic_load_n(&g_free, __ATOMIC_SEQ_CST)) <= RING; }
static inline bool room_seen(uint32_t end) { return __builtin_expect(end - g_free_seen <= RING, 1) || room_for(end); }
static bool all_done(uint32_t at) { return (int32_t)(__atomic_load_n(&g_done, __ATOMIC_SEQ_CST) - at) >= 0; }
static bool one_left(uint32_t n) { return __atomic_load_n(&g_shown, __ATOMIC_SEQ_CST) + 1 >= n; }
static void until(bool (*is)(uint32_t), uint32_t x) {
    tell();
    for (int i = 0; i < 100; i++) if (is(x)) return;
    pthread_mutex_lock(&g_m);
    g_waits_x = x;
    __atomic_store_n(&g_waits, is, __ATOMIC_SEQ_CST);
    while (!is(x)) pthread_cond_wait(&g_less, &g_m);
    __atomic_store_n(&g_waits, NULL, __ATOMIC_SEQ_CST);
    pthread_mutex_unlock(&g_m);
}
static inline Entry *entry(uint32_t bytes) {            // so many after the Entry itself
    const uint32_t size = ((uint32_t)sizeof(Entry) + bytes + 15) & ~15u;   // data begins at a multiple of 16, see gq_keep()
    const uint32_t left = RING - g_w % RING;
    if (size > left) {
        if (!room_seen(g_w + left)) until(room_for, g_w + left);
        *(Entry *)(void *)(g_ring + g_w % RING) = (Entry){ .size = left };
        if (g_check > 0) check_written((const Entry *)(const void *)(g_ring + g_w % RING));
        g_w += left;
    }
    if (!room_seen(g_w + size)) until(room_for, g_w + size);
    Entry *e = (Entry *)(void *)(g_ring + g_w % RING);
    e->size = size;
    if (g_check > 0) memset((uint8_t *)e + 4, 0, size - 4);
    return e;
}
static uint32_t g_pending;                       // bytes copied for a draw that is not written yet: they stay in the ring until it is done, so they may never fill it
static inline void written(const Entry *e) { if (g_check > 0) check_written(e); g_w += e->size; if (g_w - g_told >= TELL) tell(); }
static void post(void *fn, int n, const GqWord *a, bool last) {
    if (!g_on) { run((Call *)fn, (uint32_t)n, a); return; }
    Entry *e = entry((uint32_t)n * 4);
    e->fn = (Call *)fn; e->n = (uint16_t)n; e->last = last;
    for (int i = 0; i < n; i++) e->a[i] = a[i];
    written(e);
}
void gq_post(void *fn, int n, const GqWord *a) { post(fn, n, a, false); }
void gq_draw(void *fn, int n, const GqWord *a) { post(fn, n, a, true); g_pending = 0; }
const void *gq_keep(const void *p, size_t n) {
    if (!g_on) return p;
    if (n + g_pending > AT_ONCE * 2 || n > AT_ONCE) return NULL;
    Entry *e = entry((uint32_t)n + 4);           // 12 bytes of Entry and 4 make 16
    e->fn = NULL;
    e->n = 1;                                    // a copy; the empty end of the ring has 0
    void *to = (uint8_t *)e + 16;
    if (g_check > 0) {                           // all of it there?
        extern int pipe(int *); extern int write(int, const void *, size_t), read(int, void *, size_t);
        static int ends[2]; static int said;
        if (!ends[1]) pipe(ends);
        for (uintptr_t q = (uintptr_t)p; q < (uintptr_t)p + n; q = (q | 4095) + 1) { char c; if (write(ends[1], (void *)q, 1) == 1) read(ends[0], &c, 1); else if (said++ < 20) printf("QUEUE: %zu bytes of %p, no memory from %#x on; asked by %p\n", n, p, (unsigned)q, __builtin_return_address(0)); }
    }
    memcpy(to, p, n);
    if (g_check > 0) check_written(e);
    g_pending += e->size;
    g_w += e->size;                              // not told: nothing to do for it alone
    return to;
}
typedef struct { Call *fn; GqWord a[WORDS], result; void (*what)(void *); void *arg; } Ask;
static void answer(GqWord ask) {
    Ask *q = (Ask *)(uintptr_t)ask;
    if (q->what) { q->what(q->arg); return; }
    typedef GqWord W;
    const W *a = q->a;
    q->result = ((W (*)(W, W, W, W, W, W, W, W, W))q->fn)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8]);
}
static void ask(Ask *q) {
    gq_post((void *)answer, 1, (const GqWord[]){ (GqWord)(uintptr_t)q });
    g_use.asked++;
    until(all_done, g_w);
}
void gq_call(void (*what)(void *), void *arg) { if (!g_on) what(arg); else ask(&(Ask){ .what = what, .arg = arg }); }
void gq_wait(void) { if (g_on) until(all_done, g_w); }
void gq_data(void *fn, int n, const GqWord *a, int at, const void *p, size_t bytes) {
    if (!g_on || !p) { gq_post(fn, n, a); return; }
    const bool alone = !g_pending;               // nothing waits for a draw: these bytes are free again after this call
    const void *q = gq_keep(p, bytes);
    if (!q) { Ask k = { .fn = (Call *)fn }; memcpy(k.a, a, (size_t)n * 4); ask(&k); return; }
    GqWord b[WORDS];
    memcpy(b, a, (size_t)n * 4);
    b[at] = (GqWord)(uintptr_t)q;
    post(fn, n, b, alone);
    if (alone) g_pending = 0;
}
void glGenBuffers(int, unsigned *); void glGenTextures(int, unsigned *);
typedef struct { bool texture; int n; unsigned *to; } Gen;
static void gen(void *arg) { const Gen *g = arg; if (g->texture) glGenTextures(g->n, g->to); else glGenBuffers(g->n, g->to); }
void gq_gen(bool texture, int n, unsigned *to) { // numbers for buffers are asked for 32 at a time: still.c makes many, in the middle of a picture
    static unsigned store[32];
    static int have;
    if (!g_on || texture || n != 1) { gq_call(gen, &(Gen){ texture, n, to }); return; }
    if (!have) { gq_call(gen, &(Gen){ false, 32, store }); have = 32; }
    *to = store[--have];
}
void gq_swap(void (*show)(void)) {
    if (!g_on) { show(); return; }
    gq_post((void *)shown, 1, (const GqWord[]){ (GqWord)(uintptr_t)show });
    g_wanted++;
    const uint64_t t = plat_us();
    until(one_left, g_wanted);
    g_use.waited_us += (unsigned)(plat_us() - t);
}
QueueUse gq_use(void) { QueueUse u = g_use; g_use = (QueueUse){ 0 }; return u; }
unsigned gq_busy_us(void) { return __atomic_load_n(&g_last_busy, __ATOMIC_RELAXED); }

// ---- the game's own calls ------------------------------------------------------------------------------------------------
// How each of them is written down: its number of words; then for those with a list, which word points to it and how long it is. Everything
// else is asked: done on the other thread, and the game waits.
enum { LIST_NONE, LIST_WORDS, LIST_BYTES, LIST_PIXELS };                   // words: a[count] * each * 4 bytes; bytes: a[count]
typedef struct { const char *name; uint8_t n, list, at, count, each; } Kind;
static const Kind g_kinds[] = {
    { "glActiveTexture", 1, 0, 0, 0, 0 }, { "glAttachShader", 2, 0, 0, 0, 0 }, { "glBindFramebuffer", 2, 0, 0, 0, 0 }, { "glBindFramebufferOES", 2, 0, 0, 0, 0 },
    { "glBindRenderbuffer", 2, 0, 0, 0, 0 }, { "glBindRenderbufferOES", 2, 0, 0, 0, 0 }, { "glBlendEquation", 1, 0, 0, 0, 0 }, { "glBlendEquationSeparate", 2, 0, 0, 0, 0 },
    { "glClear", 1, 0, 0, 0, 0 }, { "glClearColor", 4, 0, 0, 0, 0 }, { "glClearDepthf", 1, 0, 0, 0, 0 }, { "glClearStencil", 1, 0, 0, 0, 0 }, { "glCullFace", 1, 0, 0, 0, 0 },
    { "glDeleteProgram", 1, 0, 0, 0, 0 }, { "glDeleteShader", 1, 0, 0, 0, 0 }, { "glDepthFunc", 1, 0, 0, 0, 0 }, { "glDepthMask", 1, 0, 0, 0, 0 }, { "glDepthRangef", 2, 0, 0, 0, 0 },
    { "glFlush", 0, 0, 0, 0, 0 }, { "glFrontFace", 1, 0, 0, 0, 0 }, { "glGenerateMipmap", 1, 0, 0, 0, 0 }, { "glGenerateMipmapOES", 1, 0, 0, 0, 0 }, { "glHint", 2, 0, 0, 0, 0 },
    { "glLineWidth", 1, 0, 0, 0, 0 }, { "glPixelStorei", 2, 0, 0, 0, 0 }, { "glPolygonOffset", 2, 0, 0, 0, 0 }, { "glScissor", 4, 0, 0, 0, 0 },
    { "glStencilFunc", 3, 0, 0, 0, 0 }, { "glStencilMask", 1, 0, 0, 0, 0 }, { "glStencilOp", 3, 0, 0, 0, 0 }, { "glTexParameterf", 3, 0, 0, 0, 0 }, { "glTexParameteri", 3, 0, 0, 0, 0 },
    { "glUniform1f", 2, 0, 0, 0, 0 }, { "glUniform2f", 3, 0, 0, 0, 0 }, { "glUniform3f", 4, 0, 0, 0, 0 }, { "glUniform4f", 5, 0, 0, 0, 0 },
    { "glUniform1i", 2, 0, 0, 0, 0 }, { "glUniform2i", 3, 0, 0, 0, 0 }, { "glUniform3i", 4, 0, 0, 0, 0 }, { "glUniform4i", 5, 0, 0, 0, 0 }, { "glViewport", 4, 0, 0, 0, 0 },
    { "glUniform1fv", 3, LIST_WORDS, 2, 1, 1 }, { "glUniform2fv", 3, LIST_WORDS, 2, 1, 2 }, { "glUniform3fv", 3, LIST_WORDS, 2, 1, 3 }, { "glUniform4fv", 3, LIST_WORDS, 2, 1, 4 },
    { "glUniform1iv", 3, LIST_WORDS, 2, 1, 1 }, { "glUniformMatrix2fv", 4, LIST_WORDS, 3, 1, 4 }, { "glUniformMatrix3fv", 4, LIST_WORDS, 3, 1, 9 }, { "glUniformMatrix4fv", 4, LIST_WORDS, 3, 1, 16 },
    { "glBufferData", 4, LIST_BYTES, 2, 1, 1 }, { "glBufferSubData", 4, LIST_BYTES, 3, 2, 1 },
    { "glTexImage2D", 9, LIST_PIXELS, 8, 3, 0 }, { "glTexSubImage2D", 9, LIST_PIXELS, 8, 4, 0 },
};
static struct { void *fn; const char *name; const Kind *kind; unsigned asked; } g_calls[160];
static int g_ncalls;
static GqWord go(int i, GqWord *a) {
    Call *fn = (Call *)g_calls[i].fn;
    const Kind *k = g_calls[i].kind;
    typedef GqWord W;
    if (!g_on) return ((W (*)(W, W, W, W, W, W, W, W, W))fn)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8]);
    if (k && !k->list) { gq_post((void *)fn, k->n, a); return 0; }
    if (k && (k->list != LIST_PIXELS || (a[6] == 0x1908 && a[7] == 0x1401))) {                  // pictures: only RGBA with 8 bits; others are asked
        const size_t bytes = k->list == LIST_WORDS ? (size_t)a[k->count] * k->each * 4 : k->list == LIST_BYTES ? a[k->count] : (size_t)a[k->count] * a[k->count + 1] * 4;
        gq_data((void *)fn, k->n, a, k->at, (const void *)(uintptr_t)a[k->at], bytes);
        return 0;
    }
    g_calls[i].asked++;
    Ask q = { .fn = fn };
    memcpy(q.a, a, sizeof q.a);
    ask(&q);
    return q.result;
}
// The game may pass fewer words than nine: the rest is whatever its stack holds, and nobody looks at it. Floats come in the same registers as numbers.
#define THUNK(i) static GqWord thunk_##i(GqWord a, GqWord b, GqWord c, GqWord d, GqWord e, GqWord f, GqWord g, GqWord h, GqWord k) { return go(0x##i - 0x100, (GqWord[]){ a, b, c, d, e, f, g, h, k }); }
#define ROW(M, r) M(r##0) M(r##1) M(r##2) M(r##3) M(r##4) M(r##5) M(r##6) M(r##7) M(r##8) M(r##9) M(r##a) M(r##b) M(r##c) M(r##d) M(r##e) M(r##f)
#define ROWS(M) ROW(M, 10) ROW(M, 11) ROW(M, 12) ROW(M, 13) ROW(M, 14) ROW(M, 15) ROW(M, 16) ROW(M, 17) ROW(M, 18) ROW(M, 19)
ROWS(THUNK)
#define NAME(i) (void *)thunk_##i,
static void *const g_thunks[160] = { ROWS(NAME) };

static bool among(const char *name, const SymEntry *const *t, int n) {
    for (int i = 0; i < n; i++) for (const SymEntry *e = t[i]; e->name; e++) if (!strcmp(e->name, name) && e->addr == sym_lookup(name)) return true;
    return false;
}
void gq_setup(const SymEntry *const *tables, int n, const SymEntry *const *ours, int nours) {
    static SymEntry out[161];
    for (int i = 0; i < n; i++) for (const SymEntry *e = tables[i]; e->name; e++) {
        if (strncmp(e->name, "gl", 2) || among(e->name, ours, nours) || g_ncalls == 160) continue;
        bool twice = false;
        for (int k = 0; k < g_ncalls; k++) twice = twice || !strcmp(g_calls[k].name, e->name);
        if (twice) continue;
        g_calls[g_ncalls].name = e->name;
        g_calls[g_ncalls].fn = sym_lookup(e->name);
        for (size_t k = 0; k < sizeof g_kinds / sizeof *g_kinds; k++) if (!strcmp(g_kinds[k].name, e->name)) g_calls[g_ncalls].kind = &g_kinds[k];
        out[g_ncalls] = (SymEntry){ e->name, g_thunks[g_ncalls] };
        g_ncalls++;
    }
    sym_override_table(out);
}
void gq_report(void);
void gq_report(void) {                           // bench: what the game asks for in the middle of a picture
    printf("QUEUE asked:");
    for (int i = 0; i < g_ncalls; i++) if (g_calls[i].asked) { printf(" %s %u", g_calls[i].name, g_calls[i].asked); g_calls[i].asked = 0; }
    printf("\n");
    if (g_check > 0) printf("QUEUE checked: %lu entries, %lu wrong, %lu from another thread\n", g_checked, g_wrong, g_foreign);
}
bool gq_start(void (*first)(void)) {
    if (g_on || !g_ncalls) return g_on;
    if (!g_ring) g_ring = memalign(16, RING);
    if (plat_is_bench() && getenv("BH_QUEUE_CHECK")) g_check = 1;
    g_owner = pthread_self();
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 2 << 20);      // it may have to make an effect, and the compiler wants room
    g_on = g_ring && !pthread_create(&g_thread, &a, drawer, (void *)first);
    pthread_attr_destroy(&a);
    if (g_on) LOGI("gl", "drawing on a second processor"); else LOGW("gl", "no second thread for drawing: as before");
    return g_on;
}
