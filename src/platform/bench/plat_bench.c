// The test bench: 32-bit ARM Linux (built with arm-linux-gnueabihf-gcc, the same hard-float calling
// convention as the Vita) run under qemu-arm on a PC. Memory is plain mmap; no screen.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../platform.h"
#include "../../core/log.h"
#include "../../loader/so_loader.h"
#include <sys/mman.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <signal.h>
#include <pthread.h>
#include <sched.h>
#include <ucontext.h>
#include "../../core/crash.h"

static bool map_fixed(uintptr_t addr, size_t size, int prot) {
    void *p = mmap((void *)addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) return false;
    if ((uintptr_t)p != addr) { munmap(p, size); return false; }
    return true;
}

// Code stays writable on the bench (it is the Vita's kubridge that needs special writes).
bool plat_map_code(uintptr_t addr, size_t size) { return map_fixed(addr, size, PROT_READ | PROT_WRITE | PROT_EXEC); }
bool plat_map_data(uintptr_t addr, size_t size) { return map_fixed(addr, size, PROT_READ | PROT_WRITE); }
void plat_code_write(void *dst, const void *src, size_t n) { memcpy(dst, src, n); }
// Runnable memory, with a check for what only a real processor minds: code that was written but whose cache was never flushed.
static struct { uint8_t *at, *flushed; size_t n; } g_exec[64];
static int g_nexec;
void plat_flush_code(void *addr, size_t n) {
    for (int i = 0; i < g_nexec; i++) {
        uint8_t *a = (uint8_t *)((uintptr_t)addr & ~31u), *b = (uint8_t *)(((uintptr_t)addr + n + 31) & ~31u);
        if (a < g_exec[i].at) a = g_exec[i].at;
        if (b > g_exec[i].at + g_exec[i].n) b = g_exec[i].at + g_exec[i].n;
        if (a < b) memcpy(g_exec[i].flushed + (a - g_exec[i].at), a, (size_t)(b - a));
    }
    __builtin___clear_cache((char *)addr, (char *)addr + n);
}
void bench_check_flushes(void) {
    for (int i = 0; i < g_nexec; i++) {
        size_t bad = 0, first = 0, used = 0;
        for (size_t k = 0; k + 4 <= g_exec[i].n; k += 4) {
            uint32_t now, then;
            memcpy(&now, g_exec[i].at + k, 4);
            memcpy(&then, g_exec[i].flushed + k, 4);
            if (now) used++;
            if (now != then && !bad++) first = k;
        }
        printf("runnable memory %p: %zu KB, %zu words used, %zu never flushed", (void *)g_exec[i].at, g_exec[i].n / 1024, used, bad);
        if (bad) printf(" (first at +%#zx: %08x)", first, *(unsigned *)(void *)(g_exec[i].at + first));
        printf("\n");
    }
}
void *plat_alloc_exec(size_t n) {
    if (getenv("BH_NOEXEC")) return NULL;        // as 0.1.0 on a real Vita
    void *p = mmap(NULL, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (p == MAP_FAILED) return NULL;
    if (g_nexec < 64) { g_exec[g_nexec].at = p; g_exec[g_nexec].n = n; g_exec[g_nexec].flushed = calloc(1, n); g_nexec++; }
    return p;
}
uintptr_t plat_image_area(void) { return 0x60000000u; }

const char *plat_data_dir(void) {
    const char *d = getenv("BENCH_DIR");
    return d && *d ? d : "bench-data";
}
// While tools/a9 counts, a picture takes about 20 times as long; the game's clock then goes that much slower, so that things happen as often as they do on the Vita.
static uint64_t g_slow_from; static unsigned g_slow = 1;
static uint64_t real_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_nsec / 1000; }
void bench_slow_clock(unsigned times) { g_slow_from = real_us(); g_slow = times; }
uint64_t plat_ms(void) { return plat_us() / 1000; }
void plat_sleep_ms(unsigned ms) { usleep(ms * 1000u); }
bool plat_is_bench(void) { return true; }
uint64_t plat_us(void) { uint64_t t = real_us(); return g_slow > 1 ? g_slow_from + (t - g_slow_from) / g_slow : t; }
int64_t plat_realtime_us(void) { struct timeval tv; gettimeofday(&tv, NULL); return (int64_t)tv.tv_sec * 1000000 + tv.tv_usec; }
int32_t plat_utc_offset_s(void) {
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    return (int32_t)lt.tm_gmtoff;
}
void plat_yield(void) { sched_yield(); }
uint32_t plat_thread_id(void) { return (uint32_t)syscall(SYS_gettid); }
void plat_random(void *buf, size_t n) {
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f || fread(buf, 1, n, f) != n) { for (size_t i = 0; i < n; i++) ((unsigned char *)buf)[i] = (unsigned char)rand(); }
    if (f) fclose(f);
}
bool plat_disk_space(const char *path, uint64_t *total, uint64_t *avail) {
    struct statvfs v;
    if (statvfs(path, &v) != 0 && statvfs(".", &v) != 0) return false;
    *total = (uint64_t)v.f_blocks * v.f_frsize;
    *avail = (uint64_t)v.f_bavail * v.f_frsize;
    return true;
}
void *plat_big_alloc(size_t n) { void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); return p == MAP_FAILED ? NULL : p; }
void plat_big_free(void *p, size_t n) { munmap(p, n); }
static size_t g_spare_size;
void *plat_spare_alloc(size_t n) { g_spare_size = n; return plat_big_alloc(n); }
unsigned plat_video_free_mb(void) {               // BH_ROOM=NUMBER, or a file with a number that can be changed while it runs
    const char *e = getenv("BH_ROOM");
    unsigned n = 999;
    FILE *f = e && *e == '/' ? fopen(e, "r") : NULL;
    if (f) { if (fscanf(f, "%u", &n) != 1) n = 999; fclose(f); } else if (e) n = (unsigned)atoi(e);
    return n;
}
void plat_spare_free(void *p) { munmap(p, g_spare_size); }
void plat_exit(int code) { fflush(NULL); _exit(code); }

// Sound on the bench: nothing is heard, but it takes as long as playing would. BENCH_PCM=file keeps what was played.
static int g_rate;
static uint64_t g_audio_t0, g_audio_frames;
static FILE *g_pcm;
bool plat_audio_open(int rate) {
    g_rate = rate;
    if (getenv("BENCH_PCM")) g_pcm = fopen(getenv("BENCH_PCM"), "wb");
    return true;
}
void plat_audio_write(const int16_t *s, int frames) {
    if (!g_rate) return;
    if (!g_audio_t0) g_audio_t0 = plat_us();
    if (g_pcm) fwrite(s, 4, (size_t)frames, g_pcm);
    g_audio_frames += (uint64_t)frames;
    int64_t early = (int64_t)(g_audio_t0 + g_audio_frames * 1000000 / (uint64_t)g_rate) - (int64_t)plat_us() - 40000;
    if (early > 0) usleep((useconds_t)early);
    if (early < -200000) { g_audio_t0 = plat_us(); g_audio_frames = 0; }
}
void plat_audio_silence(void) { }

// The keyboard: BH_TYPE="words" is what gets typed every time it opens ("-": it is closed again).
static int g_typing;
bool plat_keyboard_open(const char *title, const char *text, int most, bool lines) {
    LOGI("bench", "keyboard: \"%s\", now \"%s\", up to %d letters%s", title, text ? text : "", most, lines ? ", lines" : "");
    g_typing = 40;
    return true;
}
bool plat_keyboard_on(void) { return g_typing > 0; }
int plat_keyboard_done(char *to, size_t size) {
    const char *t = getenv("BH_TYPE");
    if (g_typing <= 0) return -1;
    if (--g_typing) return 0;
    if (!t || !strcmp(t, "-")) return -1;
    snprintf(to, size, "%s", t);
    return 1;
}

bool bench_watch_hit(siginfo_t *si, void *ctx);
static void on_crash(int sig, siginfo_t *si, void *ctx) {
    if (sig == SIGSEGV && bench_watch_hit(si, ctx)) return;
    ucontext_t *uc = ctx;
    const mcontext_t *m = &uc->uc_mcontext;
    CrashInfo c = { .fault_addr = (uint32_t)(uintptr_t)si->si_addr, .cpsr = (uint32_t)m->arm_cpsr };
    const unsigned long *regs = &m->arm_r0;      // r0..r10, fp, ip, sp, lr, pc follow each other
    for (int i = 0; i < 16; i++) c.r[i] = (uint32_t)regs[i];
    c.what = sig == SIGSEGV ? "memory fault" : sig == SIGILL ? "illegal instruction" : sig == SIGBUS ? "bus error" :
             sig == SIGFPE ? "arithmetic fault" : "abort";
    crash_report(&c);
    _exit(128 + sig);
}

uintptr_t plat_stack_end(uintptr_t sp) {
    pthread_attr_t a;
    void *lo;
    size_t n;
    if (pthread_getattr_np(pthread_self(), &a) != 0) return 0;
    pthread_attr_getstack(&a, &lo, &n);
    pthread_attr_destroy(&a);
    uintptr_t hi = (uintptr_t)lo + n;
    return sp >= (uintptr_t)lo && sp < hi ? hi : 0;
}

// Study aid: where a thread is right now (bench_where(tid) sends it SIGUSR2)

static void on_where(int sig, siginfo_t *si, void *ctx) {
    (void)sig; (void)si;
    const unsigned long *regs = &((ucontext_t *)ctx)->uc_mcontext.arm_r0;
    CrashInfo c = { .what = "WHERE" };
    for (int i = 0; i < 16; i++) c.r[i] = (uint32_t)regs[i];
    crash_report(&c);
    extern char __executable_start, etext;       // our own functions: addr2line -fe run_game OFFSET
    const uint32_t *sp = (const uint32_t *)(uintptr_t)c.r[13], from = (uint32_t)(uintptr_t)&__executable_start, to = (uint32_t)(uintptr_t)&etext, end = (uint32_t)plat_stack_end(c.r[13]);
    char line[600]; int n = 0;
    for (int i = 0; i < 400 && (uint32_t)(uintptr_t)(sp + i) < end && n < 560; i++) if (sp[i] >= from && sp[i] < to) n += snprintf(line + n, sizeof line - (size_t)n, " %x", (unsigned)(sp[i] - from));
    LOGE("crash", "OURS thread %d:%s", (int)syscall(SYS_gettid), line);
    log_flush();
}
void bench_where(void) {
    int pid = getpid();
    char p[64];
    for (int t = pid; t < pid + 60; t++) { snprintf(p, sizeof p, "/proc/%d/task/%d", pid, t); if (access(p, F_OK) == 0 && t != (int)plat_thread_id()) { syscall(SYS_tgkill, pid, t, SIGUSR2); usleep(100000); } }
}

// BH_PROF=FROM: from that second on, notes 1000 times a second of processor time where the game is; bench_profile() writes
// the notes to /tmp/bh-prof.txt (tools/prof.py makes a list of functions of it).
static uint32_t g_prof[200000], g_prof_ms[100000];                     // and when (milliseconds of the log)
static volatile int g_nprof;
static uint64_t g_prof_t0;
static int g_prof_thread;
// Who called whom, on the drawing thread: the game's functions keep a chain of frames in r11 (saved r11, then the return address).
#define DEEP 28
static uint32_t (*g_stacks)[DEEP];
static uintptr_t g_prof_stack_end;
static void on_prof(int sig, siginfo_t *si, void *ctx) {
    (void)sig; (void)si;
    const mcontext_t *m = &((ucontext_t *)ctx)->uc_mcontext;
    int i = __atomic_fetch_add(&g_nprof, 1, __ATOMIC_RELAXED);
    if (g_stacks && i < 99999 && syscall(SYS_gettid) == g_prof_thread) {
        uint32_t fp = (uint32_t)m->arm_fp, sp = (uint32_t)m->arm_sp;
        int n = 0;
        g_stacks[i][n++] = (uint32_t)m->arm_pc;
        g_stacks[i][n++] = (uint32_t)m->arm_lr;
        while (n < DEEP && fp >= sp && fp < g_prof_stack_end - 8 && !(fp & 3)) {
            uint32_t next = ((uint32_t *)(uintptr_t)fp)[0];
            g_stacks[i][n++] = ((uint32_t *)(uintptr_t)fp)[1];
            if (next <= fp) break;
            fp = next;
        }
    }
    if (i < 99999) { g_prof_ms[i] = (uint32_t)(plat_ms() - g_prof_t0); g_prof[i * 2] = (uint32_t)m->arm_pc | (syscall(SYS_gettid) == g_prof_thread ? 0x80000000u : 0); g_prof[i * 2 + 1] = (uint32_t)m->arm_lr; }
}
void bench_profile_thread(void) { int here; g_prof_thread = (int)syscall(SYS_gettid); g_prof_stack_end = plat_stack_end((uintptr_t)&here); if (getenv("BH_PROF")) g_stacks = calloc(100000, sizeof *g_stacks); }
// BH_SLOW=MS: only the notes of pictures that took longer than that are kept (what is it that makes the game stop for a moment?)
void bench_profile_picture(void) {
    static int from, slow = -1;
    if (slow < 0) slow = getenv("BH_SLOW") ? atoi(getenv("BH_SLOW")) : 0;
    if (!slow || !g_stacks) return;
    int n = g_nprof, mine = 0;
    for (int i = from; i < n && i < 99999; i++) mine += g_prof[i * 2] >> 31;
    if (mine >= slow) { LOGI("bench", "a picture of %d ms", mine); from = n; return; }
    memset(g_stacks[from], 0, (size_t)(n - from) * sizeof *g_stacks);
    g_nprof = from;
}
void bench_profile_start(void) {
    extern uint64_t log_began(void);
    g_prof_t0 = log_began();
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_prof;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGPROF, &sa, NULL);
    struct itimerval t = { { 0, 1000 }, { 0, 1000 } };
    setitimer(ITIMER_PROF, &t, NULL);
}
void bench_profile_end(void) {
    struct itimerval off = { { 0, 0 }, { 0, 0 } };
    setitimer(ITIMER_PROF, &off, NULL);
    FILE *f = fopen("/tmp/bh-prof.txt", "w");
    int n = g_nprof < 99999 ? g_nprof : 99999;
    for (int i = 0; f && i < n; i++) {
        char a[160], b[160];
        uint32_t pc = g_prof[i * 2] & 0x7fffffffu, lr = g_prof[i * 2 + 1];
        if (!so_module_at(pc)) snprintf(a, sizeof a, "ours:%lx", (unsigned long)pc);
        fprintf(f, "%u %c %s < %s\n", g_prof_ms[i], g_prof[i * 2] >> 31 ? 'M' : 'o', so_module_at(pc) ? so_describe(pc, a, sizeof a) : a, so_module_at(lr) ? so_describe(lr, b, sizeof b) : "ours");
    }
    if (f) fclose(f);
    f = g_stacks ? fopen("/tmp/bh-stacks.txt", "w") : NULL;       // tools/prof_tree.py
    for (int i = 0; f && i < n; i++) if (g_stacks[i][0]) {
        fprintf(f, "%u ", g_prof_ms[i]);
        for (int k = 0; k < DEEP && g_stacks[i][k]; k++) { char a[160]; fprintf(f, "%s ", so_module_at(g_stacks[i][k]) ? so_describe(g_stacks[i][k], a, sizeof a) : "ours"); }
        fputc('\n', f);
    }
    if (f) fclose(f);
}

void plat_install_crash_handler(void) {
    static char alt[64 * 1024];
    stack_t ss = { .ss_sp = alt, .ss_size = sizeof alt };
    sigaltstack(&ss, NULL);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_crash;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sa.sa_sigaction = on_where;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGUSR2, &sa, NULL);
    sa.sa_sigaction = on_crash;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    int sigs[] = { SIGSEGV, SIGILL, SIGBUS, SIGFPE, SIGABRT };
    for (int i = 0; i < 5; i++) sigaction(sigs[i], &sa, NULL);
}
void plat_close_app(void) { printf("the app would save and close now\n"); }
uint64_t plat_thread_ran_us(uint32_t id) { (void)id; return 0; }
int plat_battery(void) { const char *e = getenv("BH_BATTERY"); return e ? atoi(e) : 77; }
bool plat_charging(void) { return false; }
void plat_helper_thread(const char *name) { (void)name; if (nice(5) == -1) { } }
