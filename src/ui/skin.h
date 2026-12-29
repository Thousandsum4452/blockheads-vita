#pragma once
// The look of the game's own menus for our screens: its letters (the picture font of its buttons, not the .otf file), its buttons,
// switches and windows. Everything is read from the player's own APK once, put on one picture in video memory (the sheet), and drawn from there by
// the graphics chip. What is painted between skin_begin() and skin_end() is kept as a list; skin_show() draws it with every picture.
// Main thread only. Places in screen pixels, y down.
#include <stdbool.h>
#include <stdint.h>
typedef enum { SKIN_BLUE, SKIN_GREEN, SKIN_RED, SKIN_COLORS } SkinColor;
#define SKIN_WHITE 0xffffffu
#define SKIN_YELLOW 0xffe680u
#define SKIN_DIM 0xc0ccecu
#define SKIN_SIZE 26.0f                          // letters as large as in the game's menus
bool skin_open(void);                            // false: the game's pictures are not there
void skin_close(void);
#define SKIN_SHEET_W 1024
#define SKIN_SHEET_H 512
void skin_begin(void);
bool skin_end(void);                             // false: paint it all once more (the sheet was full)
void skin_show(void);
bool skin_cover(float to[4]);                    // x, y, width, height of what a large window hides completely; false: nothing
int skin_count(void);                            // how many pieces are on the list
void skin_squeeze(float x, float y, float w, float h, float scale);       // what follows is that much smaller, around the middle of that place; 1: as it is
void skin_box(float x, float y, float w, float h, uint32_t argb);
void skin_arrow(float x, float y, int r, int way);
float skin_sign(int button, float x, float y, float size);                 // of a Vita button, as ui_button(); says how wide it is
float skin_width(const char *s, float size);
void skin_text(float x, float y, const char *s, float size, int align, uint32_t rgb);         // y: the middle of the capitals; align: 0 left, 1 middle, 2 right
void skin_fit(float x, float y, const char *s, float size, int align, uint32_t rgb, float most);                              // the same, smaller when it would be wider than that
int skin_lines(float x, float y, float w, const char *s, float size, float step, int align, uint32_t rgb, bool draw);         // words in lines; y: the first one. How many lines
// finger: one is on it, or it was just pressed; the game has a second picture for that, with a white light at its edges.
void skin_button(float x, float y, float w, float h, SkinColor color, bool dark, bool finger);                                // dark: cannot be pressed now
void skin_segment(float x, float y, float w, float h, int n, int on);        // one button in n parts, the chosen one green
void skin_switch(float x, float y, float h, bool on, bool finger);         // twice as wide as high
void skin_switch_word(float x, float y, float h, bool on);
void skin_window(float x, float y, float w, float h, const char *title);  // title NULL: a plain box
