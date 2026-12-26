// See controls_screen.h. The colours and boxes follow the game's own windows.
#include "controls_screen.h"
#include "backups_screen.h"
#include "reader.h"
#include "ui.h"
#include "../audio/java_audio.h"
#include "../core/log.h"
#include "../game/controls.h"
#include "../game/creative.h"
#include "../game/game.h"
#include <stdio.h>

// Two pages. BUTTONS: the sticks, their speed and what holding does on the left, the eight buttons on the right. OPTIONS: everything else, with a
// few words about the selected one. Four buttons at the bottom.
enum { ROW_DIR = 0, ROW_SPEED = DIR_COUNT, ROW_BACK, ROW_PAGE, ROW_HEADS, ROW_BUTTON, ROW_HINTS = ROW_BUTTON + PAD_BUTTONS, ROW_SEE, ROW_DRAW, ROW_TOUCHES, ROW_ARROWS, ROW_SOUND, ROW_PICTURE, ROW_REST, ROW_CREATIVE, ROW_RESET, ROW_INFO, ROW_OTHER, ROW_DONE, ROWS };
typedef struct { float x, y, w, h; } Box;
#define ROW_H 46.0f
#define ROW_STEP 51.0f
#define TOP 62.0f
#define WHITE 0xffffffffu
#define DIM 0xffb8c8e8u
#define YELLOW 0xffffe680u
static bool g_open, g_options;                   // g_options: on the second page
static int g_row = ROW_BUTTON, g_pressed = -1, g_page = -1;                // g_pressed: the row a finger is on; g_page: of the info, -1 for none

static int left_first(void) { return g_options ? ROW_HINTS : ROW_DIR; }
static int left_rows(void) { return g_options ? ROW_RESET - ROW_HINTS : ROW_BUTTON; }
static bool here_now(int row) { return row >= ROW_RESET || (row >= ROW_HINTS) == g_options; }
static Box box(int row) {
    if (row >= ROW_RESET) return (Box){ 24 + (float)(row - ROW_RESET) * 231, 484, 219, 48 };
    if (row >= ROW_BUTTON && row < ROW_HINTS) return (Box){ 488, TOP + (float)(row - ROW_BUTTON) * ROW_STEP, 448, ROW_H };
    if (g_options) return (Box){ 24, TOP + (float)(row - ROW_HINTS) * 42.0f, 448, 38 };
    return (Box){ 24, TOP + (float)row * ROW_STEP, 448, ROW_H };
}
static void show(int row, const char **name, const char **value) {
    if (row < DIR_COUNT) { *name = layout_dir_name(row); *value = layout_move_text(g_layout.dir[row]); }
    else if (row == ROW_SPEED) {
        static char t[8];
        snprintf(t, sizeof t, "%d", g_layout.speed);
        *name = "Stick speed"; *value = t; }
    else if (row == ROW_BACK) { *name = "Camera returns"; *value = layout_back_text(g_layout.back); }
    else if (row == ROW_PAGE) {
        static char t[40];
        int b = 0;
        while (b < PAD_BUTTONS && g_layout.button[b] != ACT_ITEM_OPEN) b++;
        snprintf(t, sizeof t, "Hold %s", b < PAD_BUTTONS ? layout_button_name(b) : "inventory");
        *name = t; *value = layout_page_text(g_layout.page); }
    else if (row == ROW_HEADS) { *name = "Other character"; *value = layout_heads_text(g_layout.heads); }
    else if (row == ROW_ARROWS) { *name = "Screen arrows"; *value = layout_arrows_text(g_layout.arrows); }
    else if (row == ROW_HINTS) { *name = "Button hints"; *value = layout_hints_text(g_layout.hints); }
    else if (row == ROW_SEE) { *name = "Transparency"; *value = layout_see_text(g_layout.see); }
    else if (row == ROW_DRAW) { *name = "Baskets, L / R"; *value = layout_draw_text(g_layout.draw); }
    else if (row == ROW_TOUCHES) { *name = "Touch buttons"; *value = layout_touches_text(g_layout.touches); }
    else if (row == ROW_SOUND) { *name = "Sound"; *value = layout_loud_text(g_layout.loud); }
    else if (row == ROW_PICTURE) { *name = "Picture"; *value = layout_picture_text(g_layout.picture); }
    else if (row == ROW_REST) { *name = "Pause when idle"; *value = layout_rest_text(g_layout.rest); }
    else if (row == ROW_CREATIVE) { *name = "Creative mode"; *value = creative_world() ? "On in this world" : "Off"; }
    else { *name = layout_button_name(row - ROW_BUTTON); *value = layout_action_text(g_layout.button[row - ROW_BUTTON]); }
}
static const char *about(int row) {
    switch (row) {
    case ROW_HINTS: return "The line at the bottom of the screen that says what each button does right now. Turn it off when you know them all.";
    case ROW_SEE: return "How well you can see the world through the button hints. Normal: through all of it. A lot: even more. Background only: the signs and words stay white. Off: not at all.";
    case ROW_DRAW: return "What L and R take out of a basket. The gold slot, right beside the basket, is for what you use most: they only stop there. Or they go through every slot.";
    case ROW_TOUCHES: return "Extra buttons in the game's menus, for playing with touch only: SAVE & QUIT in the pause menu, STORE ALL at a chest, THROW AWAY after you tap the hand. Off: the menus are as they were.";
    case ROW_ARROWS: return "The big arrows for walking by touch. \"When touching\" shows them only after you touch the screen. If \"Blockhead D-pad\" is off in the game's own options, they never come.";
    case ROW_SOUND: return "How loud the game is. Louder is the loudest, but may sound a little rough.";
    case ROW_PICTURE: return "Auto makes the picture a little less sharp when a world is too heavy, and sharp again when it is not.";
    case ROW_REST: return "The game goes to the pause menu by itself when you do nothing for this long. In the chest with all items it never does.";
    case ROW_CREATIVE: return "Only for this world. The inventory button opens a chest with every item of the game. No hunger, tiredness or damage, tools stay whole, and digging takes no time. When you turn it on, a backup of the world is made first.";
    default: return "Choose an option to read what it does.";
    }
}
static void turn(uint8_t *v, int step, int n) { *v = (uint8_t)((*v + step + n) % n); }
// The slider: 10 places on a line, for a finger as well.
static Box track(void) { Box b = box(ROW_SPEED); return (Box){ b.x + 184, b.y + b.h / 2 - 4, 196, 8 }; }
static void set_speed(int v) {
    v = v < SPEED_LEAST ? SPEED_LEAST : v > SPEED_MOST ? SPEED_MOST : v;
    if (v != g_layout.speed) { g_layout.speed = (uint8_t)v; ui_changed(); }
}
static bool slide(float x, float y, bool started) {                        // started: the finger went down on it, and may leave it now
    Box b = box(ROW_SPEED), t = track();
    if (g_options || (!started && (x < t.x - 24 || x > b.x + b.w || y < b.y - 2 || y > b.y + b.h + 2))) return false;
    set_speed(SPEED_LEAST + (int)((x - t.x) / t.w * (float)(SPEED_MOST - SPEED_LEAST) + 0.5f));
    return true;
}
static void close_screen(void) { g_open = false; g_page = -1; layout_save(); ui_changed(); LOGI("controls", "layout saved"); }
static void other_page(void) { g_options = !g_options; if (g_row < ROW_RESET) g_row = g_options ? ROW_HINTS : ROW_BUTTON; ui_changed(); }
static void change(int row, int step) {
    if (row == ROW_DONE) { if (step > 0) close_screen(); return; }
    if (row == ROW_INFO) { if (step > 0) g_page = 0; }
    else if (row == ROW_OTHER) { if (step > 0) other_page(); }
    else if (row == ROW_RESET) { if (step > 0) { layout_default(); audio_loudness(g_layout.loud); } }
    else if (row < DIR_COUNT) turn(&g_layout.dir[row], step, MOVE_COUNT);
    else if (row == ROW_SPEED) { set_speed(g_layout.speed + step); return; }
    else if (row == ROW_BACK) turn(&g_layout.back, step, BACK_COUNT);
    else if (row == ROW_PAGE) turn(&g_layout.page, step, PAGE_COUNT);
    else if (row == ROW_HEADS) turn(&g_layout.heads, step, HEADS_COUNT);
    else if (row == ROW_ARROWS) turn(&g_layout.arrows, step, ARROWS_COUNT);
    else if (row == ROW_HINTS) turn(&g_layout.hints, step, HINTS_COUNT);
    else if (row == ROW_SEE) turn(&g_layout.see, step, SEE_COUNT);
    else if (row == ROW_DRAW) turn(&g_layout.draw, step, DRAW_COUNT);
    else if (row == ROW_TOUCHES) turn(&g_layout.touches, step, TOUCHES_COUNT);
    else if (row == ROW_SOUND) { turn(&g_layout.loud, step, LOUD_COUNT); audio_loudness(g_layout.loud); }
    else if (row == ROW_PICTURE) turn(&g_layout.picture, step, PICTURE_COUNT);
    else if (row == ROW_REST) turn(&g_layout.rest, step, REST_COUNT);
    else if (row == ROW_CREATIVE) creative_switch();
    else turn(&g_layout.button[row - ROW_BUTTON], step, ACT_COUNT);
    ui_changed();
}

void controls_screen_show(void) { g_open = true; g_options = false; g_row = ROW_BUTTON; g_pressed = g_page = -1; ui_changed(); LOGI("controls", "controls screen"); }
bool controls_screen_open(void) { return g_open || reader_open() || backups_open(); }        // the help pages (reader.c) are shown the same way

static int beside(int row, int dx, int dy) {     // the row the cursor goes to
    const int first = left_first(), rows = left_rows();
    if (row >= ROW_RESET) {
        if (dx) return ROW_RESET + (row - ROW_RESET + dx + ROWS - ROW_RESET) % (ROWS - ROW_RESET);
        bool right = row >= ROW_OTHER && !g_options;
        return right ? (dy > 0 ? ROW_BUTTON : ROW_HINTS - 1) : (dy > 0 ? first : first + rows - 1);
    }
    bool left = row < ROW_BUTTON || row >= ROW_HINTS;
    int i = left ? row - first : row - ROW_BUTTON, n = left ? rows : PAD_BUTTONS;
    if (dx) return g_options ? row : left ? ROW_BUTTON + i : first + (i < rows ? i : rows - 1);
    i += dy;
    if (i < 0 || i >= n) return left ? ROW_RESET : ROW_DONE;
    return left ? first + i : ROW_BUTTON + i;
}

// ---- the info: what the buttons do, in words -------------------------------------------------------------------------------
#define PAGES 7
typedef struct { int sign[4]; const char *text; int lines; } Line;         // signs: 1 + PAD_... or UI_...; 0 ends them
#define S(b) (1 + (b))
static int sign_of(Action a) { for (int i = 0; i < PAD_BUTTONS; i++) if (g_layout.button[i] == a) return S(i); return 0; }
static void signs_of(Move m, int to[4]) {        // everything that is set to it
    static const int from[DIR_COUNT] = { UI_LSTICK, UI_RSTICK, UI_DPAD };
    int n = 0;
    for (int i = 0; i < DIR_COUNT; i++) if (g_layout.dir[i] == m && n < 3) to[n++] = S(from[i]);
    to[n] = 0;
}
static bool looks(void) { for (int i = 0; i < DIR_COUNT; i++) if (g_layout.dir[i] == MOVE_CAMERA) return true; return false; }
static int page_lines(int page, const char **title, Line *l) {
    int n = 0;
#define SAY(text, lines, ...) l[n++] = (Line){ { __VA_ARGS__ }, text, lines }
    switch (page) {
    case 0:                                      // follows the player's own layout
        *title = "OUT IN THE WORLD";
        SAY("Walk. Push up or down to climb.", 1, 0); signs_of(MOVE_WALK, l[n - 1].sign);
        SAY("Move the marker, the square your item will be used on. Yellow: there is something to do. White: he walks there.", 2, 0); signs_of(MOVE_MARK, l[n - 1].sign);
        if (looks()) { SAY(g_layout.back == BACK_WALK ? "Look around without walking. The view comes back to him when he walks." : "Look around without walking. Let go: the view comes back to him.", 1, 0); signs_of(MOVE_CAMERA, l[n - 1].sign); }
        SAY("Use what he holds on the marked square: dig, place, open, plant. Hold it and move the marker to do several squares.", 2, sign_of(ACT_USE));
        SAY("Stop what he is doing. Once more: hide the marker.", 1, sign_of(ACT_CANCEL));
        SAY(g_layout.draw == DRAW_GOLD ? "The item before or after this one; of a basket only what is in its gold slot. Both together: empty hand." : "The item before or after this one. Both together: empty hand. Then one of them brings the item back.", 2, sign_of(ACT_ITEM_PREV), sign_of(ACT_ITEM_NEXT));
        SAY("Eat, drink or put on what he holds.", 1, sign_of(ACT_ITEM_USE));
        SAY("Inventory", 1, sign_of(ACT_ITEM_OPEN));
        SAY("Zoom, out to the map and back", 1, sign_of(ACT_ZOOM));
        SAY("Pause menu", 1, sign_of(ACT_PAUSE));
        break;
    case 1:
        *title = "YOUR CHARACTERS";
        if (g_layout.page == PAGE_HOLD) SAY("Hold it: his page. There he can sleep, you see his needs, change his name or get a workbench. The ring fills up while you hold.", 2, sign_of(ACT_ITEM_OPEN));
        if (g_layout.heads == HEADS_HOLD || g_layout.heads == HEADS_BOTH) SAY("Hold one of them: go to your previous or next Blockhead.", 1, sign_of(ACT_ITEM_PREV), sign_of(ACT_ITEM_NEXT));
        if (g_layout.heads == HEADS_ON_PAGE || g_layout.heads == HEADS_BOTH) SAY("On his page: the page of your previous or next Blockhead.", 1, S(PAD_L), S(PAD_R));
        SAY("Close his page", 1, S(PAD_CIRCLE));
        SAY("Another way: open the inventory, press L, choose one with X. X again: his page.", 1, 0);
        SAY("PLAYING WITH TOUCH ONLY", 1, 0);
        SAY("Tap a square to walk there, dig it or place something. Tap his picture on the left for his page.", 2, 0);
        SAY("Two fingers: zoom, out to the map. Drag an item onto another one: they change places.", 1, 0);
        if (g_layout.touches == TOUCHES_ON) SAY("Throw away: tap the hand, THROW AWAY, then each item, then DONE. An open chest has STORE ALL. SAVE & QUIT is in the pause menu.", 2, 0);
        break;
    case 2:
        *title = "INVENTORY AND CHESTS";
        SAY("Go from slot to slot. Slots, clothes and baskets are all open.", 1, S(UI_DPAD), S(UI_LSTICK));
        SAY("Take the stack, then X again where it should go. What you put into one of your slots is what he holds; X twice on a slot: he holds that.", 2, S(PAD_CROSS));
        SAY("Take half of it. While you carry something: put down one.", 1, S(PAD_SQUARE));
        SAY("To where it belongs: chest, clothes, or between gold and blue slots.", 2, S(PAD_TRIANGLE));
        SAY("Jump between your things and the chest. Without a chest: to your Blockheads, to choose one or to let him sleep.", 2, S(PAD_L), S(PAD_R));
        SAY("With a chest: put in all that is in your baskets. Without: throw out what the picker is on, or what you carry.", 2, S(PAD_SELECT));
        SAY("Put back what you carry. Nothing carried: close.", 1, S(PAD_CIRCLE));
        SAY("A chest opened with X opens like this by itself.", 1, 0);
        break;
    case 3:
        *title = "MENUS AND CRAFTING";
        SAY("Go to another button. The one that glows is selected.", 1, S(UI_DPAD), S(UI_LSTICK));
        SAY("Press it", 1, S(PAD_CROSS));
        SAY("Back", 1, S(PAD_CIRCLE));
        SAY("In the list of worlds: the one to the left or to the right.", 1, S(PAD_L), S(PAD_R));
        SAY("AT A WORKBENCH", 1, 0);
        SAY("Put the marker on the bench and press X to open it.", 1, S(PAD_CROSS));
        SAY("Choose what to make. Green: you have all it needs.", 1, S(UI_DPAD));
        SAY("How many of it", 1, S(PAD_L), S(PAD_R));
        SAY("Make it", 1, S(PAD_CROSS));
        SAY("Names and signs: the Vita's keyboard opens by itself. For a sign, close the keyboard when the text is done.", 2, 0);
        break;
    case 4:
        *title = "CREATIVE MODE, BACKUPS AND TIME";
        SAY("Creative mode is an option of each world: Controls, Options, Creative mode. The inventory button then opens a chest with every item.", 2, sign_of(ACT_ITEM_OPEN));
        SAY("In that chest: take one.", 1, S(PAD_CROSS));
        SAY("A full stack, straight to your own bar on the right.", 1, S(PAD_TRIANGLE));
        SAY("The next kind: blocks, workbenches, tools, food and so on.", 1, S(PAD_L), S(PAD_R));
        SAY("To your own things beside it and back. Or just walk over with the D-pad.", 1, S(PAD_SQUARE));
        SAY("Too much of something? Take it with X, go over to the chest with it and press X again. It is gone then.", 2, S(PAD_CROSS));
        SAY("Playing with touch: tap the hand to open it, and tap the hand again to close everything.", 1, 0);
        SAY("Backups: in the menu every world has a BACKUP button. Make one there, or put one back. It comes back as a world of its own, so nothing is lost.", 2, 0);
        SAY("Time: your Blockheads go on sleeping and working while the game is closed or the Vita sleeps, for up to a day. When you come back you read what they did.", 2, 0);
        break;
    case 6:
        *title = "CREDITS";
        SAY("The Blockheads: David Frampton, Majic Jungle Software. For Android: Noodlecake Studios.", 2, 0);
        SAY("Blockheads Vita: Thousandsum4452, with a lot of help from AI.", 1, 0);
        SAY("Artist and contributor: Clammy_VI", 1, 0);
        SAY("vitaGL and vitaShaRK: Rinnegatamante. kubridge and SceShaccCgExt: bythos14.", 1, 0);
        SAY("reviveheads: Harkavya. taiHEN: yifanlu. VitaShell: TheFloW. And the VitaSDK team.", 1, 0);
        SAY("Also in here: FFmpeg, FreeType, libpng, zlib and libdeflate.", 1, 0);
        SAY("This is an unofficial fan project, free for everybody.", 1, 0);
        break;
    default:
        *title = "FIRST STEPS";
        SAY("1. Put the marker on the portal and press X. Your Blockheads come out of it.", 1, 0);
        SAY("2. Dig dirt with the spade. For one block of dirt the portal gives you a workbench.", 1, 0);
        SAY("3. Hold the workbench and place it on the ground. There you make the other benches.", 1, 0);
        SAY("4. The tool bench needs dirt and flint. Flint looks like shiny black stones in the dirt.", 1, 0);
        SAY("5. The right tool is faster: spade for dirt, pickaxe for stone and ore, machete for sticks and plants.", 2, 0);
        SAY("6. A basket holds four stacks in one slot. The craft bench makes it.", 1, 0);
        SAY("7. A campfire gives light and warmth at night. Keep it away from wood and trees.", 1, 0);
        SAY("8. Tired? Hold the inventory button: he can sleep on his page.", 1, 0);
        break;
    }
    return n;
}
static void paint_page(void) {
    Line l[16];
    const char *title;
    int n = page_lines(g_page, &title, l);
    char count[16] = { (char)('1' + g_page), ' ', '/', ' ', '0' + PAGES, 0 };
    float y = 58, all = 0;
    for (int i = 0; i < n; i++) all += l[i].lines > 1 ? 58 : 40;
    const float room = 436 - 2 * (float)n, tight = all > room ? room / all : 1;                          // so that a long page ends above the button
    ui_box(0, 0, 960, 544, 0xff0a1238u);
    ui_box(0, 0, 960, 46, 0xff14205au);
    ui_text(0, 0, 960, 46, title, 28, 1, WHITE);
    ui_text(840, 0, 100, 46, count, 20, 2, DIM);
    for (int i = 0; i < n; i++) {
        const float h = (l[i].lines > 1 ? 58 : 40) * tight;
        float x = 28;
        bool alone = !l[i].sign[0];
        for (int k = 0; k < 4 && l[i].sign[k]; k++) { ui_button(l[i].sign[k] - 1, x, y + (h - 30) / 2, 30); x += ui_button_width(l[i].sign[k] - 1, 30) + 6; }
        ui_text(alone ? 28 : 176, y, alone ? 904 : 760, h, l[i].text, 19, 0, alone && g_page < 4 ? YELLOW : WHITE);
        y += h + 2;
    }
    ui_button(PAD_L, 300, 503, 28); ui_button(PAD_R, 334, 503, 28);
    ui_text(370, 501, 120, 32, "Next page", 18, 0, DIM);
    ui_button(PAD_CIRCLE, 520, 503, 28);
    ui_text(554, 501, 120, 32, "Back", 18, 0, DIM);
}
static void turn_page(int step) { g_page = (g_page + step + PAGES) % PAGES; ui_changed(); }

// ---- input ----------------------------------------------------------------------------------------------------------------------
void controls_screen_buttons(uint32_t pressed, uint32_t held, float dt) {
    if (backups_open()) { backups_buttons(pressed, held, dt); return; }
    if (reader_open()) { reader_buttons(pressed, held, dt); return; }
    static float wait;
    static uint32_t were;
    const uint32_t arrows = 1u << PAD_UP | 1u << PAD_DOWN | 1u << PAD_LEFT | 1u << PAD_RIGHT;
    uint32_t go = pressed & arrows;
    if (go || (held & arrows) != were) wait = 0.35f;
    else if ((held & arrows) && (wait -= dt) <= 0) { go = held & arrows; wait = 0.12f; }
    were = held & arrows;
    int dx = (go >> PAD_RIGHT & 1) - (go >> PAD_LEFT & 1), dy = (go >> PAD_DOWN & 1) - (go >> PAD_UP & 1);
    if (g_page >= 0) {
        dx += (pressed >> PAD_R & 1) - (pressed >> PAD_L & 1) + (pressed >> PAD_CROSS & 1);
        if (pressed & (1u << PAD_CIRCLE | 1u << PAD_START)) { g_page = -1; ui_changed(); }
        else if (dx) turn_page(dx > 0 ? 1 : -1);
        return;
    }
    if ((pressed >> PAD_L | pressed >> PAD_R) & 1) { other_page(); return; }
    if (dx && !dy && g_row == ROW_SPEED) set_speed(g_layout.speed + dx);         // left and right move the slider
    else if (dx || dy) { g_row = beside(g_row, dy ? 0 : dx, dy); ui_changed(); }
    // On this screen the buttons always mean the same, whatever has been chosen.
    if (pressed >> PAD_CROSS & 1) change(g_row, 1);
    else if (pressed >> PAD_SQUARE & 1) change(g_row, -1);
    else if (pressed & (1u << PAD_CIRCLE | 1u << PAD_START)) close_screen();
}
void controls_screen_touch(int kind, float x, float y) {
    if (backups_open()) { backups_touch(kind, x, y); return; }
    if (reader_open()) { reader_touch(kind, x, y); return; }
    if (g_page >= 0) {                           // the middle at the bottom goes back, the rest turns the page
        if (kind != TOUCH_UP) return;
        if (y > 490 && x > 500 && x < 680) { g_page = -1; ui_changed(); } else turn_page(x < 320 ? -1 : 1);
        return;
    }
    static bool sliding;
    if (kind == TOUCH_DOWN && slide(x, y, false)) { sliding = true; g_pressed = -1; g_row = ROW_SPEED; ui_changed(); return; }
    if (sliding) { if (kind == TOUCH_MOVE) slide(x, y, true); else if (kind != TOUCH_DOWN) sliding = false; return; }
    int hit = -1;
    for (int i = 0; i < ROWS; i++) { Box b = box(i); if (here_now(i) && x >= b.x && x < b.x + b.w && y >= b.y - 2 && y < b.y + b.h + 2) hit = i; }
    if (kind == TOUCH_DOWN) { g_pressed = hit; if (hit >= 0) { g_row = hit; ui_changed(); } return; }
    if (kind != TOUCH_UP) { if (kind == TOUCH_CANCEL) g_pressed = -1; return; }
    if (hit >= 0 && hit == g_pressed && hit != ROW_SPEED) { Box b = box(hit); change(hit, hit < ROW_RESET && x < b.x + 216 && x > b.x + 150 ? -1 : 1); }
    g_pressed = -1;
}

void controls_screen_paint(void) {
    if (backups_open()) { backups_paint(); return; }
    if (reader_open()) { reader_paint(); return; }
    if (g_page >= 0) { paint_page(); return; }
    ui_box(0, 0, 960, 544, 0xff0a1238u);
    ui_box(0, 0, 960, 46, 0xff14205au);
    ui_text(0, 0, 960, 46, g_options ? "OPTIONS" : "CONTROLS", 28, 1, WHITE);
    ui_button(PAD_L, 24, 9, 28); ui_button(PAD_R, 58, 9, 28);
    ui_text(94, 0, 200, 46, g_options ? "Buttons" : "Options", 17, 0, DIM);
    for (int i = 0; i < ROWS; i++) {
        static const int dirs[DIR_COUNT] = { UI_LSTICK, UI_RSTICK, UI_DPAD };
        if (!here_now(i)) continue;
        Box b = box(i);
        bool here = i == g_row;
        if (here) ui_box(b.x - 3, b.y - 3, b.w + 6, b.h + 6, WHITE);
        if (i >= ROW_RESET) {
            const char *const words[4] = { "Back to standard", "Info: how to play", g_options ? "Buttons" : "Options", "Done" };
            static const uint32_t color[4] = { 0xff2c56a8u, 0xff2c56a8u, 0xff2c56a8u, 0xff1c7a24u };
            ui_box(b.x, b.y, b.w, b.h, color[i - ROW_RESET]);
            ui_text(b.x, b.y, b.w, b.h, words[i - ROW_RESET], 21, 1, WHITE);
            continue;
        }
        const char *name, *value;
        show(i, &name, &value);
        ui_box(b.x, b.y, b.w, b.h, here ? 0xff2c56a8u : 0xff1a2c6cu);
        bool button = i >= ROW_BUTTON && i < ROW_HINTS;
        int sign = i < DIR_COUNT ? dirs[i] : button ? i - ROW_BUTTON : -1;
        bool word = sign == PAD_START || sign == PAD_SELECT || sign == PAD_L || sign == PAD_R;                 // the sign says it already
        if (sign >= 0) ui_button(sign, b.x + 10, b.y + 9, 28);
        if (!word) ui_text(b.x + (sign >= 0 ? 48 : 12), b.y, 150, b.h, name, 17, 0, WHITE);
        if (i == ROW_SPEED) {
            Box t = track();
            float at = t.w * (float)(g_layout.speed - SPEED_LEAST) / (float)(SPEED_MOST - SPEED_LEAST);
            ui_box(t.x, t.y, t.w, t.h, 0xff0a1238u);
            ui_box(t.x, t.y, at, t.h, YELLOW);
            ui_box(t.x + at - 7, t.y - 10, 14, t.h + 20, WHITE);
            ui_text(b.x + b.w - 52, b.y, 42, b.h, value, 21, 1, YELLOW);
            continue;
        }
        ui_text(b.x + 172, b.y, 30, b.h, "<", 24, 1, DIM);
        ui_text(b.x + 206, b.y, b.w - 246, b.h, value, 19, 1, YELLOW);
        ui_text(b.x + b.w - 40, b.y, 30, b.h, ">", 24, 1, DIM);
    }
    if (g_options) {
        ui_box(488, TOP, 448, 250, 0xff14205au);
        ui_text(508, TOP + 10, 408, 230, about(g_row), 20, 0, WHITE);
    }
    ui_text(500, 0, 436, 46, g_row == ROW_SPEED ? "Left and right: slower, faster   Circle done" : "X next   Square previous   Circle done", 15, 2, DIM);
}
