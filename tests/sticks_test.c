// gcc -Wall -fsanitize=address,undefined -o /tmp/sticks_test tests/sticks_test.c -lm && /tmp/sticks_test
#include "../src/platform/sticks.c"
#include <stdio.h>
#include <assert.h>
static Stick s; static uint64_t t = 1000000; static float o[2]; static int news;
static uint8_t shake(int v) { v += rand() % 5 - 2; return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
static void run(int x, int y, float sec, int doubt) { for (int i = 0; i < sec * 60; i++) { t += 16667; news += stick_read(&s, shake(x), shake(y), t, doubt, o); } }
#define IS(a,b) do { if (fabsf(o[0]-(a))>0.12f || fabsf(o[1]-(b))>0.12f) { printf("line %d: %f %f\n", __LINE__, o[0], o[1]); return 1; } } while (0)
int main(void) {
    stick_woke(&s); run(128,128,1,0); IS(0,0); assert(!news);
    run(255,128,0.1f,0); IS(1,0); run(255,128,60,0); IS(1,0);            // a long walk with the left stick
    run(128,0,0.1f,0); IS(0,1); run(128,128,.5f,0); IS(0,0); assert(!news);
    stick_woke(&s);                                                    // woken up with a stick that says up-right
    for (int i = 0; i < 20; i++) { run(255,0,0.2f,1); IS(0,0); } assert(news == 1 && s.moved);
    run(255,0,30,1); IS(0,0); assert(news == 1);
    run(0,255,0.1f,1); IS(-1,-1); run(255,0,1,1); IS(0,0);             // it can still go the other way
    run(128,128,.5f,1); IS(0,0); assert(news == 2 && !s.moved);          // well again
    run(255,128,1,1); IS(1,0); run(255,128,5,1); IS(0,0); run(128,128,.4f,1); run(0,128,.2f,1); IS(-1,0); // held for 5 s: doubted; let go: fine
    news = 0; stick_woke(&s); run(0,128,3,0); IS(0,0); run(128,128,.3f,0); run(0,128,.2f,0); IS(-1,0);   // held while it wakes: works after letting go
    stick_woke(&s); for (int i = 0; i < 60; i++) { run(rand()%256, rand()%256, .02f, 1); assert(!o[0] && !o[1]); }  // turned about while waking: not yet
    stick_woke(&s); run(190,80,1,1); IS(0,0); assert(s.moved); run(255,80,.1f,1); IS(1,0);
    puts("sticks: all fine"); return 0;
}
