// Compares png_read() with libpng: tests/png_test.sh FILES
#include "../src/game/png_read.h"
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1e6; }
int main(int argc, char **argv) {
    int bad = 0, seen = 0;
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
        uint8_t *all = malloc((size_t)n), *copy = malloc((size_t)n);
        if (fread(all, 1, (size_t)n, f) != (size_t)n) return 1;
        fclose(f);
        memcpy(copy, all, (size_t)n);
        int w = 0, h = 0;
        double t0 = now();
        uint8_t *a = png_read(copy, (size_t)n, &w, &h);
        double t1 = now();
        png_image im = { .version = PNG_IMAGE_VERSION };
        if (!png_image_begin_read_from_memory(&im, all, (size_t)n)) { printf("%s: libpng cannot read it; ours %s\n", argv[i], a ? "can?!" : "neither"); free(a); continue; }
        if (!a) { png_image_free(&im); free(all); free(copy); continue; }
        im.format = PNG_FORMAT_RGBA;
        uint8_t *b = malloc(PNG_IMAGE_SIZE(im));
        double t2 = now();
        png_image_finish_read(&im, NULL, b, 0, NULL);
        double t3 = now();
        long wrong = 0;
        for (long k = 0; k < (long)w * h; k++) for (int c = 0; c < 4; c++) {
            unsigned al = b[k * 4 + 3], v = b[k * 4 + c], m = v * al + 128, want = c == 3 ? al : (m + (m >> 8)) >> 8;
            if (a[k * 4 + c] != want) wrong++;
        }
        seen++;
        if (wrong || (int)im.width != w) bad++;
        if (wrong || w >= 1024) printf("%s %dx%d: %ld wrong; %.0f ms, libpng %.0f\n", strrchr(argv[i], '/') + 1, w, h, wrong, t1 - t0, t3 - t2);
        free(a); free(b); free(all); free(copy);
    }
    printf("%d pictures, %d bad\n", seen, bad);
    return bad != 0;
}
