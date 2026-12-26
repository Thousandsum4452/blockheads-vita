// See backups_screen.h.
#include "backups_screen.h"
#include "menu.h"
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

enum { MOST = 80, SEEN = 4 };                    // backups; rows on the screen
static char g_world[33], g_name[64], g_said[120];
static Backup g_list[MOST];
static int g_n, g_mine, g_first, g_at;           // all; those of this world, which come first; the first one on the screen; the one that was picked
static bool g_others;                            // the list shows those of other worlds
static uint64_t g_said_until;

// ---- the work, on a thread of its own ----------------------------------------------------------------------------------------
typedef enum { MAKE, GO_BACK, OPEN_NEW, REMOVE } Work;
static struct { int busy; Work kind; char what[80], id[33]; const char *why; bool creative, was_creative, quiet; BackupResult result; } g_work;           // busy: 1 at it, 2 done
static void *work(void *unused) {
    plat_helper_thread("backups");
    BackupResult r = BACKUP_OK;
    if (g_work.kind == MAKE) r = worlds_backup(g_work.id, g_work.was_creative, g_work.why, late_count);
    else if (g_work.kind == GO_BACK) { r = worlds_backup(g_work.id, g_work.was_creative, "BEFORE GOING BACK", late_count); if (r == BACKUP_OK) r = worlds_go_back(g_work.what, g_work.id, late_count); }
    else if (g_work.kind == OPEN_NEW) r = worlds_put_back(g_work.what, g_work.id);
    else worlds_backup_remove(g_work.what);
    g_work.result = r;
    __atomic_store_n(&g_work.busy, 2, __ATOMIC_RELEASE);
    return unused;
}
static int busy(void) { return __atomic_load_n(&g_work.busy, __ATOMIC_ACQUIRE); }
static bool stay(void) { return busy() && !g_work.quiet && (g_work.kind == GO_BACK || g_work.kind == OPEN_NEW); }            // a world is being changed: nobody may open it now
static bool begin(Work kind, const char *id, const Backup *b, const char *why, bool quiet) {
    if (busy()) return false;
    g_work.kind = kind; g_work.why = why; g_work.quiet = quiet;
    g_work.was_creative = id && creative_has(id); g_work.creative = b && b->creative;
    snprintf(g_work.id, sizeof g_work.id, "%s", id ? id : "");
    snprintf(g_work.what, sizeof g_work.what, "%s", b ? b->folder : "");
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 128 * 1024);
    g_work.busy = 1;
    const bool ok = pthread_create(&t, &a, work, NULL) == 0;
    if (ok) pthread_detach(t); else g_work.busy = 0;
    pthread_attr_destroy(&a);
    if (!quiet) { g_said[0] = 0; ui_changed(); }
    return ok;
}
static bool recent(const char *world) {          // one of the last ten minutes will do
    Backup last;
    return worlds_backups(world, &last, 1) == 1 && !strcmp(last.id, world) && plat_realtime_us() / 1000000 - last.when < 600 && plat_realtime_us() / 1000000 >= last.when;
}
void backups_before_creative(const char *world) {
    if (!recent(world) && !begin(MAKE, world, NULL, "BEFORE CREATIVE", true)) LOGW("worlds", "no backup before creative mode: another one is just being made");
}
bool backups_before_rules(const char *world) {
    for (int i = 0; i < 100 && busy() == 1; i++) plat_sleep_ms(50);
    return worlds_backup(world, creative_has(world), "BEFORE CUSTOM RULES", late_count) == BACKUP_OK;
}

// ---- the pages -------------------------------------------------------------------------------------------------------------------------
static const Menu g_list_page, g_one_page;
bool backups_open(void) { return menu_has(&g_list_page); }
static void read_again(void) {
    g_n = worlds_backups(g_world, g_list, MOST);
    for (g_mine = 0; g_mine < g_n && !strcmp(g_list[g_mine].id, g_world); g_mine++) { }
    if (g_others && g_mine == g_n) g_others = false;
    g_first = 0;
}
static int from(void) { return g_others ? g_mine : 0; }
static int count(void) { return g_others ? g_n - g_mine : g_mine; }
static void say(const char *text) { snprintf(g_said, sizeof g_said, "%s", text); g_said_until = plat_ms() + 6000; ui_changed(); }
void backups_tick(bool menu) {
    if (backups_open() && g_said[0] && plat_ms() > g_said_until) { g_said[0] = 0; ui_changed(); }
    if (busy() != 2 || (!menu && (g_work.kind == GO_BACK || g_work.kind == OPEN_NEW))) return;                   // in a world the game's list of worlds is left alone
    const bool ok = g_work.result == BACKUP_OK, open = backups_open();
    if (!g_work.quiet) {
        static const char *const well[] = { [MAKE] = "THE BACKUP IS MADE.", [GO_BACK] = "DONE. YOUR WORLD IS AS IT WAS THEN. PRESS PLAY.", [OPEN_NEW] = "DONE. IT IS A NEW WORLD NOW, NEXT TO YOUR OTHER WORLDS.", [REMOVE] = "THE BACKUP IS DELETED." };
        if (ok && g_work.kind == OPEN_NEW) { creative_mark(g_work.id, g_work.creative); world_menu_added(g_work.id); }
        if (ok && g_work.kind == GO_BACK) { creative_mark(g_work.id, g_work.creative); world_menu_changed(); }
        if (open) {
            char at[sizeof g_list[0].folder] = "";
            if (menu_has(&g_one_page)) snprintf(at, sizeof at, "%s", g_list[g_at].folder);
            read_again();                        // there may be a new one in front, so the same number is another backup now
            for (g_at = g_n - 1; g_at >= 0 && strcmp(g_list[g_at].folder, at); g_at--) { }
            if (menu_now() == &g_one_page && (ok || g_at < 0)) menu_back();                      // to the list
            if (g_at < 0) g_at = 0;
        }
        say(ok ? well[g_work.kind] : g_work.result == BACKUP_FULL ? "THE MEMORY CARD IS NEARLY FULL, SO NOTHING WAS DONE." : "THAT DID NOT WORK. NOTHING WAS CHANGED.");
    }
    __atomic_store_n(&g_work.busy, 0, __ATOMIC_RELEASE);
    ui_changed();
}
static const char *when(const Backup *b, char *t, size_t size) {           // "TODAY, 02:05"
    static const char *const months[12] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };
    const int64_t zone = plat_utc_offset_s(), now = plat_realtime_us() / 1000000 + zone, then = b->when + zone, days = now / 86400 - then / 86400;
    const time_t at = (time_t)then;
    struct tm tm;
    gmtime_r(&at, &tm);
    if (days == 0 || days == 1) snprintf(t, size, "%s, %02d:%02d", days ? "YESTERDAY" : "TODAY", tm.tm_hour, tm.tm_min);
    else if (now / 86400 - then / 86400 < 300) snprintf(t, size, "%d %s, %02d:%02d", tm.tm_mday, months[tm.tm_mon % 12], tm.tm_hour, tm.tm_min);
    else snprintf(t, size, "%d %s %d", tm.tm_mday, months[tm.tm_mon % 12], tm.tm_year + 1900);
    return t;
}
static const char *news(void) {                  // what is going on, or how it went; NULL: nothing
    static const char *const doing[] = { [MAKE] = "MAKING THE BACKUP...", [GO_BACK] = "ONE MOMENT: SAVING HOW IT IS NOW, THEN GOING BACK...", [OPEN_NEW] = "ONE MOMENT: ADDING THE WORLD...", [REMOVE] = "DELETING..." };
    const char *t = busy() && !g_work.quiet ? doing[g_work.kind] : g_said;
    return t[0] ? t : NULL;
}

static void leave(void) { if (!stay()) menu_back(); }
enum { MAKE_ONE = 1, OTHERS, LEAVE, ROW };
static int list_items(Item *to) {
    static char words[SEEN][48];
    int n = 0;
    const bool at_it = busy() && !g_work.quiet;
    if (!g_others) to[n++] = (Item){ .kind = ITEM_BUTTON, .id = MAKE_ONE, .x = 40, .y = 212, .w = 390, .h = 62, .text = "MAKE A BACKUP", .color = SKIN_GREEN, .dark = at_it };
    to[n++] = (Item){ .kind = ITEM_BUTTON, .id = OTHERS, .x = 40, .y = 386, .w = 390, .h = 62, .text = g_others ? "THIS WORLD..." : "OTHER WORLDS...", .dark = !g_others && g_n == g_mine };
    to[n++] = (Item){ .kind = ITEM_BUTTON, .id = LEAVE, .x = 40, .y = 462, .w = 390, .h = 62, .text = "<- BACK", .dark = stay() };
    for (int i = 0; i < SEEN && g_first + i < count(); i++) {
        const Backup *b = &g_list[from() + g_first + i];
        when(b, words[i], sizeof words[i]);
        to[n++] = (Item){ .kind = ITEM_ROW, .id = ROW + i, .x = 456, .y = 226 + (float)i * 68, .w = 464, .h = 62, .text = words[i], .size = 23, .note = g_others ? b->name : b->why, .dark = at_it };
    }
    return n;
}
static bool list_scroll(int by) {
    const int to = g_first + by;
    if (to < 0 || to > count() - SEEN) return false;
    g_first = to;
    return true;
}
static void list_act(int id, int step) {
    (void)step;
    if (id == MAKE_ONE) begin(MAKE, g_world, NULL, NULL, false);
    else if (id == OTHERS) { g_others = !g_others; g_first = 0; g_said[0] = 0; }
    else if (id == LEAVE) menu_back();
    else if (id >= ROW && id - ROW + g_first < count()) { g_at = from() + g_first + id - ROW; g_said[0] = 0; menu_show(&g_one_page); }
}
static void panel(float x, float y, float w, float h, const char *text, uint32_t rgb) {
    skin_window(x, y, w, h, NULL);
    const int n = skin_lines(0, 0, w - 28, text, 17, 23, 0, 0, false);
    skin_lines(x + 14, y + h / 2 - (float)(n - 1) * 11.5f - 1, w - 28, text, 17, 23, 0, rgb, true);
}
static void list_paint(bool over) {
    if (over) return;
    char t[40];
    if (!g_others) panel(40, 284, 390, 92, news() ? news() : "A BACKUP IS A COPY OF YOUR WORLD AS IT IS RIGHT NOW. IF SOMETHING GOES WRONG, YOU CAN GO BACK.", news() ? SKIN_YELLOW : SKIN_WHITE);
    else panel(40, 212, 390, 164, news() ? news() : "BACKUPS OF YOUR OTHER WORLDS, ALSO OF WORLDS THAT YOU HAVE DELETED. PICK ONE TO OPEN IT AS A NEW WORLD.", news() ? SKIN_YELLOW : SKIN_WHITE);
    skin_text(686, 206, g_others ? "BACKUPS OF OTHER WORLDS" : "YOUR BACKUPS", 24, 1, SKIN_YELLOW);
    if (!count()) { skin_window(456, 228, 464, 120, NULL); skin_text(688, 274, "NO BACKUPS YET.", 17, 1, SKIN_WHITE); skin_text(688, 300, "PRESS THE GREEN BUTTON TO MAKE ONE.", 17, 1, SKIN_WHITE); }
    if (count() > SEEN) { snprintf(t, sizeof t, "%d - %d OF %d", g_first + 1, g_first + SEEN, count()); skin_text(920, 507, t, 15, 2, SKIN_DIM); }
}
static const Menu g_list_page = { .items = list_items, .act = list_act, .paint = list_paint, .scroll = list_scroll, .back = leave, .columns = true, .first = MAKE_ONE };

enum { BACK_TO = 1, AS_NEW, DELETE, RETURN };
static bool mine(void) { return g_at < g_mine; }
static int one_items(Item *to) {
    const bool at_it = busy() && !g_work.quiet;
    int n = 0;
    if (mine()) to[n++] = (Item){ .kind = ITEM_BUTTON, .id = BACK_TO, .text = "GO BACK TO THIS", .color = SKIN_GREEN, .dark = at_it };
    to[n++] = (Item){ .kind = ITEM_BUTTON, .id = AS_NEW, .text = "OPEN AS NEW WORLD", .color = mine() ? SKIN_BLUE : SKIN_GREEN, .dark = at_it };
    to[n++] = (Item){ .kind = ITEM_BUTTON, .id = DELETE, .text = "DELETE BACKUP", .color = SKIN_RED, .dark = at_it };
    to[n++] = (Item){ .kind = ITEM_BUTTON, .id = RETURN, .text = "<- BACK", .dark = stay() };
    for (int i = 0; i < n; i++) { to[i].x = 60; to[i].y = 230 + (float)i * 76; to[i].w = 380; to[i].h = 62; }
    return n;
}
static void one_paint(bool over) {
    static const char *const about[] = { [BACK_TO] = "YOUR WORLD BECOMES AS IT WAS THEN.\nHOW IT IS NOW IS SAVED FIRST.", [AS_NEW] = "ADDS IT NEXT TO YOUR WORLDS.\nTHE OTHERS DO NOT CHANGE.", [DELETE] = "REMOVES ONLY THIS BACKUP.\nYOUR WORLD STAYS." };
    char t[48], line[140];
    if (over) return;
    const Backup *b = &g_list[g_at];
    snprintf(line, sizeof line, mine() ? "BACKUP OF %s" : "BACKUP OF %s - %s", when(b, t, sizeof t), b->name);
    skin_fit(480, 206, line, 24, 1, SKIN_YELLOW, 900);
    Item it[4] = { 0 };
    const int n = one_items(it);
    for (int i = 0; i < n; i++) if (it[i].id != RETURN) panel(456, it[i].y, 462, 62, about[it[i].id], SKIN_WHITE);
    if (news()) panel(456, 230 + (float)(n - 1) * 76, 462, 62, news(), SKIN_YELLOW);
}
static void do_go_back(void) { begin(GO_BACK, g_world, &g_list[g_at], NULL, false); }
static void do_new(void) { begin(OPEN_NEW, NULL, &g_list[g_at], NULL, false); }
static void do_remove(void) { begin(REMOVE, NULL, &g_list[g_at], NULL, false); }
static void one_act(int id, int step) {
    char t[48];
    (void)step;
    when(&g_list[g_at], t, sizeof t);
    if (id == RETURN) menu_back();
    if (id == BACK_TO) menu_ask("GO BACK TO THIS BACKUP?", t, "YOUR WORLD BECOMES AS IT WAS THEN.\nHOW IT IS NOW IS SAVED AS A BACKUP FIRST, SO NOTHING GETS LOST.", "CANCEL", "GO BACK", SKIN_GREEN, do_go_back);
    if (id == AS_NEW) do_new();
    if (id == DELETE) menu_ask("DELETE THIS BACKUP?", t, "IT CANNOT BE BROUGHT BACK. YOUR WORLD ITSELF STAYS AS IT IS.", "CANCEL", "DELETE", SKIN_RED, do_remove);
}
static const Menu g_one_page = { .items = one_items, .act = one_act, .paint = one_paint, .back = leave, .columns = true, .first = BACK_TO };

void backups_show(const char *world, const char *name) {
    snprintf(g_world, sizeof g_world, "%s", world); snprintf(g_name, sizeof g_name, "%s", name);
    g_said[0] = 0; g_others = false;
    read_again();
    LOGI("worlds", "backups of %s: %d, and %d of others", g_name, g_mine, g_n - g_mine);
    menu_show(&g_list_page);
}
