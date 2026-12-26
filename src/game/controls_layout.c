// The player's own layout: which stick or button does what. Kept as words, so that it can be read and changed on a PC too.
#include "controls.h"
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
    .arrows = ARROWS_AUTO, .hints = HINTS_ON, .loud = LOUD_LOUD, .picture = PICTURE_AUTO, .page = PAGE_HOLD, .heads = HEADS_HOLD, .touches = TOUCHES_ON,
    .back = BACK_WALK, .speed = SPEED_MIDDLE, .draw = DRAW_GOLD, .rest = REST_ONE, .see = SEE_ALL,
};
typedef struct { const char *key, *text; } Word;                          // in the file, on the screen
static const Word g_buttons[PAD_BUTTONS] = { {"cross", "Cross"}, {"circle", "Circle"}, {"square", "Square"}, {"triangle", "Triangle"}, {"l", "L"}, {"r", "R"}, {"start", "Start"}, {"select", "Select"} };
static const Word g_dirs[DIR_COUNT] = { {"leftstick", "Left stick"}, {"rightstick", "Right stick"}, {"dpad", "D-pad"} };
static const Word g_actions[ACT_COUNT] = { {"nothing", "Nothing"}, {"use", "Use marked square"}, {"cancel", "Stop / go back"}, {"previousitem", "Previous item"}, {"nextitem", "Next item"},
    {"openitem", "Inventory"}, {"useitem", "Eat / use item"}, {"pause", "Pause menu"}, {"zoom", "Zoom"}, {"markerback", "Marker to me"}, {"nextblockhead", "Next Blockhead"}, {"blockheadpage", "Sleep and needs"} };
static const Word g_moves[MOVE_COUNT] = { {"nothing", "Nothing"}, {"walk", "Walk"}, {"marker", "Move the marker"}, {"camera", "Move the camera"} };
static const Word g_back[BACK_COUNT] = { {"walking", "When he walks"}, {"atonce", "At once"} };
static const Word g_draw[DRAW_COUNT] = { {"gold", "Gold slot only"}, {"all", "Every slot"} };
static const Word g_rest[REST_COUNT] = { {"1", "After 1 minute"}, {"5", "After 5 minutes"}, {"never", "Never"} };
static const Word g_hints[HINTS_COUNT] = { {"on", "On"}, {"off", "Off"} };
static const Word g_see[SEE_COUNT] = { {"normal", "Normal"}, {"much", "A lot"}, {"background", "Background only"}, {"off", "Off"} };
static const Word g_loud[LOUD_COUNT] = { {"normal", "Normal"}, {"loud", "Loud"}, {"louder", "Louder"} };
static const Word g_picture[PICTURE_COUNT] = { {"auto", "Auto"}, {"sharp", "Sharpest"}, {"faster", "Faster"}, {"fastest", "Fastest"} };
static const Word g_page[PAGE_COUNT] = { {"page", "Character page"}, {"nothing", "Nothing"} };
static const Word g_heads[HEADS_COUNT] = { {"hold", "Hold L or R"}, {"page", "L / R on his page"}, {"both", "Both"}, {"off", "Off"} };
static const Word g_touches[TOUCHES_COUNT] = { {"on", "On"}, {"off", "Off"} };
static const Word g_arrows[ARROWS_COUNT] = { {"auto", "When touching"}, {"shown", "Always"}, {"hidden", "Never"} };

const char *layout_button_name(int i) { return g_buttons[i].text; }
const char *layout_dir_name(int i) { return g_dirs[i].text; }
const char *layout_action_text(int a) { return g_actions[a].text; }
const char *layout_move_text(int m) { return g_moves[m].text; }
const char *layout_arrows_text(int a) { return g_arrows[a].text; }
const char *layout_hints_text(int h) { return g_hints[h].text; }
const char *layout_loud_text(int l) { return g_loud[l].text; }
const char *layout_picture_text(int p) { return g_picture[p].text; }
const char *layout_page_text(int p) { return g_page[p].text; }
const char *layout_heads_text(int h) { return g_heads[h].text; }
const char *layout_touches_text(int t) { return g_touches[t].text; }
const char *layout_back_text(int b) { return g_back[b].text; }
const char *layout_draw_text(int d) { return g_draw[d].text; }
const char *layout_rest_text(int r) { return g_rest[r].text; }

const char *layout_see_text(int s) { return g_see[s].text; }

void layout_default(void) { g_layout = g_default; }

static int find(const Word *w, int n, const char *key) { for (int i = 0; i < n; i++) if (!strcmp(w[i].key, key)) return i; return -1; }
static void set(uint8_t *to, int v) { if (v >= 0) *to = (uint8_t)v; }

void layout_load(void) {
    char path[256], line[128], key[32], val[32];
    layout_default();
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
        else if (!strcmp(key, "holdinventory")) set(&g_layout.page, find(g_page, PAGE_COUNT, val));
        else if (!strcmp(key, "switchblockhead")) set(&g_layout.heads, find(g_heads, HEADS_COUNT, val));
        else if (!strcmp(key, "touchbuttons")) set(&g_layout.touches, find(g_touches, TOUCHES_COUNT, val));
        else if (!strcmp(key, "cameraback")) set(&g_layout.back, find(g_back, BACK_COUNT, val));
        else if (!strcmp(key, "quickdraw")) set(&g_layout.draw, find(g_draw, DRAW_COUNT, val));
        else if (!strcmp(key, "pausewhenidle")) set(&g_layout.rest, find(g_rest, REST_COUNT, val));
        else if (!strcmp(key, "stickspeed")) { int v = atoi(val); if (v >= SPEED_LEAST && v <= SPEED_MOST) g_layout.speed = (uint8_t)v; }
    }
    fclose(f);
    LOGI("controls", "the player's own layout: %s", memcmp(&g_layout, &g_default, sizeof g_layout) ? "changed" : "as delivered");
}

void layout_save(void) {
    char path[256], t[2048];
    size_t n = 0;
#define SAY(...) do { int k_ = snprintf(t + n, sizeof t - n, __VA_ARGS__); n += k_ > 0 && (size_t)k_ < sizeof t - n ? (size_t)k_ : 0; } while (0)
    snprintf(path, sizeof path, "%s/controls.txt", plat_data_dir());
    SAY("# Blockheads Vita controls. Easier to change in the game: pause menu, Controls. Delete this file to start over.\r\n");
    for (int i = 0; i < DIR_COUNT; i++) SAY("%s=%s\r\n", g_dirs[i].key, g_moves[g_layout.dir[i]].key);
    for (int i = 0; i < PAD_BUTTONS; i++) SAY("%s=%s\r\n", g_buttons[i].key, g_actions[g_layout.button[i]].key);
    SAY("stickspeed=%d\r\ncameraback=%s\r\n", g_layout.speed, g_back[g_layout.back].key);
    SAY("arrows=%s\r\nhints=%s\r\nsound=%s\r\n", g_arrows[g_layout.arrows].key, g_hints[g_layout.hints].key, g_loud[g_layout.loud].key);
    SAY("picture=%s\r\n", g_picture[g_layout.picture].key);
    SAY("holdinventory=%s\r\nswitchblockhead=%s\r\ntouchbuttons=%s\r\n", g_page[g_layout.page].key, g_heads[g_layout.heads].key, g_touches[g_layout.touches].key);
    SAY("transparency=%s\r\n", g_see[g_layout.see].key);
    SAY("quickdraw=%s\r\npausewhenidle=%s\r\n", g_draw[g_layout.draw].key, g_rest[g_layout.rest].key);
#undef SAY
    keep_text(path, t);
}
