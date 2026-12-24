// A plugin for qemu-arm: what does the drawing thread cost on a Cortex-A9? It follows calls and returns, counts instructions with
// the processor's rough costs and imitates its caches (32 KB each, 2 MB second level), so that walking through a lot of memory is as
// expensive here as on the Vita. The bench says when: system call 0xB0B0 with 1 (start, for the thread that says it) or 2 (stop, writes a9.txt).
#include <qemu-plugin.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

enum { NONE, CALL, INDIRECT, COND };
typedef struct Tb { uint32_t at, end, last_target; uint32_t cost, n; uint8_t kind, guess; uint64_t times, total; struct Tb *next; } Tb;      // costs in 1/8 cycles
typedef struct { uint32_t entry; int parent, next; uint64_t times, cost, wait, n, miss1, miss2; } Node;
#define NN (1 << 20)
#define NH (1 << 21)
static Node *g_node; static int *g_hash; static int g_nn = 1;
static struct { uint32_t ret; int node; uint32_t n; } g_stack[4096];
static int g_deep, g_cur;                        // the node we are in
static Tb *g_prev, *g_tb, *g_all;
static volatile int g_on = 0; static unsigned g_cpu = ~0u;
static qemu_plugin_id_t g_id;
static const char *g_out = "/tmp/a9.txt";

static int child(int parent, uint32_t entry) {
    uint32_t h = (entry * 2654435761u ^ (uint32_t)parent * 0x9E3779B1u) >> 11;
    for (;; h = (h + 1) & (NH - 1)) {
        int i = g_hash[h];
        if (!i) break;
        if (g_node[i].entry == entry && g_node[i].parent == parent) return i;
    }
    if (g_nn >= NN) return parent;
    g_node[g_nn] = (Node){ .entry = entry, .parent = parent };
    g_hash[h] = g_nn;
    return g_nn++;
}
// ---- caches ----
typedef struct { int sets, ways, shift; uint32_t *tag; uint32_t *age; uint32_t clock; } Cache;
static Cache D1 = { 256, 4, 5 }, I1 = { 256, 4, 5 }, L2 = { 8192, 8, 5 };
static void cache_new(Cache *c) { c->tag = calloc((size_t)(c->sets * c->ways), 4); c->age = calloc((size_t)(c->sets * c->ways), 4); }
static int cached(Cache *c, uint32_t line) {
    uint32_t s = (line & (uint32_t)(c->sets - 1)) * (uint32_t)c->ways, old = s;
    c->clock++;
    for (uint32_t i = s; i < s + (uint32_t)c->ways; i++) { if (c->tag[i] == line + 1) { c->age[i] = c->clock; return 1; } if (c->age[i] < c->age[old]) old = i; }
    c->tag[old] = line + 1; c->age[old] = c->clock;
    return 0;
}
#define L2_HIT (20 * 8)
#define L2_MISS (80 * 8)
static void wait_for(uint32_t c) { Node *n = &g_node[g_cur]; n->cost += c; n->wait += c; if (g_tb) g_tb->total += c; }
static void on_mem(unsigned cpu, qemu_plugin_meminfo_t info, uint64_t at, void *u) {
    (void)u;
    if (cpu != g_cpu || !g_on) return;
    uint32_t line = (uint32_t)at >> 5;
    if (cached(&D1, line)) return;
    Node *n = &g_node[g_cur];
    uint32_t c;
    if (cached(&L2, line)) { c = L2_HIT; n->miss1++; } else { c = L2_MISS; n->miss2++; }
    if (qemu_plugin_mem_is_store(info)) c /= 3;                  // the store buffer hides most of it
    wait_for(c);
}
static void on_tb(unsigned cpu, void *u) {
    if (cpu != g_cpu || !g_on) return;
    Tb *t = u, *p = g_prev;
    uint32_t extra = 0;
    if (p) {
        if (p->kind == CALL && t->at != p->end) {
            if (g_deep < 4095) { g_stack[g_deep].ret = p->end; g_stack[g_deep].node = g_cur; g_stack[g_deep].n = 0; g_deep++; }
            g_cur = child(g_cur, t->at); g_node[g_cur].times++;
            if (p->last_target != t->at) { extra += 8 * 8; p->last_target = t->at; }
        } else if (p->kind == INDIRECT) {
            int d = g_deep - 1;
            while (d >= 0 && d > g_deep - 200 && g_stack[d].ret != t->at) d--;
            if (d >= 0 && g_stack[d].ret == t->at) { g_cur = g_stack[d].node; g_deep = d; }
            else {
                uint32_t far = t->at > p->at ? t->at - p->at : p->at - t->at;
                if (g_deep && (far > 0x40000 || g_stack[g_deep - 1].n < 10)) { g_cur = child(g_stack[g_deep - 1].node, t->at); g_node[g_cur].times++; g_stack[g_deep - 1].n = 0; }
                if (p->last_target != t->at) { extra += 8 * 8; p->last_target = t->at; }
            }
        } else if (p->kind == COND) {
            int taken = t->at != p->end;
            if (taken != (p->guess >= 2)) extra += 8 * 8;
            if (taken) { if (p->guess < 3) p->guess++; } else if (p->guess) p->guess--;
        }
    }
    Node *n = &g_node[g_cur];
    if (g_deep) g_stack[g_deep - 1].n += t->n;
    n->n += t->n; n->cost += t->cost + extra;
    t->times++; t->total += t->cost + extra;
    g_tb = g_prev = t;
    for (uint32_t l = t->at >> 5; l <= (t->end - 1) >> 5; l++) if (!cached(&I1, l)) wait_for(cached(&L2, l) ? L2_HIT : L2_MISS);
}
static int is(const char *s, const char *with) { return !strncmp(s, with, strlen(with)); }
static uint32_t cost_of(const char *s) {
    if (is(s, "vdiv")) return strstr(s, "f64") ? 25 * 8 : 15 * 8;
    if (is(s, "vsqrt")) return strstr(s, "f64") ? 32 * 8 : 17 * 8;
    if (is(s, "vmrs")) return 4 * 8;
    if (is(s, "dmb") || is(s, "dsb") || is(s, "mcr")) return 20 * 8;
    if (is(s, "ldrex") || is(s, "strex")) return 5 * 8;
    if (is(s, "vld") || is(s, "vst")) return 12;
    if (is(s, "vmul") || is(s, "vmla") || is(s, "vmls") || is(s, "vcvt")) return strstr(s, "f64") ? 16 : 10;
    if (s[0] == 'v') return 9;
    if (is(s, "mul") || is(s, "mla") || is(s, "umull") || is(s, "smull") || is(s, "umlal")) return 16;
    if (is(s, "ldm") || is(s, "stm") || is(s, "push") || is(s, "pop") || is(s, "ldrd") || is(s, "strd")) { uint32_t n = 1; const char *b = strchr(s, '{'); for (; b && *b; b++) n += *b == ','; return 8 + n * 4; }
    if (is(s, "ldr")) return 10;
    if (is(s, "str")) return 8;
    return 6;
}
static void on_trans(qemu_plugin_id_t id, struct qemu_plugin_tb *tb) {
    (void)id;
    size_t n = qemu_plugin_tb_n_insns(tb);
    Tb *t = calloc(1, sizeof *t);
    t->at = (uint32_t)qemu_plugin_tb_vaddr(tb); t->n = (uint32_t)n; t->guess = 1;
    for (size_t i = 0; i < n; i++) {
        struct qemu_plugin_insn *in = qemu_plugin_tb_get_insn(tb, i);
        char *s = qemu_plugin_insn_disas(in);
        t->cost += cost_of(s);
        t->end = (uint32_t)qemu_plugin_insn_vaddr(in) + (uint32_t)qemu_plugin_insn_size(in);
        qemu_plugin_register_vcpu_mem_cb(in, on_mem, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_RW, NULL);
        if (i == n - 1) {
            char m[16] = ""; sscanf(s, "%15s", m);
            size_t l = strlen(m);
            if (!strcmp(m, "bl") || is(m, "blx") || (is(m, "bl") && l == 4)) t->kind = CALL;
            else if (is(m, "bx") || strstr(s, "pc}") || (is(m, "ldr") && strstr(s, " pc,")) || (is(m, "mov") && strstr(s, "pc,")) || (is(m, "add") && strstr(s, "pc,")) || is(m, "tb")) t->kind = INDIRECT;
            else if (m[0] == 'b' && m[1] && !is(m, "bic") && !is(m, "bfi") && !is(m, "bfc") && !is(m, "b.w") && !is(m, "bkpt")) t->kind = COND;
            else if (is(m, "cbz") || is(m, "cbnz")) t->kind = COND;
        }
        free(s);
    }
    t->next = g_all; g_all = t;
    qemu_plugin_register_vcpu_tb_exec_cb(tb, on_tb, QEMU_PLUGIN_CB_NO_REGS, t);
}
static int g_early;                              // "early=1": counting code is put in from the start. Slower, but a thread may end while it counts (qemu hangs then after a reset)
static void on_syscall(qemu_plugin_id_t id, unsigned cpu, int64_t num, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8);
static void again(qemu_plugin_id_t id) {
    qemu_plugin_register_vcpu_tb_trans_cb(id, on_trans);
    qemu_plugin_register_vcpu_syscall_cb(id, on_syscall);
}
static void dump(const char *to) {
    FILE *f = fopen(to, "w");
    if (!f) return;
    for (int i = 0; i < g_nn; i++) { Node *n = &g_node[i]; fprintf(f, "N %d %d %x %llu %llu %llu %llu %llu %llu\n", i, n->parent, n->entry, (unsigned long long)n->times, (unsigned long long)n->n, (unsigned long long)n->cost / 8, (unsigned long long)n->wait / 8, (unsigned long long)n->miss1, (unsigned long long)n->miss2); }
    for (Tb *t = g_all; t; t = t->next) if (t->times) fprintf(f, "T %x %x %llu %llu\n", t->at, t->end, (unsigned long long)t->times, (unsigned long long)t->total / 8);
    fclose(f);
}
static void on_syscall(qemu_plugin_id_t id, unsigned cpu, int64_t num, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8) {
    (void)a4; (void)a5; (void)a6; (void)a7; (void)a8;
    if (num != 0xB0B0) return;
    if (a1 == 1) { g_cpu = cpu; if (!g_early) qemu_plugin_reset(id, again); }          // from now on everything is translated anew, with counting
    if (a1 == 3) g_on = 1;
    if (a1 == 2 && g_on) { g_on = 0; dump(g_out); }
    if (a1 == 4 && g_on) {                       // a picture is over: a2 = its number, a3 = thousands of cycles above which it is written down as a9-slow-N.txt
        uint64_t all = 0;
        for (int i = 0; i < g_nn; i++) all += g_node[i].cost;
        if (all / 8000 > a3) { char to[64]; snprintf(to, sizeof to, "/tmp/a9-slow-%u.txt", (unsigned)a2); dump(to); fprintf(stderr, "a9: picture %u: %u thousand cycles\n", (unsigned)a2, (unsigned)(all / 8000)); }
        for (int i = 0; i < g_nn; i++) g_node[i].times = g_node[i].cost = g_node[i].wait = g_node[i].n = g_node[i].miss1 = g_node[i].miss2 = 0;
        for (Tb *t = g_all; t; t = t->next) t->times = t->total = 0;
    }
}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info, int argc, char **argv) {
    (void)info;
    for (int i = 0; i < argc; i++) { if (is(argv[i], "out=")) g_out = strdup(argv[i] + 4); if (is(argv[i], "early=1")) g_early = 1; }
    g_id = id;
    g_node = calloc(NN, sizeof *g_node); g_hash = calloc(NH, sizeof *g_hash);
    cache_new(&D1); cache_new(&I1); cache_new(&L2);
    qemu_plugin_register_vcpu_syscall_cb(id, on_syscall);
    if (g_early) qemu_plugin_register_vcpu_tb_trans_cb(id, on_trans);
    return 0;
}
