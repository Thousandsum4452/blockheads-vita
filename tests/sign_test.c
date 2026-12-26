// gcc -Wall -Wextra -o /tmp/sign_test tests/sign_test.c src/ui/sign_text.c && /tmp/sign_test
#include "../src/ui/sign_text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int bad;
static void is(const char *in, const char *out, bool ok) { char t[64]; bool r = sign_text(in, t, sizeof t); if (r != ok || strcmp(t, out)) { bad++; printf("WRONG \"%s\" -> \"%s\" %d\n", in, t, r); } }
int main(void) {
    is("", "", true); is("HOME", "HOME", true); is("HOME\n", "HOME", true); is("A\n\nB", "A\n\nB", true);
    is("123456789012\n123456789012\n123456789012", "123456789012\n123456789012\n123456789012", true);
    is("WELCOME TO MY HOUSE", "WELCOME TO\nMY HOUSE", true);
    is("WELCOME TO MY BIG HOUSE IN THE SNOW", "WELCOME TO\nMY BIG HOUSE\nIN THE SNOW", true);
    is("ABCDEFGHIJKLMNOP", "ABCDEFGHIJKL\nMNOP", true);
    is("A\nB\nC\nD", "A\nB\nC", false); is("ONE TWO THREE FOUR FIVE SIX SEVEN EIGHT", "ONE TWO\nTHREE FOUR\nFIVE SIX", false);
    is("\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89", "\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89\xc3\x89", true);
    for (int i = 0; i < 300000; i++) {           // whatever is typed: never more than fits, and the same text again stays as it is
        char in[80], a[160], b[160];
        int n = rand() % 60;
        for (int k = 0; k < n; k++) in[k] = "ABC  \nDE\xc3\x89"[rand() % 10];
        in[n] = 0;
        sign_text(in, a, sizeof a);
        int line = 1, on = 0;
        for (char *p = a; *p; p++) { if (*p == '\n') { line++; on = 0; } else if ((*p & 0xc0) != 0x80 && ++on > SIGN_LETTERS) line = 99; }
        if (line > SIGN_LINES || !sign_text(a, b, sizeof b) || strcmp(a, b)) { bad++; printf("WRONG %d: [%s] -> [%s] -> [%s]\n", line, in, a, b); if (bad > 5) break; }
    }
    puts(bad ? "signs: WRONG" : "signs: all right");
    return bad != 0;
}
