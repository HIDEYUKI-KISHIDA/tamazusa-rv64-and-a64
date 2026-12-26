/* tzhome.c — Tamazusa のホーム画面（PHONE の形の最小版）。Wayland のクライアントとして動く。
 *   構成の参考: Phosh などの「シェルは合成役とは別のクライアント」という分け方（★ 自作の部分: 見た目、起動の仕組み）。
 *   窓は xdg-shell の全画面。大きなタイルを指で押して離すと、そのアプリを起動する。
 *   アプリの起動は、先に分けておいた小さな補助プロセスに 1 バイト送って頼む（絵の共有メモリを持ったまま fork しないため）。
 *   タイルは 3 つ（絵は数字。文字の描画は次の段）:  1 = 赤、2 = 緑、3 = 青 のデモ窓（wlclient）。 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#if defined(__has_include)
# if __has_include("font8x8_basic.h")
#  include "font8x8_basic.h"          /* 8x8 の字形（公開されたもの、パブリックドメイン）third_party/font8x8。なければ文字は出さない */
#  define HAVE_FONT 1
# endif
#endif

#define NTILE 3
/* ドック: 画面の下（ホームの帯の上）に固定した、アプリのアイコンの列。上の広い所は、あとで格子やウィジェットを置くために空ける */
#define TILE_W 88
#define TILE_H 88
#define TILE_Y 598
#define DOCK_GAP 40                         /* アイコンの間 */
#define DOCK_PAD 32                         /* ドックの端とアイコンの間 */
#define DOCK_Y 584
#define DOCK_H 134
#define DOCK_W (NTILE * TILE_W + (NTILE - 1) * DOCK_GAP + 2 * DOCK_PAD)     /* アイコンが増えると、ドックは横に広がる（中央ぞろえ） */
#define DOCK_X ((1024 - DOCK_W) / 2)
static int tile_x(int i) { return DOCK_X + DOCK_PAD + i * (TILE_W + DOCK_GAP); }
static const char *const tile_label[NTILE] = { "Red", "Green", "Blue" };
static const uint32_t tile_color[NTILE] = { 0x00e06030u, 0x0030a060u, 0x003070e0u };
static const char *const app_color[NTILE] = { "0x00a03030", "0x0030a030", "0x003030a0" };   /* 起動するデモ窓の色（タイルとは別の色） */
static const uint8_t glyph[NTILE][7] = {
    { 0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e },
    { 0x0e, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1f },
    { 0x1e, 0x01, 0x01, 0x0e, 0x01, 0x01, 0x1e },
};

struct home {
    struct wl_compositor *comp;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct wl_touch *touch;
    struct xdg_wm_base *wm;
    int configured, cfg_w, cfg_h, w, h, down_tile, helper_fd, quit;
    uint32_t *px;
};

static int tile_at(int x, int y)
{
    int i;
    for (i = 0; i < NTILE; i++)
        if (x >= tile_x(i) && x < tile_x(i) + TILE_W && y >= TILE_Y && y < TILE_Y + TILE_H) return i;
    return -1;
}

/* 角の丸い四角（r = 丸みの半径） */
static void fill_round(struct home *c, int x0, int y0, int w, int h, int r, uint32_t col)
{
    int x, y;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            int cx = x < r ? r - x : (x > w - 1 - r ? x - (w - 1 - r) : 0);
            int cy = y < r ? r - y : (y > h - 1 - r ? y - (h - 1 - r) : 0);
            int px = x0 + x, py = y0 + y;
            if (cx * cx + cy * cy > r * r) continue;
            if (px >= 0 && py >= 0 && px < c->w && py < c->h) c->px[py * c->w + px] = col;
        }
}

/* 8x8 の字形を scale 倍で描く。字形の 1 行は 1 バイトで、下位ビットが左 */
static void draw_text(struct home *c, int x0, int y0, const char *t, int scale, uint32_t color)
{
#ifdef HAVE_FONT
    for (; *t; t++, x0 += 8 * scale) {
        unsigned ch = (unsigned char)*t;
        int gy, gx, y, x;
        if (ch >= 128) continue;
        for (gy = 0; gy < 8; gy++)
            for (gx = 0; gx < 8; gx++)
                if (font8x8_basic[ch][gy] & (1 << gx))
                    for (y = 0; y < scale; y++)
                        for (x = 0; x < scale; x++) {
                            int px = x0 + gx * scale + x, py = y0 + gy * scale + y;
                            if (px >= 0 && py >= 0 && px < c->w && py < c->h) c->px[py * c->w + px] = color;
                        }
    }
#else
    (void)c; (void)x0; (void)y0; (void)t; (void)scale; (void)color;
#endif
}

static void draw_home(struct home *c)
{
    int i, x, y, gx, gy;
    /* 背景: 全面に和紙（仕様書の和紙色 #EDE9E4 に、ごく細かいざらつき。x86_64 の元の絵に差し替える予定の仮のもの） */
    for (y = 0; y < c->h; y++)
        for (x = 0; x < c->w; x++) {
            unsigned n = ((((unsigned)x * 73856093u) ^ ((unsigned)y * 19349663u)) >> 9) & 3u;
            c->px[y * c->w + x] = ((0xedu - n) << 16) | ((0xe9u - n) << 8) | (0xe4u - n);
        }
    fill_round(c, DOCK_X, DOCK_Y, DOCK_W, DOCK_H, 30, 0x00d3cdc4u);      /* ドックの台（角が丸い） */
    for (i = 0; i < NTILE; i++) {
        fill_round(c, tile_x(i), TILE_Y, TILE_W, TILE_H, 20, tile_color[i]);   /* アイコンも角を丸く */
        for (gy = 0; gy < 7; gy++)
            for (gx = 0; gx < 5; gx++)
                if (glyph[i][gy] & (0x10 >> gx))
                    for (y = 0; y < 7; y++)
                        for (x = 0; x < 7; x++) {
                            int px = tile_x(i) + 26 + gx * 7 + x, py = TILE_Y + 19 + gy * 7 + y;
                            if (px < c->w && py < c->h) c->px[py * c->w + px] = 0x00ffffffu;
                        }
    }
    draw_text(c, 16, 12, "Tamazusa", 2, 0x00333333u);                 /* 上の帯（のちにステータスバー） */
    for (i = 0; i < NTILE; i++) {                                         /* タイルの名前（タイルの下、中央ぞろえ） */
        int len = (int)strlen(tile_label[i]);
        draw_text(c, tile_x(i) + (TILE_W - len * 16) / 2, TILE_Y + TILE_H + 6, tile_label[i], 2, 0x00333333u);
    }
    for (y = 752; y < 758 && y < c->h; y++)          /* 下の「ホームの線」。この帯を押すと、どのアプリからでもここへ戻る */
        for (x = 412; x < 612 && x < c->w; x++) c->px[y * c->w + x] = 0x00666666u;
}

/* ---- タッチ ---- */
static void t_down(void *d, struct wl_touch *t, uint32_t serial, uint32_t time, struct wl_surface *sf, int32_t id, wl_fixed_t x, wl_fixed_t y)
{ struct home *c = d; (void)t; (void)serial; (void)time; (void)sf; (void)id; c->down_tile = tile_at(wl_fixed_to_int(x), wl_fixed_to_int(y)); }
static void t_up(void *d, struct wl_touch *t, uint32_t serial, uint32_t time, int32_t id)
{
    struct home *c = d;
    (void)t; (void)serial; (void)time; (void)id;
    /* 押した所と離した所が同じタイルなら、起動（離した位置は motion で追う代わりに、押したタイルだけで決める簡単な形） */
    if (c->down_tile >= 0) {
        char b = (char)('0' + c->down_tile);
        if (write(c->helper_fd, &b, 1) == 1) printf("[tzhome] OK   launch tile %d\n", c->down_tile + 1);
        c->down_tile = -1;
    }
}
static void t_motion(void *d, struct wl_touch *t, uint32_t time, int32_t id, wl_fixed_t x, wl_fixed_t y)
{ (void)d; (void)t; (void)time; (void)id; (void)x; (void)y; }
static void t_frame(void *d, struct wl_touch *t) { (void)d; (void)t; }
static void t_cancel(void *d, struct wl_touch *t) { struct home *c = d; (void)t; c->down_tile = -1; }
static const struct wl_touch_listener touch_l = { t_down, t_up, t_motion, t_frame, t_cancel };

static void seat_caps(void *d, struct wl_seat *seat, uint32_t caps)
{
    struct home *c = d;
    if ((caps & WL_SEAT_CAPABILITY_TOUCH) && c->touch == NULL) {
        c->touch = wl_seat_get_touch(seat);
        wl_touch_add_listener(c->touch, &touch_l, c);
    }
}
static void seat_name(void *d, struct wl_seat *seat, const char *n) { (void)d; (void)seat; (void)n; }
static const struct wl_seat_listener seat_l = { seat_caps, seat_name };

static void wm_ping(void *d, struct xdg_wm_base *wm, uint32_t serial) { (void)d; xdg_wm_base_pong(wm, serial); }
static const struct xdg_wm_base_listener wm_l = { wm_ping };
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial)
{ struct home *c = d; xdg_surface_ack_configure(xs, serial); c->configured = 1; }
static const struct xdg_surface_listener xs_l = { xs_configure };
static void tl_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st)
{ struct home *c = d; (void)t; (void)st; c->cfg_w = w; c->cfg_h = h; }
static void tl_close(void *d, struct xdg_toplevel *t) { struct home *c = d; (void)t; c->quit = 1; }
static const struct xdg_toplevel_listener tl_l = { tl_configure, tl_close };

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver)
{
    struct home *c = d;
    if (strcmp(iface, "wl_compositor") == 0) c->comp = wl_registry_bind(r, name, &wl_compositor_interface, ver < 4 ? ver : 4);
    else if (strcmp(iface, "wl_shm") == 0) c->shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (strcmp(iface, "xdg_wm_base") == 0) {
        c->wm = wl_registry_bind(r, name, &xdg_wm_base_interface, ver < 2 ? ver : 2);
        xdg_wm_base_add_listener(c->wm, &wm_l, c);
    } else if (strcmp(iface, "wl_seat") == 0) {
        c->seat = wl_registry_bind(r, name, &wl_seat_interface, ver < 5 ? ver : 5);
        wl_seat_add_listener(c->seat, &seat_l, c);
    }
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t name) { (void)d; (void)r; (void)name; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };

/* ---- 起動の補助プロセス: 1 バイト(タイルの番号)を受けて、アプリを起動する ---- */
static void helper_main(int rfd)
{
    char b;
    while (read(rfd, &b, 1) == 1) {
        int i = b - '0';
        pid_t pid;
        if (i < 0 || i >= NTILE) continue;
        pid = fork();
        if (pid == 0) {
            char *argv[] = { "wlclient.elf", (char *)app_color[i], "320", "200", "100000", "6", NULL };
            execv("wlclient.elf", argv);
            _exit(127);
        }
        while (waitpid(-1, NULL, WNOHANG) > 0) { }
    }
    while (waitpid(-1, NULL, 0) > 0) { }            /* ホームが終わったら、起動したアプリが終わるのを待って自分も終わる */
    _exit(0);
}

int main(void)
{
    struct home c;
    struct wl_display *dpy = NULL;
    struct wl_registry *reg;
    struct wl_surface *surf;
    struct xdg_surface *xs;
    struct xdg_toplevel *tl;
    struct wl_shm_pool *pool;
    struct wl_buffer *buf;
    struct timespec ts = { 0, 50 * 1000 * 1000 };
    int pfd[2], mfd, tries;
    pid_t helper;
    size_t size;

    memset(&c, 0, sizeof(c));
    c.down_tile = -1;
    if (getenv("XDG_RUNTIME_DIR") == NULL) setenv("XDG_RUNTIME_DIR", "/tmp", 1);
    if (pipe(pfd) != 0) { puts("[tzhome] NG   pipe"); return 1; }
    helper = fork();                                    /* 絵の共有メモリを持つ前に分ける */
    if (helper == 0) { close(pfd[1]); helper_main(pfd[0]); }
    close(pfd[0]);
    c.helper_fd = pfd[1];
    for (tries = 0; tries < 200 && dpy == NULL; tries++) {      /* 合成役が待ち口を作るまで待つ（最大 10 秒） */
        dpy = wl_display_connect(NULL);
        if (dpy == NULL) nanosleep(&ts, NULL);
    }
    if (dpy == NULL) { puts("[tzhome] NG   connect"); return 1; }
    reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, &c);
    if (wl_display_roundtrip(dpy) < 0 || wl_display_roundtrip(dpy) < 0 || c.comp == NULL || c.shm == NULL || c.wm == NULL) {
        puts("[tzhome] NG   registry");
        return 1;
    }
    surf = wl_compositor_create_surface(c.comp);
    xs = xdg_wm_base_get_xdg_surface(c.wm, surf);
    xdg_surface_add_listener(xs, &xs_l, &c);
    tl = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(tl, &tl_l, &c);
    xdg_toplevel_set_title(tl, "Home");
    xdg_toplevel_set_app_id(tl, "tamazusa.home");
    wl_surface_commit(surf);
    for (tries = 0; tries < 20 && !c.configured; tries++)
        if (wl_display_roundtrip(dpy) < 0) break;
    if (!c.configured) { puts("[tzhome] NG   no configure"); return 1; }
    c.w = (c.cfg_w > 0 && c.cfg_w <= 1024) ? c.cfg_w : 1024;
    c.h = (c.cfg_h > 0 && c.cfg_h <= 768) ? c.cfg_h : 768;
    size = (size_t)c.w * c.h * 4;
    mfd = memfd_create("tzhome", MFD_CLOEXEC);
    if (mfd < 0 || ftruncate(mfd, (off_t)size) != 0) { puts("[tzhome] NG   memfd"); return 1; }
    c.px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, mfd, 0);
    if (c.px == MAP_FAILED) { puts("[tzhome] NG   mmap"); return 1; }
    pool = wl_shm_create_pool(c.shm, mfd, (int)size);
    buf = wl_shm_pool_create_buffer(pool, 0, c.w, c.h, c.w * 4, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(mfd);
    draw_home(&c);
    wl_surface_attach(surf, buf, 0, 0);
    wl_surface_damage(surf, 0, 0, c.w, c.h);
    wl_surface_commit(surf);
    printf("[tzhome] OK   home screen shown %dx%d\n", c.w, c.h);
    while (!c.quit && wl_display_dispatch(dpy) != -1) { }
    puts("[tzhome] closing");
    close(c.helper_fd);                                 /* 補助プロセスが、アプリの終了を待って終わる */
    waitpid(helper, NULL, 0);
    return 0;
}
