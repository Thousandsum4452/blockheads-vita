// See quick.h. The gold is made here from the pictures of the player's own copy of the game: its blue button, with every blue turned into a
// gold that is as light or dark, and what is grey or white (the frame, which tells what is in his hand) nearly as it was.
#include "quick.h"
#include "fast_png.h"
#include "png_read.h"
#include "../android/vfs.h"
#include "../core/log.h"
#include "../loader/so_loader.h"
#include "../ui/ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIELDS(F) F(WorldUI, inventoryButtons) F(InventoryButton, subButtons) F(InventoryButton, isClothingSlot) F(MJButton, backgroundTexture) F(MJButton, backgroundSelectedTexture) \
    F(MJButton, backgroundHighlightedTexture) F(MJButton, backgroundHighlightedSelectedTexture)
FIELDS(DECLARE_FIELD)

static float mix(float a, float b, float t) { return a + (b - a) * t; }
static void gild(uint8_t *px, int n) {           // R G B A, the colours multiplied by the alpha
    static const float dark[3] = { 88, 54, 6 }, light[3] = { 255, 200, 70 };
    for (int i = 0; i < n; i++, px += 4) {
        const float a = px[3] / 255.0f;
        if (px[3] == 0) continue;
        float c[3] = { px[0] / a, px[1] / a, px[2] / a };
        const float most = fmaxf(c[0], fmaxf(c[1], c[2])), least = fminf(c[0], fminf(c[1], c[2]));
        const float blue = most > 1 ? fminf(1, (most - least) / most * 1.7f) : 0, how = fminf(1, fmaxf(0, (most - 60) / 130));
        for (int k = 0; k < 3; k++) px[k] = (uint8_t)(fminf(255, mix(c[k], mix(dark[k], light[k], how), blue)) * a + 0.5f);
    }
}
static uint8_t *read_picture(const char *name, int *w, int *h) {
    char path[200];
    snprintf(path, sizeof path, GAME_PICTURES "%s", name);
    int fd = vfs_open(path);
    VfsStat st;
    uint8_t *file = NULL, *px = NULL;
    if (fd < 0) return NULL;
    if (vfs_fstat(fd, &st) && st.size > 60 && st.size < 1u << 20 && (file = malloc(st.size)) && vfs_read(fd, file, st.size) == (int)st.size) px = png_read(file, st.size, w, h);
    free(file);
    vfs_close(fd);
    return px;
}
enum { NAME, SIZE, WIDTH, HEIGHT, FORMAT, MAX_S, MAX_T, KEPT };
static int g_at[KEPT];                           // where its class for pictures keeps them (no symbols: the class itself is asked)
static bool look_up(void) {
    static const char *const names[KEPT] = { "_name", "_size", "_width", "_height", "_format", "_maxS", "_maxT" };
    for (int i = 0; i < KEPT; i++) if (!(g_at[i] = objc_offset("CPTexture2D", names[i]))) return false;
    return true;
}
#define KEEPS(type, o, what) (*(type *)((char *)(o) + g_at[what]))
// A picture like the game's own object for one, with ours in it. It stays for as long as the app runs.
static void *gold_of(void *was, const char *name) {
    int w = 0, h = 0;
    uint8_t *px = read_picture(name, &w, &h);
    if (!px) return NULL;
    void *cls = ((void *(*)(const char *))so_symbol_any("objc_getClass"))("CPTexture2D"), *t = NULL;
    if (was && cls && look_up()) {
        LOGD("quick", "%s: %dx%d, the game's %ux%u, up to %g, %g", name, w, h, KEEPS(unsigned, was, WIDTH), KEEPS(unsigned, was, HEIGHT), (double)KEEPS(float, was, MAX_S), (double)KEEPS(float, was, MAX_T));
        gild(px, w * h);
        const unsigned id = overlay_new_picture(px, w, h);
        t = id ? SEND(SEND(cls, "alloc"), "init") : NULL;
        if (t) {
            KEEPS(unsigned, t, NAME) = id;
            for (int i = 0; i < 2; i++) (&KEEPS(uint32_t, t, SIZE))[i] = (&KEEPS(uint32_t, was, SIZE))[i];
            KEEPS(unsigned, t, WIDTH) = (unsigned)w; KEEPS(unsigned, t, HEIGHT) = (unsigned)h;
            KEEPS(int, t, FORMAT) = KEEPS(int, was, FORMAT); KEEPS(float, t, MAX_S) = 1; KEEPS(float, t, MAX_T) = 1;
        }
    }
    free(px);
    return t;
}
void quick_gold(const Scene *s) {
    static int state;                            // 0: nothing yet, 1: works, -1: does not
    static void *gold[3];                        // as it is, touched, in his hand
    if (state < 0 || !s->wui) return;
    if (!state) {
        int missing = 0;
        FIELDS(FIND_FIELD)
        if (missing) { state = -1; return; }
    }
    void *row = AT(void *, s->wui, WorldUI_inventoryButtons);
    for (int i = 1, n = count_of(row); i < n; i++) {
        void *b = item_at(row, i), *sub = b && !AT(char, b, InventoryButton_isClothingSlot) ? item_at(AT(void *, b, InventoryButton_subButtons), QUICK_PART) : NULL;
        if (!sub) continue;
        if (!state) {
            gold[0] = gold_of(AT(void *, sub, MJButton_backgroundTexture), "InventoryButtonBackground.png");
            gold[1] = gold_of(AT(void *, sub, MJButton_backgroundSelectedTexture), "InventoryButtonBackgroundSelected.png");
            gold[2] = gold_of(AT(void *, sub, MJButton_backgroundHighlightedTexture), "InventoryButtonBackgroundHighlighted.png");
            state = gold[0] && gold[1] && gold[2] ? 1 : -1;
            if (state < 0) { LOGW("quick", "no gold slots"); return; }
        }
        const bool is = AT(void *, sub, MJButton_backgroundTexture) == gold[0], want = g_layout.draw == DRAW_GOLD;
        if (is == want) continue;
        if (!want) {                             // blue again, as the slot next to it
            void *other = item_at(AT(void *, b, InventoryButton_subButtons), QUICK_PART + 1);
            if (!other) continue;
            SEND(sub, "setBackgroundTexture:", AT(void *, other, MJButton_backgroundTexture)); SEND(sub, "setBackgroundSelectedTexture:", AT(void *, other, MJButton_backgroundSelectedTexture));
            SEND(sub, "setBackgroundHighlightedTexture:", AT(void *, other, MJButton_backgroundHighlightedTexture)); SEND(sub, "setBackgroundHighlightedSelectedTexture:", AT(void *, other, MJButton_backgroundHighlightedSelectedTexture));
            continue;
        }
        SEND(sub, "setBackgroundTexture:", gold[0]); SEND(sub, "setBackgroundSelectedTexture:", gold[1]);
        SEND(sub, "setBackgroundHighlightedTexture:", gold[2]); SEND(sub, "setBackgroundHighlightedSelectedTexture:", gold[1]);
    }
}
