// See controls_screen.h. Two pages: what the sticks and buttons do, and everything about hints and touch. Painted by menu.c.
#include "controls_screen.h"
#include "backups_screen.h"
#include "menu.h"
#include "menus.h"
#include "reader.h"
#include "ui.h"
#include "../audio/java_audio.h"
#include "../core/log.h"
#include "../game/controls.h"
#include "../game/game.h"
#include "../game/scene.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- the two pages --------------------------------------------------------------------------------------------------------------------
enum { DONE = 1, STANDARD, HOW_TO, OTHER, SPEED, BACK, PAGE, HEADS, HINTS, SEE, DRAW, TOUCHES, ARROWS, SIDE, STORE, STAY, DIRS, BUTTONS = DIRS + DIR_COUNT };
#define LEFT 48.0f
#define RIGHT 492.0f
#define VALUE_W 250.0f
#define ROW_H 42.0f
#define ROW_Y(i) (70.0f + (float)(i) * 46.0f)
#define SMALL 20.0f
static Item row(float x, int i, ItemKind kind, int id, const char *label) { return (Item){ .kind = kind, .id = id, .x = x + 428 - VALUE_W - 4, .y = ROW_Y(i), .w = VALUE_W, .h = ROW_H, .label = label, .label_x = x, .size = SMALL }; }
static int bottom(Item *to, const char *other) {
    static const char *const words[4] = { "STANDARD", "HOW TO PLAY", NULL, "DONE" };
    static const int ids[4] = { STANDARD, HOW_TO, OTHER, DONE };
    for (int i = 0; i < 4; i++) to[i] = (Item){ .kind = ITEM_BUTTON, .id = ids[i], .x = 44 + (float)i * 219, .y = 458, .w = 213, .h = 56, .text = words[i] ? words[i] : other, .size = 23, .color = i == 3 ? SKIN_GREEN : SKIN_BLUE };
    return 4;
}
static int buttons_items(Item *to) {
    static const int dirs[DIR_COUNT] = { UI_LSTICK, UI_RSTICK, UI_DPAD };
    static const char *const back[] = { "WALKING", "AT ONCE" };
    static char speed[4];
    int n = 0, b = 0;
    (void)dirs;
    for (int i = 0; i < DIR_COUNT; i++) { to[n] = row(LEFT, i, ITEM_VALUE, DIRS + i, layout_dir_name(i)); to[n++].text = layout_move_text(g_layout.dir[i]); }
    snprintf(speed, sizeof speed, "%d", g_layout.speed);
    to[n] = row(LEFT, 3, ITEM_SLIDER, SPEED, "STICK SPEED"); to[n].x += 14; to[n].w = VALUE_W - 66; to[n].marks = SPEED_MOST - SPEED_LEAST; to[n].text = speed; to[n++].at = (float)(g_layout.speed - SPEED_LEAST) / (SPEED_MOST - SPEED_LEAST);
    to[n] = row(LEFT, 4, ITEM_PARTS, BACK, "CAMERA BACK"); to[n].names = back; to[n].parts = 2; to[n++].on = g_layout.back;
    while (b < PAD_BUTTONS && g_layout.button[b] != ACT_ITEM_OPEN) b++;
    to[n] = row(LEFT, 5, ITEM_VALUE, PAGE, "HOLD"); to[n].sign = b < PAD_BUTTONS ? 1 + b : 0; to[n++].text = layout_page_text(g_layout.page);
    to[n] = row(LEFT, 6, ITEM_VALUE, HEADS, "HOLD L / R"); to[n++].text = layout_heads_text(g_layout.heads);
    for (int i = 0; i < PAD_BUTTONS; i++) { to[n] = row(RIGHT, i, ITEM_VALUE, BUTTONS + i, NULL); to[n].label_x = RIGHT + 4; to[n].sign = 1 + i; to[n++].text = layout_action_text(g_layout.button[i]); }
    return n + bottom(to + n, "OPTIONS");
}
static void *defaults(void) { static void *c; if (!c) c = objc_class("NSUserDefaults"); return c ? SEND(c, "standardUserDefaults") : NULL; }
static bool kept(const char *key) { void *k = objc_text(key), *d = defaults(); const bool is = d && YES(d, "boolForKey:", k); SEND(k, "release"); return is; }
static void keep(const char *key, bool is) { void *k = objc_text(key), *d = defaults(); if (d) SEND(d, "setBool:forKey:", is, k); SEND(k, "release"); }
static void *arrows(void) { void *w = controls_world(), *ui = w ? SEND(w, "uiManager") : NULL; return ui ? SEND(ui, "dpad") : NULL; }
static bool side(void) { void *a = arrows(); return a ? YES(a, "rightSide") : kept("dpadRightSide"); }
static int options_items(Item *to) {
    static const char *const hints[] = { "ON", "AUTO", "OFF" }, *const draw[] = { "GOLD", "ALL" }, *const shown[] = { "AUTO", "ON", "OFF" }, *const sides[] = { "LEFT", "RIGHT" }, *const store[] = { "ALL", "SAME ITEMS" };
    int n = 0;
    to[n] = row(LEFT, 0, ITEM_PARTS, HINTS, "BUTTON HINTS"); to[n].names = hints; to[n].parts = 3; to[n++].on = g_layout.hints;
    to[n] = row(LEFT, 1, ITEM_VALUE, SEE, "TRANSPARENCY"); to[n++].text = layout_see_text(g_layout.see);
    to[n] = row(LEFT, 2, ITEM_PARTS, DRAW, "BASKETS, L / R"); to[n].names = draw; to[n].parts = 2; to[n++].on = g_layout.draw;
    to[n] = row(LEFT, 3, ITEM_PARTS, STORE, "STORE ALL"); to[n].names = store; to[n].parts = 2; to[n++].on = g_layout.store;
    to[n] = row(LEFT, 4, ITEM_SWITCH, TOUCHES, "TOUCH BUTTONS"); to[n].x += VALUE_W - 2 * ROW_H; to[n].w = 2 * ROW_H; to[n++].on = g_layout.touches == TOUCHES_ON;
    to[n] = row(RIGHT, 1, ITEM_PARTS, ARROWS, "SCREEN D-PAD"); to[n].names = shown; to[n].parts = 3; to[n++].on = g_layout.arrows;
    to[n] = row(RIGHT, 2, ITEM_PARTS, SIDE, "D-PAD SIDE"); to[n].names = sides; to[n].parts = 2; to[n++].on = side();
    to[n] = row(RIGHT, 4, ITEM_SWITCH, STAY, "CAMERA STAYS"); to[n].x += VALUE_W - 2 * ROW_H; to[n].w = 2 * ROW_H; to[n++].on = g_layout.stay;
    return n + bottom(to + n, "BUTTONS");
}
static const char *about(int id) {
    switch (id) {
    case HINTS: return "THE LINE AT THE BOTTOM THAT SAYS WHAT EACH BUTTON DOES. AUTO: IT GOES AWAY AFTER A MOMENT, AND COMES BACK WHEN SOMETHING CHANGES.";
    case SEE: return "HOW WELL YOU SEE THE WORLD THROUGH THE BUTTON HINTS. BACKGROUND: THE SIGNS AND WORDS STAY WHITE.";
    case DRAW: return "WHAT L AND R TAKE OUT OF A BASKET. GOLD: ONLY WHAT IS IN THE GOLD SLOT BESIDE IT. ALL: EVERY SLOT.";
    case STORE: return "WHAT STORE ALL PUTS INTO A CHEST OUT OF YOUR BASKETS. SAME ITEMS: ONLY WHAT THE CHEST ALREADY HAS SOME OF.";
    case TOUCHES: return "EXTRA BUTTONS FOR PLAYING WITH TOUCH ONLY: SAVE & QUIT, STORE ALL, THROW AWAY.";
    case ARROWS: return "THE BIG ARROWS FOR WALKING BY TOUCH. AUTO SHOWS THEM ONLY AFTER YOU TOUCH THE SCREEN. OFF: NEVER.";
    case STAY: return "WHEN YOU LOOKED AWAY FROM HIM, THE CAMERA STAYS THERE: ALSO WHEN HE GOES TO BED, CRAFTS OR WORKS. WALK WITH THE STICK, AND IT IS BACK WITH HIM.";
    case SIDE: return "WHERE THOSE ARROWS ARE.";
    default: return "CHOOSE SOMETHING TO READ WHAT IT DOES.";
    }
}
static void options_paint(bool over) {
    if (!over) return;
    skin_text(RIGHT + 212, ROW_Y(0) + 22, "FROM THE GAME", SMALL, 1, SKIN_YELLOW);
    skin_lines(480, 368, 780, about(menu_selected()), 18, 25, 1, SKIN_WHITE, true);
}
static void change(int id, int step);
static void other_page(int step);
static const Menu g_page_buttons = { .title = "PAUSED - CONTROLS", .x = 28, .w = 904, .items = buttons_items, .act = change, .columns = true, .turn = other_page, .first = DIRS };
static const Menu g_page_options = { .title = "PAUSED - CONTROLS", .x = 28, .w = 904, .items = options_items, .act = change, .paint = options_paint, .columns = true, .turn = other_page, .first = HINTS };
static void other_page(int step) {
    (void)step;
    const bool was = menu_now() == &g_page_options;
    const int at = menu_selected();
    menu_back();
    menu_show(was ? &g_page_buttons : &g_page_options);
    if (at <= OTHER) menu_select(at);
}
static void info_show(void);
static void turn(uint8_t *v, int step, int n) { *v = (uint8_t)(step >= STEP_PART ? step - STEP_PART : (*v + step + n) % n); }
static void arrows_told(void) {                  // the game has a switch of its own for them, which its menu no longer shows
    void *w = controls_world();
    if (w) SEND(w, "setDpadDirectControlDisabled:", g_layout.arrows == ARROWS_HIDDEN); else keep("dpadDirectControlDisabled", g_layout.arrows == ARROWS_HIDDEN);
}
static void change(int id, int step) {
    if (id == DONE) { menu_back(); return; }
    if (id == HOW_TO) { info_show(); return; }
    if (id == OTHER) { other_page(1); return; }
    if (id == STANDARD) {                        // what is not on these pages stays
        const Layout was = g_layout;
        layout_default();
        g_layout.loud = was.loud; g_layout.picture = was.picture; g_layout.graphics = was.graphics; g_layout.shine = was.shine; g_layout.glow = was.glow; g_layout.clouds = was.clouds; g_layout.edges = was.edges; g_layout.rest = was.rest; g_layout.fps = was.fps; g_layout.battery = was.battery; g_layout.nohud = was.nohud; g_layout.film = was.film;
        g_layout.crystals = was.crystals;
        arrows_told();
    }
    else if (id >= BUTTONS) turn(&g_layout.button[id - BUTTONS], step, ACT_COUNT);
    else if (id >= DIRS) turn(&g_layout.dir[id - DIRS], step, MOVE_COUNT);
    else if (id == SPEED) g_layout.speed = (uint8_t)(SPEED_LEAST + (int)lroundf((float)(step - STEP_SLIDE) / 1000 * (SPEED_MOST - SPEED_LEAST)));
    else if (id == BACK) turn(&g_layout.back, step, BACK_COUNT);
    else if (id == PAGE) turn(&g_layout.page, step, PAGE_COUNT);
    else if (id == HEADS) turn(&g_layout.heads, step, HEADS_COUNT);
    else if (id == HINTS) turn(&g_layout.hints, step, HINTS_COUNT);
    else if (id == SEE) turn(&g_layout.see, step, SEE_COUNT);
    else if (id == DRAW) turn(&g_layout.draw, step, DRAW_COUNT);
    else if (id == STORE) turn(&g_layout.store, step, STORE_COUNT);
    else if (id == STAY) g_layout.stay = !g_layout.stay;
    else if (id == TOUCHES) turn(&g_layout.touches, 1, TOUCHES_COUNT);
    else if (id == ARROWS) { turn(&g_layout.arrows, step, ARROWS_COUNT); arrows_told(); }
    else if (id == SIDE) { void *a = arrows(); const bool r = step == STEP_PART + 1; if (a) SEND(a, "setRightSide:", r); keep("dpadRightSide", r); }
    layout_save();
}
void menus_controls(void) { menu_show(&g_page_buttons); }

// ---- the info: what the buttons do, in words -------------------------------------------------------------------------------
#define PAGES 8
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
        for (int i = 0, all = n; i < all; i++) { if (!i) n = 0; if (l[i].sign[0]) l[n++] = l[i]; }        // what no button is set to is left out
        break;
    case 1:
        *title = "YOUR CHARACTERS";
        if (g_layout.page == PAGE_HOLD && sign_of(ACT_ITEM_OPEN)) SAY("Hold it: the player menu. There he can sleep, you see his needs, change his name or get a workbench. The ring fills up while you hold.", 2, sign_of(ACT_ITEM_OPEN));
        if (g_layout.heads == HEADS_HOLD || g_layout.heads == HEADS_BOTH) SAY("Hold one of them: go to your previous or next Blockhead.", 1, sign_of(ACT_ITEM_PREV), sign_of(ACT_ITEM_NEXT));
        if (g_layout.heads == HEADS_ON_PAGE || g_layout.heads == HEADS_BOTH) SAY("In the player menu: your previous or next Blockhead.", 1, S(PAD_L), S(PAD_R));
        SAY("Close the player menu", 1, S(PAD_CIRCLE));
        SAY("Another way: open the inventory, press L, choose one with X. X again: the player menu.", 1, 0);
        SAY("PLAYING WITH TOUCH ONLY", 1, 0);
        SAY("Tap a square to walk there, dig it or place something. Tap his picture on the left for the player menu.", 2, 0);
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
        SAY("Creative mode is an option of each world: Options, Cheats. The inventory button then opens a chest with every item.", 2, sign_of(ACT_ITEM_OPEN));
        SAY("In that chest: take one.", 1, S(PAD_CROSS));
        SAY("A full stack, straight to your own bar on the right.", 1, S(PAD_TRIANGLE));
        SAY("The next kind: blocks, workbenches, tools, food and so on.", 1, S(PAD_L), S(PAD_R));
        SAY("Search: type a part of a name, such as BRICK.", 1, S(PAD_SELECT));
        SAY("To your own things beside it and back. Or just walk over with the D-pad.", 1, S(PAD_SQUARE));
        SAY("Too much of something? Take it with X, go over to the chest with it and press X again. It is gone then.", 2, S(PAD_CROSS));
        SAY("Playing with touch: tap the hand to open it, and tap the hand again to close everything.", 1, 0);
        SAY("Backups: in the menu every world has a BACKUP button. Make one there, or go back to one. How the world is now is saved first, so nothing is lost.", 2, 0);
        SAY("Time: your Blockheads go on sleeping and working while the game is closed or the Vita sleeps, for up to a day. When you come back you read what they did.", 2, 0);
        break;
    case 6:
        *title = "FILMING, TIME AND WEATHER";
        SAY("Hold SELECT and press START: everything on the screen is hidden, or comes back. The same as NO HUD in the video options.", 2, S(PAD_SELECT), S(PAD_START));
        SAY("Hold SELECT and press Triangle: the film camera. It goes slowly and evenly, and stays where you leave it.", 2, S(PAD_SELECT), S(PAD_TRIANGLE));
        SAY("With no HUD a tap in the top left corner still pauses.", 1, 0);
        SAY("Options, Cheats, Time & weather: choose morning, noon, evening or night, and clear, rain or heavy rain. LOCK keeps it like that in this world.", 2, 0);
        SAY("Time-lapse: a whole day in 20 seconds. Only the light changes, so nothing grows faster.", 1, 0);
        break;
    case 7:
        *title = "CREDITS";
        SAY("The Blockheads: David Frampton, Majic Jungle Software. For Android: Noodlecake Studios.", 2, 0);
        SAY("Creator of the PS Vita port: Thousandsum4452, with a lot of help from AI.", 1, 0);
        SAY("Artist: Clammy_VI", 1, 0);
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
        SAY("8. Tired? Hold the inventory button: he can sleep in the player menu.", 1, 0);
        break;
    }
    return n;
}
static int g_page;
enum { P_BACK = 1, P_LAST, P_NEXT };
static int info_items(Item *to) {
    static const char *const words[3] = { "<- PAGE", "BACK", "PAGE ->" };
    static const int ids[3] = { P_LAST, P_BACK, P_NEXT };
    for (int i = 0; i < 3; i++) to[i] = (Item){ .kind = ITEM_BUTTON, .id = ids[i], .x = 44 + (float)i * 292, .y = 466, .w = 286, .h = 50, .text = words[i], .size = 23, .color = i == 1 ? SKIN_GREEN : SKIN_BLUE };
    return 3;
}
static void info_turn(int step) { g_page = (g_page + step + PAGES) % PAGES; ui_changed(); }
static void info_act(int id, int step) { (void)step; if (id == P_BACK) menu_back(); else info_turn(id == P_NEXT ? 1 : -1); }
static void info_paint(bool over) {
    Line l[16];
    const char *title;
    char head[64];
    if (over) return;
    const int n = page_lines(g_page, &title, l);
    snprintf(head, sizeof head, "%s  %d / %d", title, g_page + 1, PAGES);
    skin_window(28, 15, 904, 514, head);
    float room = 394, all = 0;
    int rows[16];
    for (int i = 0; i < n; i++) { rows[i] = skin_lines(0, 0, l[i].sign[0] ? 700 : 856, l[i].text, 17, 21, 0, 0, false); all += (float)rows[i] * 21; }
    float gap = n ? (room - all) / (float)n : 0, y = 66;
    if (gap > 20) gap = 20;
    for (int i = 0; i < n; i++) {
        const float h = (float)rows[i] * 21 + gap;
        float x = 48;
        const bool alone_ = !l[i].sign[0];
        for (int k = 0; k < 4 && l[i].sign[k]; k++) x += skin_sign(l[i].sign[k] - 1, x, y + (h - 28) / 2, 28) + 6;
        skin_lines(alone_ ? 48 : 206, y + gap / 2 + 10, alone_ ? 856 : 700, l[i].text, 17, 21, 0, alone_ && g_page < 4 ? SKIN_YELLOW : SKIN_WHITE, true);
        y += h;
    }
}
static const Menu g_info = { .items = info_items, .act = info_act, .paint = info_paint, .columns = true, .turn = info_turn, .first = P_NEXT };
static void info_show(void) { g_page = 0; menu_show(&g_info); }

// ---- everything of ours that lies over the game --------------------------------------------------------------------------------------------
void controls_screen_show(void) { menus_controls(); }
bool controls_screen_open(void) { return menu_open() || reader_open(); }                   // the help pages (reader.c) are shown the same way
void controls_screen_buttons(uint32_t pressed, uint32_t held, float dt) { if (menu_open()) menu_buttons(pressed, held, dt); else if (reader_open()) reader_buttons(pressed, held, dt); }
void controls_screen_touch(int kind, float x, float y) { if (menu_open()) menu_touch(kind, x, y); else if (reader_open()) reader_touch(kind, x, y); }
void controls_screen_paint(void) { if (menu_open()) menu_paint(); else if (reader_open()) reader_paint(); }
