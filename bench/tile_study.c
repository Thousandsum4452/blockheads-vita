// Bench only, BH_TILES=1: which bytes of a square (64 bytes) the game's small questions about it depend on.
#include "../src/loader/so_loader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *const g_f[] = { "_Z15tileIsTreeTrunkP4Tile", "_Z19tileIsDeadTreeTrunkP4Tile", "_Z10tileIsTreeP4Tile", "_Z14tileIsDeadTreeP4Tile", "_Z10tileIsBushP4Tile", "_Z11tileIsPlantP4Tile", "_Z17tileIsBushOrScrubP4Tile",
    "_Z11tileIsWaterP4Tile", "_Z11tileIsSolidP4Tile", "_Z9tileIsAirP4Tile", "_Z20tileIsAirWaterOrSnowP4Tile", "_Z15tileIsAirOrSnowP4Tile", "_Z16tileContainsGateP4Tile", "_Z16tileContainsDoorP4Tile", "_Z20tileContainsTrapDoorP4Tile",
    "_Z31tileIsSemiTransparentSolidBlockP4Tile", "_Z19tileIsBurnableBlockP4Tile", "_Z15tileIsWorkbenchP4Tile", "_Z23tileIsInteractionObjectP4Tile", "_Z21tileRequiresGlowBlockP4Tile", "_Z10tileIsRockP4Tile", "_Z23tileConductsElectricityP4Tile" };
void tile_study(void) {
    if (!getenv("BH_TILES")) return;
    for (unsigned k = 0; k < sizeof g_f / sizeof g_f[0]; k++) {
        int (*f)(unsigned char *) = (int (*)(unsigned char *))so_symbol_any(g_f[k]);
        if (!f) { printf("tiles: no %s\n", g_f[k]); continue; }
        unsigned dep[64] = { 0 }, yes = 0;
        for (int r = 0; r < 60000; r++) {
            unsigned char t[64];
            for (int i = 0; i < 64; i++) t[i] = (unsigned char)(rand() >> 7);
            if (r & 1) t[0] = (unsigned char)(rand() % 90);
            if (r & 2) t[3] = (unsigned char)(rand() % 120);
            char a = (char)f(t); yes += a != 0;
            for (int i = 0; i < 16; i++) { unsigned char o = t[i]; t[i] = (unsigned char)(rand() >> 7); if ((char)f(t) != a) dep[i]++; t[i] = o; }
        }
        printf("tiles: %-46s yes %5u, bytes:", g_f[k], yes);
        for (int i = 0; i < 64; i++) if (dep[i]) printf(" %d(%u)", i, dep[i]);
        printf("\n");
    }
    fflush(stdout);
}

// BH_CHECK=PICTURE: compares the shorter functions (src/game/faster.c) with the game's own, in the world that is open then.
#include "../src/game/faster.h"
#include "../src/game/noise.h"
void check_faster(unsigned long picture, void *controller) {
    static int done;
    const char *e = getenv("BH_CHECK");
    if (done || !e || picture < (unsigned long)atol(e) || !controller) return;
    done = 1;
    int *a = so_symbol_any("OBJC_IVAR_$_EvolutionViewController.gameView"), *b = so_symbol_any("OBJC_IVAR_$_GameView.world");
    void *world = *(void **)(*(char **)((char *)controller + *a) + *b);
    printf("faster: %d differences\n", world ? faster_check(world) : -1);
    printf("noise: %d differences\n", noise_check(60000));
    fflush(stdout);
}
