// See world_menu.h. Main thread only.
#include "world_menu.h"
#include "spots.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../ui/backups_screen.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define FIELDS(F) F(GameView, mainMenuUI) F(GameView, gameSaves) F(MainMenuUI, loadWorldUI) F(MainMenuUI, settingsButton) F(MainMenuUI, timeCrystalButton) F(MainMenuUI, moreGamesButton) F(LoadWorldUI, playButton) F(LoadWorldUI, optionsButton) F(LoadWorldUI, state) F(LoadWorldUI, gameSave) \
    F(LoadWorldUI, cache) F(LoadWorldUI, windowInfo) F(MJView, frame) F(MJButton, backgroundTexture) F(MJButton, backgroundSelectedTexture)
FIELDS(DECLARE_FIELD)
static bool g_ok, g_away;
static void *g_view, *g_load, *g_button;         // GameView; the LoadWorldUI our button belongs to; the button
static void *(*g_class)(const char *);
static char (*g_add)(void *, void *, void *, const char *);
static float g_wide;                             // of the three buttons, in the game's points

static const char *value(void *save, const char *key, char *to, int size) {                                        // of one of the game's descriptions of a world
    void *k = objc_text(key);
    text_of(save ? SEND(save, "objectForKey:", k) : NULL, to, size);
    SEND(k, "release");
    return to;
}
static void pressed(void *self, void *cmd, void *button) {                 // -[LoadWorldUI bhBackupButton:]
    char id[80], name[80];
    (void)cmd; (void)button;
    void *save = AT(void *, self, LoadWorldUI_gameSave);
    if (!save) return;
    backups_show(value(save, "saveID", id, sizeof id), value(save, "worldName", name, sizeof name));
}
static void place(void *b, float x, const Rect *of, float w) { SEND(b, "setFrame:", bits(x), bits(of->y), bits(w), bits(of->h)); }
static void lay_out(void) {                      // "Options..." and "Play" make room, whenever the game has put them in their places
    void *options = AT(void *, g_load, LoadWorldUI_optionsButton), *play = AT(void *, g_load, LoadWorldUI_playButton);
    if (!options || !play) return;
    const Rect o = AT(Rect, options, MJView_frame), p = AT(Rect, play, MJView_frame);
    if (g_button && fabsf(o.w - g_wide) < 0.5f && fabsf(p.w - g_wide) < 0.5f) return;
    if (p.x < o.x + o.w || fabsf(p.y - o.y) > 1) return;                   // not side by side: a screen this game never had here
    const float gap = p.x - o.x - o.w, w = floorf((p.x + p.w - o.x - 2 * gap) / 3), x = o.x + w + gap;
    if (!g_button) {
        static bool can;
        if (!can) can = g_add(g_class("LoadWorldUI"), g_sel("bhBackupButton:"), (void *)pressed, "v@:@") != 0;                         // the classes are not there yet at setup
        if (!can) { LOGW("worlds", "no backup button"); g_ok = false; return; }
        void *title = objc_text("BACKUP"), *b = SEND(g_class("MJButton"), "alloc");
        g_button = b ? SEND(b, "initWithFrame:cache:windowInfo:title:", bits(x), bits(o.y), bits(w), bits(o.h), AT(void *, g_load, LoadWorldUI_cache), AT(void *, g_load, LoadWorldUI_windowInfo), title) : NULL;
        SEND(title, "release");
        if (!g_button) return;
        SEND(g_button, "setBackgroundTexture:", AT(void *, options, MJButton_backgroundTexture));
        SEND(g_button, "setBackgroundSelectedTexture:", AT(void *, options, MJButton_backgroundSelectedTexture));
        SEND(g_button, "setTarget:action:", g_load, g_sel("bhBackupButton:"));
    }
    g_wide = w;
    place(options, o.x, &o, w); place(g_button, x, &o, w); place(play, x + w + gap, &p, w);
}
static void look_at(void *menu) {
    void *load = menu ? AT(void *, menu, MainMenuUI_loadWorldUI) : NULL;
    if (load != g_load) { if (g_button) SEND(g_button, "release"); g_button = NULL; g_load = load; }                                      // the menu is made anew after each world
    if (g_load) lay_out();
}
static void others_away(void *menu, bool away);
void world_menu_made(void *menu) { if (g_ok) look_at(menu); }
void world_menu_tick(const Scene *s) {
    if (!g_ok) return;
    g_view = s->view;
    void *menu = s->view && !s->world ? AT(void *, s->view, GameView_mainMenuUI) : NULL;
    look_at(menu);
    static void *of;                             // the menu whose buttons are away
    const bool away = menu && backups_open();
    if (of != menu) { of = NULL; g_away = false; }
    if (away != g_away && menu) { others_away(menu, away); g_away = away; of = menu; }
}

// ---- it is drawn with its neighbour, and gets its fingers -------------------------------------------------------------------------
static void after(void *button, const float m[16], float dt) {
    if (g_button && g_load && button == AT(void *, g_load, LoadWorldUI_optionsButton)) spots_render_button(g_button, m, dt);
}
typedef char (*Touch)(void *, void *, uint32_t, uint32_t);                 // x and y as bits
static Touch g_touch[3];
static bool ours(void *self) { return g_button && self == g_load && AT(int, self, LoadWorldUI_state) == 0; }
static char start(void *self, void *cmd, uint32_t x, uint32_t y) { return g_touch[0](self, cmd, x, y) | (ours(self) ? (char)(YES(g_button, "startTouch:", x, y) != 0) : 0); }
static char move(void *self, void *cmd, uint32_t x, uint32_t y) { if (ours(self)) SEND(g_button, "moveTouch:", x, y); return g_touch[1](self, cmd, x, y); }
static char end(void *self, void *cmd, uint32_t x, uint32_t y) { if (ours(self)) SEND(g_button, "endTouch:", x, y); return g_touch[2](self, cmd, x, y); }

void world_menu_changed(void) {                  // a world is another one than before, under the same ID
    if (!g_ok || !g_view) return;
    SEND(g_view, "populateGameSaves");
    void *menu = AT(void *, g_view, GameView_mainMenuUI);
    if (menu) SEND(menu, "gameSavesChanged");
}
// While the backups are shown, only the picture of the world and its name stay: the page and the buttons around it are away.
typedef struct { float m[16] __attribute__((aligned(8))); } Matrix;       // GLKMatrix4, as the game passes it
static void (*g_page)(void *, void *, uint32_t, Matrix) __attribute__((pcs("aapcs")));
static void __attribute__((pcs("aapcs"))) page(void *self, void *cmd, uint32_t dt, Matrix m) { if (!g_away) g_page(self, cmd, dt, m); }      // -[LoadWorldUI renderFrame:projectionMatrix:]
static void others_away(void *menu, bool away) {
    void *const b[3] = { AT(void *, menu, MainMenuUI_settingsButton), AT(void *, menu, MainMenuUI_timeCrystalButton), AT(void *, menu, MainMenuUI_moreGamesButton) };
    static char were[3];
    for (int i = 0; i < 3; i++) if (b[i]) { if (away) were[i] = (char)YES(b[i], "hidden"); SEND(b[i], "setHidden:", away || were[i]); }
}

static void (*g_migrate)(void *, void *);
static void migrate(void *self, void *cmd) {     // -[MainMenuUI migrateCurrentWorldToCustomRules]: there is no way back from that but a backup
    char id[80];
    void *load = AT(void *, self, MainMenuUI_loadWorldUI), *save = load ? AT(void *, load, LoadWorldUI_gameSave) : NULL;
    if (save && strlen(value(save, "saveID", id, sizeof id)) == 32) LOGI("worlds", "custom rules: %s", backups_before_rules(id) ? "a backup is made first" : "NO backup could be made");
    g_migrate(self, cmd);
}

void world_menu_added(const char *id) {
    char name[80], other[80], fresh[80];
    if (!g_ok || !g_view) return;
    SEND(g_view, "populateGameSaves");           // as the game does when it comes back to the front
    void *saves = AT(void *, g_view, GameView_gameSaves);
    const int n = count_of(saves);
    int at = -1;
    for (int i = 0; i < n; i++) if (!strcmp(value(item_at(saves, i), "saveID", other, sizeof other), id)) at = i;
    if (at >= 0) {
        value(item_at(saves, at), "worldName", name, sizeof name);
        size_t l = strlen(name);
        if (l > 2 && name[l - 2] == ' ' && name[l - 1] >= '2' && name[l - 1] <= '9') name[l - 2] = 0;                                   // "MY WORLD 2" back again is "MY WORLD 3"
        for (int k = 1; k < 100; k++) {          // the first that no other world has
            bool taken = false;
            if (k == 1) snprintf(fresh, sizeof fresh, "%s", name); else snprintf(fresh, sizeof fresh, "%.17s %d", name, k);
            for (int i = 0; i < n && !taken; i++) taken = i != at && !strcmp(value(item_at(saves, i), "worldName", other, sizeof other), fresh);
            if (!taken) break;
        }
        void *text = objc_text(fresh);
        SEND(g_view, "renameWorldAtIndex:withName:", at, text);
        SEND(text, "release");
    }
    void *menu = AT(void *, g_view, GameView_mainMenuUI);
    if (menu) SEND(menu, "gameSavesChanged");
    LOGI("worlds", "the menu knows it: number %d of %d, %s", at + 1, n, at >= 0 ? fresh : "not found");
}

bool world_menu_setup(uintptr_t app) {
    static const uint32_t at[3] = { 0x803bf4, 0x804630, 0x804c78 };
    int missing = 0;
    FIELDS(FIND_FIELD)
    for (int i = 0; i < 3; i++) if (*(const uint32_t *)(app + at[i]) >> 16 != 0xe92d) missing++;
    *(void **)&g_class = so_symbol_any("objc_getClass");
    *(void **)&g_add = so_symbol_any("class_addMethod");
    if (missing || !g_class || !g_add) { LOGW("worlds", "not the code expected; the menu has no backup button"); return false; }
    static void *const with[3] = { (void *)start, (void *)move, (void *)end };
    for (int i = 0; i < 3; i++) *(void **)&g_touch[i] = so_hook_arm_keep(app + at[i], with[i]);
    g_spots_button = after;
    if (*(const uint32_t *)(app + 0x7f6428) >> 16 == 0xe92d) *(void **)&g_page = so_hook_arm_keep(app + 0x7f6428, (void *)page);
    if (*(const uint32_t *)(app + 0xa0d060) >> 16 == 0xe92d) *(void **)&g_migrate = so_hook_arm_keep(app + 0xa0d060, (void *)migrate); else LOGW("worlds", "not the code expected; no backup before custom rules");
    return g_ok = g_touch[0] && g_touch[1] && g_touch[2];
}
