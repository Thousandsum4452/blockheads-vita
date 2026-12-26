#pragma once
// Buttons of ours that are the game's own kind: its pictures, its letters, its round corners. They are drawn with the matrix of the screen around the
// world and get their fingers from us. Places in screen pixels, y down. Main thread only.
#include "scene.h"
typedef enum { ROUND_BLUE, ROUND_GREEN, ROUND_RED } RoundColor;
typedef struct { void *is, *ui; float x, y, w, h; int color; char title[24]; bool lit, moved; float m[4]; } RoundButton;
void round_draw(RoundButton *b, const Scene *s, const float m[16], float dt, float x, float y, float w, float h, const char *title, RoundColor color, bool lit);
void round_forget(RoundButton *b);               // the world is about to go
void round_paint(void *button, void *cache, RoundColor color);             // any of the game's buttons
