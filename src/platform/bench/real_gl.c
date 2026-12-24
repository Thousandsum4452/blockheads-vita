// The bench with real pictures: Mesa's software OpenGL ES 2 instead of fake_gl.c (tests/run_bench.sh with BH_GL=1).
// One context on the game's main thread, drawing into an off-screen buffer of the Vita's size. BH_SHOT="100,400" saves
// those pictures as /tmp/bh-gl/shot-N.ppm. GLES1 names exist only because the shared symbol table lists them.
#include "../../core/log.h"
#include "../../android/bionic.h"
#include "../platform.h"
#include "fake.h"
#include "../../ui/ui.h"
#include "../../game/camera.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>

FakeGlStats g_fake_gl;
static int g_w = 960, g_h = 544;                 // the size it draws, see BH_SIZE below
#define NOTHING(n) void n(void) { LOGW("real-gl", #n " is not OpenGL ES 2"); }
NOTHING(glAlphaFunc) NOTHING(glClientActiveTexture) NOTHING(glColor4f) NOTHING(glColor4ub) NOTHING(glColorPointer) NOTHING(glDisableClientState)
NOTHING(glEnableClientState) NOTHING(glFogf) NOTHING(glFogfv) NOTHING(glFrustumf) NOTHING(glLightfv) NOTHING(glLoadIdentity) NOTHING(glLoadMatrixf)
NOTHING(glMaterialf) NOTHING(glMaterialfv) NOTHING(glMatrixMode) NOTHING(glMultMatrixf) NOTHING(glNormalPointer) NOTHING(glOrthof) NOTHING(glPointSize)
NOTHING(glPopMatrix) NOTHING(glPushMatrix) NOTHING(glRotatef) NOTHING(glScalef) NOTHING(glShadeModel) NOTHING(glTexCoordPointer) NOTHING(glTexEnvf)
NOTHING(glTexEnvfv) NOTHING(glTexEnvi) NOTHING(glTranslatef) NOTHING(glVertexPointer)

void real_gl_start(void) {                       // on the game's main thread
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    EGLConfig c;
    EGLint n = 0;
    static const EGLint want[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 16, EGL_STENCIL_SIZE, 8, EGL_NONE };
    static const EGLint size[] = { EGL_WIDTH, 960, EGL_HEIGHT, 544, EGL_NONE }, es2[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    if (!eglInitialize(d, NULL, NULL) || !eglChooseConfig(d, want, &c, 1, &n) || n < 1) { LOGE("real-gl", "no display (%#x)", eglGetError()); exit(1); }
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLSurface s = eglCreatePbufferSurface(d, c, size);
    EGLContext x = eglCreateContext(d, c, EGL_NO_CONTEXT, es2);
    if (!eglMakeCurrent(d, s, s, x)) { LOGE("real-gl", "no context (%#x)", eglGetError()); exit(1); }
    int size_no = getenv("BH_SIZE") ? atoi(getenv("BH_SIZE")) : 0;
    if (size_no) { g_w = size_no == 1 ? 720 : 640; g_h = size_no == 1 ? 408 : 368; }
    camera_picture(g_w, g_h);
    LOGI("real-gl", "%s, picture %dx%d", (const char *)glGetString(GL_RENDERER), g_w, g_h);
}

// Drawing in software is slow: the screen is only drawn for the pictures that will be saved (off-screen drawing always).
static bool g_draw = true;
static unsigned g_fbo, g_screen_fbo;
// BH_SIZE=1 or 2: the smaller pictures of gfx_picture() (720x408, 640x368), drawn in the lower left corner as in our vitaGL
static void small(int *x, int *y, int *w, int *h) {
    if (g_fbo != g_screen_fbo || g_w == 960) return;
    int x2 = (*x + *w) * g_w / 960, y2 = (*y + *h) * g_h / 544;
    *x = *x * g_w / 960; *y = *y * g_h / 544; *w = x2 - *x; *h = y2 - *y;
}
extern void overlay_view_is(int, int, int, int);
static bool g_square;                            // the picture of a world behind its portal is being made (320x320): always drawn
static void viewport(int x, int y, int w, int h) { g_square = w == h; overlay_view_is(x, y, w, h); small(&x, &y, &w, &h); glViewport(x, y, w, h); }
static void scissor(int x, int y, int w, int h) { small(&x, &y, &w, &h); glScissor(x, y, w, h); }
static bool wanted(unsigned long n) {
    const char *p = getenv("BH_SHOT");
    while (p && *p) { if (strtoul(p, (char **)&p, 10) == n) return true; if (*p) p++; }
    return false;
}
void real_gl_picture(unsigned long n) {          // picture n is ready
    GLenum e = glGetError();
    if (e) LOGW("real-gl", "picture %lu: OpenGL error %#x", n, e);
    g_screen_fbo = g_fbo;
    bool save = wanted(n);
    g_draw = wanted(n + 1);
    if (!save) return;
    static unsigned char px[960 * 544 * 4];
    char name[64];
    snprintf(name, sizeof name, "/tmp/bh-gl/shot-%lu.ppm", n);
    uint64_t t0 = plat_ms();
    glFinish();
    uint64_t t1 = plat_ms();
    glReadPixels(0, 0, g_w, g_h, 0x80E1 /* BGRA: the buffer's own order */, GL_UNSIGNED_BYTE, px);
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", g_w, g_h);
    for (int y = g_h - 1; y >= 0; y--) {
        unsigned char row[960 * 3];
        const unsigned char *q = px + y * g_w * 4;
        for (int i = 0; i < g_w; i++, q += 4) { row[i * 3] = q[2]; row[i * 3 + 1] = q[1]; row[i * 3 + 2] = q[0]; }
        fwrite(row, 1, (size_t)g_w * 3, f);
    }
    fclose(f);
    printf("saved picture %lu (finish %u ms, read %u ms)\n", n, (unsigned)(t1 - t0), (unsigned)(plat_ms() - t1));
}

// Counting and complaining versions of a few calls; everything else goes straight to Mesa.
// Finds the call behind an OpenGL error (first few only).
static void check(const char *what, unsigned a, int b) {
    static int told;
    GLenum e = glGetError();
    if (!e || told >= 25) return;
    told++;
    int prog = 0, ab = 0, eb = 0, tex = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prog); glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &ab); glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &eb); glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    LOGW("real-gl", "error %#x at %s(%#x, %d): program %d, buffers %d %d, texture %d, framebuffer %u (status %#x)", e, what, a, b, prog, ab, eb, tex, g_fbo, glCheckFramebufferStatus(GL_FRAMEBUFFER));
}
static bool skip(void) { return !g_draw && !g_square && g_fbo == g_screen_fbo; }
static void bind_framebuffer(unsigned t, unsigned f) { if (t == GL_FRAMEBUFFER) g_fbo = f; glBindFramebuffer(t, f); }
// (linked with --wrap, as src/gfx/still.c calls them, not the game)
void __real_glDrawArrays(unsigned, int, int); void __real_glDrawElements(unsigned, int, unsigned, const void *);
extern unsigned still_reading(void);
static void arrays_known(void) {                 // does the shader read an array the game didn't name (gl_overlay.c, s_name_array)?
    static unsigned char seen[512];
    GLint p = 0, n = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &p);
    if (p <= 0 || p >= 512 || seen[p]) return;
    seen[p] = 1;
    glGetProgramiv((GLuint)p, GL_ACTIVE_ATTRIBUTES, &n);
    for (int i = 0; i < n; i++) {
        char name[80]; GLint size; GLenum type;
        glGetActiveAttrib((GLuint)p, (GLuint)i, sizeof name, NULL, &size, &type, name);
        int at = glGetAttribLocation((GLuint)p, name);
        if (at >= 0 && !(still_reading() >> at & 1)) LOGE("real-gl", "program %d reads array %d (%s), which is left out", p, at, name);
    }
    LOGI("real-gl", "program %d: %d arrays, told %#x", p, n, still_reading());
}
// BH_TIE=UNITS: whatever is drawn from the game's own memory (doors, flames, people; not the ground, which has buffers) lies that much further
// back (or nearer, below 0). Units are the smallest steps of the depth buffer: only what shares a plane with the ground changes.
static void tie(bool on) {
    static int units = 1 << 20;
    if (units == 1 << 20) units = getenv("BH_TIE") ? atoi(getenv("BH_TIE")) : 0;
    if (!units) return;
    static int flip = -1;                        // BH_TIE_FLIP=1: every other picture the other way, so that two in a row show who shares a plane
    extern unsigned long g_swaps;
    if (flip < 0) flip = getenv("BH_TIE_FLIP") != NULL;
    if (on) { glEnable(0x8037); glPolygonOffset(0, (float)(flip && (g_swaps & 1) ? -units : units)); } else glDisable(0x8037);
}
// BH_PIXEL="PICTURE:X,Y": which draws of that picture change that pixel, and how depth is compared then.
extern const char *still_last(void);
extern bool still_from_memory(void);
static void pixel(int n) {
    extern unsigned long g_swaps;
    static unsigned long at = ~0ul;
    static int x, y;
    static unsigned was, count;
    if (at == ~0ul) { at = 0; if (getenv("BH_PIXEL")) sscanf(getenv("BH_PIXEL"), "%lu:%d,%d", &at, &x, &y); }
    if (!at || g_swaps != at) return;
    unsigned now = 0;
    int func = 0, prog = 0, offset = glIsEnabled(0x8037), test = glIsEnabled(0x0B71);
    glReadPixels(x, 543 - y, 1, 1, 0x1908, 0x1401, &now);
    glGetIntegerv(0x0B74, &func); glGetIntegerv(0x8B8D, &prog);
    count++;
    if (now != was) {
        extern const char *still_who(void);
        float v[16];
        char src[6000]; int len = 0; unsigned sh[2] = { 0, 0 };
        glGetAttachedShaders((unsigned)prog, 2, &len, sh);
        (void)sh; (void)len; (void)src;
        printf("WHO: %s\n", still_who());
        (void)v;
        extern void still_corners(void); still_corners();
    }
    if (now != was) printf("PIXEL: draw %u (%d corners) makes it %08x; program %d, depth %s func %#x, offset %d; %s\n", count, n, now, prog, test ? "on" : "off", func, offset, still_last());
    was = now;
}
void __wrap_glDrawElements(unsigned m, int n, unsigned t, const void *i) {
    const bool buffer = !still_from_memory();
    g_fake_gl.draws++; check("before draw", m, n); arrays_known();
    if (!buffer) tie(true);
    if (!skip()) __real_glDrawElements(m, n, t, i);
    pixel(n);
    if (!buffer) tie(false);
    check("glDrawElements", m, n);
}
void __wrap_glDrawArrays(unsigned m, int f, int n) {
    const bool buffer = !still_from_memory();
    g_fake_gl.draws++; check("before draw", m, n); arrays_known();
    if (!buffer) tie(true);
    if (!skip()) __real_glDrawArrays(m, f, n);
    pixel(-n);
    if (!buffer) tie(false);
    check("glDrawArrays", m, n);
}
static void clear(unsigned m) { g_fake_gl.clears++; check("before clear", m, 0); if (!skip()) glClear(m); check("glClear", m, 0); }
// BH_PICK=1: the smaller copies of the largest textures as vitaGL made them until 0.5.0: every second pixel, instead of the average of four
static const uint32_t *g_px;
static int g_pw, g_ph;
static void tex_image(unsigned t, int l, int f, int w, int h, int b, unsigned fm, unsigned ty, const void *p) { g_px = p; g_pw = w; g_ph = h; glTexImage2D(t, l, f, w, h, b, fm, ty, p); }
static void generate_mipmap(unsigned t) {
    glGenerateMipmap(t);
    if (!getenv("BH_PICK") || !g_px || (g_pw <= 1024 && g_ph <= 1024)) return;
    int w = g_pw / 2, h = g_ph / 2;
    uint32_t *a = malloc((size_t)w * (size_t)h * 4);
    for (int y = 0; a && y < h; y++) for (int x = 0; x < w; x++) a[y * w + x] = g_px[y * 2 * g_pw + x * 2];
    for (int l = 1; a && w >= 1 && h >= 1; l++, w /= 2, h /= 2) {
        glTexImage2D(t, l, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, a);
        uint8_t *q = (uint8_t *)a;
        for (int y = 0; y < h / 2; y++) for (int x = 0; x < w / 2; x++) for (int c = 0; c < 4; c++)
            q[(y * (w / 2) + x) * 4 + c] = (uint8_t)((q[(y * 2 * w + x * 2) * 4 + c] + q[(y * 2 * w + x * 2 + 1) * 4 + c] + q[((y * 2 + 1) * w + x * 2) * 4 + c] + q[((y * 2 + 1) * w + x * 2 + 1) * 4 + c]) / 4);
    }
    free(a);
}
static void gen_textures(int n, unsigned *t) { g_fake_gl.textures += (unsigned)n; glGenTextures(n, t); }
static void compile(unsigned s) {
    int ok = 0;
    char text[600] = "";
    g_fake_gl.shaders++;
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { glGetShaderInfoLog(s, sizeof text, NULL, text); LOGE("real-gl", "shader: %s", text); }
}
static void link_program(unsigned p) {
    int ok = 0;
    char text[600] = "";
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { glGetProgramInfoLog(p, sizeof text, NULL, text); LOGE("real-gl", "program: %s", text); }
}
void glDrawRangeElements(unsigned m, unsigned a, unsigned b, int n, unsigned t, const void *i) { (void)a; (void)b; glDrawElements(m, n, t, i); }
const SymEntry g_gl_bench_syms[] = {
    SYM_AS("glBindFramebuffer", bind_framebuffer), SYM_AS("glBindFramebufferOES", bind_framebuffer), SYM_AS("glClear", clear), SYM_AS("glGenTextures", gen_textures),
    SYM_AS("glTexImage2D", tex_image), SYM_AS("glGenerateMipmap", generate_mipmap), SYM_AS("glGenerateMipmapOES", generate_mipmap),
    SYM_AS("glViewport", viewport), SYM_AS("glScissor", scissor), SYM_AS("glCompileShader", compile), SYM_AS("glLinkProgram", link_program), SYM_END
};
