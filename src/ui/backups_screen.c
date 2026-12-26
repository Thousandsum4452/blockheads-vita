// See backups_screen.h.
#include "backups_screen.h"
#include "ui.h"
#include "../android/writer.h"
#include "../core/log.h"
#include "../game/controls.h"
#include "../game/creative.h"
#include "../game/game.h"
#include "../game/world_menu.h"
#include "../platform/platform.h"
#include "../setup/worlds.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { MOST = 60, SEEN = 7 };                    // backups; rows on the screen
enum { NEW = -1, DONE = -2 };                    // what is not a backup: the button above the list, and the one below
enum { PUT_BACK, REMOVE };
#define WHITE 0xffffffffu
#define DIM 0xffb8c8e8u
#define YELLOW 0xffffe680u
#define ROW_Y(i) (124.0f + (float)(i) * 51)
#define ROW_H 46.0f
typedef struct { float x, y, w, h; } Box;
static bool g_open;
static char g_world[33], g_name[64], g_said[96];
static Backup g_list[MOST];
static int g_n, g_first, g_row = NEW, g_col, g_sure = -99;                 // g_sure: row * 2 + column that was pressed once
static uint64_t g_sure_until;

// ---- the work, on a thread of its own ----------------------------------------------------------------------------------------
static struct { int busy, kind; char what[80], id[33]; bool creative, quiet; BackupResult result; } g_work;                              // busy: 1 at it, 2 done. kind: NEW, PUT_BACK, REMOVE
static void *work(void *unused) {
    if (g_work.kind == NEW) g_work.result = worlds_backup(g_work.what, g_work.creative, late_count);
    else if (g_work.kind == PUT_BACK) g_work.result = worlds_put_back(g_work.what, g_work.id);
    else { worlds_backup_remove(g_work.what); g_work.result = BACKUP_OK; }
    __atomic_store_n(&g_work.busy, 2, __ATOMIC_RELEASE);
    return unused;
}
static int busy(void) { return __atomic_load_n(&g_work.busy, __ATOMIC_ACQUIRE); }
static bool begin(int kind, const char *what, bool creative, bool quiet) {
    if (busy()) return false;
    g_work.kind = kind; g_work.creative = creative; g_work.quiet = quiet;
    snprintf(g_work.what, sizeof g_work.what, "%s", what);
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 128 * 1024);
    g_work.busy = 1;
    const bool ok = pthread_create(&t, &a, work, NULL) == 0;
    if (ok) pthread_detach(t); else g_work.busy = 0;
    pthread_attr_destroy(&a);
    return ok;
}
void backups_before_creative(const char *world) {
    Backup last;                                 // one of the last ten minutes will do
    if (worlds_backups(world, &last, 1) == 1 && !strcmp(last.id, world) && plat_realtime_us() / 1000000 - last.when < 600) return;
    if (!begin(NEW, world, false, true)) LOGW("worlds", "no backup before creative mode: another one is just being made");
}
static void read_again(void) { g_n = worlds_backups(g_world, g_list, MOST); if (g_row >= g_n) g_row = g_n - 1; if (g_first > g_n - SEEN) g_first = g_n > SEEN ? g_n - SEEN : 0; }
void backups_tick(bool menu) {                   // the screen may have been closed meanwhile. In a world the game's list of worlds is left alone
    if (busy() != 2 || (!menu && g_work.kind == PUT_BACK)) return;
    const bool quiet = g_work.quiet;
    if (!quiet) {
        static const char *const well[3] = { "The backup is made.", "It's back, as a world of its own.", "The backup is removed." };
        snprintf(g_said, sizeof g_said, "%s", g_work.result == BACKUP_OK ? well[g_work.kind + 1] : g_work.result == BACKUP_FULL ? "The memory card is nearly full, so nothing was done." : "That didn't work. The log says more.");
        if (g_work.kind == PUT_BACK && g_work.result == BACKUP_OK) { creative_mark(g_work.id, g_work.creative); world_menu_added(g_work.id); }
    }
    g_work.busy = 0;
    if (g_open) { read_again(); ui_changed(); }
}

// ---- what is pressed ---------------------------------------------------------------------------------------------------------------
void backups_show(const char *world, const char *name) {
    snprintf(g_world, sizeof g_world, "%s", world); snprintf(g_name, sizeof g_name, "%s", name);
    g_row = NEW; g_col = 0; g_first = 0; g_sure = -99; g_said[0] = 0;
    g_open = true;
    read_again();
    if (g_row != NEW) g_row = NEW;
    ui_changed();
    LOGI("worlds", "backups of %s: %d in all", g_name, g_n);
}
bool backups_open(void) { return g_open; }
static void close_screen(void) { g_open = false; ui_changed(); }
static void do_it(int row, int col) {
    if (row == DONE) { close_screen(); return; }
    if (busy()) return;
    g_said[0] = 0;
    if (row == NEW) { begin(NEW, g_world, creative_has(g_world), false); ui_changed(); return; }
    if (row < 0 || row >= g_n) return;
    if (g_sure != row * 2 + col || plat_ms() > g_sure_until) { g_sure = row * 2 + col; g_sure_until = plat_ms() + 4000; ui_changed(); return; }
    g_sure = -99;
    begin(col, g_list[row].folder, g_list[row].creative, false);
    ui_changed();
}
static void go(int dy) {                         // NEW, the list, DONE
    int at = g_row == NEW ? 0 : g_row == DONE ? g_n + 1 : g_row + 1;
    at = (at + dy + g_n + 2) % (g_n + 2);
    g_row = at == 0 ? NEW : at == g_n + 1 ? DONE : at - 1;
    if (g_row >= 0) { if (g_row < g_first) g_first = g_row; if (g_row >= g_first + SEEN) g_first = g_row - SEEN + 1; }
    g_sure = -99;
    ui_changed();
}
void backups_buttons(uint32_t pressed, uint32_t held, float dt) {
    static float wait;
    static uint32_t were;
    const uint32_t arrows = 1u << PAD_UP | 1u << PAD_DOWN;
    uint32_t g = pressed & arrows;
    if (g_sure > -99 && plat_ms() > g_sure_until) { g_sure = -99; ui_changed(); }
    if (!g_open) return;
    if (g || (held & arrows) != were) wait = 0.35f;
    else if ((held & arrows) && (wait -= dt) <= 0) { g = held & arrows; wait = 0.12f; }
    were = held & arrows;
    if (g) go(g >> PAD_DOWN & 1 ? 1 : -1);
    if (pressed & (1u << PAD_LEFT | 1u << PAD_RIGHT)) { g_col ^= 1; g_sure = -99; ui_changed(); }
    if (pressed >> PAD_CROSS & 1) do_it(g_row, g_col);
    else if (pressed & (1u << PAD_CIRCLE | 1u << PAD_START)) close_screen();
}
static Box box(int row, int col) {
    if (row == NEW) return (Box){ 24, 62, 912, 50 };
    if (row == DONE) return (Box){ 717, 490, 219, 46 };
    return (Box){ col == PUT_BACK ? 560 : 772, ROW_Y(row - g_first), col == PUT_BACK ? 204 : 164, ROW_H };
}
static bool in(Box b, float x, float y) { return x >= b.x && x < b.x + b.w && y >= b.y - 2 && y < b.y + b.h + 2; }
void backups_touch(int kind, float x, float y) {
    static int down_row = -99, down_col;
    static float from;
    int row = -99, col = 0;
    if (in(box(NEW, 0), x, y)) row = NEW; else if (in(box(DONE, 0), x, y)) row = DONE;
    else for (int i = g_first; i < g_n && i < g_first + SEEN; i++) for (int c = 0; c < 2; c++) if (in(box(i, c), x, y)) { row = i; col = c; }
    if (kind == TOUCH_DOWN) { down_row = row; down_col = col; from = y; if (row > -99) { g_row = row; g_col = col; ui_changed(); } return; }
    if (kind == TOUCH_MOVE) {                    // the list moves with the finger
        const int by = (int)((from - y) / 51);
        if (by && g_n > SEEN) { int to = g_first + by; to = to < 0 ? 0 : to > g_n - SEEN ? g_n - SEEN : to; from -= (float)by * 51; if (to != g_first) { g_first = to; down_row = -99; ui_changed(); } }
        return;
    }
    if (kind == TOUCH_UP && row > -99 && row == down_row && col == down_col) do_it(row, col);
    down_row = -99;
}

void backups_paint(void) {
    char t[160];
    const int at_it = busy();
    ui_box(0, 0, 960, 544, 0xff0a1238u);
    ui_box(0, 0, 960, 46, 0xff14205au);
    snprintf(t, sizeof t, "BACKUPS: %s", g_name);
    ui_text(0, 0, 960, 46, t, 28, 1, WHITE);
    Box b = box(NEW, 0);
    if (g_row == NEW) ui_box(b.x - 3, b.y - 3, b.w + 6, b.h + 6, WHITE);
    ui_box(b.x, b.y, b.w, b.h, at_it ? 0xff33406au : 0xff1c7a24u);
    ui_text(b.x, b.y, b.w, b.h, at_it && !g_work.quiet ? "One moment..." : "Make a backup now", 24, 1, WHITE);
    if (!g_n) {
        ui_text(28, 150, 904, 60, "There are no backups yet. A backup is a copy of the whole world as it is now.", 20, 0, DIM);
        ui_text(28, 200, 904, 60, "If something goes wrong later, you can put it back here: it comes in as a second world, and the one you have stays.", 20, 0, DIM);
    }
    for (int i = g_first; i < g_n && i < g_first + SEEN; i++) {
        const Backup *k = &g_list[i];
        const float y = ROW_Y(i - g_first);
        const time_t here = (time_t)(k->when + plat_utc_offset_s());
        struct tm at;
        gmtime_r(&here, &at);
        static const char *const months[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
        ui_box(24, y, 528, ROW_H, i == g_row ? 0xff2c56a8u : 0xff1a2c6cu);
        snprintf(t, sizeof t, "%d %s %d, %02d:%02d", at.tm_mday, months[at.tm_mon % 12], at.tm_year + 1900, at.tm_hour, at.tm_min);
        ui_text(38, y, 220, ROW_H, t, 19, 0, YELLOW);
        ui_text(262, y, 204, ROW_H, k->name, 17, 0, strcmp(k->id, g_world) ? DIM : WHITE);
        snprintf(t, sizeof t, "%u.%u MB", k->kb / 1024, k->kb % 1024 * 10 / 1024);
        ui_text(462, y, 80, ROW_H, t, 17, 2, DIM);
        for (int c = 0; c < 2; c++) {
            const bool sure = g_sure == i * 2 + c;
            b = box(i, c);
            if (i == g_row && c == g_col) ui_box(b.x - 3, b.y - 3, b.w + 6, b.h + 6, WHITE);
            ui_box(b.x, b.y, b.w, b.h, sure ? 0xff8a2020u : 0xff2c56a8u);
            ui_text(b.x, b.y, b.w, b.h, sure ? (c ? "Sure? Gone!" : "Press again") : c ? "Remove" : "Put back", 19, 1, WHITE);
        }
    }
    b = box(DONE, 0);
    if (g_row == DONE) ui_box(b.x - 3, b.y - 3, b.w + 6, b.h + 6, WHITE);
    ui_box(b.x, b.y, b.w, b.h, 0xff2c56a8u);
    ui_text(b.x, b.y, b.w, b.h, "Back", 21, 1, WHITE);
    ui_text(28, 490, 676, 46, g_said[0] ? g_said : g_n ? "Put back: it comes in as a second world. The one you have stays." : "", 19, 0, g_said[0] ? YELLOW : DIM);
}
