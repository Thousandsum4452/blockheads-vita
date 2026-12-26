// The PS Vita under the loader.
// Code memory comes from the kubridge kernel plugin (the user installs kubridge.skprx): it can place a
// memory block at a fixed address, write into executable memory and flush the caches, which the
// Vita's user mode alone cannot. The game's libraries are mapped from 0x98000000 on.
#include "../platform.h"
#include "../../core/crash.h"
#include "../../core/log.h"
#include <kubridge.h>
#include <psp2/power.h>
#include <psp2/apputil.h>
#include <psp2/audioout.h>
#include <psp2/io/devctl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/rng.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>
#include <psp2/system_param.h>
#include <string.h>

#define IMAGE_AREA 0x98000000u
#ifndef SCE_KERNEL_MEMBLOCK_TYPE_USER_RX
#define SCE_KERNEL_MEMBLOCK_TYPE_USER_RX 0x0C20D050   // executable main memory (kernel headers name it)
#endif

static SceKernelLwMutexWork g_exec_lock;
static void __attribute__((constructor)) exec_lock_init(void) { sceKernelCreateLwMutex(&g_exec_lock, "bh_exec", 0, 0, NULL); }

static bool alloc_fixed(const char *name, SceKernelMemBlockType type, uintptr_t addr, size_t size) {
    SceKernelAllocMemBlockKernelOpt opt;
    memset(&opt, 0, sizeof opt);
    opt.size = sizeof opt;
    opt.attr = 0x1;                               // the block gets the virtual address in field_C
    opt.field_C = (SceUInt32)addr;
    SceUID id = kuKernelAllocMemBlock(name, type, (SceSize)size, &opt);
    if (id < 0) { LOGE("vita", "kubridge could not give %u KB at %#x (%#x)", (unsigned)(size / 1024), (unsigned)addr, (unsigned)id); return false; }
    void *base = NULL;
    sceKernelGetMemBlockBase(id, &base);
    if ((uintptr_t)base != addr) { LOGE("vita", "memory block at %p, wanted %#x", base, (unsigned)addr); return false; }
    return true;
}

bool plat_map_code(uintptr_t addr, size_t size) { return alloc_fixed("bh_rx", SCE_KERNEL_MEMBLOCK_TYPE_USER_RX, addr, size); }
bool plat_map_data(uintptr_t addr, size_t size) { return alloc_fixed("bh_rw", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, addr, size); }
void plat_code_write(void *dst, const void *src, size_t n) { kuKernelCpuUnrestrictedMemcpy(dst, src, (SceSize)n); }
void plat_flush_code(void *addr, size_t n) { kuKernelFlushCaches(addr, (SceSize)n); }
// Memory the game writes small pieces of code into and runs (Objective-C block trampolines), in 1 MB blocks. kubridge has one
// proper way for memory that may be read, written and run: reserve addresses, then commit pages with those rights. The second way
// (an ordinary block whose rights are changed) works only for some kinds of block, and is here in case the first is refused.
#define RWX (KU_KERNEL_PROT_READ | KU_KERNEL_PROT_WRITE | KU_KERNEL_PROT_EXEC)
static void *exec_block(size_t n) {
    void *b = NULL;
    int r = 0;
    SceUID id = kuKernelMemReserve(&b, (SceSize)n, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW);
    if (id >= 0 && b && (r = kuKernelMemCommit(b, (SceSize)n, RWX, NULL)) >= 0) return b;
    LOGW("vita", "runnable memory, first way: reserve %#x at %p, commit %#x", (unsigned)id, b, (unsigned)r);
    if (id >= 0) sceKernelFreeMemBlock(id);

    SceKernelAllocMemBlockKernelOpt opt;         // may not be NULL: kubridge copies it without looking (this stopped 0.1.0)
    memset(&opt, 0, sizeof opt);
    opt.size = sizeof opt;
    b = NULL;
    id = kuKernelAllocMemBlock("bh_rwx", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, (SceSize)n, &opt);
    if (id >= 0 && sceKernelGetMemBlockBase(id, &b) >= 0 && (r = kuKernelMemProtect(b, (SceSize)n, RWX)) >= 0) return b;
    LOGE("vita", "runnable memory, second way: block %#x at %p, rights %#x", (unsigned)id, b, (unsigned)r);
    if (id >= 0) sceKernelFreeMemBlock(id);
    return NULL;
}
void *plat_alloc_exec(size_t size) {
    static char *area;
    static size_t left;
    void *p = NULL;
    size = (size + 0xfff) & ~(size_t)0xfff;
    sceKernelLockLwMutex(&g_exec_lock, 1, NULL);
    if (size > left) {
        size_t n = (size + 0xfffff) & ~(size_t)0xfffff;
        char *b = exec_block(n);
        if (b) { area = b; left = n; memset(b, 0, n); LOGI("vita", "runnable memory: %u KB at %p", (unsigned)(n / 1024), (void *)b); }
    }
    if (size <= left) { p = area; area += size; left -= size; }
    sceKernelUnlockLwMutex(&g_exec_lock, 1);
    return p;
}
// Writes a function that answers a number, runs it, changes it and runs it again: right rights and working cache flushes.
bool plat_vita_exec_ok(void) {
    uint32_t *code = plat_alloc_exec(4096);
    if (!code) return false;
    for (unsigned k = 0; k < 8; k++) {
        code[0] = 0xe3a00000u | (k * 17 + 3);    // mov r0, #...
        code[1] = 0xe12fff1eu;                   // bx lr
        plat_flush_code(code, 8);
        unsigned got = ((unsigned (*)(void))(uintptr_t)code)();
        if (got != k * 17 + 3) { LOGE("vita", "runnable memory answers %u instead of %u", got, k * 17 + 3); return false; }
    }
    LOGI("vita", "runnable memory works");
    return true;
}
// A few very large blocks (the databases of the saved worlds): straight from the system, so that they do not cut up the heap.
void *plat_big_alloc(size_t size) {
    void *p = NULL;
    SceUID id = sceKernelAllocMemBlock("bh_big", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, (SceSize)((size + 0xfff) & ~(size_t)0xfff), NULL);
    if (id < 0 || sceKernelGetMemBlockBase(id, &p) < 0) { LOGI("vita", "no room for a block of %u MB at the moment (%#x)", (unsigned)(size >> 20), (unsigned)id); return NULL; }
    memset(p, 0, size);
    LOGI("vita", "a block of %u MB for a saved world", (unsigned)(size >> 20));
    return p;
}
void plat_big_free(void *p, size_t size) {
    SceUID id = sceKernelFindMemBlockByAddr(p, (SceSize)size);
    if (id < 0 || sceKernelFreeMemBlock(id) < 0) LOGW("vita", "a large block could not be given back");
}
uintptr_t plat_image_area(void) { return IMAGE_AREA; }

// Is kubridge there? (an unresolved kubridge import fails instead of answering)
bool plat_vita_kubridge_ok(void) {
    SceKernelAllocMemBlockKernelOpt opt;
    memset(&opt, 0, sizeof opt);
    opt.size = sizeof opt;
    SceUID id = kuKernelAllocMemBlock("bh_probe", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1000, &opt);
    if (id < 0) return false;
    sceKernelFreeMemBlock(id);
    return true;
}

const char *plat_data_dir(void) { return "ux0:data/blockheads"; }
uint64_t plat_ms(void) { return sceKernelGetProcessTimeWide() / 1000; }
uint64_t plat_us(void) { return sceKernelGetProcessTimeWide(); }
void plat_sleep_ms(unsigned ms) { sceKernelDelayThread(ms * 1000); }
bool plat_is_bench(void) { return false; }

int64_t plat_realtime_us(void) {
    SceRtcTick t;
    sceRtcGetCurrentTickUtc(&t);                  // microseconds since 0001-01-01
    return (int64_t)t.tick - 62135596800LL * 1000000LL;
}

int32_t plat_utc_offset_s(void) {
    static int cached = -100000;
    if (cached == -100000) {
        int tz = 0, dst = 0;
        sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_TIME_ZONE, &tz);           // minutes
        sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_DAYLIGHT_SAVINGS, &dst);
        cached = (tz + (dst ? 60 : 0)) * 60;
    }
    return cached;
}

void plat_yield(void) { sceKernelDelayThread(10); }          // the C library's sched_yield() sleeps a whole millisecond
uint32_t plat_thread_id(void) { return (uint32_t)sceKernelGetThreadId(); }
uint64_t plat_thread_ran_us(uint32_t id) {
    SceKernelThreadInfo i;
    memset(&i, 0, sizeof i);
    i.size = sizeof i;
    return id && sceKernelGetThreadInfo((SceUID)id, &i) >= 0 ? (uint64_t)i.runClocks : 0;
}

void plat_random(void *buf, size_t n) {
    unsigned char *p = buf;
    while (n) {
        size_t k = n < 64 ? n : 64;
        sceKernelGetRandomNumber(p, (SceSize)k);
        p += k;
        n -= k;
    }
}

bool plat_disk_space(const char *host_path, uint64_t *total, uint64_t *avail) {
    char dev[8] = "ux0:";
    const char *colon = strchr(host_path, ':');
    if (colon && colon - host_path < 6) { memcpy(dev, host_path, (size_t)(colon - host_path + 1)); dev[colon - host_path + 1] = 0; }
    struct { SceOff max_size, free_size; SceSize cluster_size; void *unk; } info;
    memset(&info, 0, sizeof info);
    if (sceIoDevctl(dev, 0x3001, NULL, 0, &info, sizeof info) < 0) return false;
    *total = (uint64_t)info.max_size;
    *avail = (uint64_t)info.free_size;
    return true;
}

void plat_exit(int code) {
    log_flush();
    sceKernelExitProcess(code);
    for (;;) sceKernelDelayThread(1000000);
}

// ---- sound: blocks of 1024 stereo samples; sceAudioOutOutput() waits until the one before has started --------------
#define GRAIN 1024
static int g_port = -1;
static int16_t g_pcm[3][GRAIN * 2];              // one playing, one waiting, one being filled
static int g_buf, g_fill;
bool plat_audio_open(int rate) {
    if (g_port >= 0) return true;                // the BGM port takes other rates than 48000 Hz
    g_port = sceAudioOutOpenPort(rate == 48000 ? SCE_AUDIO_OUT_PORT_TYPE_MAIN : SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, rate, SCE_AUDIO_OUT_MODE_STEREO);
    if (g_port < 0) { LOGE("vita", "no sound output at %d Hz (%#x)", rate, (unsigned)g_port); return false; }
    LOGI("vita", "sound output: %d Hz", rate);
    return true;
}
void plat_audio_write(const int16_t *s, int frames) {
    if (g_port < 0) { sceKernelDelayThread((SceUInt)(frames * 1000 / 44) ); return; }    // no sound, but the game's mixer keeps its pace
    while (frames > 0) {
        int n = GRAIN - g_fill < frames ? GRAIN - g_fill : frames;
        memcpy(g_pcm[g_buf] + g_fill * 2, s, (size_t)n * 4);
        s += n * 2;
        frames -= n;
        g_fill += n;
        if (g_fill < GRAIN) return;
        sceAudioOutOutput(g_port, g_pcm[g_buf]);
        g_buf = (g_buf + 1) % 3;
        g_fill = 0;
    }
}
void plat_audio_silence(void) { g_fill = 0; }

// ---- crashes: kubridge's exception handlers ---------------------------------------------------------
static void on_exception(KuKernelExceptionContext *e) {
    CrashInfo c;
    memset(&c, 0, sizeof c);
    const SceUInt32 *r = &e->r0;                  // r0..r12, sp, lr, pc follow each other
    for (int i = 0; i < 16; i++) c.r[i] = r[i];
    c.cpsr = e->SPSR;
    c.fault_addr = e->FAR;
    c.what = e->exceptionType == KU_KERNEL_EXCEPTION_TYPE_DATA_ABORT ? "memory fault (data abort)" :
             e->exceptionType == KU_KERNEL_EXCEPTION_TYPE_PREFETCH_ABORT ? "memory fault (prefetch abort)" : "illegal instruction";
    crash_report(&c);
    plat_exit(1);
}

uintptr_t plat_stack_end(uintptr_t sp) {
    SceKernelThreadInfo info;
    memset(&info, 0, sizeof info);
    info.size = sizeof info;
    if (sceKernelGetThreadInfo(sceKernelGetThreadId(), &info) < 0) return 0;
    uintptr_t lo = (uintptr_t)info.stack, hi = lo + info.stackSize;
    return sp >= lo && sp < hi ? hi : 0;
}

void plat_install_crash_handler(void) {
    KuKernelExceptionHandlerOpt opt = { .size = sizeof opt };
    kuKernelRegisterExceptionHandler(KU_KERNEL_EXCEPTION_TYPE_DATA_ABORT, on_exception, NULL, &opt);
    kuKernelRegisterExceptionHandler(KU_KERNEL_EXCEPTION_TYPE_PREFETCH_ABORT, on_exception, NULL, &opt);
    kuKernelRegisterExceptionHandler(KU_KERNEL_EXCEPTION_TYPE_UNDEFINED_INSTRUCTION, on_exception, NULL, &opt);
}
int plat_battery(void) { const int n = scePowerGetBatteryLifePercent(); return n < 0 ? 0 : n; }
bool plat_charging(void) { return scePowerIsBatteryCharging() || scePowerIsPowerOnline(); }
void plat_helper_thread(const char *name) {      // a higher number is less important: normal is 160, the least 191
    const SceUID me = sceKernelGetThreadId();
    const int was = sceKernelGetThreadCurrentPriority(), r = sceKernelChangeThreadPriority(me, 176);
    LOGI("vita", "a helper: %s, priority %d -> %d (%#x)", name, was, sceKernelGetThreadCurrentPriority(), (unsigned)r);
}
