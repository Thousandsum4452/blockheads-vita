// vitaGL for this game: starting it, and the few calls that need something beyond gl_syms.c / gl_more.c.
// The library is a variant of vitaGL that keeps compiled shaders on the memory card (tools/build_vitagl.sh).
#include "gl_vita.h"
#include "effects.h"
#include "lean.h"
#include "measure.h"
#include "pairs.h"
#include "../game/behind.h"
#include "queue.h"
#include "turn.h"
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
    static int parts = 15;
    const bool other = parts != gfx_parts_now();
    parts = gfx_parts_now();
    if (picture_size() || other) { g_chip_ms = 0; empty = false; again = t + 1500000; }                // measured afresh
    vglSwapBuffers(plat_keyboard_on());          // the Vita's keyboard is drawn on top
    if (empty) { glFinish(); g_chip_ms = (float)(plat_us() - t) / 1000.0f; empty = false; again = t + 20000000; }
    else if (t > again) { if (again) { glFinish(); empty = true; } else again = t + 12000000; }
}
unsigned gfx_video_free_mb(void) { return (unsigned)(vglMemFree(VGL_MEM_VRAM) >> 20); }
unsigned plat_video_free_mb(void) { return gfx_video_free_mb(); }
unsigned gfx_main_free_mb(void) { return (unsigned)(vglMemFree(VGL_MEM_RAM) >> 20); }

// A block of 16 MB for a moment (platform.h). vitaGL took all 26 MB of the memory that is in one piece when it started, and this game leaves nearly
// all of that empty. Then video memory, when the pictures that are about to come (54 MB) fit beside it. Its memory belongs to the drawing thread.
typedef struct { size_t size; void *p; int from; } Spare;
static Spare g_spare_block;
static void spare_get(void *a) {
    Spare *s = a;
    const unsigned all = (unsigned)(vglMemFree(VGL_MEM_PHYCONT) >> 20), video = (unsigned)(vglMemFree(VGL_MEM_VRAM) >> 20);
    s->from = 1;
    if ((s->p = vglAlloc((uint32_t)s->size, VGL_MEM_PHYCONT)) == NULL && video >= 72) { s->from = 2; s->p = vglAlloc((uint32_t)s->size, VGL_MEM_VRAM); }
    LOGI("gl", "a block of %u MB: %s (free in one piece %u MB, video %u MB)", (unsigned)(s->size >> 20), !s->p ? "none" : s->from == 1 ? "from the memory in one piece" : "from video memory", all, video);
}
static void spare_give(void *a) { vglFree(((Spare *)a)->p); }
void *plat_spare_alloc(size_t size) {
    g_spare_block = (Spare){ .size = size };
    gq_call(spare_get, &g_spare_block);
    if (!g_spare_block.p) { g_spare_block.from = 3; g_spare_block.p = plat_big_alloc(size); }
    return g_spare_block.p;
}
void plat_spare_free(void *p) {
    if (g_spare_block.from == 3) plat_big_free(p, g_spare_block.size); else gq_call(spare_give, &g_spare_block);
    g_spare_block.p = NULL;
}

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
    pair_shader(sh, s);
    char *lean = lean_for(s);                    // ours, when it could be made (lean.h)
    if (lean) { free(s); s = lean; }
    if (strstr(s, g_shader_fixes[0].find))
        for (size_t i = 0; i < sizeof g_shader_fixes / sizeof g_shader_fixes[0]; i++) s = replaced(s, g_shader_fixes[i].find, g_shader_fixes[i].put);
    if (strstr(s, "gl_FragColor = sizeOpacity;")) s = replaced(s, "varying highp vec4 outTexCoord;", "");      // Star.fsh
    const GLchar *one = s;
    glShaderSource(sh, 1, &one, NULL);
    free(s);
}
static unsigned simple_program(unsigned like, const char *vertex, const char *fragment) {              // for pairs.c
    static const char *const arrays[] = { "position", "texCoord", "other", "paintColor", "normal" };
    const GLchar *const text[2] = { vertex, fragment };
    const GLuint part[2] = { glCreateShader(GL_VERTEX_SHADER), glCreateShader(GL_FRAGMENT_SHADER) }, p = glCreateProgram();
    GLint ok = 0;
    for (int i = 0; i < 2; i++) { glShaderSource(part[i], 1, &text[i], NULL); glCompileShader(part[i]); glAttachShader(p, part[i]); }
    for (size_t i = 0; i < sizeof arrays / sizeof *arrays; i++) { const int at = glGetAttribLocation(like, arrays[i]); if (at >= 0) glBindAttribLocation(p, (GLuint)at, arrays[i]); }
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    for (int i = 0; i < 2; i++) glDeleteShader(part[i]);
    if (!ok) glDeleteProgram(p);
    return ok ? p : 0;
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
    if (ok) pair_linked(p, simple_program);
    if (g_gfx_programs) g_gfx_programs(g_linked);
}
// All of the game's effects, once per installation, before its first picture (effects.h). The compiler works on this thread, as it does when the
// game asks; nothing else happens meanwhile, and the memory it needs is there now, before the pictures and the world are.
static bool g_turn, g_is_turned;                 // pictures in the chip's own order (measure.h); g_is_turned: the one that is bound got all its sizes already
static bool turned(const uint32_t *px, int w, int h), as_always(const uint32_t *px, int w, int h);
static unsigned link_texts(const char *vertex, const char *fragment) {     // for measure.c: exactly these
    const GLchar *const text[2] = { vertex, fragment };
    const GLuint part[2] = { glCreateShader(GL_VERTEX_SHADER), glCreateShader(GL_FRAGMENT_SHADER) }, p = glCreateProgram();
    GLint ok = 0;
    for (int i = 0; i < 2; i++) { glShaderSource(part[i], 1, &text[i], NULL); glCompileShader(part[i]); glAttachShader(p, part[i]); }
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    for (int i = 0; i < 2; i++) glDeleteShader(part[i]);
    if (!ok) glDeleteProgram(p);
    return ok ? p : 0;
}
static bool make_effect(const char *name, const char *vertex, const char *fragment) {
    (void)name;
    const GLchar *const text[2] = { vertex, fragment };
    const GLuint part[2] = { glCreateShader(GL_VERTEX_SHADER), glCreateShader(GL_FRAGMENT_SHADER) }, p = glCreateProgram();
    GLint ok = 0;
    for (int i = 0; i < 2; i++) { shader_source(part[i], 1, &text[i], NULL); glCompileShader(part[i]); glAttachShader(p, part[i]); }
    glLinkProgram(p);                            // makes both and writes them to the card, or finds them there
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    for (int i = 0; i < 2; i++) glDeleteShader(part[i]);
    glDeleteProgram(p);
    return ok != 0;
}
extern const char *bh_vgl_sums;                  // in our variant of vitaGL
void gfx_effects(void (*progress)(int done, int all)) {
    char path[128];
    bh_vgl_sums = lean_sums;
    snprintf(path, sizeof path, "%s/shaders", plat_data_dir());
    effects_prepare(path, make_effect, progress);
    g_turn = gfx_measure(path, &(Measure){ link_texts, as_always, turned });
    if (!g_behind_off && !gfx_measure_sky(&(Measure){ link_texts, as_always, NULL })) g_behind_off = true;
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
// Those pictures (all the ground is drawn from them) are also kept in the order the chip likes best, when it said that it is quicker so (measure.h).
extern void *bh_vgl_turned(int w, int h, int levels);
static bool turned(const uint32_t *px, int w, int h) {
    int levels = 1;
    while (w >> levels >= 8 && h >> levels >= 8) levels++;
    uint32_t *half = malloc((size_t)w * (size_t)h);                        // the next smaller size, made from the one before in the same place
    uint32_t *to = half ? bh_vgl_turned(w, h, levels) : NULL;
    for (int i = 0; to && i < levels; i++, w /= 2, h /= 2) {
        turn_rgba(to, px, w, h);
        to += (size_t)w * (size_t)h;
        if (i + 1 < levels) half_rgba(half, px, w, h);
        px = half;
    }
    free(half);
    return to != NULL;
}
static void no_half(void) { free((void *)bh_vgl_half); bh_vgl_half = NULL; }
static void tex_image(GLenum target, GLint level, GLint kind, GLsizei w, GLsizei h, GLint border, GLenum format, GLenum type, const void *px) {
    uint64_t t = plat_us();
    no_half();
    const bool large = level == 0 && g_smaller && (w > 1024 || h > 1024);
    g_is_turned = level == 0 && g_turn && g_smaller && px && w * h >= 256 * 256 && turn_fits(w, h) && format == GL_RGBA && type == GL_UNSIGNED_BYTE && kind == GL_RGBA && turned(px, w, h);
    if (g_is_turned) {
        g_smaller = false;
        waited(WAIT_TEXTURES, t);
        if (large) LOGI("gl", "a picture of %dx%d, turned, took %u ms to the graphics chip", w, h, (unsigned)((plat_us() - t) / 1000));
        return;
    }
    if (large && px && format == GL_RGBA && type == GL_UNSIGNED_BYTE && !(w & 15) && !(h & 1)) {
        uint8_t *to = malloc((size_t)w * (size_t)h);
        if (to) { half_rgba((uint32_t *)(void *)to, px, w, h); bh_vgl_half = to; bh_vgl_half_w = w / 2; bh_vgl_half_h = h / 2; }
    }
    bh_vgl_smaller = level == 0 && g_smaller;
    glTexImage2D(target, level, kind, w, h, border, format, type, px);
    bh_vgl_smaller = 0;
    if (level == 0 && ((w & (w - 1)) || (h & (h - 1)))) { glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); }                          // its own size (trim.c): its last row must not mix with its first
    if (level == 0) g_smaller = false;
    waited(WAIT_TEXTURES, t);
    if (large) LOGI("gl", "a picture of %dx%d took %u ms to the graphics chip", w, h, (unsigned)((plat_us() - t) / 1000));
}
static void generate_mipmap(GLenum target) {
    if (g_is_turned) { g_is_turned = false; return; }
    uint64_t t = plat_us();
    const bool large = bh_vgl_half != NULL;
    glGenerateMipmap(target);
    no_half();
    waited(WAIT_TEXTURES, t);
    if (large) LOGI("gl", "its smaller copies took %u ms", (unsigned)((plat_us() - t) / 1000));
}
static bool as_always(const uint32_t *px, int w, int h) {                  // for measure.c, as the game does it
    tex_parameter(GL_TEXTURE_2D, 0x8191, 1);
    tex_image(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    generate_mipmap(GL_TEXTURE_2D);
    return true;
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
