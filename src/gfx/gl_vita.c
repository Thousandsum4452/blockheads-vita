// vitaGL for this game: starting it, and the few calls that need something beyond gl_syms.c / gl_more.c.
// The library is a variant of vitaGL that keeps compiled shaders on the memory card (tools/build_vitagl.sh).
#include "gl_vita.h"
#include "../game/camera.h"
#include "../android/bionic.h"
#include "../core/log.h"
#include "../core/waits.h"
#include "../platform/platform.h"
#include <arm_neon.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vitaGL.h>

void (*g_gfx_programs)(int linked);
static int g_linked;

void bh_vgl_log(const char *fmt, ...) {          // vitaGL's messages
    static int said;
    char s[1024];
    va_list ap;
    if (said > 300) return;                      // the same trouble in every picture must not fill the card
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    const char *file = strstr(s, "source/");
    LOGW("vitagl", "%s%s", file && file < s + 40 ? file : s, ++said > 300 ? " (no more messages from here on)" : "");
}

bool gfx_start(int w, int h, int keep_free) {
    char path[128];
    uint64_t t = plat_ms();
    snprintf(path, sizeof path, "%s/shaders", plat_data_dir());
    vglSetShaderCachePath(path);
    vglSetCircularPoolSize(12 * 1024 * 1024);    // the game sends about 0.5 MB of geometry per picture; the default is 32 MB
    if (vglInitExtended(0, w, h, keep_free, SCE_GXM_MULTISAMPLE_NONE) == GL_TRUE) LOGW("gl", "vitaGL changed the resolution");
    LOGI("gl", "vitaGL started in %u ms: %u MB video and %u MB main memory free inside it", (unsigned)(plat_ms() - t),
         (unsigned)(vglMemFree(VGL_MEM_VRAM) >> 20), (unsigned)(vglMemFree(VGL_MEM_RAM) >> 20));
    return true;
}
// How long the graphics chip needs for a picture: once in a while we wait until it has nothing left to do, and then see how
// long it takes for the next one. Costs one late picture every 20 seconds.
static float g_chip_ms;
extern void bh_vgl_view(int w, int h);           // in our variant of vitaGL (tools/build_vitagl.sh)
static int g_step;
void gfx_picture(int step) { __atomic_store_n(&g_step, step < 0 ? 0 : step > 2 ? 2 : step, __ATOMIC_RELAXED); }
static bool picture_size(void) {                 // before the picture is handed over: true when the next one has another size
    static const struct { int w, h; } size[3] = { { 960, 544 }, { 720, 408 }, { 640, 368 } };
    static int now;
    int want = plat_keyboard_on() ? 0 : __atomic_load_n(&g_step, __ATOMIC_RELAXED);          // the keyboard is drawn for the full size
    if (want == now) return false;
    now = want;
    bh_vgl_view(size[now].w, size[now].h);
    camera_picture(size[now].w, size[now].h);
    LOGI("gl", "the picture is %dx%d now", size[now].w, size[now].h);
    return true;
}
float gfx_chip_ms(void) { return g_chip_ms; }
void gfx_show(void) {
    static uint64_t again;
    static bool empty;
    uint64_t t = plat_us();
    if (picture_size()) { g_chip_ms = 0; empty = false; again = t + 1500000; }                // measured afresh
    vglSwapBuffers(plat_keyboard_on());          // the Vita's keyboard is drawn on top
    if (empty) { glFinish(); g_chip_ms = (float)(plat_us() - t) / 1000.0f; empty = false; again = t + 20000000; }
    else if (t > again) { if (again) { glFinish(); empty = true; } else again = t + 12000000; }
}
unsigned gfx_video_free_mb(void) { return (unsigned)(vglMemFree(VGL_MEM_VRAM) >> 20); }
unsigned gfx_main_free_mb(void) { return (unsigned)(vglMemFree(VGL_MEM_RAM) >> 20); }

// ---- shaders ---------------------------------------------------------------------------------------------------
// Two of the game's shaders are correct for phones and wrong for the Vita's compiler: a variable may not be made from a texture
// of the same name there, and nothing may be received that the vertex part does not send.
static const struct { const char *find, *put; } g_shader_fixes[] = {
    { "lowp vec4 mask = texture2D(mask, outTexCoord.xy);", "lowp vec4 maskv = texture2D(mask, outTexCoord.xy);" },
    { "* mask.r;", "* maskv.r;" },
};
static char *replaced(char *s, const char *find, const char *put) {
    char *at = strstr(s, find);
    if (!at) return s;
    size_t lf = strlen(find), lp = strlen(put), n = strlen(s);
    char *r = malloc(n - lf + lp + 1);
    if (!r) return s;
    memcpy(r, s, (size_t)(at - s));
    memcpy(r + (at - s), put, lp);
    strcpy(r + (at - s) + lp, at + lf);
    free(s);
    return r;
}
static void shader_source(GLuint sh, GLsizei n, const GLchar *const *src, const GLint *len) {
    size_t total = 0;
    for (int i = 0; i < n; i++) total += len && len[i] >= 0 ? (size_t)len[i] : strlen(src[i]);
    char *s = malloc(total + 1), *p = s;
    if (!s) { glShaderSource(sh, n, src, len); return; }
    for (int i = 0; i < n; i++) { size_t l = len && len[i] >= 0 ? (size_t)len[i] : strlen(src[i]); memcpy(p, src[i], l); p += l; }
    *p = 0;
    if (strstr(s, g_shader_fixes[0].find))
        for (size_t i = 0; i < sizeof g_shader_fixes / sizeof g_shader_fixes[0]; i++) s = replaced(s, g_shader_fixes[i].find, g_shader_fixes[i].put);
    if (strstr(s, "gl_FragColor = sizeOpacity;")) s = replaced(s, "varying highp vec4 outTexCoord;", "");      // Star.fsh
    const GLchar *one = s;
    glShaderSource(sh, 1, &one, NULL);
    free(s);
}
static void link_program(GLuint p) {             // vitaGL compiles both parts here, or takes them from the card
    uint64_t t = plat_ms();
    const uint64_t us = plat_us();
    GLint ok = 0;
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    unsigned ms = (unsigned)(plat_ms() - t);
    waited(WAIT_SHADERS, us);
    g_linked++;
    if (!ok) LOGE("gl", "shader program %u could not be made (%u ms)", p, ms);
    else if (ms > 60) LOGI("gl", "shader program %u made in %u ms", p, ms);
    else LOGD("gl", "shader program %u ready in %u ms", p, ms);
    if (g_gfx_programs) g_gfx_programs(g_linked);
}
static void validate_program(GLuint p) { (void)p; }        // vitaGL has none; the game ignores the result

// ---- small differences -------------------------------------------------------------------------------------------
static void get_integer(GLenum what, GLint *v) {
    if (what == 0x8CA7 || what == 0x8CA6) { *v = 0; return; }   // renderbuffer and framebuffer in use: the screen's own
    glGetIntegerv(what, v);
}
static void renderbuffer_storage(GLenum t, GLenum f, GLsizei w, GLsizei h) { (void)t; (void)f; (void)w; (void)h; }   // the screen has its own depth buffer
static void bind_renderbuffer(GLenum t, GLuint r) { (void)t; (void)r; }
// The game asks for GL_GENERATE_MIPMAP (0x8191), which OpenGL ES 2 no longer has: harmless, but vitaGL writes a warning each time.
// (Empty lists, another 300 warnings, are left out in still.c.)
// But it tells us in time that the next picture will get smaller copies (glGenerateMipmap), which it is drawn from wherever it is smaller
// than it was painted. For the three largest vitaGL took every second pixel, so half of all thin lines between blocks were gone. We
// make the first copy ourselves, the average of each four pixels, from the game's own memory: reading video memory is slow.
extern const void *bh_vgl_half;
extern int bh_vgl_half_w, bh_vgl_half_h, bh_vgl_smaller;
static bool g_smaller;
static void tex_parameter(GLenum target, GLenum what, GLint v) { if (what == 0x8191) g_smaller = v != 0; else glTexParameteri(target, what, v); }
static void half(uint8_t *to, const uint8_t *from, int w, int h) {         // w is a multiple of 8
    for (int y = 0; y + 1 < h; y += 2) {
        const uint8_t *a = from + (size_t)y * (size_t)w * 4, *b = a + (size_t)w * 4;
        for (int x = 0; x + 4 <= w; x += 4, a += 16, b += 16, to += 8) {
            const uint8x16_t p = vld1q_u8(a), q = vld1q_u8(b);
            const uint16x8_t l = vaddl_u8(vget_low_u8(p), vget_low_u8(q)), r = vaddl_u8(vget_high_u8(p), vget_high_u8(q));
            vst1_u8(to, vrshrn_n_u16(vcombine_u16(vadd_u16(vget_low_u16(l), vget_high_u16(l)), vadd_u16(vget_low_u16(r), vget_high_u16(r))), 2));
        }
    }
}
static void no_half(void) { free((void *)bh_vgl_half); bh_vgl_half = NULL; }
static void tex_image(GLenum target, GLint level, GLint kind, GLsizei w, GLsizei h, GLint border, GLenum format, GLenum type, const void *px) {
    uint64_t t = plat_us();
    no_half();
    const bool large = level == 0 && g_smaller && (w > 1024 || h > 1024);
    if (large && px && format == GL_RGBA && type == GL_UNSIGNED_BYTE && !(w & 15) && !(h & 1)) {
        uint8_t *to = malloc((size_t)w * (size_t)h);
        if (to) { half(to, px, w, h); bh_vgl_half = to; bh_vgl_half_w = w / 2; bh_vgl_half_h = h / 2; }
    }
    bh_vgl_smaller = level == 0 && g_smaller;
    glTexImage2D(target, level, kind, w, h, border, format, type, px);
    bh_vgl_smaller = 0;
    if (level == 0) g_smaller = false;
    waited(WAIT_TEXTURES, t);
    if (large) LOGI("gl", "a picture of %dx%d took %u ms to the graphics chip", w, h, (unsigned)((plat_us() - t) / 1000));
}
static void generate_mipmap(GLenum target) {
    uint64_t t = plat_us();
    const bool large = bh_vgl_half != NULL;
    glGenerateMipmap(target);
    no_half();
    waited(WAIT_TEXTURES, t);
    if (large) LOGI("gl", "its smaller copies took %u ms", (unsigned)((plat_us() - t) / 1000));
}
static void *map_buffer(GLenum target, GLenum access) { return glMapBuffer(target, access); }
static GLboolean unmap_buffer(GLenum target) { return glUnmapBuffer(target); }

const SymEntry g_gl_vita_syms[] = {
    SYM_AS("glShaderSource", shader_source), SYM_AS("glLinkProgram", link_program), SYM_AS("glValidateProgram", validate_program),
    SYM_AS("glGetIntegerv", get_integer), SYM_AS("glRenderbufferStorage", renderbuffer_storage), SYM_AS("glRenderbufferStorageOES", renderbuffer_storage),
    SYM_AS("glBindRenderbuffer", bind_renderbuffer), SYM_AS("glBindRenderbufferOES", bind_renderbuffer),
    SYM_AS("glTexParameteri", tex_parameter), SYM_AS("glTexImage2D", tex_image), SYM_AS("glGenerateMipmap", generate_mipmap), SYM_AS("glGenerateMipmapOES", generate_mipmap),
    SYM_AS("glMapBufferOES", map_buffer), SYM_AS("glUnmapBufferOES", unmap_buffer),
    SYM_END
};
