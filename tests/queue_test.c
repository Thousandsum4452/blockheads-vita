// The drawing queue alone: does it ever stand still, and does every call get the bytes it was given?
// arm-linux-gnueabihf-gcc -O1 -g -Wall -D_GNU_SOURCE -o /tmp/queue_test tests/queue_test.c src/gfx/queue.c -lpthread && qemu-arm -L /usr/arm-linux-gnueabihf /tmp/queue_test
#include "../src/gfx/queue.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static unsigned long done, wrong, at; static const char *what;
static void plain(void) { done++; }
static void looks(const unsigned char *p, unsigned n, unsigned seed) { for (unsigned i = 0; i < n; i++) if (p[i] != (unsigned char)(seed + i * 7)) { wrong++; break; } }
static void show(void) { }
void sym_override_table(const SymEntry *t) { (void)t; } void *sym_lookup(const char *n) { (void)n; return (void *)plain; }
bool plat_is_bench(void) { return true; } uint64_t plat_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000; }
uint64_t plat_ms(void) { return plat_us() / 1000; } void plat_yield(void) { usleep(10); }
void log_write(int l, const char *t, const char *f, ...) { (void)l; (void)t; (void)f; }
void glGenBuffers(int n, unsigned *b) { (void)n; (void)b; } void glGenTextures(int n, unsigned *b) { (void)n; (void)b; }
static void late(int s) { (void)s; printf("STUCK: %s, after %lu\n", what, at); fflush(stdout); _exit(1); }
int main(void) {
    static const SymEntry t[] = { { "glFlush", (void *)plain }, { 0, 0 } }, none[] = { { 0, 0 } };
    static unsigned char bytes[300000];
    gq_setup((const SymEntry *const[]){ t }, 1, (const SymEntry *const[]){ none }, 1);
    gq_start(NULL);
    signal(SIGALRM, late);
    what = "calls without a draw"; alarm(60);
    for (at = 0; at < 1000000; at++) gq_post((void *)plain, 0, NULL);
    gq_wait();
    what = "everything mixed"; alarm(240);
    for (at = 0; at < 200000; at++) {
        const unsigned r = (unsigned)rand(), n = r % 50 == 0 ? r / 64 % 250000 : r / 64 % 3000, seed = r >> 9;
        for (unsigned i = 0; i < n; i++) bytes[i] = (unsigned char)(seed + i * 7);
        if (r % 3 == 0) gq_data((void *)looks, 3, (const GqWord[]){ (GqWord)(uintptr_t)bytes, n, seed }, 0, bytes, n);
        else if (r % 3 == 1) {                   // two copies, calls in between, then the draw that uses the first
            const void *p = gq_keep(bytes, n), *q = gq_keep("x", 2);
            for (unsigned k = r >> 20; k % 40; k--) gq_post((void *)plain, 0, NULL);
            gq_draw((void *)looks, 3, (const GqWord[]){ (GqWord)(uintptr_t)(p && q ? p : bytes), n, seed });
            if (!p || !q) gq_wait();
        } else for (unsigned k = 0; k < (r >> 8) % 100; k++) gq_post((void *)plain, 0, NULL);
        if (r % 400 == 0) gq_swap(show);
    }
    gq_wait();
    printf("queue: %s (%lu wrong)\n", wrong ? "WRONG" : "all right", wrong);
    return wrong != 0;
}
