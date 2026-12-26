#pragma once
// What fits on a sign: 3 lines of 12 letters. The Vita's keyboard can only count letters, not lines, so the text is looked at afterwards.
#include <stdbool.h>
#include <stddef.h>
enum { SIGN_LINES = 3, SIGN_LETTERS = 12, SIGN_MOST = SIGN_LINES * SIGN_LETTERS + SIGN_LINES - 1 };
// The text as it goes on the sign: as it is when it fits, else broken into other lines between words. False: more than fits, even so; "to" is then as much as does.
bool sign_text(const char *s, char *to, size_t size);
