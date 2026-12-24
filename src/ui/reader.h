#pragma once
// The game's help and credits: a page of HTML that a phone shows in a web view. Here its words are laid out as pages to turn, in the look of
// the info pages. The text is the player's own copy's; links are only words.
#include "../jni/jni.h"
#include <stdbool.h>
#include <stdint.h>
extern const JavaMethodDef g_java_reader[];
bool reader_open(void);
void reader_buttons(uint32_t pressed, uint32_t held, float dt);            // bits as in game/controls.h
void reader_touch(int kind, float x, float y);
void reader_paint(void);                         // from ui_draw()
