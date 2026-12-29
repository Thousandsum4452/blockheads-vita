// See pairs.h.
#include "pairs.h"
#include "lean.h"
#include "queue.h"
#include "../core/log.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int glGetUniformLocation(unsigned, const char *); void glGetProgramiv(unsigned, unsigned, int *); void glGetAttachedShaders(unsigned, int, int *, unsigned *); void glUseProgram(unsigned);
void glUniform1f(int, float); void glUniform2f(int, float, float); void glUniform3f(int, float, float, float); void glUniform4f(int, float, float, float, float); void glUniform1i(int, int);
void glUniform1fv(int, int, const float *); void glUniform2fv(int, int, const float *); void glUniform3fv(int, int, const float *); void glUniform4fv(int, int, const float *);
void glUniformMatrix4fv(int, int, unsigned char, const float *);
void glDetachShader(unsigned, unsigned); void glDeleteProgram(unsigned);
#define SFP __attribute__((pcs("aapcs")))

// ---- what is wanted ------------------------------------------------------------------------------------------------------------------
static int g_asked = 15, g_now = 15;             // bits: shine, glow, clouds, edges
void gfx_parts(GfxParts p) {
    const char *bench = getenv("BH_GFX");        // BH_GFX=BITS: whatever the player chose
    __atomic_store_n(&g_asked, bench ? atoi(bench) : p.shine | p.glow << 1 | p.clouds << 2 | p.edges << 3, __ATOMIC_RELEASE);
}
static bool g_simple;                            // the thread that draws
static void simple_from_now(uint32_t yes) { g_simple = yes != 0; }
void gfx_parts_picture(void) {
    const int was = g_now;
    g_now = __atomic_load_n(&g_asked, __ATOMIC_ACQUIRE);
    if ((was ^ g_now) & 1) gq_post((void *)simple_from_now, 1, (const GqWord[]){ !(g_now & 1) });
}
int gfx_parts_now(void) { return __atomic_load_n(&g_asked, __ATOMIC_ACQUIRE); }
#define PROGRAMS 4096
static uint8_t g_part[PROGRAMS];                 // the bit it belongs to: glow 2, clouds 4, edges 8
bool gfx_left_out(unsigned p) { return p < PROGRAMS && g_part[p] & ~g_now; }

// ---- pairs ---------------------------------------------------------------------------------------------------------------------------
#define VALUES 12
typedef struct { int of[2], n, rows; bool known, whole; float v[16]; } Value;                                    // of: its place in the first and in the second; n: numbers in a row
typedef struct { unsigned id[2]; int now; bool stale[2]; int n; Value value[VALUES]; } Pair;
#define PAIRS 8
static Pair g_pair[PAIRS], *g_in_use;
static int g_npairs;
#define SHADERS 1024
static struct { char *text; int8_t which; bool fragment; } g_shader[SHADERS];
void pair_shader(unsigned sh, const char *text) {
    if (sh >= SHADERS) return;
    free(g_shader[sh].text); g_shader[sh].text = NULL;
    bool fragment;
    g_shader[sh].which = (int8_t)lean_which(text, &fragment);
    if (g_shader[sh].which < 0) return;
    g_shader[sh].fragment = fragment;
    if (lean_simple_allowed(g_shader[sh].which)) g_shader[sh].text = lean_simple(g_shader[sh].which, text, fragment);
}
// The game makes its effects anew for every world and gives them up when he leaves it.
void pair_gone(unsigned p) {
    for (int i = 0; p && i < g_npairs; i++) if (g_pair[i].id[0] == p) {
        if (g_in_use == &g_pair[i]) g_in_use = NULL;
        glDeleteProgram(g_pair[i].id[1]);
        g_pair[i].id[0] = 0;
    }
}
void pair_linked(unsigned p, unsigned (*make)(unsigned, const char *, const char *)) {
    unsigned part[2]; int n = 0;
    if (p < PROGRAMS) g_part[p] = 0;
    pair_gone(p);                                // the number is used again
    glGetAttachedShaders(p, 2, &n, part);
    const char *text[2] = { NULL, NULL };
    int which = -1;
    for (int i = 0; i < n && i < 2; i++) if (part[i] < SHADERS && g_shader[part[i]].which >= 0) { text[g_shader[part[i]].fragment] = g_shader[part[i]].text; if (g_shader[part[i]].fragment) which = g_shader[part[i]].which; }
    if (which < 0) return;
    if (p < PROGRAMS) g_part[p] = which == lean_find("LightQuads") ? 2 : which == lean_find("CloudHD") ? 4 : which == lean_find("Vignette") ? 8 : 0;
    int at = 0;
    while (at < g_npairs && g_pair[at].id[0]) at++;
    if (!text[0] || !text[1] || at == PAIRS) return;
    const unsigned q = make(p, text[0], text[1]);
    if (!q) { LOGW("gl", "no simpler version of effect %u", p); return; }
    if (at == g_npairs) g_npairs++;
    Pair *r = &g_pair[at];
    *r = (Pair){ .id = { p, q } };
    static const char *const names[] = { "mvp_matrix", "lightPosition", "daylight", "texture", "light_texture", "destruct_texture" };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) { const int a = glGetUniformLocation(p, names[i]), b = glGetUniformLocation(q, names[i]); if (a != -1) r->value[r->n++] = (Value){ .of = { a, b } }; }
    for (int i = 0; i < n; i++) if (part[i] < SHADERS) { free(g_shader[part[i]].text); g_shader[part[i]].text = NULL; }
    LOGI("gl", "effect %u has a simpler version", p);
}
static void give(const Value *v, int to) {
    if (to == -1) return;
    if (v->whole) glUniform1i(to, (int)v->v[0]);
    else if (v->n == 16) glUniformMatrix4fv(to, 1, 0, v->v);
    else if (v->n == 4) glUniform4fv(to, 1, v->v); else if (v->n == 3) glUniform3fv(to, 1, v->v); else if (v->n == 2) glUniform2fv(to, 1, v->v); else glUniform1fv(to, 1, v->v);
}
void pair_use(unsigned p) {
    g_in_use = NULL;
    for (int i = 0; p && i < g_npairs; i++) if (g_pair[i].id[0] == p) g_in_use = &g_pair[i];
    Pair *r = g_in_use;
    if (!r) { glUseProgram(p); return; }
    r->now = g_simple;
    glUseProgram(r->id[r->now]);
    if (!r->stale[r->now]) return;               // what came while the other one was in use
    for (int i = 0; i < r->n; i++) if (r->value[i].known) give(&r->value[i], r->value[i].of[r->now]);
    r->stale[r->now] = false;
}
// Remembers a value, and says where it goes in the one that is in use.
static int place(int at, int n, bool whole, const float *v) {
    Pair *r = g_in_use;
    if (!r || at == -1) return at;
    for (int i = 0; i < r->n; i++) if (r->value[i].of[0] == at) {
        Value *u = &r->value[i];
        u->n = n; u->whole = whole; u->known = true;
        memcpy(u->v, v, (size_t)n * 4);
        r->stale[!r->now] = true;
        return u->of[r->now];
    }
    return r->now ? -1 : at;                     // one we did not know of
}
SFP static void u1f(int at, float x) { const float v[1] = { x }; at = place(at, 1, false, v); if (at != -1) glUniform1f(at, x); }
SFP static void u2f(int at, float x, float y) { const float v[2] = { x, y }; at = place(at, 2, false, v); if (at != -1) glUniform2f(at, x, y); }
SFP static void u3f(int at, float x, float y, float z) { const float v[3] = { x, y, z }; at = place(at, 3, false, v); if (at != -1) glUniform3f(at, x, y, z); }
SFP static void u4f(int at, float x, float y, float z, float w) { const float v[4] = { x, y, z, w }; at = place(at, 4, false, v); if (at != -1) glUniform4f(at, x, y, z, w); }
static void u1i(int at, int x) { const float v[1] = { (float)x }; at = place(at, 1, true, v); if (at != -1) glUniform1i(at, x); }
static void u1fv(int at, int n, const float *v) { if (n == 1) at = place(at, 1, false, v); if (at != -1) glUniform1fv(at, n, v); }
static void u2fv(int at, int n, const float *v) { if (n == 1) at = place(at, 2, false, v); if (at != -1) glUniform2fv(at, n, v); }
static void u3fv(int at, int n, const float *v) { if (n == 1) at = place(at, 3, false, v); if (at != -1) glUniform3fv(at, n, v); }
static void u4fv(int at, int n, const float *v) { if (n == 1) at = place(at, 4, false, v); if (at != -1) glUniform4fv(at, n, v); }
static void um4(int at, int n, unsigned char turn, const float *v) { if (n == 1 && !turn) at = place(at, 16, false, v); if (at != -1) glUniformMatrix4fv(at, n, turn, v); }
const SymEntry g_pair_syms[] = {
    SYM_AS("glUniform1f", u1f), SYM_AS("glUniform2f", u2f), SYM_AS("glUniform3f", u3f), SYM_AS("glUniform4f", u4f), SYM_AS("glUniform1i", u1i), SYM_AS("glUniform1fv", u1fv),
    SYM_AS("glUniform2fv", u2fv), SYM_AS("glUniform3fv", u3fv), SYM_AS("glUniform4fv", u4fv), SYM_AS("glUniformMatrix4fv", um4), SYM_END
};
