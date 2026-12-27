/*
 * kookaburra: the KOOKABURRA row in the stock Select Aircraft menu of the G3 (fw 01.00.1600). After OpenOFDM's aircraft.c
 * (its OPENOFDM row), which is after the ANALOG row of tinkerglass's Analog mod: the same three pointers, called through in the
 * same way, whatever was there before. This one is put in last. A press asks the tinkerglass menu to start this mod's program.
 *
 * Built without Android's NDK: only what bionic has as well, by name and by layout, is used (see build.sh, which checks it).
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <fcntl.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "tg.h"
#include "tg_request.h"

/* per goggles model in contract.json ("stock_menu", from tinkerglass-mod-analog#33): G3 fw 01.00.1600, N3 01.00.0900 */
#define TG_STOCK_MENU_BUILD "38460"
#define BUILD_LINE "ro.build.version.incremental=" TG_STOCK_MENU_BUILD
#define SET_GOT_FROM_VMT 179072    /* the setter's GOT slot, relative to the tile class vtable */
#define SLOT_SIZE 11
#define SLOT_AT   12
#define SETTLE_MS 6000              /* after libew_gls.so: the Analog mod's checks and OpenOFDM's row (3 s) come first */

/* MxBindableMenuItemData */
#define TILE_VALUE 32
#define TILE_TITLE 128
#define TILE_IDENT 136
#define TILE_TYPE  144
#define TILE_TYPE_UAV_SWITCH 0x17

typedef struct { void *obj; void *fn; } slot_t;

typedef struct {
    void **ds_vmt, **set_slot;
    int   (*size)(void *ds);
    void *(*at)(void *ds, int index);
    void  (*set)(void *self, int index);
    void  *dismiss;
    const void *value_class;
    void *(*new_str)(const char *);
    void *(*share_str)(void *);
    void *(*new_obj)(const void *cls, long arg);
    void *(*copy_tile)(void *tile);
    void  (*post)(slot_t slot, void *sender);
    /* optional: the tile's own picture (assets/tile.rgba), as the Analog mod draws its own */
    void  (*set_bitmap)(void *value, void *bitmap);
    void *(*create_bmp)(int, uint64_t, uint64_t, int);
    void *(*lock_bmp)(void *, int, uint64_t, uint64_t, int, int);
    void  (*unlock_bmp)(void *);
    const void *res_bmp;
} ew_syms_t;

static const tg_host *H;
static ew_syms_t g_ew;
static int g_row = -1;              /* the index of the KOOKABURRA row last handed to the menu */
static char g_launch[192];

#define NOTE(lvl, ...) do { if (H) TG_LOG(H, lvl, __VA_ARGS__); } while (0)

/* The menu's launch request (core.menu, tg_request.h) */
static int launch_it(void)
{
    char path[TG_REQUEST_PATH];
    static const char line[] = "kookaburra\n";
    return tg_request_put(g_launch, "kookaburra", line, sizeof line - 1, path, sizeof path);
}

/* ---- the tile's picture: 200x120, as DuStatusMenuUavSwitchIndexedImageMenuItem shows it ---- */
#define TILE_W 200
#define TILE_H 120
static unsigned char g_icon[TILE_W * TILE_H * 4];   /* premultiplied BGRA, as the UI keeps it */
static int g_icon_ok;
static uint64_t xy(int x, int y) { return (uint32_t)x | (uint64_t)(uint32_t)y << 32; }

/* NC01: "NC01", width, height (LE32), RGBA; centred */
static int icon_load(const char *path)
{
    static unsigned char line[TILE_W * 4];
    unsigned char h[12];
    g_icon_ok = 0;
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    if (read(fd, h, 12) == 12 && !memcmp(h, "NC01", 4)) {
        const int w = h[4] | h[5] << 8, n = h[8] | h[9] << 8, x0 = (TILE_W - w) / 2, y0 = (TILE_H - n) / 2;
        g_icon_ok = w > 0 && n > 0 && w <= TILE_W && n <= TILE_H;
        for (int y = 0; g_icon_ok && y < n; y++) {
            if (read(fd, line, (size_t)w * 4) != w * 4) { g_icon_ok = 0; break; }
            for (int x = 0; x < w; x++) {
                unsigned char *d = g_icon + ((y0 + y) * TILE_W + x0 + x) * 4;
                const unsigned a = line[4 * x + 3];
                for (int c = 0; c < 3; c++) d[c] = (unsigned char)((line[4 * x + 2 - c] * a + 127) / 255);
                d[3] = (unsigned char)a;
            }
        }
    }
    close(fd);
    return g_icon_ok;
}

/* A ResourcesBitmap around a new bitmap with the picture, as core.menu and the Analog mod make theirs */
static void *tile_bitmap(void)
{
    if (!g_icon_ok || !g_ew.create_bmp || !g_ew.lock_bmp || !g_ew.unlock_bmp || !g_ew.res_bmp) return NULL;
    unsigned char *raw = g_ew.create_bmp(0, xy(TILE_W, TILE_H), 0, 1);
    unsigned char *lk = raw ? g_ew.lock_bmp(raw, 0, 0, xy(TILE_W, TILE_H), 0, 1) : NULL;
    if (!lk) return NULL;
    unsigned char *px = *(unsigned char **)lk;
    const int dx = *(int *)(lk + 8), dy = *(int *)(lk + 12), ok = px && dx == 4 && dy >= TILE_W * 4;
    for (int y = 0; ok && y < TILE_H; y++) memcpy(px + (long)y * dy, g_icon + y * TILE_W * 4, TILE_W * 4);
    g_ew.unlock_bmp(lk);
    unsigned char *o = ok ? g_ew.new_obj(g_ew.res_bmp, 0) : NULL;
    if (!o) return NULL;
    *(void **)(o + 40) = raw;
    memcpy(o + 48, raw + 12, 4);
    memcpy(o + 52, raw + 20, 4);
    memcpy(o + 56, raw + 4, 8);
    o[65] = 1;
    return o;
}

/* Built anew for every list: EW collects strings and objects that no live object refers to */
static void *make_tile(void *ds, int n)
{
    char *stock = NULL;
    for (int i = 0; i < n && !stock; i++) {
        char *t = g_ew.at(ds, i);
        if (t && *(int32_t *)(t + TILE_TYPE) == TILE_TYPE_UAV_SWITCH) stock = t;
    }
    if (!stock) return NULL;
    void *title = g_ew.new_str("KOOKABURRA");
    void *value = g_ew.new_obj(g_ew.value_class, 0);
    void *icon = value && g_ew.set_bitmap ? tile_bitmap() : NULL;
    if (icon) g_ew.set_bitmap(value, icon);         /* without it, the stock tile's own picture */
    char *tile = title && value ? g_ew.copy_tile(stock) : NULL;
    if (!tile) return NULL;
    title = g_ew.share_str(title);
    *(void **)(tile + TILE_TITLE) = title;
    *(void **)(tile + TILE_IDENT) = title;
    *(void **)(tile + TILE_VALUE) = value;
    return tile;
}

static int hook_size(void *ds)
{
    const int n = g_ew.size(ds);
    return n > 0 ? n + 1 : n;
}

static void *hook_at(void *ds, int index)
{
    const int n = g_ew.size(ds);
    if (n <= 0 || index != n) return g_ew.at(ds, index);
    void *tile = make_tile(ds, n);
    g_row = tile ? index : -1;
    if (!tile) NOTE(TG_INFO, "no KOOKABURRA row: tile not built");
    return tile;                    /* the radio group skips NULL */
}

static void hook_set(void *self, int index)
{
    if (g_row < 0 || index != g_row) { g_ew.set(self, index); return; }
    if (launch_it() == 0) NOTE(TG_INFO, "KOOKABURRA -> the live picture");
    else { NOTE(TG_WARN, "KOOKABURRA pressed, but the launch request cannot be written"); return; }
    /* Posted, not called: the pressed row is still on the stack */
    g_ew.post((slot_t){ self, g_ew.dismiss }, self);
}

/* ---- install ---- */

/* Vtable and GOT are RELRO: read-only after load, and left read-only */
static int poke(void **slot, void *value)
{
    const uintptr_t ps = 4096;                  /* (sysconf's numbers differ between the C libraries) */
    void *page = (void *)((uintptr_t)slot & ~(ps - 1));
    if (mprotect(page, ps, PROT_READ | PROT_WRITE) != 0) return 0;
    __atomic_store_n(slot, value, __ATOMIC_RELEASE);
    mprotect(page, ps, PROT_READ);
    return 1;
}

static int row_install(const ew_syms_t *s)
{
    if (!s->ds_vmt || !s->set_slot || !s->dismiss || !s->value_class || !s->new_str || !s->share_str ||
        !s->new_obj || !s->copy_tile || !s->post) {
        NOTE(TG_WARN, "aircraft row: not installed, a symbol is missing");
        return 0;
    }
    void **size = &s->ds_vmt[SLOT_SIZE], **at = &s->ds_vmt[SLOT_AT];
    if (*size == (void *)hook_size) return 0;      /* it is there already */
    g_ew = *s;
    g_ew.size = (int (*)(void *))*size;         /* what is there, whoever put it */
    g_ew.at = (void *(*)(void *, int))*at;
    g_ew.set = (void (*)(void *, int))*s->set_slot;
    if (!g_ew.size || !g_ew.at || !g_ew.set) {
        NOTE(TG_WARN, "aircraft row: not installed, a slot is empty");
        return 0;
    }
    /* Size last: the list must not grow before At and the setter know the extra row */
    if (!poke(s->set_slot, (void *)hook_set) || !poke(at, (void *)hook_at) || !poke(size, (void *)hook_size)) {
        NOTE(TG_ERROR, "aircraft row: not installed, mprotect failed");
        return 0;
    }
    NOTE(TG_INFO, "aircraft row: KOOKABURRA added to Select Aircraft");
    return 1;
}

#ifdef ROW_TEST
void row_reset(void) { memset(&g_ew, 0, sizeof g_ew); g_row = -1; }
void row_paths(const char *launch) { snprintf(g_launch, sizeof g_launch, "%s", launch); }
void *row_hook_size(void) { return (void *)hook_size; }
void *row_hook_at(void) { return (void *)hook_at; }
void *row_hook_set(void) { return (void *)hook_set; }
#else   /* the device side */

#include <dlfcn.h>

static int build_ok(const char *prop)
{
    const size_t len = strlen(BUILD_LINE);
    while (prop) {
        if (!strncmp(prop, BUILD_LINE, len) && (prop[len] == 0 || prop[len] == '\n' || prop[len] == '\r')) return 1;
        prop = strchr(prop, '\n');
        if (prop) prop++;
    }
    return 0;
}

static void resolve(void *h, ew_syms_t *s)
{
    memset(s, 0, sizeof *s);
#define SYM(field, name) (*(void **)(&s->field) = dlsym(h, name))
    SYM(ds_vmt, "__vmt_DuStatusMenuUavSwitchItemMenuDataSource");
    SYM(dismiss, "DuStatusMenuUavSwitchDataSource_DismissCurrentMenu");
    SYM(value_class, "__vmt_MxBindableMenuItemIndexedImageValue");
    SYM(new_str, "EwNewStringAnsi");
    SYM(share_str, "EwShareString");
    SYM(new_obj, "EwNewObjectIndirect");
    SYM(copy_tile, "MxBindableMenuItemData_CreateCopy");
    SYM(post, "EwPostSignal");
    SYM(set_bitmap, "MxBindableMenuItemIndexedImageValue_OnSetBitmap");
    SYM(create_bmp, "EwCreateBitmap");
    SYM(lock_bmp, "EwLockBitmap");
    SYM(unlock_bmp, "EwUnlockBitmap");
    SYM(res_bmp, "__vmt_ResourcesBitmap");
#undef SYM
    if (s->ds_vmt) s->set_slot = (void **)((char *)s->ds_vmt + SET_GOT_FROM_VMT);
}

/* The loader runs before dji_glasses has loaded libew_gls.so */
static void *worker(void *arg)
{
    (void)arg;
    for (int i = 0; i < 160; i++) {     /* up to 40 s */
        void *h = dlopen("libew_gls.so", RTLD_NOW | RTLD_NOLOAD);
        if (!h) h = dlopen("/system/lib64/libew_gls.so", RTLD_NOW | RTLD_NOLOAD);
        if (h) {
            usleep(SETTLE_MS * 1000);
            ew_syms_t s;
            resolve(h, &s);
            row_install(&s);
            return NULL;
        }
        usleep(250 * 1000);
    }
    NOTE(TG_WARN, "aircraft row: not installed, libew_gls.so never loaded");
    return NULL;
}

#define PUBLIC __attribute__((visibility("default")))
PUBLIC const char tg_mod_id[] = "kookaburra";
PUBLIC const int tg_mod_sdk_major = 1, tg_mod_sdk_minor = 5, tg_mod_sdk_patch = 0;      /* what it uses is there since then */

PUBLIC int tg_mod_init(const tg_host *host)
{
    H = host;
    snprintf(g_launch, sizeof g_launch, "%s/%s", TG_PATH_RUN, TG_FILE_LAUNCH);
    char buf[16384];
    const int fd = open("/system/build.prop", O_RDONLY | O_CLOEXEC);
    const ssize_t n = fd >= 0 ? read(fd, buf, sizeof buf - 1) : -1;
    if (fd >= 0) close(fd);
    buf[n > 0 ? n : 0] = 0;
    if (!build_ok(buf)) {       /* the offsets are for this one build */
        TG_LOG(H, TG_WARN, "aircraft row: off, needs the firmware of build " TG_STOCK_MENU_BUILD);
        return 0;
    }
    char tile[256];
    if (H->path(TG_PATH_KIND_FILES, NULL, tile, (int)sizeof tile - 24) > 0) {
        strcat(tile, "/assets/tile.rgba");
        if (!icon_load(tile)) TG_LOG(H, TG_INFO, "aircraft row: no tile picture, the stock one shows");
    }
    pthread_t th;
    if (pthread_create(&th, NULL, worker, NULL) != 0) TG_LOG(H, TG_ERROR, "aircraft row: off, no worker thread");
    else pthread_detach(th);
    return 0;                   /* never a failed module: without the row the goggles work as before */
}
#endif
