// The bench has no GPU: these OpenGL ES 2 stand-ins accept every call, hand out object names,
// report every shader and program as compiled/linked, and count draw calls so a bench run can say
// whether the game is drawing. Shader sources are kept to report their sizes.
#include "../../core/log.h"
#include "fake.h"
#include "../../android/bionic.h"
#include <string.h>
static void own(long n);
unsigned long g_uniforms, g_programs, g_study_pictures;
char *g_study_block[64];
#include <stdint.h>
#include <stdlib.h>

static unsigned g_next_name = 1;
// What is alive: by name, its kind and size.
enum { L_NONE, L_TEX, L_BUF, L_SHADER, L_PROGRAM, L_KINDS };
static unsigned char g_kind[1 << 20];
static unsigned g_bytes[1 << 20], g_bound_tex, g_bound_buf[2];
static struct { long n, bytes; } g_live[L_KINDS];
static unsigned born(int kind) { unsigned x = g_next_name++; if (x < 1 << 20) { g_kind[x] = (unsigned char)kind; g_live[kind].n++; } return x; }
static void size_is(unsigned x, unsigned bytes) { if (x && x < 1 << 20 && g_kind[x]) { g_live[g_kind[x]].bytes += (long)bytes - (long)g_bytes[x]; g_bytes[x] = bytes; } }
static void gone(unsigned x) { if (x && x < 1 << 20 && g_kind[x]) { size_is(x, 0); g_live[g_kind[x]].n--; g_kind[x] = 0; } }
void fake_gl_alive(void) { printf("      alive: %ld textures (%ld KB), %ld buffers (%ld KB), %ld shaders, %ld programs\n", g_live[L_TEX].n, g_live[L_TEX].bytes >> 10, g_live[L_BUF].n, g_live[L_BUF].bytes >> 10, g_live[L_SHADER].n, g_live[L_PROGRAM].n); }
FakeGlStats g_fake_gl;

// BH_CALLS=1: prints every new kind of call once ("glTexImage2D 1908 1908 1401"), to compare with what vitaGL knows.
#include <stdio.h>
#include <stdlib.h>
static void note(const char *what, unsigned a, unsigned b, unsigned c, unsigned d) {
    static struct { const char *w; unsigned v[4]; } seen[400];
    static int n, on = -1;
    if (on < 0) on = getenv("BH_CALLS") != NULL;
    if (!on) return;
    for (int i = 0; i < n; i++) if (seen[i].w == what && seen[i].v[0] == a && seen[i].v[1] == b && seen[i].v[2] == c && seen[i].v[3] == d) return;
    if (n == 400) return;
    seen[n].w = what; seen[n].v[0] = a; seen[n].v[1] = b; seen[n].v[2] = c; seen[n++].v[3] = d;
    printf("CALL %s %x %x %x %x\n", what, a, b, c, d);
}

void glActiveTexture(unsigned t) { (void)t; }
void glAttachShader(unsigned p, unsigned s) { (void)p; (void)s; }
void glBindAttribLocation(unsigned p, unsigned i, const char *n) { (void)p; (void)i; (void)n; }
static unsigned g_vbo[2];
void glBindBuffer(unsigned t, unsigned b) { g_bound_buf[t == 0x8893] = b; g_vbo[t & 1] = b; note("BindBuffer", t, b != 0, 0, 0); }
// BH_TEX=1: how the large pictures are sampled, and which get smaller copies
static unsigned g_tex;
static int g_min[4096];
static bool tex_log(void) { static int on = -1; if (on < 0) on = getenv("BH_TEX") != NULL; return on; }
void glBindTexture(unsigned t, unsigned x) { g_bound_tex = x; g_tex = x & 4095; note("BindTexture", t, 0, 0, 0); }
// BH_STATE=PICTURES: what the draws of so many pictures change, on average for one picture: how often each call says something new, and how often what was so already
typedef struct { const char *name; unsigned long calls, new_; unsigned was[5]; } State;
static State g_state[] = { { "BlendFunc", 0, 0, { 0 } }, { "Enable", 0, 0, { 0 } }, { "UseProgram", 0, 0, { 0 } }, { "DepthMask", 0, 0, { 0 } }, { "DepthFunc", 0, 0, { 0 } }, { "a program drawn with another blending than its last time", 0, 0, { 0 } } };
static unsigned g_on[8], g_blend[4096], g_program;
static void state(int i, unsigned a, unsigned b) { State *s = &g_state[i]; s->calls++; if (s->was[0] != a || s->was[1] != b) { s->new_++; s->was[0] = a; s->was[1] = b; } }
static void able(unsigned c, unsigned on) { State *s = &g_state[1]; s->calls++; int i = c == 0xBE2 ? 0 : c == 0xB71 ? 1 : c == 0xB44 ? 2 : c == 0xC11 ? 3 : 4; if (g_on[i] != on) { g_on[i] = on; s->new_++; } }
static void state_draw(void) { State *s = &g_state[5]; unsigned b = g_on[0] ? 1 + g_state[0].was[0] * 4096 + g_state[0].was[1] : 0; s->calls++; if (g_blend[g_program & 4095] != b) { g_blend[g_program & 4095] = b; s->new_++; } }
void state_picture(void) {
    static int every = -1, n;
    if (every < 0) every = getenv("BH_STATE") ? atoi(getenv("BH_STATE")) : 0;
    if (!every || ++n % every) return;
    printf("BH_STATE:");
    for (unsigned i = 0; i < 6; i++) { printf(" %s %lu (new %.1f);", g_state[i].name, g_state[i].calls / (unsigned)every, (double)g_state[i].new_ / every); g_state[i].calls = g_state[i].new_ = 0; }
    printf("\n");
}
void glBlendFunc(unsigned s, unsigned d) { state(0, s, d); note("BlendFunc", s, d, 0, 0); }
void glBufferData(unsigned t, long n, const void *d, unsigned u) { size_is(g_bound_buf[t == 0x8893], (unsigned)n); if (getenv("BH_DRAWS")) { static int k; const uint16_t *x = d; if (k++ < 80) printf("buffer data: target %#x, %ld bytes, use %#x, buffer %u: %d %d %d %d %d %d %d\n", t, n, u, g_vbo[t & 1], x ? x[0] : -1, x ? x[1] : -1, x ? x[2] : -1, x ? x[3] : -1, x ? x[4] : -1, x ? x[5] : -1, x ? x[6] : -1); } note("BufferData", t, u, d != NULL, 0); g_fake_gl.buffer_bytes += (unsigned long)n; }
void glClear(unsigned m) { note("Clear", m, 0, 0, 0); g_fake_gl.clears++; }
void glClearColor(float r, float g, float b, float a) { g_fake_gl.clear_color[0] = r; g_fake_gl.clear_color[1] = g; g_fake_gl.clear_color[2] = b; g_fake_gl.clear_color[3] = a; }
void glCompileShader(unsigned s) { (void)s; g_fake_gl.shaders++; }
unsigned glCreateProgram(void) { g_fake_gl.programs++; return born(L_PROGRAM); }
unsigned glCreateShader(unsigned t) { (void)t; return born(L_SHADER); }
void glCullFace(unsigned m) { (void)m; }
void glDeleteBuffers(int n, const unsigned *b) { for (int i = 0; i < n; i++) gone(b[i]); }
void glDeleteProgram(unsigned p) { gone(p); }
void glDeleteShader(unsigned s) { gone(s); }
void glDeleteTextures(int n, const unsigned *t) { for (int i = 0; i < n; i++) gone(t[i]); }
void glDisable(unsigned c) { able(c, 0); note("Disable", c, 0, 0, 0); }
void glDisableVertexAttribArray(unsigned i) { (void)i; }
void glDrawArrays(unsigned m, int f, int c) { state_draw(); own(c); note("DrawArrays", m, f != 0, 0, 0); g_fake_gl.draws++; g_fake_gl.vertices += (unsigned long)c; }
void glDrawElements(unsigned m, int c, unsigned t, const void *i) { state_draw(); if (getenv("BH_DRAWS") && g_study_pictures == 700) printf("elements: mode %u, %d of type %#x from buffer %u at %p\n", m, c, t, g_vbo[1], i); own(c * 2 / 3); (void)i; note("DrawElements", m, t, g_vbo[1] != 0, i != NULL); g_fake_gl.draws++; g_fake_gl.indices += (unsigned long)c; }
void glEnable(unsigned c) { able(c, 1); note("Enable", c, 0, 0, 0); }
// What the game keeps in its own memory has to be copied for every draw: how much is that?
static struct { bool on, own; int step; const char *p; } g_at_[16];
unsigned long g_own_bytes, g_own_draws, g_vbo_draws;
static void own(long n) {
    const char *lo = NULL; long b = 0;
    for (int i = 0; i < 16; i++) if (g_at_[i].on && g_at_[i].own) { if (!lo || g_at_[i].p < lo || g_at_[i].p >= lo + g_at_[i].step) b += n * g_at_[i].step; if (!lo) lo = g_at_[i].p; }
    static int study = -1;
    if (study < 0) study = getenv("BH_DRAWS") ? 1 : 0;
    if (study && b) {                            // which pieces, how large, and how often are they different from the time before?
        static struct { const char *p; long n; int step, times, changed; uint32_t sum; const void *from; } t[4096];
        uint32_t h = ((uint32_t)(uintptr_t)lo >> 2) * 2654435761u >> 20, sum = 0; int step = 0;
        for (int i = 0; i < 16; i++) if (g_at_[i].on && g_at_[i].own && g_at_[i].p == lo) step = g_at_[i].step;
        for (long i = 0; i + 4 <= n * step; i += 4) sum = sum * 31 + *(const uint32_t *)(const void *)(lo + i);
        while (t[h].p && t[h].p != lo) h = (h + 1) & 4095;
        t[h].p = lo; t[h].step = step; if (n > t[h].n) t[h].n = n;
        if (t[h].times++ && sum != t[h].sum) t[h].changed++;
        t[h].sum = sum;
        extern unsigned long g_study_pictures;
        static unsigned long next = 600;
        if (g_study_pictures >= next) {
            next += 300;
            unsigned long all = 0, still = 0; int k = 0;
            for (int i = 0; i < 4096; i++) if (t[i].p) { unsigned long x = (unsigned long)t[i].n * (unsigned long)t[i].step * (unsigned long)t[i].times; all += x; if (t[i].changed * 4 < t[i].times) still += x; k++; }
            printf("draws: %d pieces, %lu KB a picture, of that %lu KB hardly ever change\n", k, all / 300 / 1024, still / 300 / 1024);
            for (int r = 0; r < 24; r++) { int m = -1; unsigned long mx = 0; for (int i = 0; i < 4096; i++) if (t[i].p) { unsigned long x = (unsigned long)t[i].n * (unsigned long)t[i].step * (unsigned long)t[i].times; if (x > mx) { mx = x; m = i; } } if (m < 0) break;
                printf("  piece %p: %ld points of %d bytes, %d times, changed %d: %lu KB a picture\n", (const void *)t[m].p, t[m].n, t[m].step, t[m].times, t[m].changed, mx / 300 / 1024); t[m].p = NULL; }
            memset(t, 0, sizeof t);
        }
    }
    extern char *g_study_block[64];
    static int off_n[0x200 / 4]; static unsigned long off_b[0x200 / 4], none_b; static int none_n;
    if (study && g_study_pictures > 700 && g_study_pictures <= 800) for (int i = 0; i < 16; i++) if (g_at_[i].on && g_at_[i].own && (i == 0 || g_at_[i].p < g_at_[0].p || g_at_[i].p >= g_at_[0].p + g_at_[0].step)) {
        int hit = -1;
        for (int k = 0; k < 64 && hit < 0; k++) if (g_study_block[k]) for (int w = 0; w < 0x1f0 / 4; w++) if (((char **)(void *)g_study_block[k])[w] == g_at_[i].p) { hit = w; break; }
        if (n * g_at_[i].step < 1024) continue;
        if (hit >= 0) { off_n[hit]++; off_b[hit] += (unsigned long)(n * g_at_[i].step); } else { none_n++; none_b += (unsigned long)(n * g_at_[i].step); if (none_n < 30) printf("not of a block: %p attribute %d, %ld points of %d\n", (const void *)g_at_[i].p, i, n, g_at_[i].step); }
    }
    static int told;
    if (study && g_study_pictures > 800 && !told) { told = 1; for (int w = 0; w < 0x80; w++) if (off_n[w]) printf("array at block + %#x: %d draws, %lu KB a picture\n", w * 4, off_n[w], off_b[w] / 100 / 1024); printf("elsewhere: %d draws, %lu KB a picture\n", none_n, none_b / 100 / 1024); }
    if (b) { g_own_bytes += (unsigned long)b; g_own_draws++; } else g_vbo_draws++;
}
void glEnableVertexAttribArray(unsigned i) { g_at_[i & 15].on = true; }
void glFrontFace(unsigned m) { (void)m; }
void glGenBuffers(int n, unsigned *b) { for (int i = 0; i < n; i++) b[i] = born(L_BUF); }
void glGenTextures(int n, unsigned *t) { for (int i = 0; i < n; i++) t[i] = born(L_TEX); g_fake_gl.textures += (unsigned)n; }
void glGetIntegerv(unsigned p, int *v) {
    note("GetIntegerv", p, 0, 0, 0);
    switch (p) {
    case 0x0D33: *v = 4096; break;               // GL_MAX_TEXTURE_SIZE
    case 0x8869: *v = 16; break;                 // GL_MAX_VERTEX_ATTRIBS
    case 0x8872: case 0x8B4D: case 0x8B4C: *v = 16; break;   // texture image units
    case 0x8DFB: *v = 256; break;                // GL_MAX_VERTEX_UNIFORM_VECTORS
    case 0x8DFD: *v = 64; break;                 // GL_MAX_FRAGMENT_UNIFORM_VECTORS
    case 0x8DFC: *v = 8; break;                  // GL_MAX_VARYING_VECTORS
    case 0x0BA2: v[0] = v[1] = 0; v[2] = 960; v[3] = 544; break;   // GL_VIEWPORT
    case 0x8CA6: case 0x8CA7: *v = 0; break;     // framebuffer / renderbuffer bindings
    default: *v = 0; LOGD("fake-gl", "glGetIntegerv(%#x) -> 0", p); break;
    }
}
void glGetProgramiv(unsigned p, unsigned n, int *v) { (void)p; *v = (n == 0x8B82 || n == 0x8B83) ? 1 : 0; }   // LINK/VALIDATE_STATUS
void glGetShaderiv(unsigned s, unsigned n, int *v) { (void)s; *v = n == 0x8B81 ? 1 : 0; }                      // COMPILE_STATUS
int glGetUniformLocation(unsigned p, const char *n) { (void)p; (void)n; return (int)(g_next_name++ & 0xffff); }
void glGetAttachedShaders(unsigned p, int most, int *n, unsigned *to) { (void)p; (void)most; (void)to; *n = 0; }
void glLineWidth(float w) { (void)w; }
void glLinkProgram(unsigned p) { (void)p; }
static unsigned char g_map_buf[4 << 20];
void *glMapBufferOES(unsigned t, unsigned a) { note("MapBuffer", t, a, 0, 0); return g_map_buf; }
void glScissor(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; }
void glShaderSource(unsigned s, int n, const char *const *src, const int *len) {
    (void)s;
    { extern void effects_text(const char *, unsigned long); extern unsigned long g_swaps; if (n == 1 && !len) effects_text(src[0], g_swaps); else if (getenv("BH_EFFECTS")) printf("BH_EFFECTS: a text in %d pieces, length %d\n", n, len ? len[0] : -1); }
    for (int i = 0; i < n; i++) g_fake_gl.shader_bytes += len && len[i] >= 0 ? (unsigned long)len[i] : strlen(src[i]);
}
void glTexImage2D(unsigned t, int l, int f, int w, int h, int b, unsigned fm, unsigned ty, const void *p) {
    if (tex_log()) printf("texture %u: %dx%d level %d, smaller: %#x\n", g_tex, w, h, l, g_min[g_tex]);
    (void)b; note("TexImage2D", (unsigned)f, fm, ty, t | (p != NULL) << 16 | (l != 0) << 17 | (((w & (w - 1)) | (h & (h - 1))) != 0) << 18);
    if (l == 0) size_is(g_bound_tex, (unsigned)w * (unsigned)h * (ty == 0x1401 && fm == 0x1908 ? 4 : ty == 0x1401 && fm == 0x1907 ? 3 : ty == 0x1401 ? 1 : 2));
    g_fake_gl.tex_uploads++;
    g_fake_gl.tex_pixels += (unsigned long)w * (unsigned long)h;
}
void glTexParameterf(unsigned t, unsigned n, float v) { note("TexParameter", t, n, (unsigned)v, 0); }
void glTexSubImage2D(unsigned t, int l, int x, int y, int w, int h, unsigned f, unsigned ty, const void *p) {
    (void)p; note("TexSubImage2D", f, ty, t | (l != 0) << 17, x || y);
    g_fake_gl.tex_uploads++;
    g_fake_gl.tex_pixels += (unsigned long)w * (unsigned long)h;
}
void glUniform1f(int l, float v) { g_uniforms++; (void)l; (void)v; }
void glUniform1fv(int l, int n, const float *v) { g_uniforms++; (void)l; (void)n; (void)v; }
void glUniform1i(int l, int v) { g_uniforms++; (void)l; (void)v; }
void glUniform2fv(int l, int n, const float *v) { g_uniforms++; (void)l; (void)n; (void)v; }
void glUniform3fv(int l, int n, const float *v) { g_uniforms++; (void)l; (void)n; (void)v; }
void glUniform4fv(int l, int n, const float *v) { g_uniforms++; (void)l; (void)n; (void)v; }
void glUniformMatrix4fv(int l, int n, unsigned char t, const float *v) { g_uniforms++; (void)l; (void)n; (void)t; (void)v; }
unsigned char glUnmapBufferOES(unsigned t) { (void)t; return 1; }
void glUseProgram(unsigned p) { g_program = p; state(2, p, 0); g_programs++; (void)p; }
void glValidateProgram(unsigned p) { (void)p; }
void glVertexAttribPointer(unsigned i, int s, unsigned t, unsigned char n, int st, const void *p) { i &= 15; g_at_[i].own = !g_vbo[0]; g_at_[i].step = st ? st : s * (t == 0x1406 ? 4 : t == 0x1402 ? 2 : 1); g_at_[i].p = p; note("VertexAttribPointer", (unsigned)s, t, n, g_vbo[0] != 0); }
void glViewport(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; }

void glBindFramebuffer(int a0, int a1) { note("BindFramebuffer", (unsigned)a0, (unsigned)a1, 0, 0); }
void glBindRenderbuffer(int a0, int a1) { (void)a0; (void)a1;  }
void glBlendEquation(int a0) { note("BlendEquation", (unsigned)a0, 0, 0, 0); (void)a0;  }
void glBlendEquationSeparate(int a0, int a1) { note("BlendEquationSeparate", (unsigned)a0, (unsigned)a1, 0, 0); (void)a0; (void)a1;  }
void glBlendFuncSeparate(int a0, int a1, int a2, int a3) { note("BlendFuncSeparate", (unsigned)a0, (unsigned)a1, (unsigned)a2, (unsigned)a3); (void)a0; (void)a1; (void)a2; (void)a3;  }
void glBufferSubData(int a0, int a1, int a2, void *a3) { (void)a0; (void)a1; (void)a2; (void)a3;  }
int glCheckFramebufferStatus(int a0) { note("CheckFramebufferStatus", (unsigned)a0, 0, 0, 0); (void)a0; return 0x8CD5; }
void glClearDepthf(float a0) { (void)a0;  }
void glClearStencil(int a0) { (void)a0;  }
void glColorMask(int a0, int a1, int a2, int a3) { note("ColorMask", (unsigned)a0, (unsigned)a1, (unsigned)a2, (unsigned)a3); (void)a0; (void)a1; (void)a2; (void)a3;  }
void glCompressedTexImage2D(int a0, int a1, int a2, int a3, int a4, int a5, int a6, void *a7) { note("CompressedTexImage2D", (unsigned)a0, (unsigned)a1, (unsigned)a2, (unsigned)a3); (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;  }
void glCopyTexImage2D(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7) { note("CopyTexImage2D", (unsigned)a0, (unsigned)a1, (unsigned)a2, (unsigned)a3); (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;  }
void glCopyTexSubImage2D(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7) { note("CopyTexSubImage2D", (unsigned)a0, (unsigned)a1, (unsigned)a2, (unsigned)a3); (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;  }
void glDeleteFramebuffers(int a0, void *a1) { (void)a0; (void)a1;  }
void glDeleteRenderbuffers(int a0, void *a1) { (void)a0; (void)a1;  }
void glDepthFunc(int a0) { state(4, (unsigned)a0, 0); note("DepthFunc", (unsigned)a0, 0, 0, 0); (void)a0;  }
void glDepthMask(int a0) { state(3, (unsigned)a0, 0); note("DepthMask", (unsigned)a0, 0, 0, 0); (void)a0;  }
void glDepthRangef(float a0, float a1) { (void)a0; (void)a1;  }
void glFinish(void) { note("Finish", 0, 0, 0, 0); }
void glFlush(void) {  }
void glFramebufferRenderbuffer(int a0, int a1, int a2, int a3) { note("FramebufferRenderbuffer", (unsigned)a0, (unsigned)a1, (unsigned)a2, (unsigned)a3); (void)a0; (void)a1; (void)a2; (void)a3;  }
void glFramebufferTexture2D(int a0, int a1, int a2, int a3, int a4) { note("FramebufferTexture2D", (unsigned)a0, (unsigned)a1, (unsigned)a2, (unsigned)a3); (void)a0; (void)a1; (void)a2; (void)a3; (void)a4;  }
void glGenFramebuffers(int a0, void *a1) { note("GenFramebuffers", 0, 0, 0, 0); for (int i = 0; i < a0; i++) ((unsigned *)a1)[i] = g_next_name++; }
void glGenRenderbuffers(int a0, void *a1) { for (int i = 0; i < a0; i++) ((unsigned *)a1)[i] = g_next_name++; }
void glGenerateMipmap(int a0) { if (tex_log()) printf("texture %u: smaller copies\n", g_tex); note("GenerateMipmap", (unsigned)a0, 0, 0, 0); (void)a0;  }
void glGetActiveAttrib(int a0, int a1, int a2, void *a3, void *a4, void *a5, void *a6) { (void)a0; (void)a1; (void)a2; (void)a3; *(int *)a4 = 1; *(int *)a5 = 0x1406; *(char *)a6 = 0; }
void glGetActiveUniform(int a0, int a1, int a2, void *a3, void *a4, void *a5, void *a6) { (void)a0; (void)a1; (void)a2; (void)a3; *(int *)a4 = 1; *(int *)a5 = 0x1406; *(char *)a6 = 0; }
int glGetAttribLocation(int a0, void *a1) { (void)a0; (void)a1; return (int)(g_next_name++ & 15); }
void glGetBooleanv(int a0, void *a1) { note("GetBooleanv", (unsigned)a0, 0, 0, 0); (void)a0; (void)a1;  }
int glGetError(void) { return 0; }
void glGetFloatv(int a0, void *a1) { note("GetFloatv", (unsigned)a0, 0, 0, 0); (void)a0; (void)a1;  }
void glGetProgramInfoLog(int a0, int a1, void *a2, void *a3) { (void)a0; if (a2) *(int *)a2 = 0; if (a1 > 0) *(char *)a3 = 0; }
void glGetShaderInfoLog(int a0, int a1, void *a2, void *a3) { (void)a0; if (a2) *(int *)a2 = 0; if (a1 > 0) *(char *)a3 = 0; }
void * glGetString(int a0) { note("GetString", (unsigned)a0, 0, 0, 0); (void)a0; return "Bench GL ES 2.0"; }
void glHint(int a0, int a1) { note("Hint", (unsigned)a0, (unsigned)a1, 0, 0); (void)a0; (void)a1;  }
int glIsEnabled(int a0) { note("IsEnabled", (unsigned)a0, 0, 0, 0); (void)a0; return 0; }
int glIsTexture(int a0) { (void)a0; return 0; }
int glIsProgram(int a0) { (void)a0; return 0; }
void glPixelStorei(int a0, int a1) { note("PixelStorei", (unsigned)a0, (unsigned)a1, 0, 0); (void)a0; (void)a1;  }
void glPolygonOffset(float a0, float a1) { (void)a0; (void)a1;  }
void glReadPixels(int a0, int a1, int a2, int a3, int a4, int a5, void *a6) { note("ReadPixels", (unsigned)a0, (unsigned)a1, (unsigned)a2, (unsigned)a3); (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6;  }
void glRenderbufferStorage(int a0, int a1, int a2, int a3) { note("RenderbufferStorage", (unsigned)a0, (unsigned)a1, (unsigned)a2, (unsigned)a3); (void)a0; (void)a1; (void)a2; (void)a3;  }
void glStencilFunc(int a0, int a1, int a2) { note("StencilFunc", (unsigned)a0, (unsigned)a1, (unsigned)a2, 0); (void)a0; (void)a1; (void)a2;  }
void glStencilMask(int a0) { note("StencilMask", (unsigned)a0, 0, 0, 0); (void)a0;  }
void glStencilOp(int a0, int a1, int a2) { note("StencilOp", (unsigned)a0, (unsigned)a1, (unsigned)a2, 0); (void)a0; (void)a1; (void)a2;  }
void glTexParameteri(int a0, int a1, int a2) { if (a1 == 0x2801) g_min[g_tex] = a2; else if (a1 == 0x8191 && tex_log()) printf("texture %u: GENERATE_MIPMAP %d\n", g_tex, a2); note("TexParameteri", (unsigned)a0, (unsigned)a1, (unsigned)a2, 0); (void)a0; (void)a1; (void)a2;  }
void glUniform1iv(int a0, int a1, void *a2) { (void)a0; (void)a1; (void)a2;  }
void glUniform2f(int a0, float a1, float a2) { g_uniforms++; (void)a0; (void)a1; (void)a2;  }
void glUniform2i(int a0, int a1, int a2) { (void)a0; (void)a1; (void)a2;  }
void glUniform3f(int a0, float a1, float a2, float a3) { g_uniforms++; (void)a0; (void)a1; (void)a2; (void)a3;  }
void glUniform3i(int a0, int a1, int a2, int a3) { (void)a0; (void)a1; (void)a2; (void)a3;  }
void glUniform4f(int a0, float a1, float a2, float a3, float a4) { g_uniforms++; (void)a0; (void)a1; (void)a2; (void)a3; (void)a4;  }
void glUniform4i(int a0, int a1, int a2, int a3, int a4) { (void)a0; (void)a1; (void)a2; (void)a3; (void)a4;  }
void glUniformMatrix2fv(int a0, int a1, int a2, void *a3) { (void)a0; (void)a1; (void)a2; (void)a3;  }
void glUniformMatrix3fv(int a0, int a1, int a2, void *a3) { (void)a0; (void)a1; (void)a2; (void)a3;  }
void glAlphaFunc(int a0, float a1) { (void)a0; (void)a1;  }
void glColor4f(float a0, float a1, float a2, float a3) { (void)a0; (void)a1; (void)a2; (void)a3;  }
void glColor4ub(int a0, int a1, int a2, int a3) { (void)a0; (void)a1; (void)a2; (void)a3;  }
void glColorPointer(int a0, int a1, int a2, void *a3) { (void)a0; (void)a1; (void)a2; (void)a3;  }
void glDisableClientState(int a0) { (void)a0;  }
void glEnableClientState(int a0) { note("EnableClientState", (unsigned)a0, 0, 0, 0); (void)a0;  }
void glLoadIdentity(void) {  }
void glLoadMatrixf(void *a0) { (void)a0;  }
void glMatrixMode(int a0) { note("MatrixMode", (unsigned)a0, 0, 0, 0); (void)a0;  }
void glMultMatrixf(void *a0) { (void)a0;  }
void glOrthof(float a0, float a1, float a2, float a3, float a4, float a5) { (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5;  }
void glFrustumf(float a0, float a1, float a2, float a3, float a4, float a5) { (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5;  }
void glPointSize(float a0) { (void)a0;  }
void glPopMatrix(void) {  }
void glPushMatrix(void) {  }
void glRotatef(float a0, float a1, float a2, float a3) { (void)a0; (void)a1; (void)a2; (void)a3;  }
void glScalef(float a0, float a1, float a2) { (void)a0; (void)a1; (void)a2;  }
void glTexCoordPointer(int a0, int a1, int a2, void *a3) { (void)a0; (void)a1; (void)a2; (void)a3;  }
void glTexEnvf(int a0, int a1, float a2) { (void)a0; (void)a1; (void)a2;  }
void glTexEnvi(int a0, int a1, int a2) { note("TexEnvi", (unsigned)a0, (unsigned)a1, (unsigned)a2, 0); (void)a0; (void)a1; (void)a2;  }
void glTexEnvfv(int a0, int a1, void *a2) { (void)a0; (void)a1; (void)a2;  }
void glTranslatef(float a0, float a1, float a2) { (void)a0; (void)a1; (void)a2;  }
void glVertexPointer(int a0, int a1, int a2, void *a3) { (void)a0; (void)a1; (void)a2; (void)a3;  }
void glClientActiveTexture(int a0) { (void)a0;  }
void glNormalPointer(int a0, int a1, void *a2) { (void)a0; (void)a1; (void)a2;  }
void glShadeModel(int a0) { (void)a0;  }
void glLightfv(int a0, int a1, void *a2) { (void)a0; (void)a1; (void)a2;  }
void glMaterialfv(int a0, int a1, void *a2) { (void)a0; (void)a1; (void)a2;  }
void glMaterialf(int a0, int a1, float a2) { (void)a0; (void)a1; (void)a2;  }
void glFogf(int a0, float a1) { (void)a0; (void)a1;  }
void glFogfv(int a0, void *a1) { (void)a0; (void)a1;  }

void glDrawRangeElements(unsigned m, unsigned a, unsigned b, int c, unsigned t, const void *i) { (void)a; (void)b; glDrawElements(m, c, t, i); }

const SymEntry g_gl_bench_syms[] = { SYM(glMapBufferOES), SYM(glUnmapBufferOES), SYM(glValidateProgram), SYM_END };
