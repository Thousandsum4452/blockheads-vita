// Bench only, BH_SOUND=1: writes down every sound the game asks for, and what OpenAL does with it.
#include "../src/core/log.h"
#include "../src/loader/so_loader.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define SOFT __attribute__((pcs("aapcs")))
extern void *so_symbol_any(const char *);
static void *(*sel)(const char *), *(*cls)(const char *), *(*get_m)(void *, void *), *(*set_i)(void *, void *);
static void *(*send)(void *, void *, ...);
static SOFT void (*o_play)(void *, void *), (*o_at)(void *, void *, float, float);
static int iv(const char *n) { char s[96] = "OBJC_IVAR_$_"; strcat(s, n); int *p = so_symbol_any(s); return p ? *p : 0; }
static const char *file(void *s) {
    void *n = send(s, sel("fileName"));
    const char *c = n ? send(n, sel("UTF8String")) : "?";
    const char *b = strrchr(c, '/');
    return b ? b + 1 : c;
}
static void after(void *s, const char *how, float x, float y) {
    SOFT void (*gf)(unsigned, int, float *) = so_symbol_any("alGetSourcef");
    void (*gi)(unsigned, int, int *) = so_symbol_any("alGetSourcei");
    int (*err)(void) = so_symbol_any("alGetError");
    unsigned src = *(unsigned *)((char *)s + iv("MJSound._source"));
    float g = -1; int state = 0, buf = 0;
    if (gf && gi) { gf(src, 0x100A, &g); gi(src, 0x1010, &state); gi(src, 0x1009, &buf); }
    LOGI("sound", "%s %s at %.1f,%.1f source %u gain %.3f state %#x buffer %d error %#x", how, file(s), (double)x, (double)y, src, (double)g, state, buf, err ? err() : 0);
}
static SOFT void my_play(void *s, void *c) { o_play(s, c); after(s, "play", 0, 0); }
static SOFT void my_at(void *s, void *c, float x, float y) { o_at(s, c, x, y); after(s, "playAt", x, y); }
static SOFT void (*m_play)(void *, void *), (*m_at)(void *, void *, float, float), (*m_after)(void *, void *, double);
static void *(*m_named)(void *, void *, void *);
static const char *mfile(void *s) { void *n = *(void **)((char *)s + iv("MJMultiSound._fileName")); return n ? send(n, sel("UTF8String")) : "(several)"; }
static void multi(void *s, const char *how, float x, float y) { LOGI("sound", "multi %s %s at %.1f,%.1f, %d sounds", how, mfile(s), (double)x, (double)y, (int)(intptr_t)send(*(void **)((char *)s + iv("MJMultiSound._sounds")), sel("count"))); }
static SOFT void my_mplay(void *s, void *c) { multi(s, "play", 0, 0); m_play(s, c); }
static SOFT void my_mat(void *s, void *c, float x, float y) { multi(s, "playAt", x, y); m_at(s, c, x, y); }
static SOFT void my_mafter(void *s, void *c, double d) { multi(s, "playAfter", (float)d, 0); m_after(s, c, d); }
static void *my_named(void *s, void *c, void *n) { void *r = m_named(s, c, n); if (!r) LOGI("sound", "multi sound named %s: none", (char *)send(n, sel("UTF8String"))); return r; }
void sound_trace(void) {
    if (!getenv("BH_SOUND")) return;
    sel = so_symbol_any("sel_registerName"); cls = so_symbol_any("objc_getClass");
    get_m = so_symbol_any("class_getInstanceMethod"); set_i = so_symbol_any("method_setImplementation"); send = so_symbol_any("objc_msgSend");
    void *k = cls("MJSound");
    o_play = set_i(get_m(k, sel("play")), my_play);
    o_at = set_i(get_m(k, sel("playAtPosition:")), my_at);
    k = cls("MJMultiSound");
    m_play = set_i(get_m(k, sel("play")), my_mplay);
    m_at = set_i(get_m(k, sel("playAtPosition:")), my_mat);
    m_after = set_i(get_m(k, sel("playAfterDelay:")), my_mafter);
    m_named = set_i(get_m(cls("MJSoundManager"), sel("multiSoundNamed:")), my_named);
    LOGI("sound", "tracing (%p %p), source at %d", (void *)o_play, (void *)o_at, iv("MJSound._source"));
}
