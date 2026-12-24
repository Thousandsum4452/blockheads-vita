#pragma once
// The fake Java side. On Android, Java owns the app and the game's C++ talks to it through JNI: it
// asks for classes, methods and fields by name and calls them through a JNIEnv. Here there is no
// Java: jni_env.c implements the JNIEnv/JavaVM function tables over a small object model, and
// java_side.c answers the methods and fields the game asks for, by class and name.
//
// Our code calls the game's own Java entry points (Java_com_..._init etc.) with jni_call_*().
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t jboolean;
typedef int8_t jbyte;
typedef uint16_t jchar;
typedef int16_t jshort;
typedef int32_t jint;
typedef int64_t jlong;
typedef float jfloat;
typedef double jdouble;
typedef jint jsize;

typedef struct JObj *jobject;
typedef jobject jclass, jstring, jarray, jthrowable, jweak;
typedef struct JMethod *jmethodID;
typedef struct JField *jfieldID;

typedef union { jboolean z; jbyte b; jchar c; jshort s; jint i; jlong j; jfloat f; jdouble d; jobject l; } jvalue;
typedef struct { const char *name; const char *signature; void *fnPtr; } JNINativeMethod;

typedef const void *JNIEnv;                     // a pointer to the function table, as in C JNI
typedef const void *JavaVM;

#define JNI_OK 0
#define JNI_ERR (-1)
#define JNI_EDETACHED (-2)
#define JNI_VERSION_1_6 0x00010006

// ---- objects ------------------------------------------------------------------------------------------
typedef enum { JK_OBJECT, JK_CLASS, JK_STRING, JK_ARRAY } JKind;

typedef struct JFieldVal { struct JField *f; jvalue v; struct JFieldVal *next; } JFieldVal;

struct JObj {
    uint32_t magic;
    JKind kind;
    struct JObj *cls;                            // the object's class (class objects: NULL)
    int refs;                                    // references held (local + global + containers)
    bool permanent;                              // never freed (classes, singletons)
    char *name;                                  // class name ("com/ea/simpsons/ScorpioJNI"), JK_CLASS only
    char *utf;                                   // JK_STRING: the text (UTF-8)
    jchar *u16;                                  // JK_STRING: UTF-16 copy, made on first request
    int len16;
    char elem;                                   // JK_ARRAY: element type Z B C S I J F D or L
    int count;
    void *data;
    JFieldVal *fields;                           // instance fields (JK_CLASS: static fields)
    void *payload;                               // for objects backed by our own data (maps, bitmaps, ...)
    void (*payload_free)(void *);
};

typedef jvalue (*JavaFn)(jobject self, const jvalue *args, struct JMethod *m);

struct JMethod {
    jobject cls;
    char *name, *sig;
    bool is_static;
    char ret;                                    // return type: V Z B C S I J F D L
    int nargs;
    char argt[24];                               // argument types
    JavaFn fn;                                   // our answer, or NULL (then 0/NULL is returned and logged)
    bool warned;
};

struct JField {
    jobject cls;
    char *name, *sig;
    bool is_static;
    bool warned;
};

void jni_init(void);
JNIEnv *jni_env(void);
JavaVM *jni_vm(void);

jclass jni_find_class(const char *name);
jstring jni_new_string(const char *utf8);
const char *jni_string_utf(jobject s);           // NULL if s is not a string
jobject jni_new_object(const char *class_name);
jobject jni_new_array(char elem, int count);
jobject jni_new_byte_array(const void *data, int count);
void jni_obj_set_payload(jobject o, void *payload, void (*free_fn)(void *));
bool jni_is_ours(const void *p);                 // is p one of our objects?

void jni_set_field(jobject o, const char *name, const char *sig, jvalue v);
bool jni_get_field(jobject o, const char *name, jvalue *out);
void jni_set_field_str(jobject o, const char *name, const char *text);
void jni_set_field_int(jobject o, const char *name, jint v);
void jni_set_field_bool(jobject o, const char *name, bool v);
void jni_set_field_float(jobject o, const char *name, float v);

// References: objects we create for a call into the game are released when it returns.
void jni_push_frame(void);
void jni_pop_frame(void);
void jni_release(jobject o);                     // drop one reference we hold

// ---- calling the game's Java_* entry points (Java -> game) ---------------------------------------------
// Arguments after sig are given as C values in signature order: ints/booleans as int, J as int64_t,
// objects as jobject. The entry point is found among RegisterNatives() registrations first, then
// among the game's exports by its JNI name. Returns false if there is no such entry point.
bool jni_call_static(const char *cls, const char *name, const char *sig, jvalue *ret, ...);
bool jni_has_native(const char *cls, const char *name, const char *sig);

// ---- the answers (java_side.c) -----------------------------------------------------------------------------
typedef struct { const char *cls; const char *name; const char *sig; JavaFn fn; } JavaMethodDef;
JavaFn java_find_method(const char *cls, const char *name, const char *sig);
bool java_call_default(jobject self, struct JMethod *m, const jvalue *args, jvalue *out);   // for methods without one
bool java_field_default(jobject obj, struct JField *f, jvalue *out);
void java_init(void);
