/* wlclient.c — 最小の Wayland クライアント（libwayland-client だけ）
 *   wl_compositor と wl_shm を使い、memfd の絵を 1 枚の窓にして、フレームのたびに縞を動かす。
 *   使い方: wlclient [色 0xRRGGBB] [幅] [高さ] [フレーム数]   つなぎ先は WAYLAND_DISPLAY（XDG_RUNTIME_DIR の中）
 *   tzcomp.c の自己試験からは、WLCLIENT_NO_MAIN を定義して取り込み、wlclient_run を直接呼ぶ。 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/mman.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"

struct wlc {
    struct wl_compositor *comp;
    struct wl_shm *shm;
    struct wl_surface *surf;
    struct wl_buffer *buf;
    uint32_t *px;
    struct wl_seat *seat;
    struct xdg_wm_base *wm;
    struct xdg_surface *xs;
    struct xdg_toplevel *tl;
    int configured, cfg_w, cfg_h, use_xdg, quit_on_tap;
    struct wl_touch *touch;
    int w, h, frame, max_frames, done, want_touch, got_down, got_up, tx, ty;
    uint32_t color;
};

static void wlc_draw(struct wlc *c)
{
    int x, y, sx = (c->frame * 8) % c->w;
    for (y = 0; y < c->h; y++)
        for (x = 0; x < c->w; x++)
            c->px[y * c->w + x] = (x >= sx && x < sx + 16) ? 0x00ffffffu : c->color;
}

static void wlc_commit(struct wlc *c);

static void wlc_frame_done(void *data, struct wl_callback *cb, uint32_t time)
{
    struct wlc *c = data;
    (void)time;
    wl_callback_destroy(cb);
    c->frame++;
    if (c->frame >= c->max_frames && (!c->want_touch || c->got_up)) {
        c->done = 1;
        return;
    }
    wlc_draw(c);
    wlc_commit(c);
}
static const struct wl_callback_listener wlc_frame_l = { wlc_frame_done };

static void wlc_commit(struct wlc *c)
{
    struct wl_callback *cb = wl_surface_frame(c->surf);
    wl_callback_add_listener(cb, &wlc_frame_l, c);
    wl_surface_attach(c->surf, c->buf, 0, 0);
    wl_surface_damage(c->surf, 0, 0, c->w, c->h);
    wl_surface_commit(c->surf);
}

static void t_down(void *d, struct wl_touch *t, uint32_t serial, uint32_t time, struct wl_surface *sf, int32_t id, wl_fixed_t x, wl_fixed_t y)
{ struct wlc *c = d; (void)t; (void)serial; (void)time; (void)sf; (void)id; c->got_down = 1; c->tx = wl_fixed_to_int(x); c->ty = wl_fixed_to_int(y); }
static void t_up(void *d, struct wl_touch *t, uint32_t serial, uint32_t time, int32_t id)
{ struct wlc *c = d; (void)t; (void)serial; (void)time; (void)id; if (c->got_down) c->got_up = 1; if (c->quit_on_tap) c->done = 1; }
static void t_motion(void *d, struct wl_touch *t, uint32_t time, int32_t id, wl_fixed_t x, wl_fixed_t y)
{ (void)d; (void)t; (void)time; (void)id; (void)x; (void)y; }
static void t_frame(void *d, struct wl_touch *t) { (void)d; (void)t; }
static void t_cancel(void *d, struct wl_touch *t) { (void)d; (void)t; }
static const struct wl_touch_listener wlc_touch_l = { t_down, t_up, t_motion, t_frame, t_cancel };

static void seat_caps(void *d, struct wl_seat *seat, uint32_t caps)
{
    struct wlc *c = d;
    if ((caps & WL_SEAT_CAPABILITY_TOUCH) && c->touch == NULL) {
        c->touch = wl_seat_get_touch(seat);
        wl_touch_add_listener(c->touch, &wlc_touch_l, c);
    }
}
static void seat_name(void *d, struct wl_seat *seat, const char *name) { (void)d; (void)seat; (void)name; }
static const struct wl_seat_listener wlc_seat_l = { seat_caps, seat_name };

static void wm_ping(void *d, struct xdg_wm_base *wm, uint32_t serial) { (void)d; xdg_wm_base_pong(wm, serial); }
static const struct xdg_wm_base_listener wlc_wm_l = { wm_ping };
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial)
{ struct wlc *c = d; xdg_surface_ack_configure(xs, serial); c->configured = 1; }
static const struct xdg_surface_listener wlc_xs_l = { xs_configure };
static void tl_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st)
{ struct wlc *c = d; (void)t; (void)st; c->cfg_w = w; c->cfg_h = h; }
static void tl_close(void *d, struct xdg_toplevel *t) { struct wlc *c = d; (void)t; c->done = 1; }
static const struct xdg_toplevel_listener wlc_tl_l = { tl_configure, tl_close };

static void wlc_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver)
{
    struct wlc *c = d;
    if (strcmp(iface, "wl_compositor") == 0)
        c->comp = wl_registry_bind(r, name, &wl_compositor_interface, ver < 4 ? ver : 4);
    else if (strcmp(iface, "xdg_wm_base") == 0) {
        c->wm = wl_registry_bind(r, name, &xdg_wm_base_interface, ver < 2 ? ver : 2);
        xdg_wm_base_add_listener(c->wm, &wlc_wm_l, c);
    } else if (strcmp(iface, "wl_seat") == 0) {
        c->seat = wl_registry_bind(r, name, &wl_seat_interface, ver < 5 ? ver : 5);
        wl_seat_add_listener(c->seat, &wlc_seat_l, c);
    } else if (strcmp(iface, "wl_shm") == 0)
        c->shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
}
static void wlc_global_remove(void *d, struct wl_registry *r, uint32_t name) { (void)d; (void)r; (void)name; }
static const struct wl_registry_listener wlc_reg_l = { wlc_global, wlc_global_remove };

/* 成功 0。once のときは、1 フレーム出たら終わる */
/* flags: 1 = タッチを待つ、2 = xdg-shell の窓にする（大きさは合成役の configure に従う）、4 = 押して離したら閉じる */
int wlclient_run(struct wl_display *dpy, uint32_t color, int w, int h, int frames, int flags)
{
    struct wlc c;
    struct wl_registry *reg;
    struct wl_shm_pool *pool;
    int mfd;
    size_t size = (size_t)w * h * 4;

    memset(&c, 0, sizeof(c));
    c.color = color; c.w = w; c.h = h; c.max_frames = frames; c.want_touch = flags & 1; c.use_xdg = (flags & 2) != 0; c.quit_on_tap = (flags & 4) != 0;
    int want_touch = flags & 1;
    if (dpy == NULL) { puts("[wlclient] NG   connect"); return 1; }
    reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &wlc_reg_l, &c);
    if (wl_display_roundtrip(dpy) < 0 || c.comp == NULL || c.shm == NULL || wl_display_roundtrip(dpy) < 0) {
        puts("[wlclient] NG   registry (wl_compositor / wl_shm)");
        return 1;
    }
    if (c.use_xdg) {
        int tries;
        if (c.wm == NULL) { puts("[wlclient] NG   no xdg_wm_base"); return 1; }
        c.surf = wl_compositor_create_surface(c.comp);
        c.xs = xdg_wm_base_get_xdg_surface(c.wm, c.surf);
        xdg_surface_add_listener(c.xs, &wlc_xs_l, &c);
        c.tl = xdg_surface_get_toplevel(c.xs);
        xdg_toplevel_add_listener(c.tl, &wlc_tl_l, &c);
        xdg_toplevel_set_title(c.tl, "wlclient");
        xdg_toplevel_set_app_id(c.tl, "tamazusa.wlclient");
        wl_surface_commit(c.surf);                      /* 最初の commit（絵なし）→ configure を待つ */
        for (tries = 0; tries < 20 && !c.configured; tries++)
            if (wl_display_roundtrip(dpy) < 0) break;
        if (!c.configured) { puts("[wlclient] NG   no xdg configure"); return 1; }
        if (c.cfg_w > 0 && c.cfg_h > 0 && c.cfg_w <= 1024 && c.cfg_h <= 768) { w = c.cfg_w; h = c.cfg_h; c.w = w; c.h = h; }
        size = (size_t)w * h * 4;
        printf("[wlclient] OK   xdg configure %dx%d\n", w, h);
    }
    mfd = memfd_create("wlclient", MFD_CLOEXEC);
    if (mfd < 0 || ftruncate(mfd, (off_t)size) != 0) { puts("[wlclient] NG   memfd"); return 1; }
    c.px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, mfd, 0);
    if (c.px == MAP_FAILED) { puts("[wlclient] NG   mmap"); return 1; }
    pool = wl_shm_create_pool(c.shm, mfd, (int)size);
    c.buf = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(mfd);
    if (c.surf == NULL) c.surf = wl_compositor_create_surface(c.comp);
    wlc_draw(&c);
    wlc_commit(&c);
    while (!c.done && wl_display_dispatch(dpy) != -1) {
    }
    printf("[wlclient] %s %d frames shown\n", c.done ? "OK  " : "NG  ", c.frame);
    if (want_touch) printf("[wlclient] %s touch down at %d,%d, up %d\n", (c.got_down && c.got_up) ? "OK  " : "NG  ", c.tx, c.ty, c.got_up);
    if (c.tl) xdg_toplevel_destroy(c.tl);
    if (c.xs) xdg_surface_destroy(c.xs);
    wl_surface_destroy(c.surf);
    wl_buffer_destroy(c.buf);
    wl_registry_destroy(reg);
    wl_display_disconnect(dpy);
    return c.done ? 0 : 1;
}

#ifndef WLCLIENT_NO_MAIN
int main(int argc, char **argv)
{
    uint32_t color = argc > 1 ? (uint32_t)strtoul(argv[1], NULL, 0) : 0x003070c0u;
    int w = argc > 2 ? atoi(argv[2]) : 320, h = argc > 3 ? atoi(argv[3]) : 200;
    int frames = argc > 4 ? atoi(argv[4]) : 600;
    int flags = argc > 5 ? atoi(argv[5]) : 2;
    if (w < 16 || h < 16 || w > 1024 || h > 768) { puts("usage: wlclient [0xRRGGBB] [w] [h] [frames]"); return 2; }
    return wlclient_run(wl_display_connect(NULL), color, w, h, frames, flags);
}
#endif
