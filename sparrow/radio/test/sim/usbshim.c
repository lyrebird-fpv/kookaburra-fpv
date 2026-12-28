/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LD_PRELOAD for tests: the USB device of the goggles' radio is the simulator behind a socket (SIM_SOCK). SHIM_HANG=ms,len: at that time nothing is done for so long, as when the goggles are busy */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
struct msg { unsigned type, id, len; }; enum { M_IN = 1, M_OUT, M_CANCEL, M_DONE };
static int dev = -1; static unsigned ids = 1; static struct { unsigned id; struct usbdevfs_urb *u; int done, len; unsigned char *d; } S[512]; static unsigned char *ib; static size_t have;
static int fix(const char *p, char *o) { if (strncmp(p, "/sys/bus/usb/devices", 20)) return 0; sprintf(o, "%s/devices%s", getenv("SIM_ROOT"), p + 20); return 1; }
DIR *opendir(const char *p) { static DIR *(*f)(const char *); if (!f) f = dlsym(RTLD_NEXT, "opendir"); char b[400]; return f(fix(p, b) ? b : p); }
int open(const char *p, int fl, ...) { static int (*f)(const char *, int, ...); if (!f) f = dlsym(RTLD_NEXT, "open"); va_list a; va_start(a, fl); int m = va_arg(a, int); va_end(a); char b[400]; if (fix(p, b)) return f(b, fl, m);
    if (!strncmp(p, "/dev/bus/usb", 12)) { int s = socket(AF_UNIX, SOCK_STREAM, 0); struct sockaddr_un u = { .sun_family = AF_UNIX }; strcpy(u.sun_path, getenv("SIM_SOCK")); if (connect(s, (void *)&u, sizeof u)) { close(s); return -1; } dev = s; have = 0; if (!ib) ib = malloc(1 << 23); memset(S, 0, sizeof S); return s; } return f(p, fl, m); }
int close(int fd) { static int (*f)(int); if (!f) f = dlsym(RTLD_NEXT, "close"); if (fd == dev && fd >= 0) dev = -1; return f(fd); }
static void put(const void *d, size_t n) { const char *p = d; while (n) { ssize_t k = send(dev, p, n, MSG_NOSIGNAL); if (k <= 0) return; p += k; n -= (size_t)k; } }
static void pump(int ms) { struct pollfd q = { .fd = dev, .events = POLLIN }; static int (*pl)(struct pollfd *, nfds_t, int); if (!pl) pl = dlsym(RTLD_NEXT, "poll"); if (pl(&q, 1, ms) <= 0) return; ssize_t k = recv(dev, ib + have, (1 << 23) - have, MSG_DONTWAIT); if (k <= 0) return; have += (size_t)k; size_t p = 0;
    while (have - p >= sizeof(struct msg)) { struct msg m; memcpy(&m, ib + p, sizeof m); if (have - p < sizeof m + m.len) break; for (int i = 0; i < 512; i++) if (S[i].id == m.id) { S[i].done = 1; S[i].len = (int)m.len; if (S[i].u) { if (m.len) memcpy(S[i].u->buffer, ib + p + sizeof m, m.len); } else { S[i].d = malloc(m.len + 1); memcpy(S[i].d, ib + p + sizeof m, m.len); } break; } p += sizeof m + m.len; }
    memmove(ib, ib + p, have - p); have -= p; }
static int slot(void) { for (int i = 0; i < 512; i++) if (!S[i].id) return i; abort(); }
static double ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void hang(void) { static double t0, at, len; static int st; if (!st) { const char *h = getenv("SHIM_HANG"); st = h && sscanf(h, "%lf,%lf", &at, &len) == 2 ? 1 : 3; t0 = ms(); } if (st == 1 && ms() - t0 > at) { st = 3; usleep((unsigned)(len * 1e3)); } }
int poll(struct pollfd *q, nfds_t n, int t) { static int (*f)(struct pollfd *, nfds_t, int); if (!f) f = dlsym(RTLD_NEXT, "poll"); if (n == 1 && q->fd == dev && dev >= 0 && (q->events & POLLOUT)) { hang(); for (int i = 0; i < 512; i++) if (S[i].id && S[i].done && S[i].u) return 1; pump(t); return 1; } return f(q, n, t); }
int ioctl(int fd, unsigned long rq, ...) { static int (*f)(int, unsigned long, ...); if (!f) f = dlsym(RTLD_NEXT, "ioctl"); va_list a; va_start(a, rq); void *x = va_arg(a, void *); va_end(a); if (fd != dev || dev < 0) return f(fd, rq, x);
    if (rq == USBDEVFS_CLAIMINTERFACE) return 0;
    if (rq == USBDEVFS_BULK) { struct usbdevfs_bulktransfer *b = x; const int i = slot(); struct msg m = { b->ep & 0x80 ? M_IN : M_OUT, S[i].id = ids++, b->len }; S[i].u = NULL; S[i].done = 0; S[i].d = NULL; put(&m, sizeof m); if (m.type == M_OUT) put(b->data, b->len); const double e = ms() + b->timeout * 10.0; while (!S[i].done && ms() < e) pump(5); if (!S[i].done) { struct msg c = { M_CANCEL, S[i].id, 0 }; put(&c, sizeof c); const double g = ms() + 300; while (!S[i].done && ms() < g) pump(5); if (S[i].d) free(S[i].d); S[i].id = 0; errno = ETIMEDOUT; return -1; } const int n = m.type == M_OUT ? (int)b->len : S[i].len; if (m.type == M_IN) memcpy(b->data, S[i].d, (size_t)n); free(S[i].d); S[i].id = 0; return n; }
    if (rq == USBDEVFS_SUBMITURB) { struct usbdevfs_urb *u = x; const int i = slot(); struct msg m = { u->endpoint & 0x80 ? M_IN : M_OUT, S[i].id = ids++, (unsigned)u->buffer_length }; S[i].u = u; S[i].done = 0; put(&m, sizeof m); if (m.type == M_OUT) put(u->buffer, m.len); return 0; }
    if (rq == USBDEVFS_REAPURBNDELAY || rq == USBDEVFS_REAPURB) { const double e = ms() + 3000; for (;;) { int b = -1; for (int i = 0; i < 512; i++) if (S[i].id && S[i].done && S[i].u && (b < 0 || S[i].id < S[b].id)) b = i; if (b >= 0) { struct usbdevfs_urb *u = S[b].u; u->status = 0; u->actual_length = u->endpoint & 0x80 ? S[b].len : u->buffer_length; S[b].id = 0; *(void **)x = u; return 0; } if (rq == USBDEVFS_REAPURBNDELAY || ms() > e) { errno = rq == USBDEVFS_REAPURB ? ENODEV : EAGAIN; return -1; } pump(10); } }
    if (rq == USBDEVFS_DISCARDURB) { for (int i = 0; i < 512; i++) if (S[i].id && S[i].u == x && !S[i].done) { struct msg c = { M_CANCEL, S[i].id, 0 }; put(&c, sizeof c); if (!(S[i].u->endpoint & 0x80)) S[i].done = 1; return 0; } errno = EINVAL; return -1; }
    errno = EINVAL; return -1; }
