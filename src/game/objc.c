// See objc.h.
#include "objc.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include <stdio.h>

void *(*g_send)(void *, void *, ...);
void (*g_send_square)(Square *, void *, void *);
void *(*g_sel)(const char *);
static void *(*g_make_text)(const void *, const char *, uint32_t);
static unsigned char (*g_read_text)(void *, char *, long, uint32_t);
static const char *(*g_class_name)(void *);

#define UTF8 0x08000100
bool objc_setup(void) {
    *(void **)&g_send = so_symbol_any("objc_msgSend");
    *(void **)&g_send_square = so_symbol_any("objc_msgSend_stret");
    *(void **)&g_sel = so_symbol_any("sel_registerName");
    *(void **)&g_make_text = so_symbol_any("CFStringCreateWithCString");
    *(void **)&g_read_text = so_symbol_any("CFStringGetCString");
    *(void **)&g_class_name = so_symbol_any("object_getClassName");
    return g_send && g_send_square && g_sel && g_make_text && g_read_text;
}
const int *objc_field(const char *cls, const char *field) {
    char name[128];
    snprintf(name, sizeof name, "OBJC_IVAR_$_%s.%s", cls, field);
    const int *at = so_symbol_any(name);
    if (!at) LOGW("game", "the game has no field %s.%s", cls, field);
    return at;
}
int objc_offset(const char *cls, const char *field) {
    void *(*class)(const char *), *(*find)(void *, const char *);
    int (*offset)(void *);
    *(void **)&class = so_symbol_any("objc_getClass"); *(void **)&find = so_symbol_any("class_getInstanceVariable"); *(void **)&offset = so_symbol_any("ivar_getOffset");
    void *c = class && find && offset ? class(cls) : NULL, *v = c ? find(c, field) : NULL;
    if (!v) LOGW("game", "the game has no field %s.%s", cls, field);
    return v ? offset(v) : 0;
}
typedef float (*FloatAnswer)(void *, void *) __attribute__((pcs("aapcs")));
float float_of(void *object, void *sel) {
    FloatAnswer send;
    *(void **)&send = *(void **)&g_send;
    return object ? send(object, sel) : 0;
}
Rect frame_of(void *view) {
    Rect r = { 0, 0, 0, 0 };
    if (view) ((void (*)(Rect *, void *, void *))g_send_square)(&r, view, SEL("frame"));
    return r;
}
void press(void *button) {
    if (!button) return;
    Rect r = frame_of(button);
    uint32_t x = bits(r.x + r.w / 2), y = bits(r.y + r.h / 2);
    SEND(button, "startTouch:", x, y);
    SEND(button, "endTouch:", x, y);
}
void *objc_class(const char *name) { static void *(*get)(const char *); if (!get) *(void **)&get = so_symbol_any("objc_getClass"); return get ? get(name) : NULL; }
void *objc_text(const char *utf8) { return g_make_text(NULL, utf8, UTF8); }
const char *text_of(void *string, char *to, int size) {
    if (!string || !g_read_text(string, to, size, UTF8)) to[0] = 0;
    return to;
}
const char *class_of(void *object) { return object && g_class_name ? g_class_name(object) : ""; }
