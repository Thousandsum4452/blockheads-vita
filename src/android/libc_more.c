// The part of Android's C library that Apportable's libraries use on top of the common set in the
// other libc_*.c files: a real environment, more maths, thread attributes, futexes, epoll.
#include "bionic.h"
#include "../core/log.h"
#include "../platform/platform.h"
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>

// ---- environment ---------------------------------------------------------------------------------
// Apportable passes everything it needs to know about the phone this way (LibraryManager.initializeLibv).
#define MAX_ENV 256
static char *g_env[MAX_ENV + 1];
static char **g_environ = g_env;                 // the game's "environ" is this variable
static pthread_mutex_t g_env_mtx = PTHREAD_MUTEX_INITIALIZER;

static int env_find(const char *name) {
    size_t n = strlen(name);
    for (int i = 0; g_env[i]; i++) if (!strncmp(g_env[i], name, n) && g_env[i][n] == '=') return i;
    return -1;
}
static char *bx_getenv(const char *name) {
    pthread_mutex_lock(&g_env_mtx);
    int i = env_find(name);
    char *v = i < 0 ? NULL : g_env[i] + strlen(name) + 1;
    pthread_mutex_unlock(&g_env_mtx);
    return v;
}
static int bx_setenv(const char *name, const char *value, int overwrite) {
    pthread_mutex_lock(&g_env_mtx);
    int i = env_find(name), r = 0;
    if (i < 0 || overwrite) {
        size_t n = strlen(name) + strlen(value) + 2;
        char *s = malloc(n);                     // the old text is kept: getenv() results stay valid
        snprintf(s, n, "%s=%s", name, value);
        if (i < 0) for (i = 0; g_env[i]; i++) {}
        if (i < MAX_ENV) g_env[i] = s;
        else { free(s); r = -1; }
    }
    pthread_mutex_unlock(&g_env_mtx);
    return r;
}
static int bx_unsetenv(const char *name) {
    pthread_mutex_lock(&g_env_mtx);
    int i = env_find(name);
    if (i >= 0) for (; g_env[i]; i++) g_env[i] = g_env[i + 1];
    pthread_mutex_unlock(&g_env_mtx);
    return 0;
}
static int bx_putenv(char *s) {
    char name[128];
    char *eq = strchr(s, '=');
    if (!eq || (size_t)(eq - s) >= sizeof name) return bx_unsetenv(s);
    memcpy(name, s, (size_t)(eq - s));
    name[eq - s] = 0;
    return bx_setenv(name, eq + 1, 1);
}
void bionic_setenv(const char *name, const char *value) { bx_setenv(name, value, 1); }

// ---- maths -----------------------------------------------------------------------------------------
#define F1(n) SFP static float m_##n(float x) { return n(x); }
#define D1(n) SFP static double m_##n(double x) { return n(x); }
#define D2(n) SFP static double m_##n(double x, double y) { return n(x, y); }
F1(cosf) F1(expf) F1(logf) F1(sqrtf)
D1(acos) D1(acosh) D1(asin) D1(asinh) D1(atan) D1(atanh) D1(cbrt) D1(cos) D1(cosh) D1(erf) D1(erfc) D1(exp2) D1(expm1)
D1(lgamma) D1(log1p) D1(logb) D1(nearbyint) D1(rint) D1(sin) D1(sinh) D1(sqrt) D1(tan) D1(tanh) D1(tgamma)
D2(atan2) D2(fmax) D2(fmin) D2(hypot) D2(remainder)
SFP static double m_frexp(double x, int *e) { return frexp(x, e); }
SFP static double m_ldexp(double x, int e) { return ldexp(x, e); }
SFP static double m_remquo(double x, double y, int *q) { return remquo(x, y, q); }
SFP static long m_lround(double x) { return lround(x); }
SFP static int m_isinf(double x) { return __builtin_isinf(x); }
SFP static int m_isinff(float x) { return __builtin_isinf(x); }
SFP static int m_isnan(double x) { return __builtin_isnan(x); }
SFP static int m_isnanf(float x) { return __builtin_isnan(x); }
SFP static int m_isfinitef(float x) { return __builtin_isfinite(x); }
SFP static int m_signbit(double x) { return __builtin_signbit(x) != 0; }
SFP static int m_fpclassifyd(double x) { return __builtin_fpclassify(1, 2, 4, 8, 16, x); }   // Android's FP_* numbers

// ---- strings -----------------------------------------------------------------------------------------
static size_t bx_strlcpy(char *d, const char *s, size_t n) {
    size_t l = strlen(s);
    if (n) { size_t k = l < n - 1 ? l : n - 1; memcpy(d, s, k); d[k] = 0; }
    return l;
}
static size_t bx_strlcat(char *d, const char *s, size_t n) {
    size_t k = 0;
    while (k < n && d[k]) k++;
    return k == n ? n + strlen(s) : k + bx_strlcpy(d + k, s, n - k);
}
static size_t bx_strnlen(const char *s, size_t n) { size_t k = 0; while (k < n && s[k]) k++; return k; }
static char *bx_strcasestr(const char *h, const char *n) {
    size_t l = strlen(n);
    for (;; h++) { if (!strncasecmp(h, n, l)) return (char *)h; if (!*h) return NULL; }
}
static void *bx_memmem(const void *h, size_t hn, const void *n, size_t nn) {
    const char *p = h;
    for (size_t i = 0; nn <= hn && i <= hn - nn; i++) if (!memcmp(p + i, n, nn)) return (void *)(p + i);
    return NULL;
}
static void bx_bcopy(const void *s, void *d, size_t n) { memmove(d, s, n); }
static void bx_bzero(void *d, size_t n) { memset(d, 0, n); }
static const char *bx_strsignal(int s) { (void)s; return "signal"; }
static int bx_iswalnum(unsigned c) { return c < 128 ? isalnum((int)c) : 1; }
static int bx_dirname_r(const char *path, char *buf, size_t n) {
    const char *s = path && *path ? strrchr(path, '/') : NULL;
    size_t k = s ? (size_t)(s - path) : 0;
    const char *r = !s ? "." : k == 0 ? "/" : path;
    if (r != path) k = 1;
    if (buf) { if (k + 1 > n) { bionic_set_errno(B_ERANGE); return -1; } memcpy(buf, r, k); buf[k] = 0; }
    return (int)k;
}
static short g_tolower_tab[257], g_toupper_tab[257];
static const short *g_tolower_ptr = g_tolower_tab, *g_toupper_ptr = g_toupper_tab;

// ---- threads -----------------------------------------------------------------------------------------
typedef struct { uint32_t flags; void *stack_base; size_t stack_size, guard_size; int32_t policy, prio; } BAttr;
typedef struct { int32_t tv_sec, tv_nsec; } BTimespec;
static int a_getdetach(const BAttr *a, int *v) { *v = a->flags & 1; return 0; }
static int a_getguard(const BAttr *a, size_t *v) { *v = a->guard_size; return 0; }
static int a_setguard(BAttr *a, size_t v) { a->guard_size = v; return 0; }
static int a_getparam(const BAttr *a, int *v) { *v = a->prio; return 0; }
static int a_getpolicy(const BAttr *a, int *v) { *v = a->policy; return 0; }
static int a_getstacksize(const BAttr *a, size_t *v) { *v = a->stack_size; return 0; }
static int a_setstacksize(BAttr *a, size_t v) { a->stack_size = v; return 0; }
static int a_getstack(const BAttr *a, void **b, size_t *n) { *b = a->stack_base; *n = a->stack_size; return 0; }
static int a_setstack(BAttr *a, void *b, size_t n) { a->stack_base = b; a->stack_size = n; return 0; }
static int a_getaddr(const BAttr *a, void **b) { *b = (char *)a->stack_base + a->stack_size; return 0; }
static int a_setaddr(BAttr *a, void *b) { a->stack_base = b; return 0; }
static int a_ok(void *a, int v) { (void)a; (void)v; return 0; }
// pthread_getattr_np: Apportable finds the current stack through it
static int a_getattr_np(uint32_t t, BAttr *a) {
    (void)t;
    memset(a, 0, sizeof *a);
    uintptr_t sp = (uintptr_t)__builtin_frame_address(0), hi = plat_stack_end(sp);
    if (!hi) hi = (sp + 0x4000) & ~(uintptr_t)0xfff;
    a->stack_size = 256 * 1024;
    a->stack_base = (void *)(hi - a->stack_size);
    a->guard_size = 4096;
    return 0;
}
extern int bionic_cond_wait(uint32_t *c, uint32_t *m);
extern int bionic_cond_timedwait_ns(uint32_t *c, uint32_t *m, int64_t ms);   // libc_pthread.c
static int c_monotonic(uint32_t *c, uint32_t *m, const BTimespec *t) {
    if (!t) return bionic_cond_wait(c, m);
    return bionic_cond_timedwait_ns(c, m, (int64_t)t->tv_sec * 1000000000 + t->tv_nsec - (int64_t)plat_us() * 1000);
}
static int c_relative(uint32_t *c, uint32_t *m, const BTimespec *t) {
    if (!t) return bionic_cond_wait(c, m);
    return bionic_cond_timedwait_ns(c, m, (int64_t)t->tv_sec * 1000000000 + t->tv_nsec);
}
static int bx_prio_max(int p) { (void)p; return 99; }
static int bx_setpriority(int w, int id, int p) { (void)w; (void)id; (void)p; return 0; }

// ---- futexes: a condition variable per address group ---------------------------------------------------
#define NBUCK 64
static struct { pthread_mutex_t m; pthread_cond_t c; } g_fx[NBUCK];
static int fx(const volatile int *p) { return (int)(((uintptr_t)p >> 2) * 2654435761u >> 26); }
static void deadline(struct timespec *ts, int64_t ms) {
    clock_gettime(CLOCK_REALTIME, ts);
    if (ms < 0) ms = 0;
    ts->tv_sec += (time_t)(ms / 1000);
    ts->tv_nsec += (long)(ms % 1000) * 1000000L;
    if (ts->tv_nsec >= 1000000000L) { ts->tv_sec++; ts->tv_nsec -= 1000000000L; }
}
int bionic_futex_wait(volatile int *p, int val, const void *rel) {        // 0, or -errno as the kernel gives
    const BTimespec *t = rel;
    int b = fx(p), r = 0;
    struct timespec ts;
    if (t) deadline(&ts, (int64_t)t->tv_sec * 1000 + (t->tv_nsec + 999999) / 1000000);
    pthread_mutex_lock(&g_fx[b].m);
    if (*p != val) r = -B_EAGAIN;
    else if (t) { if (pthread_cond_timedwait(&g_fx[b].c, &g_fx[b].m, &ts)) r = -B_ETIMEDOUT; }
    else pthread_cond_wait(&g_fx[b].c, &g_fx[b].m);
    pthread_mutex_unlock(&g_fx[b].m);
    return r;                                    // waking early is allowed: callers check again
}
int bionic_futex_wake(volatile int *p, int n) {
    int b = fx(p);
    pthread_mutex_lock(&g_fx[b].m);
    pthread_cond_broadcast(&g_fx[b].c);
    pthread_mutex_unlock(&g_fx[b].m);
    return n;
}

// ---- epoll, over poll() on our own pipes and sockets (libkqueue, inside libSystem, uses it) -------------
typedef struct { uint32_t events; uint32_t pad; uint64_t data; } BEpollEvent;   // 16 bytes on ARM
typedef struct { int fd; short events, revents; } BPollfd;
extern int net_poll(BPollfd *f, unsigned n, int ms);                             // libc_net.c
extern void net_poke(void), net_wait_any(const int *fd, const short *events, int n, int ms, unsigned pokes);
extern unsigned net_pokes(void);
#define EP_BASE 880                              // below the sockets; libkqueue wants every number under 1024
#define EP_MAX 8
#define EP_FDS 64
typedef struct { bool used; int n; struct { int fd; BEpollEvent ev; bool off; } f[EP_FDS]; } Ep;
static Ep g_ep[EP_MAX];
static pthread_mutex_t g_ep_mtx = PTHREAD_MUTEX_INITIALIZER;
bool epoll_is_fd(int fd) { return fd >= EP_BASE && fd < EP_BASE + EP_MAX; }
int epoll_close(int fd) { g_ep[fd - EP_BASE].used = false; return 0; }
static int bx_epoll_create(int n) {
    (void)n;
    pthread_mutex_lock(&g_ep_mtx);
    int r = -1;
    for (int i = 0; i < EP_MAX; i++) if (!g_ep[i].used) { memset(&g_ep[i], 0, sizeof g_ep[i]); g_ep[i].used = true; r = EP_BASE + i; break; }
    pthread_mutex_unlock(&g_ep_mtx);
    if (r < 0) bionic_set_errno(24);
    return r;
}
static int bx_epoll_ctl(int ep, int op, int fd, const BEpollEvent *ev) {
    if (!epoll_is_fd(ep)) { bionic_set_errno(B_EBADF); return -1; }
    Ep *e = &g_ep[ep - EP_BASE];
    LOGD("epoll", "ctl %d op %d fd %d events %#x", ep, op, fd, ev ? (unsigned)ev->events : 0);
    pthread_mutex_lock(&g_ep_mtx);
    int i = 0, r = 0;
    while (i < e->n && e->f[i].fd != fd) i++;
    if (op == 1) { if (i < e->n) r = B_EEXIST; else if (e->n == EP_FDS) r = B_ENOSPC; else { e->f[e->n].fd = fd; e->f[e->n].off = false; e->f[e->n++].ev = *ev; } }
    else if (i == e->n) r = B_ENOENT;
    else if (op == 2) e->f[i] = e->f[--e->n];
    else { e->f[i].ev = *ev; e->f[i].off = false; }
    pthread_mutex_unlock(&g_ep_mtx);
    if (r) { bionic_set_errno(r); return -1; }
    net_poke();                                  // whoever waits on this set looks at it again
    return 0;
}
static int ep_ready(Ep *e, BEpollEvent *out, int max) {
    int k = 0;
    pthread_mutex_lock(&g_ep_mtx);
    for (int i = 0; i < e->n && k < max; i++) {
        if (e->f[i].off) continue;
        BPollfd p = { e->f[i].fd, (short)(e->f[i].ev.events & 5), 0 };
        if (epoll_is_fd(p.fd)) {                 // an epoll inside an epoll: ready when it has something
            BEpollEvent t;
            pthread_mutex_unlock(&g_ep_mtx);
            p.revents = ep_ready(&g_ep[p.fd - EP_BASE], &t, 1) ? 1 : 0;
            pthread_mutex_lock(&g_ep_mtx);
        } else net_poll(&p, 1, 0);
        if (p.revents) {
            out[k] = e->f[i].ev;
            out[k++].events = (uint32_t)p.revents;
            if (e->f[i].ev.events & (1u << 30)) e->f[i].off = true;   // EPOLLONESHOT
        }
    }
    pthread_mutex_unlock(&g_ep_mtx);
    return k;
}
static int bx_epoll_wait(int ep, BEpollEvent *out, int max, int ms) {
    if (!epoll_is_fd(ep)) { bionic_set_errno(B_EBADF); return -1; }
    Ep *e = &g_ep[ep - EP_BASE];
    uint64_t end = plat_ms() + (uint64_t)(ms < 0 ? 0 : ms);
    for (;;) {
        unsigned pokes = net_pokes();            // before looking, so that nothing in between is missed
        int k = ep_ready(e, out, max);
        if (k || ms == 0) return k;
        int64_t left = ms < 0 ? -1 : (int64_t)(end - plat_ms());
        if (ms > 0 && left <= 0) return 0;
        int fd[EP_FDS], n = 0;
        short ev[EP_FDS];
        bool nested = false;
        pthread_mutex_lock(&g_ep_mtx);
        for (int i = 0; i < e->n; i++) {
            if (e->f[i].off) continue;
            if (epoll_is_fd(e->f[i].fd)) nested = true;
            else { fd[n] = e->f[i].fd; ev[n++] = (short)(e->f[i].ev.events & 5); }
        }
        pthread_mutex_unlock(&g_ep_mtx);
        if (nested && (left < 0 || left > 10)) left = 10;    // the inner set cannot wake us
        net_wait_any(fd, ev, n, (int)left, pokes);
    }
}
static int bx_enosys(void) { bionic_set_errno(B_ENOSYS); return -1; }

// ---- the process ---------------------------------------------------------------------------------------
static int bx_getppid(void) { return 1; }
static int bx_prctl(int op, uintptr_t a) { if (op == 15) LOGD("thread", "thread %u is \"%s\"", (unsigned)plat_thread_id(), (const char *)a); return 0; }
static int bx_getrlimit(int what, uint32_t *r) { r[0] = r[1] = what == 7 ? 1024 : what == 3 ? 1024 * 1024 : 0xffffffffu; return 0; }
static int bx_getrusage(int who, void *r) { (void)who; memset(r, 0, 72); return 0; }
static int bx_zero(void) { return 0; }
static int bx_getitimer(int w, void *v) { (void)w; memset(v, 0, 16); return 0; }
static long bx_clock(void) { return (long)plat_us(); }
static int bx_sigsuspend(const void *m) { (void)m; LOGD("sys", "a thread sleeps for good (sigsuspend)"); for (;;) plat_sleep_ms(1000); return -1; }
static int bx_property_get(const char *name, char *value) {
    static const char *const p[][2] = { {"ro.build.version.sdk", "19"}, {"ro.build.version.release", "4.4.4"},
        {"ro.product.model", "PS Vita"}, {"ro.product.manufacturer", "Sony"} };
    value[0] = 0;
    for (size_t i = 0; i < sizeof p / sizeof p[0]; i++) if (!strcmp(p[i][0], name)) strcpy(value, p[i][1]);
    LOGD("sys", "property %s = \"%s\"", name, value);
    return (int)strlen(value);
}
static int bx_cacheflush(uintptr_t from, uintptr_t to, int flags) { (void)flags; plat_flush_code((void *)from, to - from); return 0; }
static uint32_t g_page_size = 4096;
static int g_h_errno;
static int *bx_h_errno(void) { return &g_h_errno; }
static int bx_umask(int m) { (void)m; return 022; }
static char g_utc[] = "UTC", *g_tzname[2] = { g_utc, g_utc };
static int bx_dup(int fd) {
    if (net_is_socket_fd(fd)) { extern int net_dup(int); return net_dup(fd); }
    int r = dup(fd);
    if (r < 0) bionic_errno_from_host_now();
    return r;
}
static char *bx_strptime(const char *s, const char *f, void *tm) { (void)s; (void)tm; LOGW("sys", "strptime(\"%s\") has no stand-in", f); return NULL; }

void bionic_more_init(void) {
    for (int i = 0; i < NBUCK; i++) { pthread_mutex_init(&g_fx[i].m, NULL); pthread_cond_init(&g_fx[i].c, NULL); }
    g_tolower_tab[0] = g_toupper_tab[0] = -1;
    for (int i = 0; i < 256; i++) {
        g_tolower_tab[i + 1] = (short)(i >= 'A' && i <= 'Z' ? i + 32 : i);
        g_toupper_tab[i + 1] = (short)(i >= 'a' && i <= 'z' ? i - 32 : i);
    }
    bionic_setenv("ANDROID_DATA", "/data");
    bionic_setenv("ANDROID_ROOT", "/system");
    bionic_setenv("EXTERNAL_STORAGE", "/sdcard");
    bionic_setenv("OPENSSL_armcap", "1");        // NEON and nothing newer (see libc_sys.c's note in tsto-vita)
}

#define M(n) SYM_AS(#n, m_##n)
const SymEntry g_bionic_more_syms[] = {
    SYM_AS("getenv", bx_getenv), SYM_AS("setenv", bx_setenv), SYM_AS("unsetenv", bx_unsetenv), SYM_AS("putenv", bx_putenv),
    SYM_AS("environ", &g_environ),
    M(cosf), M(expf), M(logf), M(sqrtf), M(acos), M(acosh), M(asin), M(asinh), M(atan), M(atanh), M(cbrt), M(cos), M(cosh),
    M(erf), M(erfc), M(exp2), M(expm1), M(lgamma), M(log1p), M(logb), M(nearbyint), M(rint), M(sin), M(sinh), M(sqrt), M(tan),
    M(tanh), M(tgamma), M(atan2), M(fmax), M(fmin), M(hypot), M(remainder), M(frexp), M(ldexp), M(remquo), M(lround),
    M(isnan), M(isnanf), SYM_AS("scalbn", m_ldexp), SYM_AS("__isinf", m_isinf), SYM_AS("__isinfl", m_isinf),
    SYM_AS("__isinff", m_isinff), SYM_AS("__isnanl", m_isnan), SYM_AS("__isfinitef", m_isfinitef),
    SYM_AS("__signbit", m_signbit), SYM_AS("__fpclassifyd", m_fpclassifyd),
    SYM_AS("strlcpy", bx_strlcpy), SYM_AS("strlcat", bx_strlcat), SYM_AS("strnlen", bx_strnlen), SYM(strncat),
    SYM_AS("strcasestr", bx_strcasestr), SYM_AS("memmem", bx_memmem), SYM_AS("bcopy", bx_bcopy), SYM_AS("bzero", bx_bzero),
    SYM_AS("strsignal", bx_strsignal), SYM_AS("iswalnum", bx_iswalnum), SYM(bsearch),
    SYM_AS("dirname_r", bx_dirname_r), SYM_AS("_tolower_tab_", &g_tolower_ptr), SYM_AS("_toupper_tab_", &g_toupper_ptr),
    SYM_AS("pthread_attr_getdetachstate", a_getdetach), SYM_AS("pthread_attr_getguardsize", a_getguard),
    SYM_AS("pthread_attr_setguardsize", a_setguard), SYM_AS("pthread_attr_getschedparam", a_getparam),
    SYM_AS("pthread_attr_getschedpolicy", a_getpolicy), SYM_AS("pthread_attr_getstacksize", a_getstacksize),
    SYM_AS("pthread_attr_setstacksize", a_setstacksize), SYM_AS("pthread_attr_getstack", a_getstack),
    SYM_AS("pthread_attr_setstack", a_setstack), SYM_AS("pthread_attr_getstackaddr", a_getaddr),
    SYM_AS("pthread_attr_setstackaddr", a_setaddr), SYM_AS("pthread_attr_setscope", a_ok),
    SYM_AS("pthread_getattr_np", a_getattr_np),
    SYM_AS("pthread_condattr_init", a_ok), SYM_AS("pthread_condattr_destroy", a_ok), SYM_AS("pthread_condattr_setpshared", a_ok),
    SYM_AS("pthread_mutexattr_setpshared", a_ok), SYM_AS("pthread_sigmask", bx_zero),
    SYM_AS("pthread_cond_timedwait_monotonic", c_monotonic), SYM_AS("pthread_cond_timedwait_monotonic_np", c_monotonic),
    SYM_AS("pthread_cond_timedwait_relative_np", c_relative),
    SYM_AS("sched_get_priority_max", bx_prio_max), SYM_AS("setpriority", bx_setpriority),
    SYM_AS("__futex_wait", bionic_futex_wait), SYM_AS("__futex_wake", bionic_futex_wake),
    SYM_AS("epoll_create", bx_epoll_create), SYM_AS("epoll_ctl", bx_epoll_ctl), SYM_AS("epoll_wait", bx_epoll_wait),
    SYM_AS("inotify_init", bx_enosys), SYM_AS("inotify_add_watch", bx_enosys), SYM_AS("sendmsg", bx_enosys), SYM_AS("recvmsg", bx_enosys),
    SYM_AS("execv", bx_enosys), SYM_AS("execve", bx_enosys), SYM_AS("fchdir", bx_enosys),
    SYM_AS("getppid", bx_getppid), SYM_AS("prctl", bx_prctl), SYM_AS("getrlimit", bx_getrlimit), SYM_AS("setrlimit", bx_zero),
    SYM_AS("getrusage", bx_getrusage), SYM_AS("getitimer", bx_getitimer), SYM_AS("setitimer", bx_zero), SYM_AS("clock", bx_clock),
    SYM_AS("sigsuspend", bx_sigsuspend), SYM_AS("__system_property_get", bx_property_get), SYM_AS("cacheflush", bx_cacheflush),
    SYM_AS("__page_size", &g_page_size), SYM_AS("__get_h_errno", bx_h_errno), SYM_AS("umask", bx_umask), SYM_AS("setuid", bx_zero),
    SYM_AS("initgroups", bx_zero), SYM_AS("openlog", bx_zero), SYM_AS("closelog", bx_zero), SYM_AS("vsyslog", bx_zero),
    SYM_AS("tzname", g_tzname), SYM_AS("tzset", bx_zero), SYM_AS("dup", bx_dup),
    SYM_AS("flock", bx_zero), SYM_AS("msync", bx_zero), SYM_AS("isatty", bx_zero), SYM_AS("utime", bx_zero),
    SYM_AS("strptime", bx_strptime),
    SYM_END
};
