// For every loose item, button and text the game asks its cache "the shader named X with the arrays A, B, C and the values D, E, F",
// builds both lists for that, asks for the picture named Y, and then looks up every value's place as a number object in a list.
// The answers are always the same. A name that is written in the game itself (a constant) is looked up once here and then
// remembered by its address, lists made of such names at the same place in the code are kept, and a plain number or a place in a
// list is read directly. Whatever is not of that kind goes to the original.
#include "names.h"
#include "objc.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static uintptr_t g_app, g_app_end;
static bool constant(const void *p) { return (uintptr_t)p - g_app < g_app_end - g_app; }
static int g_verify;                             // bench, BH_NAMES_CHECK=1: asks the original too
static unsigned long g_checked, g_wrong;
static void same(const char *what, bool ok) {
    if (!ok && g_wrong++ < 20) printf("BH_NAMES_CHECK: %s differs\n", what);
    if (++g_checked % 200000 == 0) printf("BH_NAMES_CHECK: %lu compared, %lu wrong\n", g_checked, g_wrong);
}

// ---- numbers and lists of CoreFoundation ------------------------------------------------------------------------
static int (*g_int)(void *, void *);
static int int_value(uint8_t *number, void *cmd) {                        // -[__NSCFNumber intValue]
    if ((number[4] & 31) != 3) return g_int(number, cmd);                 // 3: 32 bits with a sign
    int v = *(const int *)(const void *)(number + 8);
    if (g_verify) same("a number", v == g_int(number, cmd));
    return v;
}
static void *(*g_at)(void *, void *, unsigned);
static void *object_at(uint8_t *list, void *cmd, unsigned i) {            // -[__NSCFArray objectAtIndex:]
    if (i < *(const unsigned *)(const void *)(list + 8)) {
        const int kind = list[4] & 3;
        void *const *items = NULL;
        if (kind == 0) items = (void *const *)(const void *)(list + ((list[4] >> 2 & 3) == 3 ? 44 : 24));       // never changes: right behind the head
        else if (kind == 2) { const unsigned *d = *(const unsigned *const *)(const void *)(list + 20); if (d) items = (void *const *)(const void *)(d + 2 + d[0]); }
        if (items) { if (g_verify) same("a list", items[i] == g_at(list, cmd, i)); return items[i]; }
    }
    return g_at(list, cmd, i);
}

// ---- lists of constant names --------------------------------------------------------------------------------------
#define NLIST 8
typedef struct { uintptr_t from; int n; void *name[NLIST]; void *list; } List;
static List g_lists[256];
static void *g_array_class;
static void *with_objects(void *class, void *cmd, void *first, ...) {     // +[NSArray arrayWithObjects:]
    (void)cmd;
    void *all[256];
    int n = 0, fixed = 0;
    va_list ap;
    va_start(ap, first);
    for (void *o = first; o && n < 256; o = va_arg(ap, void *)) { all[n++] = o; fixed += constant(o); }
    va_end(ap);
    uintptr_t from = (uintptr_t)__builtin_return_address(0);
    if (n > 0 && n <= NLIST && fixed == n && class == g_array_class && constant((void *)from)) {
        List *l = &g_lists[(from >> 2 ^ from >> 10) & 255];
        for (int k = 0; k < 4 && l->from && l->from != from; k++) l = l == g_lists + 255 ? g_lists : l + 1;
        if (l->from == from && l->n == n && !memcmp(l->name, all, (size_t)n * sizeof *all)) return l->list;
        if (!l->from) {                          // the place is only ever filled once: another thread may be reading
            void *made = SEND(SEND(class, "arrayWithObjects:count:", all, n), "retain");
            l->n = n; memcpy(l->name, all, (size_t)n * sizeof *all); l->list = made;
            __atomic_store_n(&l->from, from, __ATOMIC_RELEASE);
            return made;
        }
    }
    return SEND(class, "arrayWithObjects:count:", all, n);
}

// ---- shaders and pictures --------------------------------------------------------------------------------------------
typedef struct { void *name, *cache, *found; } Known;
static Known g_known[512];
static uint32_t g_thread;                         // only the thread that draws remembers and is answered here
static int g_nknown;
static Known *known(void *cache, void *name) {
    if (!constant(name) || g_thread != plat_thread_id()) return NULL;
    for (unsigned h = (unsigned)((uintptr_t)name >> 4), k = 0; k < 16; k++) { Known *e = &g_known[(h + k) & 511]; if (!e->name || (e->name == name && e->cache == cache)) return e; }
    return NULL;
}
#define REMEMBERED(what, ask) \
    Known *e = known(self, name); \
    if (e && e->name) { if (g_verify) same(what, e->found == ask); return e->found; } \
    void *found = ask; \
    if (e && found && !e->name) { *e = (Known){ name, self, found }; g_nknown++; } \
    return found;
static void *(*g_texture)(void *, void *, void *), *(*g_texture_mip)(void *, void *, void *, int), *(*g_texture_alpha)(void *, void *, void *, void *), *(*g_shader)(void *, void *, void *, void *, void *);
static void *texture(void *self, void *cmd, void *name) { REMEMBERED("a picture", g_texture(self, cmd, name)) }
static void *texture_mip(void *self, void *cmd, void *name, int mip) { REMEMBERED("a picture", g_texture_mip(self, cmd, name, mip)) }
static void *texture_alpha(void *self, void *cmd, void *name, void *alpha) { REMEMBERED("a picture", g_texture_alpha(self, cmd, name, alpha)) }
static void *shader(void *self, void *cmd, void *name, void *arrays, void *values) { REMEMBERED("a shader", g_shader(self, cmd, name, arrays, values)) }
static void forget(void) { memset(g_known, 0, sizeof g_known); g_nknown = 0; }
static void *(*g_purge)(void *, void *), *(*g_change)(void *, void *, int), *(*g_dealloc)(void *, void *);
static void *purge(void *self, void *cmd) { forget(); return g_purge(self, cmd); }
static void *change(void *self, void *cmd, int hd) { forget(); void *r = g_change(self, cmd, hd); forget(); return r; }
static void *dealloc(void *self, void *cmd) { forget(); return g_dealloc(self, cmd); }
void names_thread(void) {                       // by now the game's classes are there
    void *(*class_named)(const char *) = (void *(*)(const char *))so_symbol_any("objc_getClass");
    g_thread = plat_thread_id();
    g_array_class = class_named ? class_named("NSArray") : NULL;
}

void names_setup(uintptr_t app) {
    static const struct { uint32_t at; void *with, *original; } hooks[] = {                // the cache's functions; they all begin with these two instructions
        { 0xdb10a8, (void *)texture, &g_texture }, { 0xdb1364, (void *)texture_mip, &g_texture_mip }, { 0xdb0d94, (void *)texture_alpha, &g_texture_alpha }, { 0xdb1624, (void *)shader, &g_shader },
        { 0xdb1a20, (void *)purge, &g_purge }, { 0xdb1ac0, (void *)change, &g_change }, { 0xdb0c94, (void *)dealloc, &g_dealloc } };
    const SoModule *a = so_module_at(app), *cf = NULL;
    for (const SoModule *m = so_modules(); m; m = m->next) if (!strcmp(m->name, "libCoreFoundation.so")) cf = m;
    if (!a || !cf) return;
    if (plat_is_bench() && getenv("BH_NAMES_CHECK")) g_verify = atoi(getenv("BH_NAMES_CHECK"));
    if (g_verify < 0) return;
    g_app = a->base; g_app_end = a->base + a->span;
    int n = 0;
    for (size_t i = 0; i < sizeof hooks / sizeof *hooks; i++) n += (*(const uint32_t *)(app + hooks[i].at) & 0xffff4800u) == 0xe92d4800u && (*(const uint32_t *)(app + hooks[i].at + 4) & 0xfffff000u) == 0xe28db000u;
    // the first is "mov fp, sp" where a function saves nothing but fp and lr
    for (size_t i = 0; i < sizeof hooks / sizeof *hooks; i++) if (*(const uint32_t *)(app + hooks[i].at) == 0xe92d4800u && *(const uint32_t *)(app + hooks[i].at + 4) == 0xe1a0b00du) n++;
    if (n == (int)(sizeof hooks / sizeof *hooks)) for (size_t i = 0; i < sizeof hooks / sizeof *hooks; i++) *(void **)hooks[i].original = so_hook_arm_keep(app + hooks[i].at, hooks[i].with);
    else LOGW("names", "the cache of shaders and pictures is not the code expected (%d of 7)", n);
    static const uint32_t number[4] = { 0xe92d4800u, 0xe1a0b00du, 0xe24dd018u, 0xe3002009u }, list[3] = { 0xe92d4830u, 0xe28db008u, 0xe24dd038u }, with[4] = { 0xe24dd008u, 0xe92d4800u, 0xe1a0b00du, 0xe24dd048u };
    const uintptr_t c = cf->base;
    if (memcmp((void *)(c + 0x1d859c), number, sizeof number) || memcmp((void *)(c + 0x1c46e4), list, sizeof list) || memcmp((void *)(c + 0x1c2f3c), with, sizeof with)) { LOGW("names", "CoreFoundation's numbers and lists are not the code expected"); return; }
    *(void **)&g_int = so_hook_arm_keep(c + 0x1d859c, (void *)int_value);
    *(void **)&g_at = so_hook_arm_keep(c + 0x1c46e4, (void *)object_at);
    so_hook_arm(c + 0x1c2f3c, (void *)with_objects);
}
