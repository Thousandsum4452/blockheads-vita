// The player's own layout: which stick or button does what. Kept as words, so that it can be read and changed on a PC too.
#include "controls.h"
#include "graphics.h"
#include "../core/keep.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Layout g_layout;
static const Layout g_default = {
    .button = { [PAD_CROSS] = ACT_USE, [PAD_CIRCLE] = ACT_CANCEL, [PAD_SQUARE] = ACT_ITEM_USE, [PAD_TRIANGLE] = ACT_ITEM_OPEN,
                [PAD_L] = ACT_ITEM_PREV, [PAD_R] = ACT_ITEM_NEXT, [PAD_START] = ACT_PAUSE, [PAD_SELECT] = ACT_ZOOM },
    .dir = { [DIR_LSTICK] = MOVE_WALK, [DIR_RSTICK] = MOVE_CAMERA, [DIR_DPAD] = MOVE_MARK },
    .arrows = ARROWS_AUTO, .hints = HINTS_ON, .loud = LOUD_LOUD, .picture = PICTURE_SHARP, .crystals = CRYSTALS_FREE, .page = PAGE_HOLD, .heads = HEADS_HOLD, .touches = TOUCHES_ON,
    .back = BACK_WALK, .speed = SPEED_MIDDLE, .draw = DRAW_GOLD, .rest = REST_ONE, .see = SEE_ALL, .fps = FPS_AUTO, .battery = 1, .nohud = 0, .film = 0, .info = INFO_OFF, .store = STORE_ALL, .tab = TAB_OFF,
    .graphics = GRAPHICS_AUTO, .shine = 1, .glow = 1, .clouds = 1, .edges = 1, .stay = 0,
};
typedef struct { const char *key, *text; } Word;                          // in the file, on the screen
static const Word g_buttons[PAD_BUTTONS] = { {"cross", "CROSS"}, {"circle", "CIRCLE"}, {"square", "SQUARE"}, {"triangle", "TRIANGLE"}, {"l", "L"}, {"r", "R"}, {"start", "START"}, {"select", "SELECT"} };
static const Word g_dirs[DIR_COUNT] = { {"leftstick", "LEFT STICK"}, {"rightstick", "RIGHT STICK"}, {"dpad", "D-PAD"} };
static const Word g_actions[ACT_COUNT] = { {"nothing", "NOTHING"}, {"use", "USE SQUARE"}, {"cancel", "STOP / BACK"}, {"previousitem", "PREVIOUS ITEM"}, {"nextitem", "NEXT ITEM"},
    {"openitem", "INVENTORY"}, {"useitem", "EAT / USE"}, {"pause", "PAUSE MENU"}, {"zoom", "ZOOM"}, {"markerback", "MARKER TO ME"}, {"nextblockhead", "NEXT PLAYER"}, {"blockheadpage", "PLAYER MENU"} };
static const Word g_moves[MOVE_COUNT] = { {"nothing", "NOTHING"}, {"walk", "WALK"}, {"marker", "MARKER"}, {"camera", "CAMERA"} };
static const Word g_back[BACK_COUNT] = { {"walking", "WALKING"}, {"atonce", "AT ONCE"} };
static const Word g_draw[DRAW_COUNT] = { {"gold", "GOLD"}, {"all", "ALL"} };
static const Word g_rest[REST_COUNT] = { {"1", "1 MINUTE"}, {"5", "5 MINUTES"}, {"never", "NEVER"} };
static const Word g_hints[HINTS_COUNT] = { {"on", "ON"}, {"auto", "AUTO"}, {"off", "OFF"} };
static const Word g_fps[FPS_COUNT] = { {"auto", "AUTO"}, {"60", "60"}, {"30", "30"} };
static const Word g_yes[2] = { {"off", "OFF"}, {"on", "ON"} };
static const Word g_store[STORE_COUNT] = { {"all", "ALL"}, {"same", "SAME"} };
static const Word g_info[INFO_COUNT] = { {"off", "OFF"}, {"clock", "CLOCK"}, {"place", "PLACE"}, {"speed", "FPS"}, {"all", "ALL"} };
static const Word g_tabs[TAB_COUNT] = { {"off", "OFF"}, {"clock", "CLOCK"}, {"battery", "BATTERY"}, {"both", "BOTH"} };
static const Word g_see[SEE_COUNT] = { {"normal", "NORMAL"}, {"much", "A LOT"}, {"background", "BACKGROUND"}, {"off", "OFF"} };
static const Word g_loud[LOUD_COUNT] = { {"normal", "NORMAL"}, {"loud", "LOUD"}, {"louder", "LOUDER"} };
static const Word g_picture[PICTURE_COUNT] = { {"auto", "AUTO"}, {"sharp", "SHARPEST"}, {"faster", "FASTER"}, {"fastest", "FASTEST"} };
static const Word g_graphics[GRAPHICS_COUNT] = { {"auto", "AUTO"}, {"high", "HIGH"}, {"medium", "MEDIUM"}, {"low", "LOW"}, {"battery", "BATTERY"}, {"own", "MY OWN"} };
static const Word g_crystals[CRYSTALS_COUNT] = { {"free", "ON"}, {"shop", "OFF"} };
static const Word g_page[PAGE_COUNT] = { {"page", "PLAYER MENU"}, {"nothing", "NOTHING"} };
static const Word g_heads[HEADS_COUNT] = { {"hold", "NEXT PLAYER"}, {"page", "ONLY IN MENU"}, {"both", "BOTH"}, {"off", "NOTHING"} };
static const Word g_touches[TOUCHES_COUNT] = { {"on", "ON"}, {"off", "OFF"} };
static const Word g_arrows[ARROWS_COUNT] = { {"auto", "AUTO"}, {"shown", "ON"}, {"hidden", "OFF"} };

const char *layout_button_name(int i) { return g_buttons[i].text; }
const char *layout_dir_name(int i) { return g_dirs[i].text; }
const char *layout_action_text(int a) { return g_actions[a].text; }
const char *layout_move_text(int m) { return g_moves[m].text; }
const char *layout_arrows_text(int a) { return g_arrows[a].text; }
const char *layout_hints_text(int h) { return g_hints[h].text; }
const char *layout_loud_text(int l) { return g_loud[l].text; }
const char *layout_picture_text(int p) { return g_picture[p].text; }
const char *layout_graphics_text(int g) { return g_graphics[g].text; }
const char *layout_crystals_text(int c) { return g_crystals[c].text; }
const char *layout_page_text(int p) { return g_page[p].text; }
const char *layout_heads_text(int h) { return g_heads[h].text; }
const char *layout_touches_text(int t) { return g_touches[t].text; }
const char *layout_back_text(int b) { return g_back[b].text; }
const char *layout_draw_text(int d) { return g_draw[d].text; }
const char *layout_rest_text(int r) { return g_rest[r].text; }

const char *layout_see_text(int s) { return g_see[s].text; }
const char *layout_fps_text(int f) { return g_fps[f].text; }
const char *layout_tab_text(int t) { return g_tabs[t].text; }
const char *layout_info_text(int i) { return g_info[i].text; }

static struct { uint8_t fps, battery; } g_first = { FPS_AUTO, 1 };          // what settings.txt says, until he chooses in the game
void layout_first(int fps, bool battery) { g_first.fps = fps == 30 ? FPS_30 : fps == 60 ? FPS_60 : FPS_AUTO; g_first.battery = battery; }
void layout_default(void) { g_layout = g_default; }

static int find(const Word *w, int n, const char *key) { for (int i = 0; i < n; i++) if (!strcmp(w[i].key, key)) return i; return -1; }
static void set(uint8_t *to, int v) { if (v >= 0) *to = (uint8_t)v; }

void layout_load(void) {
    char path[256], line[128], key[32], val[32];
    bool graphics = false;                       // written by a version that knows them
    layout_default();
    g_layout.fps = g_first.fps; g_layout.battery = g_first.battery;
    snprintf(path, sizeof path, "%s/controls.txt", plat_data_dir());
    FILE *f = fopen(path, "rb");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, " %31[a-z] = %31[a-z0-9]", key, val) != 2) continue;
        int i;
        if ((i = find(g_buttons, PAD_BUTTONS, key)) >= 0) set(&g_layout.button[i], find(g_actions, ACT_COUNT, val));
        else if ((i = find(g_dirs, DIR_COUNT, key)) >= 0) set(&g_layout.dir[i], find(g_moves, MOVE_COUNT, val));
        else if (!strcmp(key, "arrows")) set(&g_layout.arrows, find(g_arrows, ARROWS_COUNT, val));
        else if (!strcmp(key, "hints")) set(&g_layout.hints, find(g_hints, HINTS_COUNT, val));
        else if (!strcmp(key, "transparency")) set(&g_layout.see, find(g_see, SEE_COUNT, val));
        else if (!strcmp(key, "sound")) set(&g_layout.loud, find(g_loud, LOUD_COUNT, val));
        else if (!strcmp(key, "picture")) set(&g_layout.picture, find(g_picture, PICTURE_COUNT, val));
        else if (!strcmp(key, "graphics")) { set(&g_layout.graphics, find(g_graphics, GRAPHICS_COUNT, val)); graphics = true; }
        else if (!strcmp(key, "blockdetail")) set(&g_layout.shine, find(g_yes, 2, val));
        else if (!strcmp(key, "lampglow")) set(&g_layout.glow, find(g_yes, 2, val));
        else if (!strcmp(key, "clouds")) set(&g_layout.clouds, find(g_yes, 2, val));
        else if (!strcmp(key, "darkedges")) set(&g_layout.edges, find(g_yes, 2, val));
        else if (!strcmp(key, "camerastays")) set(&g_layout.stay, find(g_yes, 2, val));
        else if (!strcmp(key, "holdinventory")) set(&g_layout.page, find(g_page, PAGE_COUNT, val));
        else if (!strcmp(key, "switchblockhead")) set(&g_layout.heads, find(g_heads, HEADS_COUNT, val));
        else if (!strcmp(key, "touchbuttons")) set(&g_layout.touches, find(g_touches, TOUCHES_COUNT, val));
        else if (!strcmp(key, "cameraback")) set(&g_layout.back, find(g_back, BACK_COUNT, val));
        else if (!strcmp(key, "quickdraw")) set(&g_layout.draw, find(g_draw, DRAW_COUNT, val));
        else if (!strcmp(key, "pausewhenidle")) set(&g_layout.rest, find(g_rest, REST_COUNT, val));
        else if (!strcmp(key, "stickspeed")) { int v = atoi(val); if (v >= SPEED_LEAST && v <= SPEED_MOST) g_layout.speed = (uint8_t)v; }
        else if (!strcmp(key, "fps")) set(&g_layout.fps, find(g_fps, FPS_COUNT, val));
        else if (!strcmp(key, "savebattery")) set(&g_layout.battery, find(g_yes, 2, val));
        else if (!strcmp(key, "nohud")) set(&g_layout.nohud, find(g_yes, 2, val));
        else if (!strcmp(key, "filmcamera")) set(&g_layout.film, find(g_yes, 2, val));
        else if (!strcmp(key, "storeall")) set(&g_layout.store, find(g_store, STORE_COUNT, val));
        else if (!strcmp(key, "menuclock")) set(&g_layout.tab, find(g_tabs, TAB_COUNT, val));
        else if (!strcmp(key, "infoline")) set(&g_layout.info, find(g_info, INFO_COUNT, val));
        else if (!strcmp(key, "crystals")) set(&g_layout.crystals, find(g_crystals, CRYSTALS_COUNT, val));
    }
    fclose(f);
    if (!graphics) g_layout.graphics = g_layout.picture <= PICTURE_AUTO ? GRAPHICS_AUTO : g_layout.picture == PICTURE_SHARP ? GRAPHICS_HIGH : GRAPHICS_OWN;                 // until 0.12.3 there was only its size
    if (g_layout.picture == PICTURE_AUTO) g_layout.picture = PICTURE_SHARP;
    LOGI("controls", "the player's own layout: %s", memcmp(&g_layout, &g_default, sizeof g_layout) ? "changed" : "as delivered");
}

void layout_save(void) {
    char path[256], t[2560];
    size_t n = 0;
#define SAY(...) do { int k_ = snprintf(t + n, sizeof t - n, __VA_ARGS__); n += k_ > 0 && (size_t)k_ < sizeof t - n ? (size_t)k_ : 0; } while (0)
    snprintf(path, sizeof path, "%s/controls.txt", plat_data_dir());
    SAY("# Blockheads Vita controls. Easier to change in the game: pause menu, Controls. Delete this file to start over.\r\n");
    for (int i = 0; i < DIR_COUNT; i++) SAY("%s=%s\r\n", g_dirs[i].key, g_moves[g_layout.dir[i]].key);
    for (int i = 0; i < PAD_BUTTONS; i++) SAY("%s=%s\r\n", g_buttons[i].key, g_actions[g_layout.button[i]].key);
    SAY("stickspeed=%d\r\ncameraback=%s\r\n", g_layout.speed, g_back[g_layout.back].key);
    SAY("arrows=%s\r\nhints=%s\r\nsound=%s\r\n", g_arrows[g_layout.arrows].key, g_hints[g_layout.hints].key, g_loud[g_layout.loud].key);
    SAY("picture=%s\r\ncrystals=%s\r\n", g_picture[g_layout.picture].key, g_crystals[g_layout.crystals].key);
    SAY("holdinventory=%s\r\nswitchblockhead=%s\r\ntouchbuttons=%s\r\n", g_page[g_layout.page].key, g_heads[g_layout.heads].key, g_touches[g_layout.touches].key);
    SAY("transparency=%s\r\n", g_see[g_layout.see].key);
    SAY("quickdraw=%s\r\npausewhenidle=%s\r\n", g_draw[g_layout.draw].key, g_rest[g_layout.rest].key);
    SAY("fps=%s\r\nsavebattery=%s\r\nnohud=%s\r\nfilmcamera=%s\r\ninfoline=%s\r\nstoreall=%s\r\nmenuclock=%s\r\n", g_fps[g_layout.fps].key, g_yes[g_layout.battery & 1].key, g_yes[g_layout.nohud & 1].key, g_yes[g_layout.film & 1].key, g_info[g_layout.info].key, g_store[g_layout.store].key, g_tabs[g_layout.tab].key);
    SAY("graphics=%s\r\nblockdetail=%s\r\nlampglow=%s\r\nclouds=%s\r\ndarkedges=%s\r\ncamerastays=%s\r\n", g_graphics[g_layout.graphics].key, g_yes[g_layout.shine & 1].key, g_yes[g_layout.glow & 1].key, g_yes[g_layout.clouds & 1].key, g_yes[g_layout.edges & 1].key, g_yes[g_layout.stay & 1].key);
#undef SAY
    keep_text(path, t);
}
