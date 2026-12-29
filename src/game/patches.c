// Fixes inside the game's libraries. The places and causes in CoreFoundation and CoreGraphics were found by
// the reviveheads project (github.com/Harkavya/reviveheads, MIT, (c) 2026 Harkavya), which got this same
// APK running on 64-bit Android. Every place is checked against the original code first, so another
// version of a library is left alone and the log says so.
#include "patches.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static uintptr_t base_of(const char *lib) {
    for (const SoModule *m = so_modules(); m; m = m->next) if (!strcmp(m->name, lib)) return m->base;
    return 0;
}
static bool put(const char *what, uintptr_t at, const uint32_t *want, const uint32_t *now, size_t n) {
    if (memcmp((const void *)at, want, n * 4)) { LOGW("patch", "%s: not the code expected at %#x; left alone", what, (unsigned)at); return false; }
    plat_code_write((void *)at, now, n * 4);
    plat_flush_code((void *)at, n * 4);
    return true;
}

// Apportable built CoreFoundation with its assertions compiled out: each NULL check compares and then
// falls through three empty branches. Those three words now return 0 instead.
#define MOV_R0_0 0xe3a00000u
#define EP_FP { MOV_R0_0, 0xe1a0d00bu /* mov sp, fp */, 0xe8bd8800u /* pop {fp, pc} */ }
#define EP_R4 { MOV_R0_0, 0xe24bd008u /* sub sp, fp, #8 */, 0xe8bd8c10u /* pop {r4, sl, fp, pc} */ }
static const struct { uint32_t at; uint32_t code[3]; } g_cf_null[] = {
    {0x107224, EP_FP}, {0x1080f8, EP_FP}, {0x108188, EP_FP}, {0x108a5c, EP_FP}, {0x108ab0, EP_FP}, {0x108af8, EP_FP},
    {0x108b48, EP_R4}, {0x108d4c, EP_FP}, {0x108e9c, EP_R4}, {0x108eb8, EP_R4}, {0x10914c, EP_R4},
};
uintptr_t g_patch_is_objc_next;
extern void patch_cf_is_objc(void);

static void core_foundation(uintptr_t b) {
    static const uint32_t empty[3] = { 0xeaffffffu, 0xeaffffffu, 0xeaffffffu };   // b to the next instruction, three times
    int n = 0;
    for (size_t i = 0; i < sizeof g_cf_null / sizeof g_cf_null[0]; i++) n += put("CF null check", b + g_cf_null[i].at, empty, g_cf_null[i].code, 3);
    static const uint32_t isobjc[2] = { 0xe5900000u /* ldr r0, [r0] */, 0xe1a00420u /* lsr r0, r0, #8 */ };
    if (!memcmp((const void *)(b + 0x107bb0), isobjc, 8)) {
        g_patch_is_objc_next = b + 0x107bb8;
        so_hook_arm(b + 0x107bb0, (void *)patch_cf_is_objc);
        n++;
    } else LOGW("patch", "CF_IS_OBJC: not the code expected; left alone");
    // Saving settings: write, read back, compare, and try again for ever while holding the settings lock.
    // One try is enough.
    static const uint32_t retry[1] = { 0x1affffcau }, once[1] = { 0xe1a00000u };
    n += put("settings retry", b + 0x1a67d8, retry, once, 1);
    LOGI("patch", "CoreFoundation: %d of 13 fixes in place", n);
}

// dns_configuration_copy() reserves 4 bytes for a structure it fills to 16 and more.
static void system_library(uintptr_t b) {
    static const uint32_t small[1] = { 0xe3001004u /* movw r1, #4 */ }, enough[1] = { 0xe3001040u /* movw r1, #64 */ };
    LOGI("patch", "libSystem: %d of 1 fixes in place", put("DNS settings block", b + 0xeb47c, small, enough, 1));
}

static void *(*g_msg)(void *, void *);            // objc_msgSend for messages without arguments
static void *(*g_sel)(const char *);
static void *send(void *obj, const char *message) { return obj ? g_msg(obj, g_sel(message)) : NULL; }
void *patch_send(void *obj, const char *message) { return send(obj, message); }
void *patch_send1(void *obj, const char *message, void *with) { return obj ? ((void *(*)(void *, void *, void *))(void (*)(void))g_msg)(obj, g_sel(message), with) : NULL; }

// Objective-C exceptions say what went wrong in words: put those in the log.
static void (*g_throw)(void *);
static void on_throw(void *exc) {
    const char *name = send(send(exc, "name"), "UTF8String"), *reason = send(send(exc, "reason"), "UTF8String");
    LOGW("objc", "exception %s: %s", name ? name : "?", reason ? reason : "?");
    g_throw(exc);
}

// -[EvolutionAppDelegate checkGDPR] asks Noodlecake's server (gone) whether to ask for consent to advertising and tracking,
// and then starts those services. The port has none of them, so there is nothing to ask: go on to the game.
static void check_consent(void *self, void *cmd) {
    (void)cmd;
    LOGI("patch", "no advertising or tracking services: consent question skipped");
    send(send(self, "viewController"), "gdprCheckComplete");
}

// main() asks for the largest iPhone screen that fits (screen mode 11): on 960x544 that is the very first one, 480x320.
// Mode 12 is the real screen, 960x544 pixels at 1.6 pixels a point.
static void application(uintptr_t b) {
    static const uint32_t iphone[1] = { 0xe300500bu /* movw r5, #11 */ }, real[1] = { 0xe300500cu /* movw r5, #12 */ };
    LOGI("patch", "game: %d of 1 fixes in place", put("screen mode", b + 0x9c5260, iphone, real, 1));
}

// CGFontCreateWithFontName(): the tutorial's texts ask for Helvetica, which only an iPhone has, and nobody checks the
// answer. Any font that is not there becomes the game's own, which it brings along itself.
static void *font_by_name(void *name) {
    static void *(*get)(int, void *), *(*make)(void *, const char *, uint32_t), *(*retain)(void *), *own;
    if (!get) {
        get = (void *(*)(int, void *))so_symbol_any("CGFontDBGetFontWithName");
        make = (void *(*)(void *, const char *, uint32_t))so_symbol_any("CFStringCreateWithCString");
        retain = (void *(*)(void *))so_symbol_any("CFRetain");
        own = make(NULL, "BlockheadsFont-Regular", 0x08000100 /* UTF-8 */);
    }
    void *f = get(0, name);
    if (!f) f = get(0, own);
    return f ? retain(f) : NULL;
}

// Replaces a method of the game; its first instruction must be the one seen when the fix was written.
static void replace(const char *lib, const char *what, uint32_t at, uint32_t first, void *with) {
    uintptr_t b = base_of(lib);
    if (!b) return;
    if (*(const uint32_t *)(b + at) != first) { LOGW("patch", "%s: not the code expected; left alone", what); return; }
    so_hook_arm(b + at, with);
}

// A door has a panel on both sides of its square, exactly on the line: in the same plane as the side of a wall next to it. The graphics
// chip then has to choose between the two; on the Vita the wall won while the door stood still, and the panel flashed up while it moved.
// Trapdoors and gates are a little inside of their square; now doors are too (0.484 instead of 0.5, both where they rest and where they move).
static void doors_inside(void) {
    enum { HALF = 0xeeb61a00, LESS = 0xeeb51a0f };                          // vmov.f32 s2, #0.5 and #0.484375
    static const uint32_t at[2] = { 0x76f618, 0x76ba54 };
    const uintptr_t b = base_of("libApplication.so");
    if (!b) return;
    if (*(const uint32_t *)(b + at[0]) != HALF || *(const uint32_t *)(b + at[1]) != HALF) { LOGW("patch", "doors: not the code expected; left alone"); return; }
    if (plat_is_bench() && getenv("BH_OLD_DOORS")) return;
    for (int i = 0; i < 2; i++) { const uint32_t w = LESS; plat_code_write((void *)(b + at[i]), &w, 4); plat_flush_code((void *)(b + at[i]), 4); }
}

// The big map is made of small pictures from the memory card, one for each 32 x 32 squares. -[MapUI render:...] reads up to 16 of them in one picture, from the
// middle to both sides, 10 ms each on a Vita: a log of 27 December 2026 had two stops of 0.2 s in a row each time the map opened. Now it reads two in a
// picture; the map is complete half a second later.
static void map_in_turn(void) {
    enum { SIXTEEN = 0xe3500010, TWO = 0xe3500002 };                        // cmp r0, #16 and #2: how many it has read in this picture
    static const uint32_t at[2] = { 0x9c9d04, 0x9ca01c };
    const uintptr_t b = base_of("libApplication.so");
    if (!b) return;
    if (*(const uint32_t *)(b + at[0]) != SIXTEEN || *(const uint32_t *)(b + at[1]) != SIXTEEN) { LOGW("patch", "the map: not the code expected; left alone"); return; }
    if (plat_is_bench() && getenv("BH_OLD_MAP")) return;
    for (int i = 0; i < 2; i++) { const uint32_t w = TWO; plat_code_write((void *)(b + at[i]), &w, 4); plat_flush_code((void *)(b + at[i]), 4); }
}

// Where he is told to put something there is a box with a picture of it until he is there. The box for a rail lay flat on the ground, a quarter turn from
// all others: seen from the side it was a line, and from above it was empty, because its picture shows its back. Now it stands up like the others.
static void rail_box(void) {
    enum { NOT_A_RAIL = 0x1a00005f, NEVER = 0xea00005f };                   // bne, b: over the quarter turn
    const uintptr_t b = base_of("libApplication.so"), at = b + 0xc594dc;
    if (!b) return;
    if (*(const uint32_t *)at != NOT_A_RAIL || *(const uint32_t *)(at - 4) != 0xe35000c7u /* cmp r0, #199: the rail */) { LOGW("patch", "rails: not the code expected; left alone"); return; }
    const uint32_t w = NEVER;
    plat_code_write((void *)at, &w, 4);
    plat_flush_code((void *)at, 4);
}

// Study aid: BH_TRACE="name=0xaddress;..." (libApplication; "S:", "C:", "F:" or "V:" before a name means libSystem,
// CoreFoundation, Foundation or libv, and a $ in a V: name that the first argument is text; tools/trace.py makes the list for methods) logs each function and its arguments when it starts. Needs a first pair of instructions that do not use pc.
// OpenAL "converts" every sound it is given from 16 bits to 16 bits, one sample and four function calls at a time.
static void copy_samples(int16_t *to, const int16_t *from, uint32_t n) { memmove(to, from, (size_t)n * 2); }

// See patches.S. Of the 2048x2048 picture of all blocks, this was more than a second.
uintptr_t g_patch_join_next;
extern void patch_join(void);
void patch_join_pixels(const uint8_t *frame);
void patch_join_pixels(const uint8_t *frame) {
#define LOCAL(type, at) (*(type const *)(const void *)(frame - (at)))
    const uint32_t n = LOCAL(uint32_t, 0xa0) * LOCAL(uint32_t, 0xa4), step = LOCAL(uint32_t, 0xb8), alpha_step = LOCAL(uint32_t, 0xe0);
    const uint8_t *from = LOCAL(const uint8_t *, 0xbc), *alpha = LOCAL(const uint8_t *, 0xe4);
    uint8_t *to = LOCAL(uint8_t *, 0xe8);
#undef LOCAL
    if ((int)step == 4 && !((uintptr_t)from & 3) && !((uintptr_t)to & 3)) {                     // the usual case, a word at a time
        const uint32_t *p = (const uint32_t *)(const void *)from;
        uint32_t *q = (uint32_t *)(void *)to;
        uint32_t i = 0;
        for (; i + 8 <= n; i += 8) {             // a cache line; the memory is asked for the next ones early, waiting for it is most of the work
            __builtin_prefetch(p + i + 64); __builtin_prefetch(alpha + 64 * alpha_step); __builtin_prefetch(q + i + 64, 1);
            for (uint32_t k = 0; k < 8; k++, alpha += alpha_step) q[i + k] = (p[i + k] & 0xffffffu) | (uint32_t)*alpha << 24;
        }
        for (; i < n; i++, alpha += alpha_step) q[i] = (p[i] & 0xffffffu) | (uint32_t)*alpha << 24;
        if (plat_is_bench() && !getenv("BH_A9")) {                                               // the same as byte by byte?
            uint32_t bad = 0;
            alpha -= (size_t)n * alpha_step;
            for (uint32_t i = 0; i < n; i++) bad += to[i * 4] != from[i * 4] || to[i * 4 + 1] != from[i * 4 + 1] || to[i * 4 + 2] != from[i * 4 + 2] || to[i * 4 + 3] != alpha[(size_t)i * alpha_step];
            LOGI("patch", "%u pixels joined with their transparency (%u a pixel), %u wrong", n, alpha_step, bad);
        }
        return;
    }
    const uint32_t g = (int)step > 1 ? 1 : 0, b = (int)step > 1 ? 2 : 0;   // one value a pixel: grey
    for (uint32_t i = 0; i < n; i++, from += step, alpha += alpha_step, to += 4) { to[0] = from[0]; to[1] = from[g]; to[2] = from[b]; to[3] = *alpha; }
}

static void trace_hit(const char *name, const uint32_t *r) {
    if (name[0] == 'V' && strchr(name, '$')) { LOGI("trace", "%s \"%s\" (%#x) from %#x", name, r[0] ? (const char *)(uintptr_t)r[0] : "", r[1], r[5]); return; }
    LOGI("trace", "%s (%#x %#x %#x %#x) from %#x", name, r[0], r[1], r[2], r[3], r[5]); }
static void trace_setup(void) {
    const char *e = getenv("BH_TRACE");
    uintptr_t b = base_of("libApplication.so");
    if (!e || !b) return;
    char *list = strdup(e);
    uint32_t *area = plat_alloc_exec(16384);
    int used = 0;
    for (char *t = strtok(list, ";"); t && used + 16 <= 4096; t = strtok(NULL, ";")) {
        char *eq = strrchr(t, '=');
        if (!eq) continue;
        *eq = 0;
        uintptr_t lib = t[1] != ':' ? b : base_of(t[0] == 'S' ? "libSystem.so" : t[0] == 'F' ? "libFoundation.so" : t[0] == 'V' ? "libv.so" : "libCoreFoundation.so");
        uintptr_t at = lib + strtoul(eq + 1, NULL, 16);
        const uint32_t *o = (const uint32_t *)at;
        if ((o[0] >> 16) != 0xe92d || ((o[1] & 0x000f0000) == 0x000f0000)) continue;   // uses pc: cannot be moved
        uint32_t *c = area + used;
        uint32_t code[13] = { 0xe92d500fu /* push {r0-r3, ip, lr} */, 0xe1a0100du /* mov r1, sp */, 0xe59f0014u /* ldr r0, name */, 0xe59fc014u /* ldr ip, fn */,
            0xe12fff3cu /* blx ip */, 0xe8bd500fu /* pop {r0-r3, ip, lr} */, ((uint32_t *)at)[0], ((uint32_t *)at)[1],
            0xe59ff004u /* ldr pc, back */, (uint32_t)(uintptr_t)t, (uint32_t)(uintptr_t)trace_hit, (uint32_t)at + 8, 0 };
        code[2] = 0xe59f0000u | (36 - 8 - 8); code[3] = 0xe59fc000u | (40 - 12 - 8); code[8] = 0xe59ff000u | (44 - 32 - 8);
        memcpy(c, code, sizeof code);
        used += 16;
        plat_flush_code(c, sizeof code);
        so_hook_arm(at, c);
        LOGD("trace", "watching %s at %#x (%08x %08x)", t, (unsigned)at, (unsigned)((uint32_t *)at)[0], (unsigned)((uint32_t *)at)[1]);
    }
}

void patches_apply(void) {
    trace_setup();
    uintptr_t t = (uintptr_t)so_symbol_any("objc_exception_throw");
    if (t && !(t & 1)) g_throw = (void (*)(void *))so_hook_arm_keep(t, (void *)on_throw);
    g_msg = (void *(*)(void *, void *))so_symbol_any("objc_msgSend");
    g_sel = (void *(*)(const char *))so_symbol_any("sel_registerName");
    doors_inside();
    rail_box();
    map_in_turn();
    replace("libApplication.so", "checkGDPR", 0xcb4174, 0xe92d4c70u, (void *)check_consent);
    replace("libCoreGraphics.so", "missing fonts", 0xa5dc0, 0xe92d4800u, (void *)font_by_name);
    replace("libOpenAL.so", "copying sounds", 0xa51c, 0xe92d4800u, (void *)copy_samples);
    uintptr_t app = base_of("libApplication.so");
    const uint32_t loop[3] = { 0xe51b00ecu /* ldr r0, [r11, #-0xec] */, 0xe51b10a0u, 0xe51b20a4u }, jump[2] = { 0xe51ff004u /* ldr pc, [pc, #-4] */, (uint32_t)(uintptr_t)patch_join };
    if (app && !memcmp((const void *)(app + 0x9a815c), loop, sizeof loop) && *(const uint32_t *)(app + 0x9a82b4) == 0xeaffffa8u /* back to its start */) {
        g_patch_join_next = app + 0x9a82d0;
        plat_code_write((void *)(app + 0x9a815c), jump, sizeof jump);
        plat_flush_code((void *)(app + 0x9a815c), sizeof jump);
    } else if (app) LOGW("patch", "joining pictures: not the code expected");
    if (app) application(app);
    uintptr_t sys = base_of("libSystem.so");
    if (sys) system_library(sys);
    uintptr_t cf = base_of("libCoreFoundation.so");
    if (cf) core_foundation(cf);
}
