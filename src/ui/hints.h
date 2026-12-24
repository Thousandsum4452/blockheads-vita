#pragma once
// The line at the bottom of the screen that tells what each button does right now, and a label above it (the name of an item).
// Whoever has the buttons says it anew at every tick; it is painted only when it changed. Main thread only.
#include <stdbool.h>
void hints_begin(void);                          // a new tick: nothing said yet
int hints_last(void);                            // how many buttons had something to do at the last tick (0 in a world: a mistake)
void hint(int button, const char *text);         // PAD_... or UI_...; text NULL: the next one's text is for both
void hint_ring(int button, float part);          // this button is being held for something: a ring around its sign fills up (0 to 1)
void hints_menu(void);                           // all of it is about what can be selected on this screen, until the next hints_begin()
bool hints_for_menu(void);
void hint_label(const char *text);
void hints_draw(bool wanted);                    // wanted: the player wants the line; the label is always shown
