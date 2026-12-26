#pragma once
// Menus of our own with the look of the game's (skin.h): a list of things on the screen, for buttons and for fingers. Each menu says what is
// on it (items) and what happens when something is pressed (act); the rest is the same for all of them. They lie over the game's picture and
// are painted with the pop-ups. Main thread only.
#include "skin.h"
#include <stdbool.h>
#include <stdint.h>
typedef enum { ITEM_BUTTON, ITEM_SWITCH, ITEM_VALUE, ITEM_PARTS, ITEM_SLIDER, ITEM_ROW } ItemKind;
// ROW: a wide button with its words at the left, a note and an arrow at the right.
typedef struct {
    ItemKind kind;
    int id;                                      // the menu's own number, 1 and up
    float x, y, w, h;                            // of what is pressed
    const char *label;                           // to its left, ending there; or at label_x when that is not 0
    float label_x;
    const char *text;                            // on it (BUTTON, VALUE, ROW)
    const char *note;                            // ROW
    const char *const *names;                    // PARTS
    int marks;                                   // SLIDER: how many places it has beside the first; one press of a button goes one further. 0: 20
    int parts, on;                               // how many, and which; SWITCH: on
    float at;                                    // SLIDER, 0 to 1
    SkinColor color;
    bool dark;                                   // cannot be used now
    float size;                                  // of its letters; 0: as in the game
    int sign;                                    // a sign of the Vita's buttons after the label: 1 + PAD_... or UI_...
} Item;
#define MENU_ITEMS 40
enum { STEP_NEXT = 1, STEP_BACK = -1, STEP_PART = 100, STEP_SLIDE = 1000 };                   // STEP_PART + n: that part; STEP_SLIDE + 0..1000: so far on the slider
typedef struct Menu {
    const char *title;                           // of the window; NULL: none
    float x, w;                                  // of the window, which is as high as the game's
    int (*items)(Item *to);
    void (*act)(int id, int step);
    void (*back)(void);                          // Circle; NULL: to the menu before
    void (*paint)(bool over);                    // more to paint: under the items, and over them
    void (*turn)(int step);                      // L and R
    bool (*scroll)(int by);                      // a list that is longer than the screen: up or down where nothing follows, or a finger that drags. False: that is the end
    bool columns;                                // left and right go to what is beside it; X and Square change it
    int first;                                   // what is selected when it opens
    bool shade;                                  // the menu before stays visible, darker
} Menu;
void menu_show(const Menu *m);                   // on top of the one that is open
void menu_back(void);                            // to the one before; the last one: closed
void menu_close(void);                           // all of them
const Menu *menu_now(void);
void menu_select(int id);
int menu_selected(void);
bool menu_open(void);
bool menu_has(const Menu *m);                    // it is open, maybe with another one on top
void menu_buttons(uint32_t pressed, uint32_t held, float dt);
void menu_touch(int kind, float x, float y);
void menu_paint(void);
bool menu_moving(void);
void menu_glow(void);                            // over it, in every picture
extern bool (*g_menu_alone)(void);               // true: no menu of the game with its dark cloth is under ours
// A question or a message over the menu that is open. yes NULL: only an OK.
void menu_ask(const char *title, const char *what, const char *text, const char *no, const char *yes, SkinColor color, void (*then)(void));
