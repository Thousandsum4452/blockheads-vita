// What the APK's Java code and Android itself would answer. The iOS layer (BridgeKit) wraps every Java
// object it gets in an Objective-C object, so classes must have the right names and families.
//
// Methods that only make something appear or change on an Android screen have nothing to do here: they
// return nothing, or a harmless object of the class they promise ("stand-in object" in the log). What
// matters to the game has a real answer in g_methods. Read from the APK's Java code where it is Apportable's.
#include "jni.h"
#include "java_side.h"
#include <stdio.h>
#include "../audio/java_audio.h"
#include "../game/game.h"
#include "../gfx/egl.h"
#include "../ui/reader.h"
#include "../ui/ui.h"
#include "class_family.h"
#include "../android/bionic.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <stdlib.h>
#include <string.h>

static JavaConfig g_cfg;
void java_configure(const JavaConfig *c) { g_cfg = *c; }
void java_init(void) {}

const char *java_superclass(const char *cls) {
    if (!strcmp(cls, "java/lang/Object")) return NULL;
    for (size_t i = 0; i < sizeof g_family / sizeof g_family[0]; i++) if (!strcmp(g_family[i][0], cls)) return g_family[i][1];
    return "java/lang/Object";
}

#define ARGS jobject self, const jvalue *a, struct JMethod *m
static jvalue V_OBJ(jobject o) { jvalue v = { .j = 0 }; v.l = o; return v; }
static jvalue V_STR(const char *s) { return V_OBJ(jni_new_string(s)); }
static jvalue V_INT(jint i) { jvalue v = { .j = 0 }; v.i = i; return v; }
static jvalue V_FLOAT(float f) { jvalue v = { .j = 0 }; v.f = f; return v; }
static jvalue V_LONG(int64_t j) { return (jvalue){ .j = j }; }
static const char *str(const jvalue *a, int i) { const char *s = jni_string_utf(a[i].l); return s ? s : ""; }

static jobject singleton(const char *cls) {      // one permanent object per class
    static struct { char cls[96]; jobject o; } made[256];
    for (int i = 0; i < 256; i++) {
        if (!made[i].o) { snprintf(made[i].cls, sizeof made[i].cls, "%s", cls); made[i].o = jni_new_object(cls); made[i].o->permanent = true; return made[i].o; }
        if (!strcmp(made[i].cls, cls)) return made[i].o;
    }
    return jni_new_object(cls);
}

// ---- java.lang ----------------------------------------------------------------------------------------
static jvalue j_class_loader(ARGS) { return V_OBJ(singleton("java/lang/ClassLoader")); }
static jvalue j_load_class(ARGS) { return V_OBJ(jni_find_class(jni_string_utf(a[0].l))); }
static jvalue j_class_name(ARGS) {
    char n[256];
    snprintf(n, sizeof n, "%s", self->name ? self->name : "java/lang/Object");
    for (char *c = n; *c; c++) if (*c == '/') *c = '.';
    return V_STR(n);
}
static jvalue j_simple_name(ARGS) { const char *s = strrchr(self->name, '/'); return V_STR(s ? s + 1 : self->name); }
static jvalue j_get_class(ARGS) { return V_OBJ(self && self->cls ? self->cls : jni_find_class("java/lang/Object")); }
static jvalue j_superclass(ARGS) { const char *s = java_superclass(self->name); return V_OBJ(s ? jni_find_class(s) : NULL); }
static jvalue j_to_string(ARGS) { const char *s = jni_string_utf(self); return V_STR(s ? s : self && self->cls ? self->cls->name : "null"); }
static jvalue j_hash(ARGS) { return V_INT((jint)(uintptr_t)self); }
static jvalue j_equals(ARGS) { return V_INT(self == a[0].l); }
static jvalue j_true(ARGS) { return V_INT(1); }
static jvalue j_zero(ARGS) { return V_INT(0); }

// ---- the activity and the screen ------------------------------------------------------------------------
static jvalue j_activity(ARGS) { return V_OBJ(singleton("com/apportable/activity/VerdeActivity")); }
static jvalue j_application(ARGS) { return V_OBJ(singleton("com/apportable/app/VerdeApplication")); }
static jvalue j_rectf(ARGS) {
    (void)m;
    static const char *const f[4] = { "left", "top", "right", "bottom" };
    for (int i = 0; i < 4; i++) jni_set_field_float(self, f[i], a[i].f);
    return V_INT(0);
}

static jvalue j_width(ARGS) { return V_INT(g_cfg.width); }
static jvalue j_height(ARGS) { return V_INT(g_cfg.height); }
static jvalue j_dpi(ARGS) { return V_FLOAT(220.0f); }              // the Vita's 5-inch 960x544 panel
static jvalue j_metrics(ARGS) {
    jni_set_field_int(a[0].l, "widthPixels", g_cfg.width);
    jni_set_field_int(a[0].l, "heightPixels", g_cfg.height);
    jni_set_field_int(a[0].l, "densityDpi", 220);
    jni_set_field_float(a[0].l, "density", 1.0f);
    jni_set_field_float(a[0].l, "scaledDensity", 1.0f);
    jni_set_field_float(a[0].l, "xdpi", 220.0f);
    jni_set_field_float(a[0].l, "ydpi", 220.0f);
    return V_INT(0);
}
static jvalue j_point(ARGS) { jni_set_field_int(a[0].l, "x", g_cfg.width); jni_set_field_int(a[0].l, "y", g_cfg.height); return V_INT(0); }
// One drawing context, always current on the game's main thread: "sharing" and "switching" give the same one.
static jvalue j_egl_context(ARGS) { return V_OBJ(singleton("javax/microedition/khronos/egl/EGLContext")); }
static jvalue j_swap(ARGS) { return V_INT(egl_swap()); }
volatile bool g_java_window_up;                  // the game has made its window and wants it on screen
static jvalue j_window_up(ARGS) { g_java_window_up = true; return V_INT(0); }
static jvalue j_package(ARGS) { return V_STR(BIONIC_PACKAGE); }
static jvalue j_millis(ARGS) { return V_LONG(plat_realtime_us() / 1000); }
static jvalue j_uptime(ARGS) { return V_LONG((int64_t)plat_ms()); }

// The phone's own ID (Apportable's prefsUuid()): made once and kept. The game builds the IDs of its worlds from it.
static jvalue j_uuid(ARGS) {
    static char id[40];
    if (!id[0]) {
        char path[256];
        snprintf(path, sizeof path, "%s/app/device-id.txt", plat_data_dir());
        FILE *f = fopen(path, "r");
        if (!f || !fgets(id, sizeof id, f) || strlen(id) != 36) {
            uint8_t r[16];
            plat_random(r, sizeof r);
            r[6] = (r[6] & 0x0f) | 0x40;
            r[8] = (r[8] & 0x3f) | 0x80;
            snprintf(id, sizeof id, "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X", r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9], r[10], r[11], r[12], r[13], r[14], r[15]);
            if (f) fclose(f);
            f = fopen(path, "w");
            if (f) fputs(id, f); else LOGW("java", "cannot keep the device ID in %s", path);
        }
        if (f) fclose(f);
    }
    return V_STR(id);
}

static jvalue j_tick(ARGS) { game_tick(); return V_INT(0); }

static const JavaMethodDef g_methods[] = {
    {"com/apportable/activity/VerdeActivity", "uuid", NULL, j_uuid},
    {"com/apportable/ui/Device", "isAutorotationOn", NULL, j_true},
    {"com/apportable/media/AndroidAudioManager", "setCategory", NULL, j_true}, {"com/apportable/media/AndroidAudioManager", "setActive", NULL, j_true},
    {"com/apportable/media/AndroidAudioManager", "isMusicActive", NULL, j_zero},
    {"java/lang/Class", "getClassLoader", NULL, j_class_loader},
    {"java/lang/Class", "forName", NULL, j_load_class},
    {"java/lang/ClassLoader", "loadClass", NULL, j_load_class},
    {"java/lang/Class", "getName", NULL, j_class_name},
    {"java/lang/Class", "getSimpleName", NULL, j_simple_name},
    {"java/lang/Class", "getSuperclass", NULL, j_superclass},
    {NULL, "getClass", "()Ljava/lang/Class;", j_get_class},
    {NULL, "toString", "()Ljava/lang/String;", j_to_string},
    {NULL, "hashCode", "()I", j_hash},
    {NULL, "equals", "(Ljava/lang/Object;)Z", j_equals},
    {"java/lang/System", "currentTimeMillis", NULL, j_millis},
    {"android/os/SystemClock", NULL, "()J", j_uptime},
    {"com/apportable/activity/VerdeActivity", "getActivity", NULL, j_activity},
    {"com/apportable/app/VerdeApplication", "getApplication", NULL, j_application},
    {NULL, "getPackageName", NULL, j_package},
    {"com/apportable/activity/VerdeActivity", "getScreenWidth", NULL, j_width},
    {"com/apportable/activity/VerdeActivity", "getScreenHeight", NULL, j_height},
    {"com/apportable/activity/VerdeActivity", "getContentWidth", NULL, j_width},
    {"com/apportable/activity/VerdeActivity", "getContentHeight", NULL, j_height},
    {"com/apportable/ui/Window", "makeKeyAndOrderFront", NULL, j_window_up},
    {NULL, "getPrimaryContext", NULL, j_egl_context}, {NULL, "createSharedContext", NULL, j_egl_context},
    {NULL, "makeCurrentContext", NULL, j_true}, {NULL, "destroyContext", NULL, j_true}, {NULL, "swapBuffers", NULL, j_swap},
    {"android/graphics/RectF", "<init>", "(FFFF)V", j_rectf},
    {"android/view/Display", "getWidth", NULL, j_width},
    {"android/view/Display", "getHeight", NULL, j_height},
    {"android/view/Display", "getMetrics", NULL, j_metrics},
    {"android/view/Display", "getRealMetrics", NULL, j_metrics},
    {"android/view/Display", "getSize", NULL, j_point},
    {"android/view/Display", "getRealSize", NULL, j_point},
    {"com/noodlecake/utils/NoodlePermissionGranter", "hasPermission", NULL, j_true}, {"com/noodlecake/utils/NoodlePermissionGranter", "isPermissionGranted", NULL, j_true},       // to keep a photo
    {"com/apportable/MainThread", "tick", NULL, j_tick},
    {NULL, NULL, NULL, NULL}
};
JavaFn java_find_method(const char *cls, const char *name, const char *sig) {
    (void)j_true; (void)j_dpi; (void)str;
    for (const JavaMethodDef *d = g_methods; d->cls || d->name; d++)
        if ((!d->cls || !strcmp(d->cls, cls)) && (!d->name || !strcmp(d->name, name)) && (!d->sig || !strcmp(d->sig, sig))) return d->fn;
    const JavaMethodDef *more[] = { g_java_ui, g_java_audio, g_java_reader };
    for (int i = 0; i < 3; i++) for (const JavaMethodDef *d = more[i]; d->cls; d++) if (!strcmp(d->cls, cls) && !strcmp(d->name, name) && (!d->sig || !strcmp(d->sig, sig))) return d->fn;
    return NULL;
}

// The arguments of a call as text, for the debug log.
static const char *args_text(const char *sig, const jvalue *a, char *b, size_t n) {
    size_t k = 0;
    b[0] = 0;
    for (const char *p = sig + 1; *p != ')' && k < n; p++, a++) {
        const char *sep = p == sig + 1 ? "" : ", ";
        if (*p == 'F') k += (size_t)snprintf(b + k, n - k, "%s%g", sep, a->f);
        else if (*p == 'D') k += (size_t)snprintf(b + k, n - k, "%s%g", sep, a->d);
        else if (*p == 'Z') k += (size_t)snprintf(b + k, n - k, "%s%s", sep, a->z ? "true" : "false");
        else if (*p != 'L' && *p != '[') k += (size_t)snprintf(b + k, n - k, "%s%d", sep, (int)a->i);
        else {
            jvalue v[4];
            static const char *const f[4] = { "left", "top", "right", "bottom" };
            if (!strncmp(p, "Ljava/lang/String;", 18)) { const char *t = a->l ? jni_string_utf(a->l) : "null"; k += (size_t)snprintf(b + k, n - k, "%s\"%s\"", sep, t); }
            else if (!strncmp(p, "Landroid/graphics/RectF;", 24) && a->l) {
                for (int i = 0; i < 4; i++) if (!jni_get_field(a->l, f[i], &v[i])) v[i].f = -1;
                k += (size_t)snprintf(b + k, n - k, "%s[%g %g %g %g]", sep, v[0].f, v[1].f, v[2].f, v[3].f);
            } else k += (size_t)snprintf(b + k, n - k, "%s%s", sep, a->l ? "object" : "null");
            while (*p == '[') p++;
            if (*p == 'L') while (*p != ';') p++;
        }
    }
    return b;
}

// Methods without an answer: nothing for "void", a stand-in object where an Android or Apportable object
// is promised, else 0. Each is logged once with the class it was called on.
bool java_call_default(jobject self, struct JMethod *m, const jvalue *args, jvalue *out) {
    (void)self;
    const char *r = strchr(m->sig, ')') + 1;
    bool object = !strncmp(r, "Landroid/", 9) || !strncmp(r, "Lcom/apportable/", 16);
    if (object) {
        char cls[128];
        snprintf(cls, sizeof cls, "%.*s", (int)strlen(r) - 2, r + 1);
        out->l = singleton(cls);
    } else if (*r != 'V') return false;
    char text[300];
    LOGD("java", "%s.%s(%s)", m->cls->name, m->name, args_text(m->sig, args, text, sizeof text));
    if (!m->warned) { m->warned = true; LOGI("java", "%s.%s%s: %s", m->cls->name, m->name, m->sig, object ? "stand-in object" : "nothing to do"); }
    return true;
}
bool java_field_default(jobject obj, struct JField *f, jvalue *out) {
    // SDK_INT 0: from version 17 on the game asks for the screen size in a roundabout way we do not answer
    static const struct { const char *cls, *name, *text; int number; } known[] = {
        {"android/os/Build$VERSION", "SDK_INT", NULL, 0},
        {"android/os/Build$VERSION", "RELEASE", "4.4", 0}, {"android/os/Build", "MODEL", "PS Vita", 0},
        {"android/os/Build", "MANUFACTURER", "Sony", 0}, {"android/os/Build", "PRODUCT", "vita", 0}, {"android/os/Build", "CPU_ABI", "armeabi-v7a", 0},
        {"android/content/res/Configuration", "keyboard", NULL, 1 /* KEYBOARD_NOKEYS */} };
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++) if (!strcmp(known[i].cls, f->cls->name) && !strcmp(known[i].name, f->name)) {
        *out = known[i].text ? V_STR(known[i].text) : V_INT(known[i].number);
        return true;
    }
    if (!strncmp(f->sig, "Landroid/", 9)) {      // enum-like constants (Bitmap.Config.ARGB_8888): an object of their own
        jobject o = jni_new_object(f->cls->name);
        o->permanent = true;
        jni_set_field(f->is_static ? f->cls : obj, f->name, f->sig, (jvalue){ .l = o });
        out->l = o;
        return true;
    }
    return false;
}
