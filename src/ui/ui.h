#pragma once
// The game draws its world and menus itself, but its pop-ups (tutorial, warnings, questions) are Android views on top of
// that. This is a small version of those views: the Java side's answers for com.apportable.ui.* keep a tree of them,
// ui_draw() paints what is visible into one picture and lays it over the game's.
#include "../jni/jni.h"
#include <stdbool.h>
#include <stdint.h>

extern const JavaMethodDef g_java_ui[];
void ui_draw(void);                              // on the game's main thread, before the picture is shown
bool ui_in_front(void);                          // a system alert, or a screen of ours: it gets the fingers
bool ui_touch(int kind, float x, float y);       // true: it took this one (kind: TouchKind)
bool ui_visible(void);
typedef struct { void *id; float x, y, w, h; char text[24]; bool field; } UiPlace;          // field: a text that can be changed
int ui_buttons(UiPlace *to, int most);           // the buttons of the pop-up in front, in screen pixels
void ui_typing(void);                            // before every picture: a pop-up that wants a name gets the console's keyboard
bool ui_typed(void);                             // true once after something has been typed
void ui_finger_down(int id, float x, float y);
bool ui_finger_lost(int id);                     // when it is lifted: the button that was under it is gone
void ui_notice(const char *title, const char *message);                    // a pop-up of ours with an OK button
void ui_changed(void);                           // something else painted by ui_draw() (the controls screen) looks different now
uint32_t *ui_canvas(int *w, int *h);          // what is painted on at the moment (premultiplied RGBA)
void ui_box(float x, float y, float w, float h, uint32_t argb);            // only while ui_draw() paints
void ui_text(float x, float y, float w, float h, const char *s, float size, int align, uint32_t argb);        // align: 0 left, 1 middle, 2 right

float ui_text_width(const char *s, float size);
void ui_paint_on(uint32_t *px, int w, int h);    // ui_box(), ui_text() and ui_button() go to this picture (premultiplied RGBA); NULL: back to the pop-ups' own
void ui_button(int button, float x, float y, float size);                  // the sign of a Vita button: PAD_... of game/controls.h, or UI_...
float ui_button_width(int button, float size);
void ui_ring(float x, float y, float r, float width, float part, uint32_t argb);              // part of a circle around x, y, from the top clockwise; part 0 to 1
enum { UI_LSTICK = 100, UI_RSTICK, UI_DPAD };

// gl_overlay.c: lays things over the screen and puts OpenGL back as the game left it. Places in screen pixels, y down.
enum { OVERLAY_POPUPS, OVERLAY_NAME, OVERLAY_HINTS, OVERLAY_RING, OVERLAY_CHEST, OVERLAY_CHEST_KIND, OVERLAY_CHEST_NAME, OVERLAY_CHEST_BAR, OVERLAY_INFO, OVERLAY_TAB, OVERLAY_PICTURES };
void overlay_picture(int slot, const uint32_t *px, int w, int h, float x, float y, float alpha, bool changed);          // premultiplied RGBA
void overlay_free(int slot);
unsigned overlay_new_picture(const void *px, int w, int h);                 // an OpenGL picture for the game itself to draw with; it stays
void overlay_glow(float x, float y, float w, float h, uint32_t argb, float strength);                                  // around that place
// The menus' own (skin.c): one picture with everything they are made of, and a list of places on it. Colours premultiplied, red in the lowest byte.
typedef struct { float x0, y0, x1, y1, u0, v0, u1, v1; uint32_t top, bottom; } SkinQuad;
void overlay_sheet(const uint32_t *px);          // all of it, SKIN_SHEET_W x SKIN_SHEET_H
void overlay_sheet_part(int x, int y, int w, int h, const uint32_t *px);
void overlay_skin(const SkinQuad *q, int n);
void overlay_cover(float x, float y, float w, float h);                    // nothing the world draws there afterwards is seen
void overlay_uncover(void);                      // from here on everything is drawn again
void ui_before_world(void);
// The square marker: its four corners on the screen (-1..1, in a circle), and how it looks (0 white, 1 yellow, 2 red).
void overlay_marker(const float corner[4][2], int look);
typedef struct { int w[40]; } OverlayState;      // the game's OpenGL state, as gl_overlay.c follows it
void overlay_state(OverlayState *to);
void overlay_state_is(const OverlayState *s);
void overlay_state_tell(void);                   // all of it to the graphics library once more
const int *overlay_view(void);                   // the part of the screen the game draws in at the moment: x, y (from below), w, h
void overlay_game_ui(bool on);                   // the settings the game has while it draws its own screens
