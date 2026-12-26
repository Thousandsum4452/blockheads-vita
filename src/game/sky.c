// See sky.h. Main thread only.
#include "sky.h"
#include "camera.h"
#include "../core/keep.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../platform/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DAY 900.0                                // seconds of the world's clock
#define FAST_S 20.0f
#define LENT_S 180.0f                            // how long a weather lasts that is not locked
#define FIELDS(F) F(World, saveID) F(World, worldTime) F(World, accurateTranslation)
FIELDS(DECLARE_FIELD)
static bool g_ok;
static void *g_world;
static char g_id[40];
typedef struct { bool lock, wet_lock; float at; int8_t wet; } Sky;         // at: the locked moment, in days after noon (0 to 1); wet: SKY_CLEAR ... or -1
static Sky g_sky = { .wet = -1 };
static bool g_fast;
static float g_lent, g_mix, g_noon, g_dt;        // seconds left of a lent weather; how much of it there is already; when it is noon where the view is
static int g_noon_x = 1 << 30;
static double g_was, g_shown;                    // the world's clock, and what it says while a picture is made
static bool g_moved;
static const float g_when[SKY_TIMES] = { 0.765f, 0, 0.235f, 0.5f };
static const float g_how[SKY_WEATHERS] = { -0.6f, 0.45f, 1.0f };

static float part(double d) { d -= floor(d); return (float)d; }
static double *clock_of(void *world) { return &AT(double, world, World_worldTime); }

// ---- the game's own answers: how light it is at x at that moment, how wet it is there --------------------------------------------
static uint32_t (*g_light)(void *, void *, uint32_t, uint32_t, uint32_t, uint32_t), (*g_wet)(void *, void *, int, int, uint32_t, uint32_t, int);
// x goes over as a float. Until 0.11.1 it went as a whole number, whose bits are a float of nearly 0: noon was always that of the place 0, and
// a locked morning was night on the other side of the world.
static float light_at(int x, double t) { uint32_t w[2], place; const float at = (float)x; memcpy(w, &t, 8); memcpy(&place, &at, 4); uint32_t r = g_light(g_world, SEL("getDayNightFractionForX:atWorldTime:"), place, 0, w[0], w[1]); float f; memcpy(&f, &r, 4); return f; }
static bool held(void) { return g_ok && g_world && (g_sky.lock || g_fast); }
static double held_at(double t) { return floor(t / DAY) * DAY + DAY * (double)part(g_noon + g_sky.at); }
static void find_noon(int x) {                   // the middle of what is light. The sun goes round the world: at another x it is another time
    double day = floor(*clock_of(g_world) / DAY) * DAY;
    float a = 0, b = 0;
    if (g_moved) day = floor(g_was / DAY) * DAY;
    for (int i = 0; i < 24; i++) { const float f = light_at(x, day + DAY * i / 24), at = (float)i * 6.2831853f / 24; a += f * cosf(at); b += f * sinf(at); }
    g_noon = part(atan2f(b, a) / 6.2831853f);
    g_noon_x = x;
    LOGD("sky", "at %d it is noon at %.3f of the day", x, (double)g_noon);
}
static float now_at(void) { return part(*clock_of(g_world) / DAY - g_noon); }                 // of the real clock
// A locked time has one light in the whole world, that of its middle. The game's own answer depends on the place: near the poles of this round world it
// is dark all day in winter, so a locked morning was night there however well noon was known.
static float held_light(void) { return 0.25f + 0.25f * cosf(g_sky.at * 6.2831853f); }
static uint32_t light(void *self, void *cmd, uint32_t x, uint32_t pad, uint32_t lo, uint32_t hi) {     // -[World getDayNightFractionForX:atWorldTime:]
    if (held() && self == g_world) { const float f = held_light(); uint32_t r; memcpy(&r, &f, 4); return r; }
    return g_light(self, cmd, x, pad, lo, hi);
}
static uint32_t wet(void *self, void *cmd, int x, int y, uint32_t lo, uint32_t hi, int sand) {                             // -[World getWeatherFractionForPos:atWorldTime:ignoreSandFraction:]
    if (g_moved && self == g_world) {            // the clouds go by the real clock
        uint32_t w[2] = { lo, hi };
        double t;
        memcpy(&t, w, 8);
        t += g_was - g_shown;
        memcpy(w, &t, 8);
        lo = w[0]; hi = w[1];
    }
    uint32_t r = g_wet(self, cmd, x, y, lo, hi, sand);
    if (g_mix > 0 && g_sky.wet >= 0 && self == g_world) { float f; memcpy(&f, &r, 4); f += (g_how[g_sky.wet] - f) * g_mix; memcpy(&r, &f, 4); }
    return r;
}
// Before a picture is made the clock is set to the locked moment, and right after it back (sky_picture_done).
void *g_sky_go_on;                               // the rest of -[World preRenderUpdate:fastSlowDT:cameraZ:projectionMatrix:]; its numbers and its matrix stay where they are
__attribute__((used)) void sky_before(void *world) {
    if (!held() || world != g_world || g_moved) return;
    double *t = clock_of(world);
    if (g_fast) g_sky.at = part(g_sky.at + g_dt / FAST_S);
    g_was = *t;
    g_shown = held_at(*t);
    *t = g_shown;
    g_moved = true;
}
extern void sky_before_picture(void);            // patches.S: sky_before(), and on with the rest
void sky_picture_done(void) {
    if (!g_moved) return;
    g_moved = false;
    if (!g_world) return;
    double *t = clock_of(g_world);
    *t = *t == g_shown ? g_was : *t + g_was - g_shown;
}

void sky_forget(void *world) { if (world == g_world) { sky_picture_done(); g_world = NULL; } }

// ---- kept for each world -----------------------------------------------------------------------------------------------------------
#define MOST 60
static struct { char id[33]; Sky sky; } g_list[MOST];
static int g_n = -1;
static void path_of(char *to, size_t n) { snprintf(to, n, "%s/sky.txt", plat_data_dir()); }
static void read_all(void) {
    char path[256], line[160], id[40], w[16];
    if (g_n >= 0) return;
    g_n = 0;
    path_of(path, sizeof path);
    FILE *f = fopen(path, "rb");
    while (f && g_n < MOST && fgets(line, sizeof line, f)) {
        int at = -1;
        if (sscanf(line, "%32[0-9a-f] time=%d weather=%15[a-z]", id, &at, w) != 3 || strlen(id) != 32) continue;
        strcpy(g_list[g_n].id, id);
        g_list[g_n++].sky = (Sky){ .lock = at >= 0, .at = at >= 0 ? (float)(at % 1000) / 1000 : 0, .wet = (int8_t)(w[0] == 'c' ? SKY_CLEAR : w[0] == 'r' ? SKY_RAIN : w[0] == 'h' ? SKY_STORM : -1), .wet_lock = w[0] != 'n' };
    }
    if (f) fclose(f);
}
static void keep(void) {
    static char t[MOST * 80 + 200];
    char path[256];
    int i = 0;
    size_t n = 0;
    if (strlen(g_id) != 32) return;
    while (i < g_n && strcmp(g_list[i].id, g_id)) i++;
    if (i == MOST) i = 0;
    if (i == g_n) g_n++;
    strcpy(g_list[i].id, g_id);
    g_list[i].sky = g_sky;
    n += (size_t)snprintf(t + n, sizeof t - n, "# Worlds with a locked time of day or weather. Easier to change in the game: Options, Cheats, Time & weather.\r\n");
    static const char *const words[] = { "clear", "rain", "heavy" };
    for (i = 0; i < g_n && n < sizeof t - 90; i++) {
        const Sky *s = &g_list[i].sky;
        if (!s->lock && !s->wet_lock) continue;
        n += (size_t)snprintf(t + n, sizeof t - n, "%s time=%d weather=%s\r\n", g_list[i].id, s->lock ? (int)lroundf(s->at * 1000) % 1000 : -1, s->wet_lock && s->wet >= 0 ? words[s->wet] : "none");
    }
    path_of(path, sizeof path);
    keep_text(path, t);
}
void sky_tick(const Scene *s) {
    if (!g_ok) return;
    g_dt = s->dt;
    if ((s->ui ? s->world : NULL) != g_world) {
        g_world = s->ui ? s->world : NULL;
        g_moved = g_fast = false;
        g_mix = g_lent = 0;
        g_noon_x = 1 << 30;
        g_sky = (Sky){ .wet = -1 };
        g_id[0] = 0;
        if (g_world) {
            read_all();
            text_of(AT(void *, g_world, World_saveID), g_id, sizeof g_id);
            for (int i = 0; i < g_n; i++) if (!strcmp(g_list[i].id, g_id)) g_sky = g_list[i].sky;
            if (g_sky.wet_lock) g_mix = 1;
            if (g_sky.lock || g_sky.wet_lock) LOGI("sky", "time %s, weather %s in this world", g_sky.lock ? "locked" : "free", g_sky.wet_lock ? "locked" : "free");
        }
    }
    if (!g_world) return;
    const int x = (int)floorf((&AT(float, g_world, World_accurateTranslation))[0]);
    if (abs(x - g_noon_x) >= 8) find_noon(x);
    if (g_sky.wet_lock) g_mix = fminf(1, g_mix + s->dt / 6);
    else if (g_lent > 0) { g_lent -= s->dt; g_mix = fminf(1, g_mix + s->dt / 6); }
    else if (g_mix > 0 && (g_mix -= s->dt / 20) <= 0) { g_mix = 0; g_sky.wet = -1; }
}
bool sky_ready(void) { return g_ok && g_world; }
static float shown_at(void) { return !g_world ? 0 : g_sky.lock || g_fast ? g_sky.at : now_at(); }
int sky_minutes(void) { return (int)(part(shown_at() + 0.5f) * 1440) % 1440; }
int sky_time(void) {
    if (!g_sky.lock) return -1;
    for (int i = 0; i < SKY_TIMES; i++) if (fabsf(part(g_sky.at - g_when[i] + 0.5f) - 0.5f) < 0.02f) return i;
    return -1;
}
int sky_weather(void) { return g_sky.wet_lock || g_lent > 0 ? g_sky.wet : -1; }
bool sky_time_locked(void) { return g_sky.lock; }
bool sky_weather_locked(void) { return g_sky.wet_lock; }
bool sky_fast(void) { return g_fast; }
static void put_clock(float at) {                // forward to the next such moment, never back
    if (!g_world) return;
    float by = part(at - now_at());
    if (by > 0.98f) by = 0;                      // it is that time already, by a moment: not a whole day further
    *clock_of(g_world) += DAY * (double)by;
    LOGI("sky", "the clock goes %d seconds forward", (int)(DAY * (double)by));
}
void sky_set_time(int t) {
    if (!sky_ready() || t < 0 || t >= SKY_TIMES) return;
    g_fast = false;
    if (g_sky.lock) { g_sky.at = g_when[t]; keep(); } else put_clock(g_when[t]);
}
void sky_lock_time(bool on) {
    if (!sky_ready() || on == g_sky.lock) return;
    if (on) { g_sky.at = shown_at(); g_fast = false; } else put_clock(g_sky.at);
    g_sky.lock = on;
    LOGI("sky", "time %s", on ? "locked" : "goes on");
    keep();
}
void sky_set_fast(bool on) {
    if (!sky_ready() || on == g_fast) return;
    if (on) { g_sky.at = shown_at(); if (g_sky.lock) { g_sky.lock = false; keep(); } }
    g_fast = on;
}
void sky_set_weather(int w) {
    if (!sky_ready() || w < 0 || w >= SKY_WEATHERS) return;
    if (g_sky.wet != w) g_mix = g_mix > 0.5f ? 0.5f : g_mix;
    g_sky.wet = (int8_t)w;
    if (g_sky.wet_lock) keep(); else g_lent = LENT_S;
}
void sky_lock_weather(bool on) {
    if (!sky_ready() || on == g_sky.wet_lock) return;
    if (on && g_sky.wet < 0) g_sky.wet = SKY_CLEAR;
    if (!on) g_lent = LENT_S;
    g_sky.wet_lock = on;
    keep();
}

void sky_setup(uintptr_t app) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    static const uint32_t at[3] = { 0x582ad8, 0x582488, 0x583c50 };
    for (int i = 0; i < 3; i++) if (*(const uint32_t *)(app + at[i]) >> 16 != 0xe92d) missing++;
    if (missing) { LOGW("sky", "not the code expected; time and weather stay as they are"); return; }
    *(void **)&g_light = so_hook_arm_keep(app + at[0], (void *)light);
    *(void **)&g_wet = so_hook_arm_keep(app + at[1], (void *)wet);
    g_sky_go_on = so_hook_arm_keep(app + at[2], (void *)sky_before_picture);
    g_ok = g_light && g_wet && g_sky_go_on;
}
