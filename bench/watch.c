// Bench only: who writes into memory that should not change? bench_watch() makes its whole pages read-only; the first write to
// each is noted in the log with the place in the game's code, and the page is opened again.
#include "../src/core/log.h"
#include "../src/loader/so_loader.h"
#include <signal.h>
#include <stdint.h>
#include <sys/mman.h>
#include <ucontext.h>
static struct { uintptr_t a, b; } g_w[4096];
static int g_n;
void bench_watch(const void *p, unsigned n) {
    uintptr_t a = ((uintptr_t)p + 4095) & ~(uintptr_t)4095, b = ((uintptr_t)p + n) & ~(uintptr_t)4095;
    if (a >= b) return;
    int i = 0;
    while (i < g_n && g_w[i].a) i++;
    if (i == 4096) return;
    g_w[i].a = a; g_w[i].b = b;
    if (i == g_n) g_n++;
    mprotect((void *)a, b - a, PROT_READ);
}
void bench_unwatch(const void *p, unsigned n) {
    uintptr_t a = ((uintptr_t)p + 4095) & ~(uintptr_t)4095, b = ((uintptr_t)p + n) & ~(uintptr_t)4095;
    if (a < b) mprotect((void *)a, b - a, PROT_READ | PROT_WRITE);
    for (int i = 0; i < g_n; i++) if (g_w[i].a == a) g_w[i].a = 0;
}
bool bench_watch_hit(siginfo_t *si, void *ctx) {
    uintptr_t x = (uintptr_t)si->si_addr;
    for (int i = 0; i < g_n; i++) if (g_w[i].a && x >= g_w[i].a && x < g_w[i].b) {
        const mcontext_t *m = &((ucontext_t *)ctx)->uc_mcontext;
        char d[160], l[160];
        LOGE("watch", "%s wrote %#x, called from %s", so_describe(m->arm_pc, d, sizeof d), (unsigned)x, so_describe(m->arm_lr, l, sizeof l));
        mprotect((void *)g_w[i].a, g_w[i].b - g_w[i].a, PROT_READ | PROT_WRITE);
        g_w[i].a = 0;
        return true;
    }
    return false;
}

// Who is drawing? The game's functions on the stack, the nearest first (BH_SENT in still.c). Its code keeps a chain of frames: where the
// frame before began, and next to it where to go back to. tools/sent.py puts the methods' names to the addresses and adds up.
#include <stdio.h>
#include <string.h>
static bool after_a_call(uint32_t a) {
    if ((a & 3) || !so_module_at(a) || !so_module_at(a - 4) || a == so_module_at(a)->base) return false;
    const uint32_t before = ((const uint32_t *)(uintptr_t)a)[-1];
    return (before >> 24 & 0xf) == 0xb || (before & 0x0ffffff0) == 0x012fff30;
}
void bench_who_draws(const void *stack, char *to, int size);
void bench_who_draws(const void *stack, char *to, int size) {
    const uint32_t *sp = stack, *end = sp + 4000;
    int n = 0, found = 0;
    for (; sp < end; sp++) if (after_a_call(sp[1]) && sp[0] > (uintptr_t)sp && sp[0] < (uintptr_t)sp + 65536 && !(sp[0] & 3) && after_a_call(((const uint32_t *)(uintptr_t)sp[0])[1])) break;
    // the function that draws may have called us without a frame between: its own place is the first address on the stack
    for (const uint32_t *q = stack; q < sp; q++) if (after_a_call(*q)) { n += snprintf(to + n, (size_t)(size - n), "< %.8s+%#x ", so_module_at(*q)->name + 3, (unsigned)(*q - so_module_at(*q)->base)); break; }
    for (; sp < end && found < 12 && n < size - 30 && after_a_call(sp[1]); sp = (const uint32_t *)(uintptr_t)sp[0], found++) {
        n += snprintf(to + n, (size_t)(size - n), "< %.8s+%#x ", so_module_at(sp[1])->name + 3, (unsigned)(sp[1] - so_module_at(sp[1])->base));
        if (sp[0] <= (uintptr_t)sp || sp[0] > (uintptr_t)sp + 65536 || (sp[0] & 3)) break;
    }
}
