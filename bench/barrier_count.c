// Bench only, BH_DMB=SECOND: counts memory barriers (dmb), which the emulator does for free but a real Cortex-A9 pays 50 cycles
// or more for. Each becomes an illegal instruction, counted and skipped by the signal handler; slow, so only for ten seconds.
#include "../src/loader/so_loader.h"
#include "../src/game/game.h"
#include "../src/platform/platform.h"
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#define TRAP 0xe7f123f4u
static struct { uint32_t pc; unsigned n; } g_t[65536];
static struct sigaction g_old;
static int g_thread; static unsigned g_mine, g_all;
static void on_ill(int sig, siginfo_t *si, void *ctx) {
    mcontext_t *m = &((ucontext_t *)ctx)->uc_mcontext;
    if (*(uint32_t *)(uintptr_t)m->arm_pc != TRAP) { g_old.sa_sigaction(sig, si, ctx); return; }
    __atomic_fetch_add(&g_all, 1, __ATOMIC_RELAXED);
    if (syscall(SYS_gettid) == g_thread) {
        g_mine++;
        uint32_t pc = (uint32_t)(getenv("BH_DMB_BY") ? m->arm_lr : m->arm_pc), h = (pc >> 2) * 2654435761u >> 16;
        while (g_t[h].pc && g_t[h].pc != pc) h = (h + 1) & 65535;
        g_t[h].pc = pc; g_t[h].n++;
    }
    m->arm_pc += 4;
}
static int by_n(const void *a, const void *b) { unsigned x = *((const unsigned *)a + 1), y = *((const unsigned *)b + 1); return x < y ? 1 : x > y ? -1 : 0; }
void barrier_count(unsigned long picture) {      // from the drawing thread, every picture
    static uint64_t t0; static int state; static unsigned long p0;
    const char *e = getenv("BH_DMB");
    if (!e || state > 1) return;
    if (!t0) t0 = plat_ms();
    if (state == 0 && plat_ms() - t0 > (uint64_t)atoi(e) * 1000) {
        struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_ill; sa.sa_flags = SA_SIGINFO; sigaction(SIGILL, &sa, &g_old);
        g_thread = (int)syscall(SYS_gettid);
        int n = 0;
        for (const SoModule *mod = so_modules(); mod; mod = mod->next) for (uint32_t *p = (uint32_t *)mod->base; p < (uint32_t *)(mod->base + mod->code_size); p++) if (*p == 0xf57ff05bu || *p == 0xf57ff05fu) { uint32_t t = TRAP; plat_code_write(p, &t, 4); n++; }
        __builtin___clear_cache((char *)0x60000000, (char *)0x60000000 + 0x4000000);
        printf("barriers: %d in the code\n", n); p0 = picture; state = 1; t0 = plat_ms();
    } else if (state == 1 && plat_ms() - t0 > 10000) {
        state = 2;
        unsigned long pics = picture - p0; if (!pics) pics = 1;
        printf("barriers: %u a picture on the drawing thread, %u on all; most:\n", (unsigned)(g_mine / pics), (unsigned)(g_all / pics));
        qsort(g_t, 65536, sizeof g_t[0], by_n);
        char b[160];
        for (int i = 0; i < 90; i++) printf("barrier %5.1f %s\n", (double)g_t[i].n / (double)pics, so_describe(g_t[i].pc, b, sizeof b));
        fflush(stdout);
    }
}
