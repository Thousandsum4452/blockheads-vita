// Torture test for our Android threads and locks (src/android/libc_pthread.c), used the way the game's libraries do: tests/threads.sh
#include "../src/android/bionic.h"
#include "../src/core/log.h"
#include "../src/loader/symbols.h"
#include "../src/platform/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define NT 8
// What the files linked with this one look for in others.
#include <signal.h>
bool bench_watch_hit(siginfo_t *si, void *ctx); bool bench_watch_hit(siginfo_t *si, void *ctx) { (void)si; (void)ctx; return false; }
unsigned g_map_files, g_map_failed;
static int (*lock_)(uint32_t *), (*trylock_)(uint32_t *), (*unlock_)(uint32_t *), (*minit)(uint32_t *, const int *), (*mdestroy)(uint32_t *);
static int (*cwait)(uint32_t *, uint32_t *), (*ctimed)(uint32_t *, uint32_t *, const int32_t *), (*csignal)(uint32_t *), (*cbroadcast)(uint32_t *);
static int (*create)(uint32_t *, const void *, void *(*)(void *), void *), (*join)(uint32_t, void **), (*detach)(uint32_t);
static int (*kcreate)(uint32_t *, void (*)(void *)), (*kset)(uint32_t, const void *), (*kdelete)(uint32_t);
static void *(*kget)(uint32_t);
static uint32_t (*me)(void);
static int bad;
#define CHECK(c, ...) do { if (!(c)) { __atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED); printf("  WRONG: " __VA_ARGS__); printf("\n"); } } while (0)

static void all(void *(*fn)(void *)) {
    uint32_t t[NT];
    for (long i = 0; i < NT; i++) CHECK(!create(&t[i], NULL, fn, (void *)i), "create");
    for (long i = 0; i < NT; i++) { void *r = NULL; CHECK(!join(t[i], &r) && r == (void *)(i + 100), "join %ld", i); }
}
// 1. plain and recursive locks around ordinary variables
static uint32_t m1, m2 = 0x4000 /* Android's recursive initializer */;
static long n1, n2, tries;
static void *counting(void *p) {
    for (int i = 0; i < 20000; i++) {
        lock_(&m1); n1++; unlock_(&m1);
        lock_(&m2); lock_(&m2); n2++; unlock_(&m2); n2++; CHECK(!trylock_(&m2), "recursive trylock"); unlock_(&m2); unlock_(&m2);
        if (!trylock_(&m1)) { n1++; __atomic_add_fetch(&tries, 1, __ATOMIC_RELAXED); unlock_(&m1); }
    }
    return (char *)p + 100;
}
// 2. a small queue: every item comes out exactly once
static uint32_t qm, room, items;
static int q[4], qn, eaten;
static long sum;
static void *queueing(void *p) {
    long id = (long)p;
    for (int i = 1; i <= 5000; i++) {
        lock_(&qm);
        if (id & 1) { while (qn == 4) cwait(&room, &qm); q[qn++] = i; csignal(&items); }
        else { while (!qn) cwait(&items, &qm); sum += q[--qn]; eaten++; csignal(&room); }
        unlock_(&qm);
    }
    return (char *)p + 100;
}
// 3. Android's read/write lock as libv writes it, with the thread's number read at offset 32
static struct { uint32_t m, c; int locks, writer, readers, writers; } rw;
static int in_w, in_r;
static int number(void) { return *(int *)(uintptr_t)(me() + 32); }
static void *readwrite(void *p) {
    for (int i = 0; i < 3000; i++) {
        bool w = (i + (long)p) % 4 == 0;
        int t = number();
        lock_(&rw.m);
        while (w ? rw.locks && rw.writer != t : rw.writers > 0 || (rw.writer && rw.writer != t)) { if (w) rw.writers++; else rw.readers++; ctimed(&rw.c, &rw.m, NULL); if (w) rw.writers--; else rw.readers--; }
        rw.locks++;
        if (w) rw.writer = t;
        unlock_(&rw.m);
        int a = w ? __atomic_add_fetch(&in_w, 1, __ATOMIC_SEQ_CST) : __atomic_add_fetch(&in_r, 1, __ATOMIC_SEQ_CST);
        if (w) CHECK(a == 1 && !__atomic_load_n(&in_r, __ATOMIC_SEQ_CST), "a writer is not alone"); else CHECK(!__atomic_load_n(&in_w, __ATOMIC_SEQ_CST), "a reader next to a writer");
        __atomic_add_fetch(w ? &in_w : &in_r, -1, __ATOMIC_SEQ_CST);
        lock_(&rw.m);
        if (!--rw.locks) { rw.writer = 0; cbroadcast(&rw.c); }
        unlock_(&rw.m);
    }
    return (char *)p + 100;
}
// 4. keys: own value in each thread, clean-up at the end
static uint32_t key; static int cleaned;
static void clean(void *v) { (void)v; __atomic_add_fetch(&cleaned, 1, __ATOMIC_RELAXED); CHECK(!kget(key), "value still there in its clean-up"); }
static void *keys(void *p) { CHECK(!kget(key), "not empty"); kset(key, (char *)p + 1); plat_yield(); CHECK(kget(key) == (char *)p + 1, "another thread's value"); return (char *)p + 100; }
static void *nothing(void *p) { return p; }

int main(void) {
    bionic_init();
    bionic_more_init();
    bionic_register_all();
    struct { const char *n; void *f; } w[] = { {"pthread_mutex_lock", &lock_}, {"pthread_mutex_trylock", &trylock_}, {"pthread_mutex_unlock", &unlock_}, {"pthread_mutex_init", &minit}, {"pthread_mutex_destroy", &mdestroy},
        {"pthread_cond_wait", &cwait}, {"pthread_cond_timedwait", &ctimed}, {"pthread_cond_signal", &csignal}, {"pthread_cond_broadcast", &cbroadcast}, {"pthread_create", &create}, {"pthread_join", &join}, {"pthread_detach", &detach},
        {"pthread_key_create", &kcreate}, {"pthread_setspecific", &kset}, {"pthread_getspecific", &kget}, {"pthread_key_delete", &kdelete}, {"pthread_self", &me} };
    for (unsigned i = 0; i < sizeof w / sizeof w[0]; i++) { void *f = sym_lookup(w[i].n); if (!f) { printf("no %s\n", w[i].n); return 1; } memcpy(w[i].f, &f, 4); }
    all(counting);
    CHECK(n1 == NT * 20000 + tries && n2 == NT * 40000, "counted %ld (%ld) and %ld", n1, NT * 20000 + tries, n2);
    printf("1 locks: %ld and %ld\n", n1, n2);
    all(queueing);
    CHECK(eaten == NT / 2 * 5000 && sum == NT / 2 * 5000L * 5001 / 2 && !qn, "queue: %d items, sum %ld", eaten, sum);
    printf("2 queue: %d items\n", eaten);
    all(readwrite);
    printf("3 read/write lock\n");
    kcreate(&key, clean);
    for (int i = 0; i < 20; i++) all(keys);
    CHECK(cleaned == NT * 20, "%d clean-ups", cleaned);
    kset(key, "old"); kdelete(key); uint32_t k2; kcreate(&k2, NULL); CHECK(k2 != key || !kget(k2), "a new key has an old value");
    for (int i = 0; i < 300; i++) { uint32_t t; CHECK(!create(&t, NULL, nothing, NULL), "create %d", i); CHECK(!detach(t), "detach %d", i); }
    printf("4 keys and short threads\n");
    uint32_t m = 0, c = 0; struct timespec a, b;
    lock_(&m); clock_gettime(CLOCK_REALTIME, &a);
    int32_t dl[2] = { (int32_t)a.tv_sec, (int32_t)a.tv_nsec + 200000000 }; if (dl[1] >= 1000000000) { dl[0]++; dl[1] -= 1000000000; }
    int r = 0; while (!r) r = ctimed(&c, &m, dl);
    clock_gettime(CLOCK_REALTIME, &b); long ms = (b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000;
    CHECK(r == 110 && ms >= 195 && ms < 400, "timed wait: %d after %ld ms", r, ms);
    CHECK(trylock_(&m) == 16, "the lock is not ours after waiting");
    int type = 2; uint32_t e; minit(&e, &type); CHECK(unlock_(&e) == 1 && !lock_(&e) && lock_(&e) == 35 && !unlock_(&e), "error-checking lock"); mdestroy(&e);
    printf("5 timed wait: %ld ms\n%s\n", ms, bad ? "FAILED" : "ALL GOOD");
    return bad != 0;
}
