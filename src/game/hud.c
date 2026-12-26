// See hud.h. Main thread only.
#include "hud.h"
#include "camera.h"
#include "spots.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include "../ui/ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIELDS(F) F(World, startPortalPos) F(World, worldWidthMacro)
FIELDS(DECLARE_FIELD)
static bool g_playing, g_right = true;           // right: his slots are at the right side of the screen
static uint64_t g_said_until, g_marker_until;
static char g_said[64], g_info[96];
static float g_fps;
bool g_hud_save;

bool hud_hidden(void) { return g_layout.nohud && g_playing; }
void hud_say(const char *text) { snprintf(g_said, sizeof g_said, "%s", text); g_said_until = plat_ms() + 2000; }
const char *hud_words(void) { return plat_ms() < g_said_until ? g_said : NULL; }
void hud_marker(int x, int y, bool used) {
    static int was_x, was_y;
    if (x != was_x || y != was_y || used) g_marker_until = plat_ms() + 1200;
    was_x = x; was_y = y;
}
bool hud_marker_hidden(void) { return hud_hidden() && plat_ms() > g_marker_until; }

// Select does its own work when it is let go, unless it was held for one of these.
static bool waits(int action) { return action != ACT_USE && action != ACT_ITEM_OPEN && action != ACT_ITEM_PREV && action != ACT_ITEM_NEXT; }
void hud_buttons(Scene *s) {
    static bool held, spent, start;              // start: the HUD changes when Start is let go, because both held for longer closes the game
    static float since;
    const uint32_t me = 1u << PAD_SELECT;
    if (!waits(g_layout.button[PAD_SELECT])) return;
    if ((s->down & me) && g_playing) { held = true; spent = false; s->down &= ~me; }
    if (start && (since += s->dt) > 1) start = false;
    if (start && !(s->pad.held >> PAD_START & 1)) {
        start = false;
        g_layout.nohud = !g_layout.nohud; layout_save(); if (!g_layout.nohud) hud_say("The buttons are back"); LOGI("hud", "no HUD: %s", g_layout.nohud ? "on" : "off");
    }
    if (!held) return;
    if (s->ui && PRESSED(s, PAD_START)) { spent = start = true; since = 0; s->down &= ~(1u << PAD_START); }
    if (s->ui && PRESSED(s, PAD_TRIANGLE)) { spent = true; s->down &= ~(1u << PAD_TRIANGLE); g_layout.film = !g_layout.film; layout_save(); hud_say(g_layout.film ? "Film camera on" : "Film camera off"); if (!g_layout.film && s->head) camera_home(s); }
    if (s->pad.held & me) return;
    held = false;
    if (!spent && g_playing) s->down |= me;                                // let go in a window that opened meanwhile: there it would mean something else
}

bool hud_took(TouchKind kind, TouchPoint p) {
    static int finger = -1;
    if (kind == TOUCH_DOWN) {
        const float x = g_right ? p.x : 960 - p.x;                         // as if his slots were at the right
        const bool on_it = hud_hidden() && !(p.x < 66 && p.y < 68) && ((p.x < 260 && p.y < 68) || x > 894 || (x < 66 && p.y > 220));
        if (on_it) finger = p.id;
        return on_it;
    }
    if (p.id != finger) return false;
    if (kind == TOUCH_UP || kind == TOUCH_CANCEL) finger = -1;
    return true;
}

// ---- the small line at the top ------------------------------------------------------------------------------------------------------
static void info(const Scene *s) {
    static uint64_t next;
    static int pictures;
    static uint64_t since;
    pictures++;
    const uint64_t now = plat_ms();
    if (now - since >= 1000) { g_fps = since ? (float)pictures * 1000 / (float)(now - since) : 0; since = now; pictures = 0; next = 0; }
    if (now < next) return;
    next = now + 250;
    char t[96] = "";
    size_t n = 0;
    const int what = g_layout.info;
#define ADD(...) n += (size_t)snprintf(t + n, n < sizeof t ? sizeof t - n : 0, __VA_ARGS__)
    if (what == INFO_CLOCK || what == INFO_ALL) {
        const int64_t m = (plat_realtime_us() / 1000000 + plat_utc_offset_s()) / 60 % 1440;
        ADD("%02d:%02d  battery %d%%", (int)(m / 60), (int)(m % 60), plat_battery());
    }
    if ((what == INFO_PLACE || what == INFO_ALL) && s->wui && s->head) {
        Square at = { 0, 0 };
        g_send_square(&at, s->world, SEL("activeBlockheadPos"));
        const int *portal = &AT(int, s->world, World_startPortalPos), w = AT(int, s->world, World_worldWidthMacro) * 32;
        int way = portal[0] - at.x;              // the short way round
        if (w > 0) { way = (way % w + w) % w; if (way > w / 2) way -= w; }
        ADD("%sx %d  height %d", n ? "   " : "", at.x, at.y - 512);
        if (w > 0 && portal[1] > 0) ADD(way ? "   portal %d %s" : "   portal here", abs(way), way < 0 ? "left" : "right");
    }
    if (what == INFO_FPS || what == INFO_ALL) ADD("%s%.0f fps", n ? "   " : "", (double)g_fps);
    if (n >= sizeof t) return;
    memcpy(g_info, t, sizeof g_info);
}
void hud_tick(const Scene *s, bool playing) {
    static float quiet;
    static int told = 100;
    g_playing = playing;
    if (s->ui) g_right = YES(s->ui, "inventoryIsOnRightOfScreen");
    if (g_layout.info) info(s); else g_info[0] = 0;
    if ((quiet += s->dt) < 20) return;           // the battery, now and then
    quiet = 0;
    const int left = plat_battery();
    if (plat_charging() || left > 12) { told = 100; return; }
    const int step = left <= 5 ? 5 : 10;
    if (s->ui && step < told && left > 0) {
        told = step;
        g_hud_save = true;
        LOGI("hud", "battery %d%%: saving", left);
        if (hud_hidden()) return;                // no words in the middle of a film
        char t[64];
        snprintf(t, sizeof t, "Battery %d%%: your world is being saved", left);
        hud_say(t);
        g_said_until += 3000;
    }
}

#define INFO_W 640
#define INFO_H 24
void hud_draw(void) {
    static uint32_t px[INFO_W * INFO_H];
    static char shown[96];
    if (!g_info[0] || !g_playing || hud_hidden()) return;
    bool changed = false;
    if (strcmp(shown, g_info)) {
        const float w = ui_text_width(g_info, 16) + 20;
        memcpy(shown, g_info, sizeof shown);
        memset(px, 0, sizeof px);
        ui_paint_on(px, INFO_W, INFO_H);
        ui_box((INFO_W - w) / 2, 0, w, INFO_H, 0x900a1230u);
        ui_text(0, 0, INFO_W, INFO_H, g_info, 16, 1, 0xffffffffu);
        ui_paint_on(NULL, 0, 0);
        changed = true;
    }
    overlay_picture(OVERLAY_INFO, px, INFO_W, INFO_H, (960 - INFO_W) / 2, 2, 1, changed);
}

static void (*g_back_items)(void *, void *, uint32_t, int);
static void back_items(void *self, void *cmd, uint32_t dt, int paused) { if (!hud_hidden()) g_back_items(self, cmd, dt, paused); }                 // -[WorldUI renderBackgroundItems:paused:]
void hud_setup(uintptr_t app) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    g_spots_hide = hud_hidden;
    if (missing) LOGW("hud", "%d fields not found", missing);
    if (*(const uint32_t *)(app + 0xce90f8) >> 16 != 0xe92d) { LOGW("hud", "not the code expected; names stay on the screen"); return; }
    *(void **)&g_back_items = so_hook_arm_keep(app + 0xce90f8, (void *)back_items);
}
