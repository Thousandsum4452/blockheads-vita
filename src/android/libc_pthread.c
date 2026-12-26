// Threads and locks.
// Android's lock objects are smaller than the host's (a mutex or condition variable is 4 bytes on
// 32-bit Android), so the game's object holds a pointer to an object of ours, made on first use. A
// "static initializer" value (0, or Android's recursive/error-checking initializers) means "not made
// yet" and says which kind of mutex to make.
#include "bionic.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

_Static_assert(sizeof(pthread_t) == 4, "Android's pthread_t is 4 bytes");

// Study aid, bench only: BH_SHAKE=N makes about one in N lock calls pause for a moment, before and after taking the lock. Threads
// then meet at locks all the time instead of once in a while, as on the Vita's three real processors.
#ifdef __linux__
static void shake(void) {
    static int n = -1;
    static __thread unsigned x;
    if (__builtin_expect(n < 0, 0)) n = getenv("BH_SHAKE") ? atoi(getenv("BH_SHAKE")) : 0;
    if (!n) return;
    if (!x) x = plat_thread_id() * 2654435761u | 1;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    if (x % (unsigned)n == 0) nanosleep(&(struct timespec){ 0, 20000 + (long)(x >> 8) % 400000 }, NULL);
}
#else
#define shake() ((void)0)
#endif

#define DEFAULT_STACK (1024 * 1024)
#define MADE_MIN 0x10000u                       // values below this are initializers, not pointers

static pthread_mutex_t g_lazy = PTHREAD_MUTEX_INITIALIZER;   // guards making objects on first use

#define COUNT(w, d) do { int n_ = __atomic_add_fetch(&g_made[w], d, __ATOMIC_RELAXED); if (n_ > g_most[w]) g_most[w] = n_; } while (0)
static int g_made[3], g_most[3];                 // mutexes, condition variables, read/write locks alive now, and the most so far
void bionic_lock_counts(int now[3], int most[3]) { memcpy(now, g_made, sizeof g_made); memcpy(most, g_most, sizeof g_most); }

static int ret_code(int host_ret) { return host_ret ? bionic_errno_from_host(host_ret) : 0; }

// ---- thread attributes (Android layout, 24 bytes) -----------------------------------------------------
typedef struct {
    uint32_t flags;                              // 1 = detached
    void *stack_base;
    size_t stack_size, guard_size;
    int32_t sched_policy, sched_priority;
} BAttr;
_Static_assert(sizeof(BAttr) == 24, "bionic pthread_attr_t is 24 bytes");

static int bx_attr_init(BAttr *a) {
    memset(a, 0, sizeof *a);
    a->stack_size = DEFAULT_STACK;
    a->guard_size = 4096;
    return 0;
}
static int bx_attr_destroy(BAttr *a) { (void)a; return 0; }
static int bx_attr_setdetachstate(BAttr *a, int state) {
    if (state) a->flags |= 1; else a->flags &= ~1u;
    return 0;
}
static int bx_attr_setschedpolicy(BAttr *a, int policy) { a->sched_policy = policy; return 0; }
static int bx_attr_setschedparam(BAttr *a, const int *param) { a->sched_priority = *param; return 0; }

// ---- threads ----------------------------------------------------------------------------------------
// The game's pthread_t points to Android's own record of a thread, and libv reads the thread's number from it at offset 32 (its
// read/write locks know the writer by it). So every thread gets a record laid out like Android's; the host's thread is in it too.
#define NKEYS 256
#define THREAD_MAGIC 0x42544852u
typedef struct TlsDtor { void (*fn)(void *); void *obj; struct TlsDtor *next; } TlsDtor;
typedef struct { uint32_t gen; void *v; } KeyValue;
typedef struct Waiter { struct Waiter *next; const void *at; bool woken, made; pthread_cond_t c; } Waiter;
typedef struct BThread {
    struct BThread *next, *prev;                 // Android's list of threads; unused
    BAttr attr;
    int32_t tid;
    uint32_t magic;
    pthread_t host;
    void *(*fn)(void *);
    void *arg;
    bool ended, let_go;                          // let_go: joined or detached. Both true: the record can be used again
    bool made;                                   // by bx_create()
    void *result;
    TlsDtor *dtors;                              // C++ thread_local objects
    KeyValue *keys;
    Waiter wait;                                 // a thread waits for one thing at a time
} BThread;
_Static_assert(offsetof(BThread, attr) == 8 && offsetof(BThread, tid) == 32, "Android's pthread_internal_t");

static pthread_key_t g_self_key;                 // the only host key: the C library of the Vita searches a list for each access
static pthread_once_t g_self_once = PTHREAD_ONCE_INIT;
static bool g_self_ready;
static void self_key_init(void) { pthread_key_create(&g_self_key, NULL); __atomic_store_n(&g_self_ready, true, __ATOMIC_RELEASE); }

static BThread *thread_record(void) {
    BThread *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    t->magic = THREAD_MAGIC;
    t->attr.stack_size = DEFAULT_STACK;
    t->attr.guard_size = 4096;
    t->keys = calloc(NKEYS, sizeof(KeyValue));
    if (!t->keys) { free(t); return NULL; }
    return t;
}
static BThread *self(void) {
    if (__builtin_expect(!__atomic_load_n(&g_self_ready, __ATOMIC_ACQUIRE), 0)) pthread_once(&g_self_once, self_key_init);
    BThread *t = pthread_getspecific(g_self_key);
    if (__builtin_expect(t != NULL, 1)) return t;
    t = thread_record();                         // a thread that the game did not start: its main thread, our own
    if (!t) { LOGE("thread", "no memory for a thread"); abort(); }
    t->tid = (int32_t)(plat_thread_id() & 0x7fffffff);
    t->host = pthread_self();
    pthread_setspecific(g_self_key, t);
    return t;
}
static BThread *record_of(uint32_t t) {
    BThread *r = (BThread *)(uintptr_t)t;
    return t >= MADE_MIN && !(t & 3) && r->magic == THREAD_MAGIC ? r : NULL;
}

// ---- waiting -----------------------------------------------------------------------------------------
// The game makes over a thousand locks. The Vita's C library takes a kernel object for each, and says nothing when there are no more.
// So locks are plain memory here. Only a thread that really has to wait uses host objects: its own condition variable, and one of 64
// queues, chosen by the address waited for.
#define NQUEUES 64
static struct { pthread_mutex_t m; Waiter *first; } g_queue[NQUEUES];
static void __attribute__((constructor)) queues_init(void) { for (int i = 0; i < NQUEUES; i++) pthread_mutex_init(&g_queue[i].m, NULL); }
static int queue_of(const void *p) { return (int)(((uintptr_t)p >> 2) * 2654435761u >> 26); }

// Waits as long as *at is val, until unpark(at) picks this thread or the deadline passes. 0, or B_ETIMEDOUT.
static int park(const int *at, int val, const struct timespec *deadline) {
    Waiter *w = &self()->wait;
    int q = queue_of(at), r = 0;
    pthread_mutex_lock(&g_queue[q].m);
    if (__atomic_load_n(at, __ATOMIC_SEQ_CST) == val) {
        if (!w->made) { pthread_cond_init(&w->c, NULL); w->made = true; }
        w->at = at;
        w->woken = false;
        w->next = NULL;
        Waiter **e = &g_queue[q].first;
        while (*e) e = &(*e)->next;              // first come, first served
        *e = w;
        while (!w->woken) {
            int h = deadline ? pthread_cond_timedwait(&w->c, &g_queue[q].m, deadline) : pthread_cond_wait(&w->c, &g_queue[q].m);
            if (w->woken || !deadline || h != ETIMEDOUT) continue;
            for (e = &g_queue[q].first; *e != w;) e = &(*e)->next;
            *e = w->next;
            r = B_ETIMEDOUT;
            break;
        }
    }
    pthread_mutex_unlock(&g_queue[q].m);
    return r;
}
static void unpark(const int *at, bool all) {    // uses only the address: the lock itself may be gone by now
    int q = queue_of(at);
    pthread_mutex_lock(&g_queue[q].m);
    for (Waiter **e = &g_queue[q].first; *e;) {
        Waiter *w = *e;
        if (w->at != at) { e = &w->next; continue; }
        *e = w->next;
        w->woken = true;
        pthread_cond_signal(&w->c);
        if (!all) break;
    }
    pthread_mutex_unlock(&g_queue[q].m);
}

// ---- mutexes -------------------------------------------------------------------------------------
enum { B_MUTEX_NORMAL = 0, B_MUTEX_RECURSIVE = 1, B_MUTEX_ERRORCHECK = 2 };
typedef struct { int state /* 0 free, 1 taken, 2 taken and somebody may be waiting */, type, depth; BThread *owner; } GMutex;

static GMutex *mutex_make(int type) {
    COUNT(0, 1);
    GMutex *m = calloc(1, sizeof *m);
    if (!m) { LOGE("thread", "no memory for a lock"); abort(); }
    m->type = type;
    return m;
}
static GMutex *mutex_get(uint32_t *slot) {
    uint32_t v = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
    if (__builtin_expect(v >= MADE_MIN, 1)) return (GMutex *)(uintptr_t)v;
    pthread_mutex_lock(&g_lazy);
    v = *slot;
    if (v < MADE_MIN) {
        // Android's initializers: type in bits 14-15 (0x4000 recursive, 0x8000 error-checking)
        int type = ((v >> 14) & 3) == 1 ? B_MUTEX_RECURSIVE : ((v >> 14) & 3) == 2 ? B_MUTEX_ERRORCHECK : B_MUTEX_NORMAL;
        v = (uint32_t)(uintptr_t)mutex_make(type);
        __atomic_store_n(slot, v, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&g_lazy);
    return (GMutex *)(uintptr_t)v;
}
static void mutex_take(GMutex *m, bool waited) { // without looking at who has it; waited: leave the mark for others who wait
    int none = 0;
    if (!waited) {
        if (__atomic_compare_exchange_n(&m->state, &none, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
        for (int i = 0; i < 60; i++) {           // most locks are held for less time than going to sleep takes
            none = 0;
            if (__atomic_load_n(&m->state, __ATOMIC_RELAXED) == 0 && __atomic_compare_exchange_n(&m->state, &none, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
        }
    }
    while (__atomic_exchange_n(&m->state, 2, __ATOMIC_SEQ_CST) != 0) park(&m->state, 2, NULL);
}
static void mutex_give(GMutex *m) { if (__atomic_exchange_n(&m->state, 0, __ATOMIC_SEQ_CST) == 2) unpark(&m->state, false); }

static int bx_mutexattr_init(int *a) { *a = B_MUTEX_NORMAL; return 0; }
static int bx_mutexattr_destroy(int *a) { (void)a; return 0; }
static int bx_mutexattr_settype(int *a, int type) {
    if (type < 0 || type > 2) return B_EINVAL;
    *a = type;
    return 0;
}
static int bx_mutex_init(uint32_t *slot, const int *attr) {
    *slot = (uint32_t)(uintptr_t)mutex_make(attr ? *attr & 3 : B_MUTEX_NORMAL);
    return 0;
}
static int bx_mutex_destroy(uint32_t *slot) {
    uint32_t v = *slot;
    if (v >= MADE_MIN) { COUNT(0, -1); free((void *)(uintptr_t)v); }
    *slot = 0;
    return 0;
}
static int bx_mutex_lock(uint32_t *slot) {
    GMutex *m = mutex_get(slot);
    shake();
    if (m->type == B_MUTEX_NORMAL) { mutex_take(m, false); shake(); return 0; }
    BThread *me = self();
    if (__atomic_load_n(&m->owner, __ATOMIC_RELAXED) == me) {
        if (m->type == B_MUTEX_ERRORCHECK) return 35 /* EDEADLK */;
        m->depth++;
        return 0;
    }
    mutex_take(m, false);
    __atomic_store_n(&m->owner, me, __ATOMIC_RELAXED);
    m->depth = 1;
    shake();
    return 0;
}
static int bx_mutex_trylock(uint32_t *slot) {
    GMutex *m = mutex_get(slot);
    BThread *me = m->type == B_MUTEX_NORMAL ? NULL : self();
    if (me && m->type == B_MUTEX_RECURSIVE && __atomic_load_n(&m->owner, __ATOMIC_RELAXED) == me) { m->depth++; return 0; }
    int none = 0;
    if (!__atomic_compare_exchange_n(&m->state, &none, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return 16 /* EBUSY */;
    if (me) { __atomic_store_n(&m->owner, me, __ATOMIC_RELAXED); m->depth = 1; }
    return 0;
}
static int bx_mutex_unlock(uint32_t *slot) {
    GMutex *m = mutex_get(slot);
    if (m->type != B_MUTEX_NORMAL) {
        if (__atomic_load_n(&m->owner, __ATOMIC_RELAXED) != self()) return 1 /* EPERM */;
        if (--m->depth) return 0;
        __atomic_store_n(&m->owner, NULL, __ATOMIC_RELAXED);
    }
    mutex_give(m);
    return 0;
}

// ---- condition variables --------------------------------------------------------------------------
typedef struct { int count; } GCond;             // goes up with every signal
static GCond *cond_make(void) {
    COUNT(1, 1);
    GCond *c = calloc(1, sizeof *c);
    if (!c) { LOGE("thread", "no memory for a lock"); abort(); }
    return c;
}
static GCond *cond_get(uint32_t *slot) {
    uint32_t v = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
    if (v >= MADE_MIN) return (GCond *)(uintptr_t)v;
    pthread_mutex_lock(&g_lazy);
    v = *slot;
    if (v < MADE_MIN) {
        v = (uint32_t)(uintptr_t)cond_make();
        __atomic_store_n(slot, v, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&g_lazy);
    return (GCond *)(uintptr_t)v;
}
static int bx_cond_init(uint32_t *slot, const void *attr) { (void)attr; *slot = (uint32_t)(uintptr_t)cond_make(); return 0; }
static int bx_cond_destroy(uint32_t *slot) {
    uint32_t v = *slot;
    if (v >= MADE_MIN) { COUNT(1, -1); free((void *)(uintptr_t)v); }
    *slot = 0;
    return 0;
}
static int cond_wake(uint32_t *slot, bool all) {
    GCond *c = cond_get(slot);
    __atomic_add_fetch(&c->count, 1, __ATOMIC_SEQ_CST);
    unpark(&c->count, all);
    return 0;
}
static int bx_cond_signal(uint32_t *slot) { return cond_wake(slot, false); }
static int bx_cond_broadcast(uint32_t *slot) { return cond_wake(slot, true); }
static int cond_wait_until(uint32_t *cs, uint32_t *ms, const struct timespec *deadline) {
    GCond *c = cond_get(cs);
    GMutex *m = mutex_get(ms);
    BThread *owner = m->owner;
    int depth = m->depth, was = __atomic_load_n(&c->count, __ATOMIC_SEQ_CST);
    if (owner) { m->depth = 0; __atomic_store_n(&m->owner, NULL, __ATOMIC_RELAXED); }
    mutex_give(m);
    shake();
    int r = park(&c->count, was, deadline);
    mutex_take(m, true);
    if (owner) { __atomic_store_n(&m->owner, owner, __ATOMIC_RELAXED); m->depth = depth; }
    return r;
}
static int bx_cond_wait(uint32_t *c, uint32_t *m) { return cond_wait_until(c, m, NULL); }
int bionic_cond_wait(uint32_t *c, uint32_t *m) { return bx_cond_wait(c, m); }

// The deadline is on the game's wall clock (which the timer settings may have moved): take that shift off again to get the host's.
typedef struct { int32_t tv_sec, tv_nsec; } BTimespec;
static int bx_cond_timedwait(uint32_t *c, uint32_t *m, const BTimespec *abst) {
    if (!abst) return bx_cond_wait(c, m);        // no deadline: Android waits for ever (libv's read/write locks do this)
    int64_t ms = (int64_t)abst->tv_sec * 1000 + abst->tv_nsec / 1000000 - bionic_clock_offset_ms();
    if (ms < 0) ms = 0;
    struct timespec ts = { .tv_sec = (time_t)(ms / 1000), .tv_nsec = (long)(ms % 1000) * 1000000L };
    return cond_wait_until(c, m, &ts);
}
int bionic_cond_timedwait_ns(uint32_t *c, uint32_t *m, int64_t ns) {   // relative wait
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    if (ns < 0) ns = 0;
    ns += ts.tv_nsec;
    ts.tv_sec += (time_t)(ns / 1000000000);
    ts.tv_nsec = (long)(ns % 1000000000);
    return cond_wait_until(c, m, &ts);
}
int bionic_cond_timedwait_ms(uint32_t *c, uint32_t *m, int64_t ms) { return bionic_cond_timedwait_ns(c, m, ms * 1000000); }

// ---- read/write locks (40-byte object; the first word holds our pointer) ---------------------------
static pthread_rwlock_t *rw_get(uint32_t *slot) {
    uint32_t v = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
    if (v >= MADE_MIN) return (pthread_rwlock_t *)(uintptr_t)v;
    pthread_mutex_lock(&g_lazy);
    v = *slot;
    if (v < MADE_MIN) {
        pthread_rwlock_t *l = malloc(sizeof *l);
        COUNT(2, 1);
        pthread_rwlock_init(l, NULL);
        v = (uint32_t)(uintptr_t)l;
        __atomic_store_n(slot, v, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&g_lazy);
    return (pthread_rwlock_t *)(uintptr_t)v;
}
static int bx_rwlock_init(uint32_t *slot, const void *attr) {
    (void)attr;
    memset(slot, 0, 40);
    rw_get(slot);
    return 0;
}
static int bx_rwlock_destroy(uint32_t *slot) {
    uint32_t v = *slot;
    if (v >= MADE_MIN) {
        COUNT(2, -1);
        pthread_rwlock_destroy((pthread_rwlock_t *)(uintptr_t)v);
        free((void *)(uintptr_t)v);
    }
    *slot = 0;
    return 0;
}
static int bx_rwlock_rdlock(uint32_t *s) { shake(); return ret_code(pthread_rwlock_rdlock(rw_get(s))); }
static int bx_rwlock_wrlock(uint32_t *s) { shake(); return ret_code(pthread_rwlock_wrlock(rw_get(s))); }
static int bx_rwlock_unlock(uint32_t *s) { return ret_code(pthread_rwlock_unlock(rw_get(s))); }

// ---- once ------------------------------------------------------------------------------------------
// 0 = not run, 1 = running, 2 = done
static int bx_once(int *once, void (*fn)(void)) {
    int st = __atomic_load_n(once, __ATOMIC_ACQUIRE);
    if (st == 2) return 0;
    int expect = 0;
    if (__atomic_compare_exchange_n(once, &expect, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        fn();
        __atomic_store_n(once, 2, __ATOMIC_RELEASE);
        return 0;
    }
    while (__atomic_load_n(once, __ATOMIC_ACQUIRE) != 2) plat_yield();
    return 0;
}

// ---- threads: beginning and end ------------------------------------------------------------------------
// A finished thread's record stays readable until 64 others have finished: the game may still look at it.
static pthread_mutex_t g_ended = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_an_end = PTHREAD_COND_INITIALIZER;
static BThread *g_old[64];
static unsigned g_nold;
static void ended_or_let_go(BThread *t, bool ended) {
    pthread_mutex_lock(&g_ended);
    bool both = ended ? t->let_go && !t->ended : t->ended && !t->let_go;
    if (ended) { t->ended = true; pthread_cond_broadcast(&g_an_end); } else t->let_go = true;
    if (both) {
        BThread **o = &g_old[g_nold++ % 64];
        if (*o) { (*o)->magic = 0; free(*o); }
        *o = t;
    }
    pthread_mutex_unlock(&g_ended);
}

// Keys. A value belongs to one life of its key (gen), so a key that is used again starts empty in every thread.
static struct { uint32_t gen; bool used; void (*dtor)(void *); } g_keys[NKEYS];
static pthread_mutex_t g_keys_mtx = PTHREAD_MUTEX_INITIALIZER;
static int bx_key_create(uint32_t *key, void (*dtor)(void *)) {
    int r = 11 /* EAGAIN */;
    pthread_mutex_lock(&g_keys_mtx);
    for (uint32_t k = 1; k < NKEYS; k++) {       // never 0: some code takes that for "not made yet"
        if (g_keys[k].used) continue;
        g_keys[k].used = true;
        g_keys[k].gen++;
        g_keys[k].dtor = dtor;
        *key = k;
        r = 0;
        break;
    }
    pthread_mutex_unlock(&g_keys_mtx);
    if (r) LOGE("thread", "no thread keys left");
    return r;
}
static int bx_key_delete(uint32_t key) {
    if (key >= NKEYS || !g_keys[key].used) return B_EINVAL;
    pthread_mutex_lock(&g_keys_mtx);
    g_keys[key].used = false;
    g_keys[key].dtor = NULL;
    pthread_mutex_unlock(&g_keys_mtx);
    return 0;
}
static void *bx_getspecific(uint32_t key) {
    if (key >= NKEYS || !g_keys[key].used) return NULL;
    const KeyValue *v = &self()->keys[key];
    return v->gen == g_keys[key].gen ? v->v : NULL;
}
static int bx_setspecific(uint32_t key, const void *value) {
    if (key >= NKEYS || !g_keys[key].used) return B_EINVAL;
    self()->keys[key] = (KeyValue){ g_keys[key].gen, (void *)(uintptr_t)value };
    return 0;
}

// What must happen when one of the game's threads ends, on that thread: C++ objects first (newest first), then the keys' clean-up.
static void thread_ends(BThread *t) {
    for (TlsDtor *d; (d = t->dtors);) { t->dtors = d->next; d->fn(d->obj); free(d); }
    for (int pass = 0, again = 1; pass < 4 && again; pass++) {
        again = 0;
        for (uint32_t k = 1; k < NKEYS; k++) {
            KeyValue v = t->keys[k];
            void (*dtor)(void *) = g_keys[k].dtor;
            if (!v.v || !g_keys[k].used || v.gen != g_keys[k].gen) continue;
            t->keys[k].v = NULL;
            if (dtor) { dtor(v.v); again = 1; }
        }
    }
}
static void thread_leaves(BThread *t) {          // the last use of the record by its own thread
    pthread_setspecific(g_self_key, NULL);
    if (t->wait.made) pthread_cond_destroy(&t->wait.c);
    t->wait.made = false;
    free(t->keys);
    t->keys = NULL;
    ended_or_let_go(t, true);
}
static void *thread_start(void *p) {
    BThread *t = p;
    pthread_setspecific(g_self_key, t);
    __atomic_store_n(&t->tid, (int32_t)(plat_thread_id() & 0x7fffffff), __ATOMIC_RELEASE);
    shake();
    void *r = t->fn(t->arg);
    t->result = r;
    thread_ends(t);
    thread_leaves(t);
    return r;
}

static int bx_create(uint32_t *out, const BAttr *battr, void *(*fn)(void *), void *arg) {
    if (!__atomic_load_n(&g_self_ready, __ATOMIC_ACQUIRE)) pthread_once(&g_self_once, self_key_init);
    BThread *t = thread_record();
    if (!t) return 11 /* EAGAIN */;
    if (battr) t->attr = *battr;
    size_t stack = t->attr.stack_size ? t->attr.stack_size : DEFAULT_STACK;
    if (stack < 256 * 1024) stack = 256 * 1024;
    t->attr.stack_size = stack;
    t->fn = fn;
    t->arg = arg;
    t->let_go = (t->attr.flags & 1) != 0;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, stack);
    // For the system every thread is on its own; who waits for one waits for its record (bx_join). Two of the game's threads for each world that is opened are
    // never waited for, and until 0.10.2 the Vita kept their stacks for ever: 2 MB a time, until after some twenty worlds there was nothing left.
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    t->made = true;
    *out = (uint32_t)(uintptr_t)t;               // before the thread runs: it may look at its creator's variable
    int r = pthread_create(&t->host, &a, thread_start, t);
    pthread_attr_destroy(&a);
    if (r) { LOGE("thread", "pthread_create failed (%d)", r); free(t->keys); free(t); return ret_code(r); }
    while (!__atomic_load_n(&t->tid, __ATOMIC_ACQUIRE)) plat_yield();       // as on Android, its number is known from here on
    LOGD("thread", "new thread %#x (stack %zu KB)%s", (unsigned)*out, stack / 1024, t->attr.flags & 1 ? ", on its own" : ", somebody may wait for it");
    return 0;
}
static int bx_join(uint32_t t, void **ret) {
    BThread *r = record_of(t);
    if (!r) return 3 /* ESRCH */;
    if (!r->made || r == self()) return r->made ? 35 /* EDEADLK */ : B_EINVAL;
    pthread_mutex_lock(&g_ended);
    const bool taken = r->let_go;
    while (!taken && !r->ended) pthread_cond_wait(&g_an_end, &g_ended);
    pthread_mutex_unlock(&g_ended);
    if (taken) return B_EINVAL;                  // detached, or somebody else has waited for it
    if (ret) *ret = r->result;
    ended_or_let_go(r, false);
    return 0;
}
static int bx_detach(uint32_t t) {
    BThread *r = record_of(t);
    if (!r) return 3;
    ended_or_let_go(r, false);
    return 0;
}
static int bx_equal(uint32_t a, uint32_t b) { return a == b; }
static uint32_t bx_self(void) { return (uint32_t)(uintptr_t)self(); }
static void bx_exit(void *ret) {
    BThread *t = self();
    t->result = ret;
    thread_ends(t);
    thread_leaves(t);
    pthread_exit(ret);
}
static int bx_kill(uint32_t t, int sig) {
    if (sig) LOGW("thread", "pthread_kill(%#x, %d) ignored", (unsigned)t, sig);
    return record_of(t) ? 0 : 3;
}
static int bx_yield(void) { plat_yield(); return 0; }
static int bx_sched_get_priority_min(int policy) { (void)policy; return 0; }

// C++ thread_local destructors
static int bx_cxa_thread_atexit_impl(void (*fn)(void *), void *obj, void *dso) {
    (void)dso;
    TlsDtor *d = malloc(sizeof *d);
    BThread *t = self();
    *d = (TlsDtor){ fn, obj, t->dtors };
    t->dtors = d;
    return 0;
}

const SymEntry g_bionic_pthread_syms[] = {
    SYM_AS("pthread_mutexattr_init", bx_mutexattr_init), SYM_AS("pthread_mutexattr_destroy", bx_mutexattr_destroy),
    SYM_AS("pthread_mutexattr_settype", bx_mutexattr_settype),
    SYM_AS("pthread_mutex_init", bx_mutex_init), SYM_AS("pthread_mutex_destroy", bx_mutex_destroy),
    SYM_AS("pthread_mutex_lock", bx_mutex_lock), SYM_AS("pthread_mutex_trylock", bx_mutex_trylock),
    SYM_AS("pthread_mutex_unlock", bx_mutex_unlock),
    SYM_AS("pthread_cond_init", bx_cond_init), SYM_AS("pthread_cond_destroy", bx_cond_destroy),
    SYM_AS("pthread_cond_signal", bx_cond_signal), SYM_AS("pthread_cond_broadcast", bx_cond_broadcast),
    SYM_AS("pthread_cond_wait", bx_cond_wait), SYM_AS("pthread_cond_timedwait", bx_cond_timedwait),
    SYM_AS("pthread_rwlock_init", bx_rwlock_init), SYM_AS("pthread_rwlock_destroy", bx_rwlock_destroy),
    SYM_AS("pthread_rwlock_rdlock", bx_rwlock_rdlock), SYM_AS("pthread_rwlock_wrlock", bx_rwlock_wrlock),
    SYM_AS("pthread_rwlock_unlock", bx_rwlock_unlock),
    SYM_AS("pthread_once", bx_once),
    SYM_AS("pthread_attr_init", bx_attr_init), SYM_AS("pthread_attr_destroy", bx_attr_destroy),
    SYM_AS("pthread_attr_setdetachstate", bx_attr_setdetachstate),
    SYM_AS("pthread_attr_setschedpolicy", bx_attr_setschedpolicy),
    SYM_AS("pthread_attr_setschedparam", bx_attr_setschedparam),
    SYM_AS("pthread_create", bx_create), SYM_AS("pthread_join", bx_join), SYM_AS("pthread_detach", bx_detach),
    SYM_AS("pthread_equal", bx_equal), SYM_AS("pthread_self", bx_self), SYM_AS("pthread_exit", bx_exit),
    SYM_AS("pthread_kill", bx_kill),
    SYM_AS("pthread_key_create", bx_key_create), SYM_AS("pthread_key_delete", bx_key_delete),
    SYM_AS("pthread_getspecific", bx_getspecific), SYM_AS("pthread_setspecific", bx_setspecific),
    SYM_AS("sched_get_priority_min", bx_sched_get_priority_min), SYM_AS("sched_yield", bx_yield),
    SYM_AS("__cxa_thread_atexit_impl", bx_cxa_thread_atexit_impl),
    SYM_END
};
