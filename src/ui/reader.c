// See reader.h.
#include "reader.h"
#include "skin.h"
#include "../game/scene.h"
#include "ui.h"
#include "../core/log.h"
#include "../game/controls.h"
#include "../game/game.h"
#include "../platform/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { PLAIN, HEAD, MIDDLE };
typedef struct { char *text; uint8_t kind, page; float y; } Row;           // one line on the screen
#define LEFT 60.0f
#define WIDE 840.0f
#define TOP 68.0f
#define END 486.0f
static Row *g_row;
static int g_rows, g_room, g_pages, g_page;
static bool g_open;
static const float g_size[3] = { 20, 26, 20 }, g_high[3] = { 28, 44, 28 };

static void add_row(const char *text, size_t n, int kind) {
    if (g_rows == g_room) {
        Row *more = realloc(g_row, (size_t)(g_room = g_room ? g_room * 2 : 128) * sizeof *more);
        if (!more) { g_room = g_rows; return; }
        g_row = more;
    }
    g_row[g_rows++] = (Row){ n ? strndup(text, n) : NULL, (uint8_t)kind, 0, 0 };
}
static void forget(void) { for (int i = 0; i < g_rows; i++) free(g_row[i].text); free(g_row); g_row = NULL; g_rows = g_room = g_pages = g_page = 0; }
// A piece of text between two breaks, cut into lines that fit.
static void add_text(char *s, int kind) {
    while (*s == ' ') s++;
    size_t n = strlen(s);
    while (n && s[n - 1] == ' ') s[--n] = 0;
    while (*s) {
        size_t fits = 0, at = 0;
        while (s[at]) {                          // word by word
            size_t end = at;
            while (s[end] && s[end] != ' ') end++;
            const char was = s[end];
            s[end] = 0;
            const bool ok = ui_text_width(s, g_size[kind]) <= WIDE;
            s[end] = was;
            if (!ok && fits) break;
            fits = end;
            if (!ok) break;                      // one word that is wider than the screen
            at = end;
            while (s[at] == ' ') at++;
        }
        add_row(s, fits, kind);
        s += fits;
        while (*s == ' ') s++;
    }
}
static int entity(const char *s, char *to, int *used) {                    // "&amp;" and its like; how many bytes it became
    static const struct { const char *name, *is; } known[] = { { "&amp;", "&" }, { "&lt;", "<" }, { "&gt;", ">" }, { "&quot;", "\"" }, { "&apos;", "'" }, { "&#39;", "'" }, { "&nbsp;", " " } };
    for (unsigned i = 0; i < sizeof known / sizeof *known; i++) if (!strncasecmp(s, known[i].name, strlen(known[i].name))) { *used = (int)strlen(known[i].name); strcpy(to, known[i].is); return (int)strlen(to); }
    *used = 1; to[0] = '&';
    return 1;
}
static bool tag_is(const char *tag, const char *name) { size_t n = strlen(name); return !strncasecmp(tag, name, n) && (tag[n] == '>' || tag[n] == ' ' || tag[n] == '/' || !tag[n]); }
static void read_html(const char *s) {
    const size_t all = strlen(s);
    char *line = malloc(all + 8);
    int n = 0, kind = PLAIN, middle = 0;
    if (!line) return;
#define BREAK(gap) do { line[n] = 0; if (n) add_text(line, kind == PLAIN && middle ? MIDDLE : kind); n = 0; if ((gap) && g_rows && g_row[g_rows - 1].text) add_row("", 0, PLAIN); } while (0)
    while (*s) {
        if (*s == '<') {
            const char *t = s + 1, *end = !strncmp(t, "!--", 3) ? strstr(s, "-->") : strchr(s, '>');
            const char *skip = tag_is(t, "script") ? "</script" : tag_is(t, "style") ? "</style" : tag_is(t, "head") ? "</head" : tag_is(t, "button") ? "</button" : NULL;
            if (skip) { const char *c = s; while (*c && strncasecmp(c, skip, strlen(skip))) c++; end = *c ? strchr(c, '>') : NULL; }
            if (!end) break;
            if (tag_is(t, "br")) BREAK(!n);             // two of them: a line between
            else if (tag_is(t, "/div") || tag_is(t, "div") || tag_is(t, "tr") || tag_is(t, "li")) BREAK(false);
            else if (tag_is(t, "p") || tag_is(t, "/p")) BREAK(true);
            else if (tag_is(t, "h1") || tag_is(t, "h2") || tag_is(t, "h3")) { BREAK(true); kind = HEAD; }
            else if (tag_is(t, "/h1") || tag_is(t, "/h2") || tag_is(t, "/h3")) { BREAK(false); kind = PLAIN; }
            else if (tag_is(t, "center")) { BREAK(false); middle++; }
            else if (tag_is(t, "/center")) { BREAK(false); if (middle) middle--; }
            s = end + 1;
        } else if (*s == '&') { int used; n += entity(s, line + n, &used); s += used; }
        else if (*s == ' ' || *s == '\n' || *s == '\r' || *s == '\t') { if (n && line[n - 1] != ' ') line[n++] = ' '; s++; }
        else line[n++] = *s++;
    }
    BREAK(false);
    free(line);
}
static void lay_out(void) {                      // which page each line is on
    float y = TOP;
    int page = 0;
    for (int i = 0; i < g_rows; i++) {
        Row *r = &g_row[i];
        const float h = r->text ? g_high[r->kind] : 14, need = r->kind == HEAD ? h + 3 * g_high[PLAIN] : h;                          // a heading stays with what follows
        if (y + need > END && y > TOP) { page++; y = TOP; }
        if (!r->text && y == TOP) { r->page = (uint8_t)page; r->y = y; continue; }
        r->page = (uint8_t)page; r->y = y;
        y += h;
    }
    g_pages = page + 1;
}
static jvalue web_view(jobject self, const jvalue *a, struct JMethod *m) {
    (void)self; (void)m;
    const char *html = jni_string_utf(a[0].l);
    forget();
    const uint64_t t = plat_ms();
    if (html) {                                  // the port has makers as well
        char head[] = "BLOCKHEADS VITA", port[] = "Creator of the PS Vita port: Thousandsum4452", artist[] = "Artist: Clammy_VI";
        add_text(head, HEAD); add_text(port, PLAIN); add_text(artist, PLAIN); add_row("", 0, PLAIN);
        const int ours = g_rows;
        read_html(html);
        if (g_rows == ours) forget();
    }
    if (!g_rows) { LOGW("reader", "nothing to show"); return (jvalue){ 0 }; }
    lay_out();
    LOGI("reader", "%d lines on %d pages, in %u ms", g_rows, g_pages, (unsigned)(plat_ms() - t));
    g_open = true;
    ui_changed();
    return (jvalue){ 0 };
}
const JavaMethodDef g_java_reader[] = { { "com/noodlecake/noodlewebview/NoodleWebView", "showBlockheadsWebView", NULL, web_view }, { NULL, NULL, NULL, NULL } };

bool reader_open(void) { return g_open; }
static void close_reader(void) { game_sound("click.wav", 1); g_open = false; forget(); ui_changed(); }
static void turn(int step) { const int to = g_page + step; if (to >= 0 && to < g_pages) { g_page = to; game_sound("littlePop.wav", 1); ui_changed(); } }
void reader_buttons(uint32_t pressed, uint32_t held, float dt) {
    static float wait;
    static uint32_t were;
    const uint32_t on = 1u << PAD_DOWN | 1u << PAD_RIGHT | 1u << PAD_R | 1u << PAD_CROSS, back = 1u << PAD_UP | 1u << PAD_LEFT | 1u << PAD_L;
    uint32_t go = pressed & (on | back);
    if (go || (held & (on | back)) != were) wait = 0.5f;
    else if (were && (wait -= dt) <= 0) { go = were; wait = 0.25f; }
    were = held & (on | back);
    if (pressed & (1u << PAD_CIRCLE | 1u << PAD_START)) { close_reader(); return; }
    if (go & on) turn(1); else if (go & back) turn(-1);
}
void reader_touch(int kind, float x, float y) {
    if (kind != TOUCH_UP) return;
    if (y > 490 && x > 500 && x < 680) close_reader(); else turn(x < 320 ? -1 : 1);
}
void reader_paint(void) {
    char title[48];
    if (!skin_open()) { g_open = false; return; }
    snprintf(title, sizeof title, "HELP AND CREDITS  %d / %d", g_page + 1, g_pages);
    skin_box(0, 0, 960, 544, 0xb0101c5cu);
    skin_window(28, 15, 904, 514, title);
    for (int i = 0; i < g_rows; i++) {
        const Row *r = &g_row[i];
        if (r->page != g_page || !r->text) continue;
        skin_fit(r->kind == MIDDLE ? 480 : LEFT - 10, r->y + g_high[r->kind] / 2, r->text, r->kind == HEAD ? 24 : 18, r->kind == MIDDLE ? 1 : 0, r->kind == HEAD ? SKIN_YELLOW : SKIN_WHITE, WIDE + 20);
    }
    if (g_pages > 1) { skin_sign(PAD_L, 290, 494, 26); skin_sign(PAD_R, 322, 494, 26); skin_text(358, 506, "TURN PAGE", 16, 0, SKIN_WHITE); }
    skin_sign(PAD_CIRCLE, 530, 494, 26);
    skin_text(564, 506, "BACK", 16, 0, SKIN_WHITE);
}
