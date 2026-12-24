// Bench only: BH_CARD=MS makes every wait for the memory card (fsync) take that long and every write a little, as on the Vita.
// BH_FULL=SECONDS: from then on the card is full.
#include <errno.h>
#include <time.h>
#include <stdbool.h>
#include <stdlib.h>
#include <unistd.h>
int __real_fsync(int);
ssize_t __real_write(int, const void *, size_t);
static int slow(void) { static int ms = -1; if (ms < 0) ms = getenv("BH_CARD") ? atoi(getenv("BH_CARD")) : 0; return ms; }
int __wrap_fsync(int fd) { if (slow()) usleep((useconds_t)slow() * 1000); return __real_fsync(fd); }
static bool full(void) {
    static int after = -1;
    static time_t t0;
    if (after < 0) { after = getenv("BH_FULL") ? atoi(getenv("BH_FULL")) : 0; t0 = time(NULL); }
    return after && time(NULL) - t0 >= after;
}
ssize_t __wrap_write(int fd, const void *p, size_t n) {
    if (fd > 2 && n > 100 && full()) { errno = ENOSPC; return -1; } if (slow() && n > 1000) usleep((useconds_t)(slow() * 1000 / 20)); return __real_write(fd, p, n); }
