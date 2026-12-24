#pragma once
// Text screen for setup and errors (before the game's graphics start).
#include <stdbool.h>

bool screen_open(void);
void screen_close(void);
void screen_clear(const char *title);
void screen_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void screen_error(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void screen_progress(float fraction, const char *label);
void screen_wait_button(const char *prompt);     // waits for Cross
