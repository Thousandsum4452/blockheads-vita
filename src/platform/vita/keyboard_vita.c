// The Vita's own keyboard (a system dialog that lies over the picture). Everything here is called on the thread that draws,
// except plat_keyboard_on(). gfx_show() gives the dialog its turn in every picture.
#include "../platform.h"
#include "../../core/log.h"
#include <psp2/common_dialog.h>
#include <psp2/ime_dialog.h>
#include <string.h>

#define MOST 512
static SceWChar16 g_title[64], g_first[MOST + 1], g_typed[MOST + 1];
static volatile bool g_on;
static bool g_lines;                             // more than one line: there Enter begins a new one, and the text is done when the keyboard is closed

static void widen(const char *s, SceWChar16 *o, size_t n) {                // UTF-8 to UTF-16
    const uint8_t *p = (const uint8_t *)(s ? s : "");
    size_t k = 0;
    while (*p && k + 1 < n) {
        uint32_t c = *p++;
        if (c >= 0xe0 && p[0] && p[1]) { c = (c & 15) << 12 | (p[0] & 63u) << 6 | (p[1] & 63u); p += 2; }
        else if (c >= 0xc0 && p[0]) { c = (c & 31) << 6 | (p[0] & 63u); p++; }
        o[k++] = (SceWChar16)c;
    }
    o[k] = 0;
}
static void narrow(const SceWChar16 *w, char *o, size_t n) {               // and back
    size_t k = 0;
    for (; *w && k + 4 < n; w++) {
        uint32_t c = *w;
        if (c >= 0xd800 && c < 0xe000) continue; // half of a letter beyond 16 bits: the game has none of those, and half a letter would be no text at all
        if (c < 0x80) o[k++] = (char)c;
        else if (c < 0x800) { o[k++] = (char)(0xc0 | c >> 6); o[k++] = (char)(0x80 | (c & 63)); }
        else { o[k++] = (char)(0xe0 | c >> 12); o[k++] = (char)(0x80 | (c >> 6 & 63)); o[k++] = (char)(0x80 | (c & 63)); }
    }
    o[k] = 0;
}

bool plat_keyboard_open(const char *title, const char *text, int most, bool lines) {
    if (g_on) return false;
    widen(title, g_title, sizeof g_title / sizeof g_title[0]);
    widen(text, g_first, sizeof g_first / sizeof g_first[0]);
    memcpy(g_typed, g_first, sizeof g_typed);    // so that nothing is lost if the system should not write to it
    g_lines = lines;
    SceImeDialogParam p;
    sceImeDialogParamInit(&p);
    p.supportedLanguages = 0x0001ffff;
    p.languagesForced = SCE_TRUE;
    p.type = SCE_IME_TYPE_DEFAULT;
    p.option = lines ? SCE_IME_OPTION_MULTILINE : 0;
    p.textBoxMode = SCE_IME_DIALOG_TEXTBOX_MODE_DEFAULT;
    p.title = g_title;
    p.maxTextLength = (SceUInt32)(most < 1 ? 1 : most > MOST ? MOST : most);
    p.initialText = g_first;
    p.inputTextBuffer = g_typed;
    int r = sceImeDialogInit(&p);
    if (r < 0) LOGE("keyboard", "the Vita's keyboard did not open: 0x%08x", (unsigned)r);
    else LOGI("keyboard", "open: %s, up to %d letters", title ? title : "", most);
    return g_on = r >= 0;
}
bool plat_keyboard_on(void) { return g_on; }
int plat_keyboard_done(char *to, size_t size) {
    static int odd;                              // pictures in which it was neither there nor finished: it must never keep the buttons for ever
    if (!g_on) return -1;
    int status = sceImeDialogGetStatus();
    if (status == SCE_COMMON_DIALOG_STATUS_RUNNING) { odd = 0; return 0; }
    if (status != SCE_COMMON_DIALOG_STATUS_FINISHED && ++odd < 180) return 0;
    odd = 0;
    SceImeDialogResult res;
    memset(&res, 0, sizeof res);
    int r = sceImeDialogGetResult(&res);
    const bool done = status == SCE_COMMON_DIALOG_STATUS_FINISHED && r >= 0 && (res.button == SCE_IME_DIALOG_BUTTON_ENTER || (g_lines && res.button == SCE_IME_DIALOG_BUTTON_CLOSE));
    if (done) narrow(g_typed, to, size);
    LOGI("keyboard", "closed: status %d, result 0x%08x, button %d, %s, %u letters", status, (unsigned)r, res.button, done ? "taken" : "not taken", done ? (unsigned)strlen(to) : 0);
    sceImeDialogTerm();
    g_on = false;
    return done ? 1 : -1;
}
