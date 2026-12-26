// See warm.h. Main thread only.
#include "warm.h"
#include "autosave.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../ui/ui.h"

static void *text(const char *s) { return SEND(objc_text(s), "autorelease"); }
static void part(int i) {
    void *window = objc_class("BlockAlertView"), *writing = objc_class("BlockTextPromptAlertView");
    if (!window || !writing) return;
    if (i == 0) SEND(window, "class");           // the first message: the class reads its font and its pictures
    if (i == 1) SEND(writing, "class");
    if (i == 2) SEND(window, "alertWithTitle:message:", text("A"), text("ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz 0123456789 .,!?'-:()"));       // never shown, and gone again with the pool
    if (i == 3) SEND(writing, "promptWithTitle:message:defaultText:singleLine:", text("A"), text(" "), text("A"), 0);
}
void warm_tick(const Scene *s) {
    static void *(*push)(void);
    static void (*pop)(void *);
    static int done, quiet;
    if (done >= 4) return;
    if (!s->view || ui_visible()) return;
    if (s->world) {                              // he was quicker: then while the world is loading, one part every few pictures
        if (s->ui || ++quiet < 5) return;
        quiet = 0;
    } else {
        if (autosave_idle_ms() < 700) { quiet = 0; return; }
        if (++quiet < 30) return;
        quiet = 15;
    }
    if (!push) { *(void **)&push = so_symbol_any("objc_autoreleasePoolPush"); *(void **)&pop = so_symbol_any("objc_autoreleasePoolPop"); }
    if (!push || !pop) { done = 4; return; }
    const uint64_t t = plat_us();
    void *pool = push();
    part(done++);
    pop(pool);
    LOGI("warm", "windows with text, part %d of 4: %u ms", done, (unsigned)((plat_us() - t) / 1000));
}
