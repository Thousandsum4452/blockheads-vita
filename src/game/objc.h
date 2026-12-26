#pragma once
// Talking to the game's own objects: sending them messages, and reading the fields of theirs that we know by name.
// Floats travel as their bits, because the game's functions take them in the integer registers. Main thread only.
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef struct { int x, y; } Square;             // the game's "intpair"
typedef struct { float x, y, w, h; } Rect;       // CGRect; in the game's own screens y goes up

extern void *(*g_send)(void *, void *, ...);
extern void (*g_send_square)(Square *, void *, void *);                  // the answer is a structure
extern void *(*g_sel)(const char *);
bool objc_setup(void);                           // after linking

#define SEL(name) ({ static void *s_; s_ ? s_ : (s_ = g_sel(name)); })
#define SEND(o, name, ...) g_send((o), SEL(name) __VA_OPT__(,) __VA_ARGS__)
#define YES(o, name, ...) ((char)(uintptr_t)g_send((o), SEL(name) __VA_OPT__(,) __VA_ARGS__) != 0)
#define INT(o, name, ...) ((int)(intptr_t)g_send((o), SEL(name) __VA_OPT__(,) __VA_ARGS__))
#define AT(type, o, field) (*(type *)((char *)(o) + *(field)))           // field: const int *, its offset in the object

// A module names the fields it needs in a list FIELDS(F) of F(Class, field), and gets a variable Class_field for each.
#define DECLARE_FIELD(c, f) static const int *c##_##f;
#define FIND_FIELD(c, f) if (!(c##_##f = objc_field(#c, #f))) missing++;
const int *objc_field(const char *cls, const char *field);                 // NULL (and a line in the log) when there is none

int objc_offset(const char *cls, const char *field);                       // the same for fields the libraries keep to themselves: the class is asked. 0: none

static inline uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline int count_of(void *array) { return array ? INT(array, "count") : 0; }
static inline void *item_at(void *array, int i) { return i >= 0 && i < count_of(array) ? SEND(array, "objectAtIndex:", i) : NULL; }
float float_of(void *object, void *sel);         // for messages that answer with a float: float_of(o, SEL("value"))
Rect frame_of(void *view);
void press(void *button);                        // as a finger in its middle
void *objc_class(const char *name);               // NULL when the game has no such class
void *objc_text(const char *utf8);               // an NSString that is never freed
const char *text_of(void *string, char *to, int size);                     // an NSString as UTF-8; "" for none
const char *class_of(void *object);              // its name; "" for none
