// See away.h.
#include "away.h"
#include "scene.h"
#include "../android/bionic.h"
#include "../core/log.h"
#include "../loader/so_loader.h"

#define FIELDS(F) F(EvolutionViewController, gameView) F(GameView, world) F(World, lastUpdateTime)
FIELDS(DECLARE_FIELD)
#define LONG_MS 15000                            // shorter is not worth a loading screen
static bool g_ok;

void away_setup(void) {
    int missing = 0;
    FIELDS(FIND_FIELD)
    g_ok = !missing;
}
void away_picture(void *controller) {
    static int64_t last;                         // the clock at the last picture
    static void *of;                             // and what the world had noted then as the time of its last step
    static double noted;
    if (!g_ok || !controller) return;
    const int64_t now = bionic_now_us() / 1000, gone = last ? now - last : 0;
    void *view = AT(void *, controller, EvolutionViewController_gameView), *world = view ? AT(void *, view, GameView_world) : NULL;
    last = now;
    if (gone > LONG_MS && world && world == of && YES(world, "loadComplete") && !YES(world, "isSimulating")) {
        void *all = SEND(SEND(world, "dynamicWorld"), "blockheads");
        bool busy = false;
        for (int i = 0, n = count_of(all); i < n && !busy; i++) busy = YES(item_at(all, i), "shouldContinueSimulating");
        LOGI("away", "back after %d s with a world open; %s", (int)(gone / 1000), busy ? "the game catches up" : "nobody had anything to do");
        if (busy) { AT(double, world, World_lastUpdateTime) = noted; SEND(view, "didBecomeActive"); }                              // a step that was only half done may have noted the new time already
    }
    of = world;
    noted = world ? AT(double, world, World_lastUpdateTime) : 0;
}
