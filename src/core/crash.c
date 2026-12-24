#include "crash.h"
#include "log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <stdio.h>

static const char *where(uint32_t a, char *buf, size_t n) {
    if (so_module_at(a)) return so_describe(a, buf, n);
    snprintf(buf, n, "%#x", a);
    return buf;
}

void crash_where(uint32_t a, const char *what) { char b[160]; LOGE("crash", "%s %s", what, where(a, b, sizeof b)); }   // for the bench's memory checker

#ifndef CRASH_ENTRIES
#define CRASH_ENTRIES 24
#endif
void crash_report(const CrashInfo *c) {
    char b1[160], b2[160];
    LOGE("crash", "%s at %s (fault address %#x)", c->what, where(c->r[15], b1, sizeof b1), c->fault_addr);
    LOGE("crash", "called from %s", where(c->r[14], b2, sizeof b2));
    for (int i = 0; i < 16; i += 4)
        LOGE("crash", "r%-2d %08x  r%-2d %08x  r%-2d %08x  r%-2d %08x", i, c->r[i], i + 1, c->r[i + 1], i + 2, c->r[i + 2], i + 3, c->r[i + 3]);
    // The game's ARM code keeps a frame chain: fp points at the caller's saved fp, the return address above it.
    // Never read past the top of the stack: that page isn't there and the report itself would fault.
    uint32_t sp0 = c->r[13], end = (uint32_t)plat_stack_end(sp0);
    if (!end || end < sp0) end = (sp0 | 0xfff) + 1;
    uint32_t fp = c->r[11];
    for (int depth = 0; depth < 32 && fp >= sp0 && fp + 8 <= end && !(fp & 3); depth++) {
        uint32_t prev = ((const uint32_t *)(uintptr_t)fp)[0], lr = ((const uint32_t *)(uintptr_t)fp)[1];
        if (!so_module_at(lr & ~1u)) break;
        LOGE("crash", "  frame %d: %s", depth, where(lr, b1, sizeof b1));
        if (prev <= fp) break;
        fp = prev;
    }
    // Return addresses into the game's code on the stack, newest first
    const uint32_t *sp = (const uint32_t *)(uintptr_t)c->r[13];
    int found = 0;
    for (int i = 0; i < 4096 && found < CRASH_ENTRIES && sp0 + 4u * (uint32_t)i + 4 <= end; i++) {
        uint32_t v = sp[i];
        if (so_module_at(v & ~1u)) { LOGE("crash", "  stack[%d] %s", i, where(v, b1, sizeof b1)); found++; }
    }
    log_flush();
}
