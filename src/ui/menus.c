// See menus.h.
#include "menus.h"
#include "controls_screen.h"
#include "menu.h"
#include "ui.h"
#include "../audio/java_audio.h"
#include "../core/log.h"
#include "../game/controls.h"
#include "../game/creative.h"
#include "../game/game.h"
#include "../game/graphics.h"
#include "../game/hud.h"
#include "../game/look.h"
#include "../game/shop.h"
#include "../game/sky.h"
#include "../loader/so_loader.h"
#include <math.h>
#include <stdio.h>

#define FIELDS(F) F(UIManager, pauseUI) F(PauseUI, optionsUI) F(OptionsUI, multiplayerWorldOptionsUI) F(OptionsUI, needsToDismissMultiplayerOptions) F(World, customRulesDict)
FIELDS(DECLARE_FIELD)
static bool g_ok;
static void *g_pause;                            // the pause menu of the game, while it is there
static void *world(void) { return controls_world(); }
static bool own_rules(void) { return g_ok && world() && AT(void *, world(), World_customRulesDict); }
static bool alone(void) { return !g_pause; }

// The window of the game's menus: 422 wide at 269; what is in it is 390 wide.
#define X 285.0f
#define W 390.0f
#define ROW(i) (62.0f + (float)(i) * 73.5f)
#define OK_Y 448.0f
#define HIGH 64.0f
#define BUTTON(i, number, words) (Item){ .kind = ITEM_BUTTON, .id = number, .x = X, .y = ROW(i) + 15, .w = W, .h = HIGH, .text = words }
#define DONE (Item){ .kind = ITEM_BUTTON, .id = 1, .x = X, .y = OK_Y, .w = W, .h = HIGH, .text = "OK", .color = SKIN_GREEN }

// ---- audio --------------------------------------------------------------------------------------------------------------------------
static void *sounds(void) { static void *c; if (!c) c = objc_class("MJSoundManager"); return c ? SEND(c, "instance") : NULL; }
enum { MUSIC = 2, SOUND, LOUD };
static int audio_items(Item *to) {
    static const char *const names[] = { "NORMAL", "LOUD", "LOUDER" };
    void *m = sounds();
    int n = 0;
    to[n++] = (Item){ .kind = ITEM_SLIDER, .id = MUSIC, .x = 412, .y = 77, .w = 234, .h = 46, .label = "MUSIC:", .at = m ? float_of(m, SEL("musicVolume")) : 0 };
    to[n++] = (Item){ .kind = ITEM_SLIDER, .id = SOUND, .x = 412, .y = 141, .w = 234, .h = 46, .label = "SOUND:", .at = m ? float_of(m, SEL("soundVolume")) : 0 };
    to[n++] = (Item){ .kind = ITEM_PARTS, .id = LOUD, .x = X, .y = 252, .w = W, .h = HIGH, .names = names, .parts = 3, .on = g_layout.loud };
    to[n++] = DONE;
    return n;
}
static void audio_act(int id, int step) {
    void *m = sounds();
    if (id == 1) { menu_back(); return; }
    if (m && id == MUSIC) SEND(m, "setMusicVolume:", bits((float)(step - STEP_SLIDE) / 1000));
    if (m && id == SOUND) SEND(m, "setSoundVolume:", bits((float)(step - STEP_SLIDE) / 1000));
    if (id == LOUD) { g_layout.loud = (uint8_t)(step - STEP_PART); audio_loudness(g_layout.loud); layout_save(); }
}
static void audio_paint(bool over) {
    if (!over) return;
    skin_text(480, 230, "LOUDNESS", SKIN_SIZE, 1, SKIN_WHITE);
    skin_lines(480, 346, 380, g_layout.loud == LOUD_LOUDER ? "LOUDER IS THE LOUDEST, BUT MAY SOUND A LITTLE ROUGH." : "HOW LOUD ALL OF THE GAME IS.", 16, 22, 1, SKIN_DIM, true);
}
static const Menu g_audio = { .title = "PAUSED - AUDIO OPTIONS", .x = 269, .w = 422, .items = audio_items, .act = audio_act, .paint = audio_paint, .first = MUSIC };

// ---- graphics -----------------------------------------------------------------------------------------------------------------------
enum { PRESET = 2, SIZE, FPS, SHINE, GLOW, CLOUDS, EDGES };
static int graphics_items(Item *to) {
    static const char *const fps[] = { "60", "30" }, *const size[] = { "SHARP", "SHARP", "SMALLER", "SMALLEST" };
    const float r = X + W, h = 37;
    int n = 0;
#define GLINE(i) (68.0f + (float)(i) * 43.0f)
    to[n++] = (Item){ .kind = ITEM_VALUE, .id = PRESET, .x = r - 236, .y = GLINE(0), .w = 236, .h = 42, .label = "PRESET:", .text = layout_graphics_text(g_layout.graphics) };
    to[n++] = (Item){ .kind = ITEM_VALUE, .id = SIZE, .x = r - 216, .y = GLINE(1.35f), .w = 216, .h = h, .label = "PICTURE:", .text = size[g_layout.picture] };
    to[n++] = (Item){ .kind = ITEM_PARTS, .id = FPS, .x = r - 216, .y = GLINE(2.35f), .w = 216, .h = h, .label = "FPS:", .names = fps, .parts = 2, .on = g_layout.fps == FPS_30 };
    to[n++] = (Item){ .kind = ITEM_SWITCH, .id = SHINE, .x = r - 2 * h, .y = GLINE(3.35f), .w = 2 * h, .h = h, .label = "BLOCK DETAIL:", .on = g_layout.shine };
    to[n++] = (Item){ .kind = ITEM_SWITCH, .id = GLOW, .x = r - 2 * h, .y = GLINE(4.35f), .w = 2 * h, .h = h, .label = "LAMP GLOW:", .on = g_layout.glow };
    to[n++] = (Item){ .kind = ITEM_SWITCH, .id = CLOUDS, .x = r - 2 * h, .y = GLINE(5.35f), .w = 2 * h, .h = h, .label = "CLOUDS:", .on = g_layout.clouds };
    to[n++] = (Item){ .kind = ITEM_SWITCH, .id = EDGES, .x = r - 2 * h, .y = GLINE(6.35f), .w = 2 * h, .h = h, .label = "DARK EDGES:", .on = g_layout.edges };
    to[n++] = (Item){ .kind = ITEM_BUTTON, .id = 1, .x = X, .y = 471, .w = W, .h = 48, .text = "OK", .color = SKIN_GREEN };
    return n;
}
static void graphics_act(int id, int step) {
    if (id == 1) { menu_back(); return; }
    if (id == PRESET) {                          // MY OWN comes by itself, with the first thing that is changed
        const int n = GRAPHICS_OWN, was = g_layout.graphics;
        graphics_choose(was == GRAPHICS_OWN ? (step < 0 ? n - 1 : 0) : (was + step + n) % n);
    } else {
        if (id == SIZE) { const int s = g_layout.picture > PICTURE_SHARP ? g_layout.picture - PICTURE_SHARP : 0; g_layout.picture = (uint8_t)(PICTURE_SHARP + (s + step + 3) % 3); }
        if (id == FPS) g_layout.fps = step == STEP_PART + 1 ? FPS_30 : FPS_60;
        if (id == SHINE) g_layout.shine = !g_layout.shine;
        if (id == GLOW) g_layout.glow = !g_layout.glow;
        if (id == CLOUDS) g_layout.clouds = !g_layout.clouds;
        if (id == EDGES) g_layout.edges = !g_layout.edges;
        if (id != FPS || g_layout.graphics == GRAPHICS_BATTERY) graphics_own();
    }
    game_aim(g_layout.fps == FPS_30 ? 30 : 60);
    layout_save();
}
static void graphics_paint(bool over) {
    if (!over) return;
    static const char *const sets[] = { "AUTO: AS GOOD AS IT GETS, AND A STEP LOWER ONLY WHEN A PLACE IS TOO HEAVY.", "HIGH: EVERYTHING ON.", "MEDIUM: SHARP, WITHOUT BLOCK DETAIL AND DARK EDGES.",
        "LOW: A SMALLER PICTURE AND NO EXTRAS. FOR THE HEAVIEST WORLDS.", "BATTERY: SHARP, NO EXTRAS, 30 FPS. LASTS THE LONGEST.", "MY OWN: WHAT YOU CHOSE BELOW." };
    static const char *const about[] = { [SIZE] = "SHARP: EVERY POINT OF THE SCREEN. SMALLER IS SOFTER, AND MUCH LESS WORK.", [FPS] = "PICTURES A SECOND. 60 IS SMOOTHER, 30 SAVES BATTERY.",
        [SHINE] = "THE SMALL BUMPS AND EDGES ON THE BLOCKS. OFF: THEY ARE SMOOTH.", [GLOW] = "THE SOFT LIGHT AROUND TORCHES AND LAMPS. THEY STILL LIGHT UP THE ROOM.", [CLOUDS] = "THE CLOUDS IN THE SKY.",
        [EDGES] = "THE SOFT SHADOW IN THE CORNERS OF THE SCREEN." };
    const int at = menu_selected();
    skin_lines(480, 396, 380, at >= SIZE && at <= EDGES ? about[at] : sets[g_layout.graphics], 15, 19, 1, SKIN_WHITE, true);
}
static const Menu g_graphics_page = { .title = "PAUSED - GRAPHICS", .x = 269, .w = 422, .items = graphics_items, .act = graphics_act, .paint = graphics_paint, .first = PRESET };
static void graphics_menu(void) { menu_show(&g_graphics_page); }

// ---- video --------------------------------------------------------------------------------------------------------------------------
enum { LOOK = 2, GRAPHIC, BATTERY, IDLE, INFO, TAB, FILM, NOHUD };
static int video_items(Item *to) {
    const float r = X + W, h = 37;
    int n = 0;
#define LINE(i) (66.0f + (float)(i) * 40.0f)
    to[n++] = (Item){ .kind = ITEM_ROW, .id = GRAPHIC, .x = X, .y = LINE(0.12f), .w = W, .h = 44, .text = "GRAPHICS", .note = layout_graphics_text(g_layout.graphics) };
    to[n++] = (Item){ .kind = ITEM_SWITCH, .id = LOOK, .x = r - 2 * h, .y = LINE(1.35f), .w = 2 * h, .h = h, .label = "CLASSIC LOOK:", .on = look_classic(), .dark = !look_ready() };
    to[n++] = (Item){ .kind = ITEM_SWITCH, .id = BATTERY, .x = r - 2 * h, .y = LINE(2.35f), .w = 2 * h, .h = h, .label = "SAVE BATTERY:", .on = g_layout.battery };
    to[n++] = (Item){ .kind = ITEM_VALUE, .id = IDLE, .x = r - 216, .y = LINE(3.35f), .w = 216, .h = h, .label = "IDLE PAUSE:", .text = layout_rest_text(g_layout.rest) };
    to[n++] = (Item){ .kind = ITEM_VALUE, .id = INFO, .x = r - 216, .y = LINE(4.35f), .w = 216, .h = h, .label = "INFO LINE:", .text = layout_info_text(g_layout.info) };
    to[n++] = (Item){ .kind = ITEM_VALUE, .id = TAB, .x = r - 216, .y = LINE(5.35f), .w = 216, .h = h, .label = "MENU CLOCK:", .text = layout_tab_text(g_layout.tab) };
    to[n++] = (Item){ .kind = ITEM_SWITCH, .id = FILM, .x = r - 2 * h, .y = LINE(6.35f), .w = 2 * h, .h = h, .label = "FILM CAMERA:", .on = g_layout.film };
    to[n++] = (Item){ .kind = ITEM_SWITCH, .id = NOHUD, .x = r - 2 * h, .y = LINE(7.35f), .w = 2 * h, .h = h, .label = "NO HUD:", .on = g_layout.nohud };
    to[n++] = (Item){ .kind = ITEM_BUTTON, .id = 1, .x = X, .y = 471, .w = W, .h = 48, .text = "OK", .color = SKIN_GREEN };
    return n;
}
static void hud_off(void) { g_layout.nohud = 1; layout_save(); ui_changed(); }
static void video_act(int id, int step) {
    if (id == 1) { menu_back(); return; }
    if (id == LOOK) { look_set(!look_classic()); return; }
    if (id == GRAPHIC) { graphics_menu(); return; }
    if (id == BATTERY) g_layout.battery = !g_layout.battery;
    if (id == IDLE) g_layout.rest = (uint8_t)((g_layout.rest + step + REST_COUNT) % REST_COUNT);
    if (id == INFO) g_layout.info = (uint8_t)((g_layout.info + step + INFO_COUNT) % INFO_COUNT);
    if (id == TAB) g_layout.tab = (uint8_t)((g_layout.tab + step + TAB_COUNT) % TAB_COUNT);
    if (id == FILM) g_layout.film = !g_layout.film;
    if (id == NOHUD) {
        if (!g_layout.nohud) { menu_ask("NO HUD", NULL, "EVERYTHING ON THE SCREEN IS HIDDEN.\n\nTO PAUSE: PRESS START, OR TAP THE TOP LEFT CORNER. THE PAUSE BUTTON IS STILL THERE, BUT INVISIBLE.\n\nSHOW IT AGAIN: HERE, OR HOLD SELECT AND PRESS START.", "CANCEL", "OK", SKIN_GREEN, hud_off); return; }
        g_layout.nohud = 0;
    }
    layout_save();
}
static void video_paint(bool over) {
    if (!over) return;
    static const char *const about[] = { [LOOK] = "THE SMALL PICTURES OF THE FIRST VERSION OF THE GAME.", [GRAPHIC] = "HOW GOOD IT LOOKS, HOW SMOOTH IT IS, AND HOW LONG THE BATTERY LASTS.",
        [BATTERY] = "SLOWS THE PROCESSOR DOWN WHEN THE GAME DOES NOT NEED ALL OF IT.", [IDLE] = "THE GAME PAUSES ITSELF WHEN YOU DO NOTHING FOR SO LONG.", [INFO] = "A SMALL LINE AT THE TOP OF THE SCREEN: CLOCK, PLACE OR PICTURES A SECOND.", [TAB] = "THE REAL TIME AND THE BATTERY AT THE TOP OF THE PLAYER MENU.",
        [FILM] = "THE CAMERA GOES SLOWLY AND EVENLY AND STAYS WHERE YOU LEAVE IT.", [NOHUD] = "NO HUD HIDES EVERYTHING. TAP THE TOP LEFT CORNER TO PAUSE." };
    const int at = menu_selected();
    const LookState look = look_state();
    const char *t = at == LOOK && look == LOOK_BUSY ? "ONE MOMENT: THE LARGE PICTURES ARE READ. THIS TAKES ABOUT FIVE SECONDS." : at == LOOK && look == LOOK_WAITS ? "THE NEW LOOK COMES WHEN YOU ARE BACK IN THE MAIN MENU." : at >= LOOK && at <= NOHUD ? about[at] : about[NOHUD];
    skin_lines(480, 438, 396, t, 15, 18, 1, at == LOOK && look != LOOK_DONE ? SKIN_YELLOW : SKIN_WHITE, true);
}
static const Menu g_video = { .title = "PAUSED - VIDEO OPTIONS", .x = 269, .w = 422, .items = video_items, .act = video_act, .paint = video_paint, .first = GRAPHIC };

// ---- time and weather ------------------------------------------------------------------------------------------------------------------
enum { TIME_LOCK = 2, WET_LOCK, TIMES, FAST = TIMES + SKY_TIMES, WETS };
static int sky_items(Item *to) {
    static const char *const times[SKY_TIMES] = { "MORNING", "NOON", "EVENING", "NIGHT" }, *const wets[SKY_WEATHERS] = { "CLEAR", "RAIN", "HEAVY RAIN" };
    const float x = 261, w = 438;
    int n = 0;
    to[n++] = (Item){ .kind = ITEM_SWITCH, .id = TIME_LOCK, .x = x + w - 96, .y = 72, .w = 96, .h = 48, .label = "LOCK:", .on = sky_time_locked() };
    for (int i = 0; i < SKY_TIMES; i++) to[n++] = (Item){ .kind = ITEM_BUTTON, .id = TIMES + i, .x = x + (float)i * w / 4 + 1, .y = 126, .w = w / 4 - 2, .h = 50, .text = times[i], .size = 18, .color = sky_time() == i ? SKIN_GREEN : SKIN_BLUE };
    to[n++] = (Item){ .kind = ITEM_BUTTON, .id = FAST, .x = x + 1, .y = 180, .w = w - 2, .h = 44, .text = sky_fast() ? "TIME-LAPSE IS ON" : "TIME-LAPSE: A DAY IN 20 SECONDS", .size = 18, .color = sky_fast() ? SKIN_GREEN : SKIN_BLUE };
    to[n++] = (Item){ .kind = ITEM_SWITCH, .id = WET_LOCK, .x = x + w - 96, .y = 238, .w = 96, .h = 48, .label = "LOCK:", .on = sky_weather_locked() };
    for (int i = 0; i < SKY_WEATHERS; i++) to[n++] = (Item){ .kind = ITEM_BUTTON, .id = WETS + i, .x = x + (float)i * w / 3 + 1, .y = 292, .w = w / 3 - 2, .h = 50, .text = wets[i], .size = 18, .color = sky_weather() == i ? SKIN_GREEN : SKIN_BLUE };
    to[n++] = (Item){ .kind = ITEM_BUTTON, .id = 1, .x = x, .y = OK_Y, .w = w, .h = HIGH, .text = "OK", .color = SKIN_GREEN };
    return n;
}
static void sky_act(int id, int step) {
    (void)step;
    if (id == 1) menu_back();
    else if (id == TIME_LOCK) sky_lock_time(!sky_time_locked());
    else if (id == WET_LOCK) sky_lock_weather(!sky_weather_locked());
    else if (id >= TIMES && id < TIMES + SKY_TIMES) sky_set_time(id - TIMES);
    else if (id == FAST) sky_set_fast(!sky_fast());
    else if (id >= WETS && id < WETS + SKY_WEATHERS) sky_set_weather(id - WETS);
}
static void sky_paint(bool over) {
    if (!over) return;
    char t[24];
    const int m = sky_minutes();
    skin_text(265, 96, "TIME", SKIN_SIZE, 0, SKIN_WHITE);
    snprintf(t, sizeof t, "NOW %02d:%02d", m / 60, m % 60);
    skin_text(352, 97, t, 17, 0, SKIN_YELLOW);
    skin_text(265, 262, "WEATHER", SKIN_SIZE, 0, SKIN_WHITE);
    skin_lines(480, 366, 430, "LOCK ON: IT STAYS LIKE THIS IN THIS WORLD, UNTIL YOU SWITCH THE LOCK OFF.\nLOCK OFF: IT CHANGES NOW, THEN GOES ON AS NORMAL.", 16, 22, 1, SKIN_WHITE, true);
}
static const Menu g_sky = { .title = "PAUSED - TIME & WEATHER", .x = 245, .w = 470, .items = sky_items, .act = sky_act, .paint = sky_paint, .columns = true, .first = TIMES };

// ---- cheats ----------------------------------------------------------------------------------------------------------------------------
enum { CREATIVE = 2, CRYSTALS, DOUBLE, SKY };
static int cheats_items(Item *to) {
    const float x = 261, w = 438, r = x + w;
    int n = 0, i = 0;
#define AT_ROW(k) (77.0f + (float)(k) * 73.5f)
    to[n++] = (Item){ .kind = ITEM_SWITCH, .id = CREATIVE, .x = r - 128, .y = AT_ROW(i), .w = 128, .h = 64, .label = "CREATIVE MODE:", .on = creative_world() }; i++;
    to[n++] = (Item){ .kind = ITEM_SWITCH, .id = CRYSTALS, .x = r - 128, .y = AT_ROW(i), .w = 128, .h = 64, .label = "FREE CRYSTALS:", .on = g_layout.crystals == CRYSTALS_FREE }; i++;
    if (shop_double_ready()) { to[n++] = (Item){ .kind = ITEM_SWITCH, .id = DOUBLE, .x = r - 128, .y = AT_ROW(i), .w = 128, .h = 64, .label = "DOUBLE-TIME:", .on = shop_double(world()) }; i++; }
    to[n++] = (Item){ .kind = ITEM_BUTTON, .id = SKY, .x = x, .y = AT_ROW(i), .w = w, .h = HIGH, .text = "TIME & WEATHER...", .dark = !sky_ready() };
    to[n++] = (Item){ .kind = ITEM_BUTTON, .id = 1, .x = x, .y = OK_Y, .w = w, .h = HIGH, .text = "OK", .color = SKIN_GREEN };
    return n;
}
static void cheats_act(int id, int step) {
    (void)step;
    if (id == 1) menu_back();
    if (id == CREATIVE) creative_switch();
    if (id == CRYSTALS) { g_layout.crystals = g_layout.crystals == CRYSTALS_FREE ? CRYSTALS_SHOP : CRYSTALS_FREE; layout_save(); }
    if (id == DOUBLE) shop_double_set(world(), !shop_double(world()));
    if (id == SKY) menu_show(&g_sky);
}
static void cheats_paint(bool over) {
    if (!over) return;
    const char *t = menu_selected() == SKY || menu_selected() == 1 ? "TIME AND WEATHER ARE FOR THIS WORLD ONLY." : NULL;
    if (menu_selected() == CREATIVE) t = own_rules() ? "CREATIVE MODE COMES BEFORE CUSTOM RULES. SWITCH IT OFF AND YOUR RULES ARE BACK." : "EVERY ITEM, NO HUNGER, NO DAMAGE. FOR THIS WORLD ONLY. A BACKUP IS MADE FIRST.";
    if (menu_selected() == CRYSTALS) t = "THE PACKS IN THE CRYSTAL SHOP COST NOTHING.";
    if (menu_selected() == DOUBLE) t = "EVERYTHING IS MADE TWICE AS FAST, IN ALL WORLDS.";
    if (t) skin_lines(480, 392, 430, t, 16, 22, 1, SKIN_WHITE, true);
}
static const Menu g_cheats = { .title = "PAUSED - CHEATS", .x = 245, .w = 470, .items = cheats_items, .act = cheats_act, .paint = cheats_paint, .first = CREATIVE };

// ---- the first one -----------------------------------------------------------------------------------------------------------------------
enum { AUDIO = 2, VIDEO, CONTROLS, CHEATS, RULES };
static int options_items(Item *to) {
    int n = 0, i = 0;
    to[n++] = BUTTON(i, AUDIO, "AUDIO OPTIONS..."); i++;
    to[n++] = BUTTON(i, VIDEO, "VIDEO OPTIONS..."); i++;
    if (!world()) { to[n++] = BUTTON(i, CONTROLS, "CONTROLS..."); i++; }
    if (world()) { to[n++] = BUTTON(i, CHEATS, "CHEATS..."); i++; }
    if (own_rules() && g_pause) to[n++] = BUTTON(i, RULES, "CUSTOM RULES...");
    to[n++] = DONE;
    return n;
}
static bool g_rules;                             // the game's own list of rules is open; behind it comes this menu again
static void (*g_options_button)(void *, void *, void *), (*g_wheel)(void *, void *, void *);
static void options_act(int id, int step) {
    (void)step;
    if (id == 1) menu_back();
    if (id == AUDIO) menu_show(&g_audio);
    if (id == VIDEO) menu_show(&g_video);
    if (id == CONTROLS) menus_controls();
    if (id == CHEATS) menu_show(&g_cheats);
    if (id == RULES && g_pause) {
        g_options_button(g_pause, SEL("optionsButton:"), NULL);            // the game's own options, which only we see
        void *o = AT(void *, g_pause, PauseUI_optionsUI);
        if (!o) return;
        creative_rules_shown(true);
        SEND(o, "multiplayerOptionsButton:", NULL);
        g_rules = true;
        menu_close();
    }
}
static const Menu g_options = { .title = "PAUSED - OPTIONS", .x = 269, .w = 422, .items = options_items, .act = options_act, .first = AUDIO };
static const Menu g_options_menu = { .title = "OPTIONS", .x = 269, .w = 422, .items = options_items, .act = options_act, .first = AUDIO };

static void options_button(void *self, void *cmd, void *button) { (void)cmd; (void)button; g_pause = self; menu_show(&g_options); }                    // -[PauseUI optionsButton:]
static void wheel(void *self, void *cmd, void *button) { (void)self; (void)cmd; (void)button; g_pause = NULL; menu_show(&g_options_menu); }              // -[MainMenuUI settingsButton:]

static void to_main_menu(void) { void *p = g_pause; menu_close(); if (p) SEND(p, "exitButton:", NULL); }
void menus_tick(const Scene *s) {
    if (!g_ok) return;
    static int ticks;
    if (s->view && !s->world && ticks <= 30 && ++ticks == 30) skin_open();                      // while nothing happens in the main menu yet: the first menu is there at once
    void *was = g_pause;
    g_pause = s->ui ? AT(void *, s->ui, UIManager_pauseUI) : NULL;
    if (look_ask() && menu_has(&g_video) && g_pause)
        menu_ask("CLASSIC LOOK", NULL, "THERE IS NOT ENOUGH FREE MEMORY FOR THE LARGE PICTURES WHILE THIS WORLD IS OPEN. IN THE MAIN MENU THERE IS.\n\nGO THERE NOW? YOUR WORLD IS SAVED FIRST.", "LATER", "MAIN MENU", SKIN_GREEN, to_main_menu);
    if (menu_open() && was && !g_pause) menu_close();                      // the pause menu went away under it
    if (g_rules) {
        void *o = g_pause ? AT(void *, g_pause, PauseUI_optionsUI) : NULL;
        if (!o) { g_rules = false; creative_rules_shown(false); }
        else if (!AT(void *, o, OptionsUI_multiplayerWorldOptionsUI) || AT(char, o, OptionsUI_needsToDismissMultiplayerOptions)) {
            g_rules = false;
            creative_rules_shown(false);
            SEND(g_pause, "dismissOptions");
            menu_show(&g_options);
            menu_select(RULES);
        }
    }
}
void menus_setup(uintptr_t app) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    static const uint32_t at[2] = { 0x9ea598, 0xa0e0d8 };
    for (int i = 0; i < 2; i++) if (*(const uint32_t *)(app + at[i]) >> 16 != 0xe92d) missing++;
    if (missing) { LOGW("menu", "not the code expected; the game's own options stay"); return; }
    *(void **)&g_options_button = so_hook_arm_keep(app + at[0], (void *)options_button);
    *(void **)&g_wheel = so_hook_arm_keep(app + at[1], (void *)wheel);
    g_menu_alone = alone;
    g_ok = g_options_button && g_wheel;
}
