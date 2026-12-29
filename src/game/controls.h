#pragma once
// The Vita's sticks and buttons for the game (controls.c), and the player's own layout of them (controls_layout.c), with a few
// other things he can choose on the same screen.
// In a world: one stick or the D-pad walks, another moves a square marker, a button uses the held item on the marked square.
// All of it goes through the game's own functions, the ones its on-screen arrows, its inventory and a tap use.
#include <stdbool.h>
#include <stdint.h>

// ---- what the console has -----------------------------------------------------------------------------------------
enum { PAD_CROSS, PAD_CIRCLE, PAD_SQUARE, PAD_TRIANGLE, PAD_L, PAD_R, PAD_START, PAD_SELECT, PAD_BUTTONS,      // the buttons that can be given an action
       PAD_UP = PAD_BUTTONS, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_COUNT };
enum { DIR_LSTICK, DIR_RSTICK, DIR_DPAD, DIR_COUNT };
typedef struct { uint32_t held; float lx, ly, rx, ry; } PadState;         // held: bit per PAD_...; sticks -1..1, up is +
void controls_pad(const PadState *p);            // from the platform's input loop, any thread, about 60 times a second
bool controls_ready(void);                       // false: this version of the game is not known; only touch works

// ---- the layout ------------------------------------------------------------------------------------------------------
typedef enum { ACT_NONE, ACT_USE, ACT_CANCEL, ACT_ITEM_PREV, ACT_ITEM_NEXT, ACT_ITEM_OPEN, ACT_ITEM_USE, ACT_PAUSE, ACT_ZOOM, ACT_HOME, ACT_NEXT_HEAD, ACT_HEAD_PAGE, ACT_COUNT } Action;
typedef enum { MOVE_NONE, MOVE_WALK, MOVE_MARK, MOVE_CAMERA, MOVE_COUNT } Move;
typedef enum { BACK_WALK, BACK_ONCE, BACK_COUNT } CameraBack;                // when the camera returns to him: when he walks, or as soon as the stick is let go
enum { SPEED_LEAST = 1, SPEED_MIDDLE = 5, SPEED_MOST = 10 };                 // how fast a stick moves the camera and the marker
typedef enum { HINTS_ON, HINTS_AUTO, HINTS_OFF, HINTS_COUNT } Hints;          // the line that tells what the buttons do; auto: it goes when nothing in it changed for a while
typedef enum { SEE_ALL, SEE_MUCH, SEE_BACK, SEE_NOT, SEE_COUNT } See;         // what is see-through of that line: all of it, all of it and more so, only the blue behind it, nothing
typedef enum { LOUD_NORMAL, LOUD_LOUD, LOUD_LOUDER, LOUD_COUNT } Loud;
typedef enum { ARROWS_AUTO, ARROWS_SHOWN, ARROWS_HIDDEN, ARROWS_COUNT } Arrows;                               // the game's on-screen arrows
typedef enum { PICTURE_AUTO, PICTURE_SHARP, PICTURE_FASTER, PICTURE_FASTEST, PICTURE_COUNT } PictureSize;                  // its size (main_vita.c)
typedef enum { CRYSTALS_FREE, CRYSTALS_SHOP, CRYSTALS_COUNT } Crystals;       // the crystal shop: its packs for nothing, or as it was (shop.c)
typedef enum { PAGE_HOLD, PAGE_OFF, PAGE_COUNT } PageHold;                     // holding the inventory's button: the page of the Blockhead himself
typedef enum { HEADS_HOLD, HEADS_ON_PAGE, HEADS_BOTH, HEADS_OFF, HEADS_COUNT } Heads;              // how L and R go to another Blockhead: held, or on that page
typedef enum { TOUCHES_ON, TOUCHES_OFF, TOUCHES_COUNT } Touches;              // our own buttons in the game's menus, for playing by touch alone (touch_buttons.c)
typedef enum { DRAW_GOLD, DRAW_ALL, DRAW_COUNT } Draw;                       // what L and R take out of a basket: the gold slot only, or everything one by one
typedef enum { REST_ONE, REST_FIVE, REST_NEVER, REST_COUNT } Rest;           // after how many minutes without a touch or a button the game pauses itself
typedef enum { FPS_AUTO, FPS_60, FPS_30, FPS_COUNT } Fps;
typedef enum { INFO_OFF, INFO_CLOCK, INFO_PLACE, INFO_FPS, INFO_ALL, INFO_COUNT } Info;            // a small line at the top (info.c)
typedef enum { TAB_OFF, TAB_CLOCK, TAB_BATTERY, TAB_BOTH, TAB_COUNT } Tab;                      // at the top of the player menu (hud.c)
typedef enum { STORE_ALL, STORE_SAME, STORE_COUNT } Store;                 // "store all": all that is in the baskets, or only what the chest already has some of
typedef struct { uint8_t button[PAD_BUTTONS], dir[DIR_COUNT], arrows, hints, loud, picture, crystals, page, heads, touches, back, speed, draw, rest, see, fps, battery, nohud, film, info, store, tab, graphics, shine, glow, clouds, edges, stay; } Layout;                       // graphics to edges: graphics.h; stay: the camera waits where he left it (camera.c)
extern Layout g_layout;
void layout_default(void);
void layout_first(int fps, bool battery);         // before layout_load(): from settings.txt
void layout_load(void);                          // <data folder>/controls.txt
void layout_save(void);
const char *layout_button_name(int i), *layout_dir_name(int i), *layout_action_text(int action), *layout_move_text(int move), *layout_arrows_text(int a), *layout_hints_text(int h), *layout_loud_text(int l), *layout_picture_text(int p), *layout_graphics_text(int g), *layout_crystals_text(int c), *layout_page_text(int p), *layout_heads_text(int h), *layout_touches_text(int t), *layout_back_text(int b), *layout_draw_text(int d), *layout_rest_text(int r), *layout_see_text(int s), *layout_fps_text(int f), *layout_info_text(int i), *layout_tab_text(int t);

// ---- on the game's main thread ------------------------------------------------------------------------------------------
void controls_setup(uintptr_t app);              // after linking: finds the game's fields, turns "View achievements" into "Controls"
void *controls_world(void);                       // the open world, or NULL; main thread
bool controls_in_world(void);                    // any thread
void controls_tick(void *view_controller);       // 60 times a second
void controls_draw(void);                        // the marker and the inventory's picker, over the game's picture
void controls_draw_over(void);                   // the selected button and the line of hints, over the pop-ups as well
void controls_touched(void);                     // a finger is in use: the marker goes, the arrows come back
