/* tzcomp.c — Tamazusa の最小の Wayland 合成役（libwayland-server と /dev/fb1 だけ）
 *   作りの参考: Wayland の標準の動き（wl_compositor・wl_surface・wl_shm・wl_callback）と、weston などの合成役の基本の流れ
 *   （commit で絵を取り込み、一定の間隔で重ねて描き、描いたあとにフレームの通知を返す）。
 *   ★ 自作の部分: commit のときにバッファを写し取ってすぐ release する（保持しない）単純な作り。窓の並べ方、カーソルの形。
 *   できること（第 2 段・PHONE の形）: wl_compositor・wl_shm・wl_output、窓は 1 枚だけ全画面（新しい窓が前面）、フレームの通知、
 *   wl_seat の wl_touch（いまのマウス位置とボタンを「指 1 本」として前面の窓へ届ける）。
 *   xdg-shell（xdg_wm_base・xdg_surface・xdg_toplevel）: 窓は常に画面全体の大きさを configure で指示（PHONE の形）。
 *   まだ: ポップアップ(xdg_popup)、マルチタッチ(ABS_MT)、PAD / DESKTOP の窓の扱い、ポインタ・キーボード、画面キーボード。
 *   使い方: tzcomp            名前つきの待ち口 wayland-0（XDG_RUNTIME_DIR、なければ /tmp）で待つ
 *           tzcomp --selftest 自分で子（wlclient）を動かし、画面に出た絵を確かめて終わる
 *           tzcomp --selftest2 tzhome（ホーム画面）を動かし、タイル→アプリ起動→下の帯でホームへ戻る、を確かめて終わる */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <wayland-server.h>
#include "xdg-shell-server-protocol.h"

#define WLCLIENT_NO_MAIN
#include "wlclient.c"          /* 自己試験で使う、クライアント側 */

#define SCR_W 1024
#define SCR_H 768
#define BG    0x002b3a55u
#define FRAME_MS 16

struct surface {
    struct wl_resource *res;
    struct wl_resource *pending_buf;        /* attach されたもの（commit で取り込む） */
    int pending_attached;
    uint32_t *px;                           /* 取り込んだ絵（XRGB に直したもの） */
    int w, h, x, y;
    struct wl_list pending_frames;          /* 次の commit で有効になる frame の通知 */
    struct wl_list ready_frames;            /* 次に描いたあと、通知を返すもの */
    struct wl_resource *xdg;                /* xdg_surface */
    struct wl_resource *toplevel;
    int cfg_sent;
    char app_id[40];
    char title[40];
    int anim_on, anim_started, anim_x, anim_y;            /* 開くときの拡大: 押した位置から全画面へ */
    uint32_t anim_t0;
    struct wl_list link;                    /* 下から上の順 */
};

struct fcb { struct wl_resource *res; struct wl_list link; };

/* 窓の大きさと置き場所。ふつうは画面いっぱい。--phone では縦長 360x640 を画面の真ん中に置く（★自作。実機の画面は縦長なので、その形で確かめるため） */
/* 前面の窓が消えたとき(アプリを閉じる・ホームが起動のために終わる)、次の窓が出るまで、その最後の絵を出し続ける（--launch のとき）。
 * 窓の絵の持ち主から絵そのものを引き取るので、コピーはしない。★自作 */
static uint32_t *ghost_px;
static int ghost_w, ghost_h, ghost_x, ghost_y;
static pid_t launcher_pid = -1;
static int terminating;
static int splash_hold;   /* 1: 起動画面を残す（--launch で、最初の窓が出るまで） */
static int launch_mode;   /* --launch: 起動役 tzlauncher を子として動かし、ふつうに動かし続ける */
static int hold_s;   /* --hold N: 見せるために、終わる前に N 秒そのままにする */
static int win_w = SCR_W, win_h = SCR_H, win_ox, win_oy;

static struct wl_display *dpy;
static struct wl_list surfaces;
static uint32_t *fb;
static int fbfd = -1, dirty = 1, cur_x = SCR_W / 2, cur_y = SCR_H / 2, nsurf;
static int selftest, verified;
static struct wl_event_source *timer;
static int tap_x, tap_y, tap_valid;         /* 直前に押した位置（アプリが開くときの拡大の出発点） */
static uint32_t tap_ms;
#define ANIM_MS 400
static struct surface *touch_target;        /* 指が下りた窓 */
static struct surface *top_surface(void);
static void home_raise(void);
static struct surface *below_surface(struct surface *top);
#define HOME_STRIP 24                       /* 画面の下のこの高さの帯から上へはじくと、ホームへ戻る（アプリには届けない） */
#define HOME_SWIPE 48                       /* 上へこれだけ動いたら「はじいた」とみなす */
static int strip_active, strip_y0;
#define HOME_APP_ID "tamazusa.home"
static int touch_stage;                     /* 自己試験: 0 まだ 1 下ろした 2 上げた */

static uint32_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

/* ---- frame の通知 ---- */
static void fcb_destroy(struct wl_resource *r)
{
    struct fcb *f = wl_resource_get_user_data(r);
    wl_list_remove(&f->link);
    free(f);
}

/* ---- wl_surface ---- */
static void s_destroy_req(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void s_attach(struct wl_client *c, struct wl_resource *r, struct wl_resource *b, int32_t x, int32_t y)
{
    struct surface *s = wl_resource_get_user_data(r);
    (void)c; (void)x; (void)y;
    s->pending_buf = b;
    s->pending_attached = 1;
}
static void s_damage(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h)
{ (void)c; (void)r; (void)x; (void)y; (void)w; (void)h; }
static void s_frame(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
    struct surface *s = wl_resource_get_user_data(r);
    struct fcb *f = calloc(1, sizeof(*f));
    if (f == NULL) { wl_client_post_no_memory(c); return; }
    f->res = wl_resource_create(c, &wl_callback_interface, 1, id);
    if (f->res == NULL) { free(f); wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(f->res, NULL, f, fcb_destroy);
    wl_list_insert(s->pending_frames.prev, &f->link);
}
static void s_region(struct wl_client *c, struct wl_resource *r, struct wl_resource *region)
{ (void)c; (void)r; (void)region; }
static void s_commit(struct wl_client *c, struct wl_resource *r)
{
    struct surface *s = wl_resource_get_user_data(r);
    (void)c;
    if (s->pending_attached) {
        int had = s->px != NULL;
        struct wl_shm_buffer *sb = s->pending_buf ? wl_shm_buffer_get(s->pending_buf) : NULL;
        if (sb != NULL) {
            int w = wl_shm_buffer_get_width(sb), h = wl_shm_buffer_get_height(sb), stride = wl_shm_buffer_get_stride(sb), y, x;
            uint32_t fmt = wl_shm_buffer_get_format(sb);
            if (w > 0 && h > 0 && w <= SCR_W * 2 && h <= SCR_H * 2) {
                if (s->w != w || s->h != h) {
                    free(s->px);
                    s->px = malloc((size_t)w * h * 4);
                    s->w = s->px ? w : 0;
                    s->h = s->px ? h : 0;
                }
                if (s->px != NULL) {
                    const uint8_t *src;
                    wl_shm_buffer_begin_access(sb);
                    src = wl_shm_buffer_get_data(sb);
                    for (y = 0; y < h; y++) {
                        const uint32_t *row = (const uint32_t *)(src + (size_t)y * stride);
                        for (x = 0; x < w; x++) {
                            uint32_t p = row[x];
                            if (fmt == WL_SHM_FORMAT_ARGB8888 && (p >> 24) != 0xff) {
                                uint32_t a = p >> 24, bgp = BG;     /* 背景の色との簡単な合成 */
                                uint32_t r = (((p >> 16) & 0xff) * a + ((bgp >> 16) & 0xff) * (255 - a)) / 255;
                                uint32_t g = (((p >> 8) & 0xff) * a + ((bgp >> 8) & 0xff) * (255 - a)) / 255;
                                uint32_t b = ((p & 0xff) * a + (bgp & 0xff) * (255 - a)) / 255;
                                p = (r << 16) | (g << 8) | b;
                            }
                            s->px[y * w + x] = p & 0x00ffffffu;
                        }
                    }
                    wl_shm_buffer_end_access(sb);
                }
            }
        } else if (s->pending_buf == NULL) {
            free(s->px);                    /* attach(NULL): 窓を隠す */
            s->px = NULL;
            s->w = s->h = 0;
        }
        if (!had && s->px != NULL && tap_valid && now_ms() - tap_ms < 6000) {      /* 初めて絵が出た窓: 押した位置から開く */
            s->anim_on = 1;
            s->anim_t0 = now_ms();
            s->anim_x = tap_x;
            s->anim_y = tap_y;
            tap_valid = 0;
        }
        if (s->pending_buf != NULL) {
            wl_buffer_send_release(s->pending_buf);     /* 写し取ったので、すぐ返す */
        }
        s->pending_buf = NULL;
        s->pending_attached = 0;
    }
    if (s->xdg != NULL && s->toplevel != NULL && !s->cfg_sent) {      /* 最初の commit: 全画面で configure */
        struct wl_array st;
        uint32_t *v;
        wl_array_init(&st);
        v = wl_array_add(&st, sizeof(uint32_t)); if (v) *v = XDG_TOPLEVEL_STATE_FULLSCREEN;
        v = wl_array_add(&st, sizeof(uint32_t)); if (v) *v = XDG_TOPLEVEL_STATE_ACTIVATED;
        xdg_toplevel_send_configure(s->toplevel, win_w, win_h, &st);
        wl_array_release(&st);
        xdg_surface_send_configure(s->xdg, wl_display_next_serial(dpy));
        s->cfg_sent = 1;
    }
    wl_list_insert_list(s->ready_frames.prev, &s->pending_frames);
    wl_list_init(&s->pending_frames);
    dirty = 1;
}
static void s_transform(struct wl_client *c, struct wl_resource *r, int32_t t) { (void)c; (void)r; (void)t; }
static void s_scale(struct wl_client *c, struct wl_resource *r, int32_t t) { (void)c; (void)r; (void)t; }
static void s_offset(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y) { (void)c; (void)r; (void)x; (void)y; }

static const struct wl_surface_interface surface_impl = {
    .destroy = s_destroy_req, .attach = s_attach, .damage = s_damage, .frame = s_frame,
    .set_opaque_region = s_region, .set_input_region = s_region, .commit = s_commit,
    .set_buffer_transform = s_transform, .set_buffer_scale = s_scale, .damage_buffer = s_damage, .offset = s_offset,
};

static void surface_gone(struct wl_resource *r)
{
    struct surface *s = wl_resource_get_user_data(r);
    if (touch_target == s) touch_target = NULL;
    if (launch_mode && s->px != NULL && top_surface() == s && below_surface(s) == NULL) {   /* 下に窓（常駐のホーム）が残るときは、その窓がすぐ見えるので、ゴーストは要らない */
        free(ghost_px);
        ghost_px = s->px; ghost_w = s->w; ghost_h = s->h; ghost_x = s->x; ghost_y = s->y;
        s->px = NULL;
    }
    {   /* 窓が消えるとき、まだ返していない frame の通知も片づける。残すと、あとで resource が消えるときに、解放済みの窓の link を触ってしまう（★自作の直し） */
        struct fcb *f, *tmp;
        wl_list_for_each_safe(f, tmp, &s->pending_frames, link) wl_resource_destroy(f->res);
        wl_list_for_each_safe(f, tmp, &s->ready_frames, link) wl_resource_destroy(f->res);
    }
    wl_list_remove(&s->link);
    free(s->px);
    free(s);
    dirty = 1;
}

/* ---- xdg-shell ---- */
static void noop_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }

static void tl_noop(struct wl_client *c, struct wl_resource *r) { (void)c; (void)r; }
static void tl_set_parent(struct wl_client *c, struct wl_resource *r, struct wl_resource *p) { (void)c; (void)r; (void)p; }
static void tl_title(struct wl_client *c, struct wl_resource *r, const char *t)
{
    struct surface *s = wl_resource_get_user_data(r);
    (void)c;
    if (s != NULL && t != NULL) { strncpy(s->title, t, sizeof(s->title) - 1); s->title[sizeof(s->title) - 1] = 0; }
}
static void tl_app_id(struct wl_client *c, struct wl_resource *r, const char *t)
{
    struct surface *s = wl_resource_get_user_data(r);
    (void)c;
    if (s != NULL && t != NULL) { strncpy(s->app_id, t, sizeof(s->app_id) - 1); s->app_id[sizeof(s->app_id) - 1] = 0; }
}
static void tl_menu(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial, int32_t x, int32_t y)
{ (void)c; (void)r; (void)seat; (void)serial; (void)x; (void)y; }
static void tl_move(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial)
{ (void)c; (void)r; (void)seat; (void)serial; }
static void tl_resize(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial, uint32_t e)
{ (void)c; (void)r; (void)seat; (void)serial; (void)e; }
static void tl_size(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h) { (void)c; (void)r; (void)w; (void)h; }
static void tl_fs(struct wl_client *c, struct wl_resource *r, struct wl_resource *o) { (void)c; (void)r; (void)o; }
static const struct xdg_toplevel_interface toplevel_impl = {
    .destroy = noop_destroy, .set_parent = tl_set_parent, .set_title = tl_title, .set_app_id = tl_app_id,
    .show_window_menu = tl_menu, .move = tl_move, .resize = tl_resize, .set_max_size = tl_size, .set_min_size = tl_size,
    .set_maximized = tl_noop, .unset_maximized = tl_noop, .set_fullscreen = tl_fs, .unset_fullscreen = tl_noop,
    .set_minimized = tl_noop,
};
static void toplevel_gone(struct wl_resource *r)
{
    struct surface *s = wl_resource_get_user_data(r);
    if (s != NULL && s->toplevel == r) { s->toplevel = NULL; s->cfg_sent = 0; }
}

static void xs_get_toplevel(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
    struct surface *s = wl_resource_get_user_data(r);
    struct wl_resource *t;
    if (s == NULL) return;
    t = wl_resource_create(c, &xdg_toplevel_interface, wl_resource_get_version(r), id);
    if (t == NULL) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(t, &toplevel_impl, s, toplevel_gone);
    s->toplevel = t;
}
static void xs_get_popup(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *parent, struct wl_resource *pos)
{
    (void)c; (void)id; (void)parent; (void)pos;
    wl_resource_post_error(r, XDG_WM_BASE_ERROR_ROLE, "popups are not supported yet");
}
static void xs_geometry(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h)
{ (void)c; (void)r; (void)x; (void)y; (void)w; (void)h; }
static void xs_ack(struct wl_client *c, struct wl_resource *r, uint32_t serial) { (void)c; (void)r; (void)serial; }
static const struct xdg_surface_interface xs_impl = { noop_destroy, xs_get_toplevel, xs_get_popup, xs_geometry, xs_ack };
static void xs_gone(struct wl_resource *r)
{
    struct surface *s = wl_resource_get_user_data(r);
    if (s != NULL && s->xdg == r) s->xdg = NULL;
}

static void pos_i(struct wl_client *c, struct wl_resource *r, int32_t a, int32_t b) { (void)c; (void)r; (void)a; (void)b; }
static void pos_rect(struct wl_client *c, struct wl_resource *r, int32_t a, int32_t b, int32_t d, int32_t e)
{ (void)c; (void)r; (void)a; (void)b; (void)d; (void)e; }
static void pos_u(struct wl_client *c, struct wl_resource *r, uint32_t a) { (void)c; (void)r; (void)a; }
static void pos_v(struct wl_client *c, struct wl_resource *r) { (void)c; (void)r; }
static const struct xdg_positioner_interface positioner_impl = {
    noop_destroy, pos_i, pos_rect, pos_u, pos_u, pos_u, pos_i, pos_v, pos_i, pos_u,
};

static void wm_create_positioner(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
    struct wl_resource *p = wl_resource_create(c, &xdg_positioner_interface, wl_resource_get_version(r), id);
    if (p == NULL) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(p, &positioner_impl, NULL, NULL);
}
static void wm_get_xdg_surface(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surf)
{
    struct surface *s = wl_resource_get_user_data(surf);
    struct wl_resource *x;
    x = wl_resource_create(c, &xdg_surface_interface, wl_resource_get_version(r), id);
    if (x == NULL) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(x, &xs_impl, s, xs_gone);
    s->xdg = x;
}
static void wm_pong(struct wl_client *c, struct wl_resource *r, uint32_t serial) { (void)c; (void)r; (void)serial; }
static const struct xdg_wm_base_interface wm_impl = { noop_destroy, wm_create_positioner, wm_get_xdg_surface, wm_pong };
static void bind_wm(struct wl_client *c, void *data, uint32_t ver, uint32_t id)
{
    struct wl_resource *r = wl_resource_create(c, &xdg_wm_base_interface, ver, id);
    (void)data;
    if (r == NULL) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &wm_impl, NULL, NULL);
}

/* ---- wl_region（形は使わないので受けるだけ） ---- */
static void rg_destroy(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static void rg_rect(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h)
{ (void)c; (void)r; (void)x; (void)y; (void)w; (void)h; }
static const struct wl_region_interface region_impl = { rg_destroy, rg_rect, rg_rect };

/* ---- wl_compositor ---- */
static void comp_create_surface(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
    struct surface *s = calloc(1, sizeof(*s));
    if (s == NULL) { wl_client_post_no_memory(c); return; }
    s->res = wl_resource_create(c, &wl_surface_interface, wl_resource_get_version(r), id);
    if (s->res == NULL) { free(s); wl_client_post_no_memory(c); return; }
    wl_list_init(&s->pending_frames);
    wl_list_init(&s->ready_frames);
    s->x = win_ox;                          /* PHONE の形: 前面の 1 枚だけ、左上に全画面で出す（★自作の単純な作り） */
    s->y = win_oy;
    nsurf++;
    wl_resource_set_implementation(s->res, &surface_impl, s, surface_gone);
    wl_list_insert(surfaces.prev, &s->link);    /* 末尾 = 一番上 */
}
static void comp_create_region(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
    struct wl_resource *rg = wl_resource_create(c, &wl_region_interface, wl_resource_get_version(r), id);
    if (rg == NULL) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(rg, &region_impl, NULL, NULL);
}
static const struct wl_compositor_interface comp_impl = { comp_create_surface, comp_create_region };
static void bind_compositor(struct wl_client *c, void *data, uint32_t ver, uint32_t id)
{
    struct wl_resource *r = wl_resource_create(c, &wl_compositor_interface, ver, id);
    (void)data;
    if (r == NULL) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &comp_impl, NULL, NULL);
}

/* ---- wl_output ---- */
static void out_release(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct wl_output_interface out_impl = { out_release };
static void bind_output(struct wl_client *c, void *data, uint32_t ver, uint32_t id)
{
    struct wl_resource *r = wl_resource_create(c, &wl_output_interface, ver < 3 ? ver : 3, id);
    (void)data;
    if (r == NULL) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &out_impl, NULL, NULL);
    wl_output_send_geometry(r, 0, 0, 0, 0, WL_OUTPUT_SUBPIXEL_UNKNOWN, "Tamazusa", "virtio-gpu", WL_OUTPUT_TRANSFORM_NORMAL);
    wl_output_send_mode(r, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED, win_w, win_h, 60000);
    if (ver >= 2) {
        wl_output_send_scale(r, 1);
        wl_output_send_done(r);
    }
}

/* ---- wl_seat / wl_touch ---- */
struct tres { struct wl_resource *res; struct wl_list link; };
static struct wl_list touches;
static int touch_active;                    /* 指が下りている間 1 */
static int touch_got;                       /* 試験用: 届けた回数 */

static void tr_gone(struct wl_resource *r)
{
    struct tres *t = wl_resource_get_user_data(r);
    wl_list_remove(&t->link);
    free(t);
}
static void tr_release(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct wl_touch_interface touch_impl = { tr_release };

static void seat_get_pointer(struct wl_client *c, struct wl_resource *r, uint32_t id) { (void)c; (void)r; (void)id; }
static void seat_get_keyboard(struct wl_client *c, struct wl_resource *r, uint32_t id) { (void)c; (void)r; (void)id; }
static void seat_get_touch(struct wl_client *c, struct wl_resource *r, uint32_t id)
{
    struct tres *t = calloc(1, sizeof(*t));
    if (t == NULL) { wl_client_post_no_memory(c); return; }
    t->res = wl_resource_create(c, &wl_touch_interface, wl_resource_get_version(r), id);
    if (t->res == NULL) { free(t); wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(t->res, &touch_impl, t, tr_gone);
    wl_list_insert(touches.prev, &t->link);
}
static void seat_release(struct wl_client *c, struct wl_resource *r) { (void)c; wl_resource_destroy(r); }
static const struct wl_seat_interface seat_impl = { seat_get_pointer, seat_get_keyboard, seat_get_touch, seat_release };
static void bind_seat(struct wl_client *c, void *data, uint32_t ver, uint32_t id)
{
    struct wl_resource *r = wl_resource_create(c, &wl_seat_interface, ver < 5 ? ver : 5, id);
    (void)data;
    if (r == NULL) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(r, &seat_impl, NULL, NULL);
    wl_seat_send_capabilities(r, WL_SEAT_CAPABILITY_TOUCH);
    if (ver >= 2) wl_seat_send_name(r, "tamazusa-touch");
}

/* kind: 0 下りた 1 動いた 2 上がった。前面の窓の持ち主のクライアントへ届ける */
static void touch_send(int kind, int x, int y)
{
    struct surface *s = kind == 0 ? top_surface() : touch_target;
    struct tres *t;
    uint32_t tm = now_ms(), serial;
    if (kind == 0 && (x < win_ox || x >= win_ox + win_w || y < win_oy || y >= win_oy + win_h)) return;   /* 窓の外は無視 */
    if (kind == 0 && y >= win_oy + win_h - HOME_STRIP) { strip_active = 1; strip_y0 = y; return; }   /* 下の帯: はじきの始まり（アプリには届けない） */
    if (strip_active) {
        if (kind == 1 && strip_y0 - y >= HOME_SWIPE) { strip_active = 0; home_raise(); }     /* 上へはじいた → ホーム */
        else if (kind == 2) {                                                                  /* ちょんと押して離しただけ(マウスで押す場合)でも、ホームへ戻る(自設計) */
            strip_active = 0;
            if (strip_y0 - y < 12 && y - strip_y0 < 12) home_raise();
        }
        return;
    }
    if (kind == 0) { tap_x = x; tap_y = y; tap_ms = now_ms(); tap_valid = 1; }
    if (s == NULL) return;
    if (kind == 0) touch_target = s;
    serial = wl_display_next_serial(dpy);
    wl_list_for_each(t, &touches, link) {
        if (wl_resource_get_client(t->res) != wl_resource_get_client(s->res)) continue;
        if (kind == 0) wl_touch_send_down(t->res, serial, tm, s->res, 0, wl_fixed_from_int(x - s->x), wl_fixed_from_int(y - s->y));
        else if (kind == 1) wl_touch_send_motion(t->res, tm, 0, wl_fixed_from_int(x - s->x), wl_fixed_from_int(y - s->y));
        else wl_touch_send_up(t->res, serial, tm, 0);
        wl_touch_send_frame(t->res);
        touch_got++;
    }
    if (kind == 2) touch_target = NULL;
}

/* ---- 描く ---- */
static const char *const arrow[] = {
    "X          ", "XX         ", "X.X        ", "X..X       ", "X...X      ", "X....X     ", "X.....X    ",
    "X......X   ", "X.......X  ", "X........X ", "X.....XXXXX", "X..X..X    ", "X.X X..X   ", "XX  X..X   ",
    "X    X..X  ", "     X..X  ", "      XX   ", 0,
};

static void draw_cursor(void)
{
    int y, x;
    for (y = 0; arrow[y]; y++)
        for (x = 0; arrow[y][x]; x++) {
            int px = cur_x + x, py = cur_y + y;
            if (arrow[y][x] == ' ' || px < 0 || py < 0 || px >= SCR_W || py >= SCR_H) continue;
            fb[py * SCR_W + px] = arrow[y][x] == 'X' ? 0x00000000u : 0x00ffffffu;
        }
}

static struct surface *top_surface(void)
{
    struct surface *s;
    for (s = wl_container_of(surfaces.prev, s, link); &s->link != &surfaces; s = wl_container_of(s->link.prev, s, link))
        if (s->px != NULL) return s;
    return NULL;
}

static void home_raise(void)
{
    struct surface *h;
    if (launch_mode) {                          /* ホームは常駐（起動役が裏に残す）。「ホームへ戻る」= 前面のアプリを閉じる。閉じるとホームの窓がそのまま前に出る */
        struct surface *t = top_surface();
        if (t != NULL && t->toplevel != NULL && strncmp(t->title, "Tamazusa Home", 13) != 0) {
            xdg_toplevel_send_close(t->toplevel);
            wl_display_flush_clients(dpy);
        }
        return;
    }
    wl_list_for_each(h, &surfaces, link)
        if (h->px != NULL && strcmp(h->app_id, HOME_APP_ID) == 0) {
            wl_list_remove(&h->link);
            wl_list_insert(surfaces.prev, &h->link);
            dirty = 1;
            return;
        }
}

static void copy_surface(struct surface *s)
{
    int y, x;
    for (y = 0; y < s->h; y++) {
        int py = s->y + y;
        if (py < 0 || py >= SCR_H) continue;
        for (x = 0; x < s->w; x++) {
            int px = s->x + x;
            if (px < 0 || px >= SCR_W) continue;
            fb[py * SCR_W + px] = s->px[y * s->w + x];
        }
    }
}

/* 窓の絵を、(rx,ry) から rw x rh に拡大・縮小して描く（最近傍） */
static void draw_scaled(struct surface *s, int rx, int ry, int rw, int rh)
{
    static int xmap[SCR_W + 1];
    int y, x;
    if (rw <= 0 || rh <= 0 || rw > SCR_W) return;
    for (x = 0; x < rw; x++) xmap[x] = (int)((long)x * s->w / rw);
    for (y = 0; y < rh; y++) {
        int py = ry + y;
        const uint32_t *row;
        if (py < 0 || py >= SCR_H) continue;
        row = s->px + (int)((long)y * s->h / rh) * s->w;
        for (x = 0; x < rw; x++) {
            int px = rx + x;
            if (px < 0 || px >= SCR_W) continue;
            fb[py * SCR_W + px] = row[xmap[x]];
        }
    }
}

/* 前面の窓の 1 つ下の（絵のある）窓 */
static struct surface *below_surface(struct surface *top)
{
    struct surface *s;
    for (s = wl_container_of(top->link.prev, s, link); &s->link != &surfaces; s = wl_container_of(s->link.prev, s, link))
        if (s->px != NULL) return s;
    return NULL;
}

static void compose(void)
{
    struct surface *s = top_surface();
    int i;
    uint32_t el = (s != NULL && s->anim_on) ? now_ms() - s->anim_t0 : 0;
    if (s != NULL && s->anim_on && el < ANIM_MS) {  /* 開くところ: 下の窓（ホーム）を背に、押した位置から全画面へ広げる */
        struct surface *b = below_surface(s);
        int t = (int)(el * 256 / ANIM_MS), e = 256 - (256 - t) * (256 - t) / 256;      /* 0..256、はじめが速く、終わりがゆっくり */
        int x0 = s->anim_x - 44, y0 = s->anim_y - 33;
        int rx = x0 * (256 - e) / 256, ry = y0 * (256 - e) / 256;
        int rw = 88 + (SCR_W - 88) * e / 256, rh = 66 + (SCR_H - 66) * e / 256;
        int first = !s->anim_started;
        dirty = 1;                              /* 動いている間は、次の周期も描く */
        if (first) {                            /* 最初の 1 枚だけ、背（ホーム）を全部描く。広がる四角は大きくなる一方なので、あとは四角だけ描けばよい */
            for (i = 0; i < SCR_W * SCR_H; i++) fb[i] = BG;
            if (b != NULL) copy_surface(b);
            s->anim_started = 1;
        }
        draw_scaled(s, rx, ry, rw, rh);
        if (first) {
            draw_cursor();
            ioctl(fbfd, 0x4606, 0);
        } else {
            uint32_t r[4];
            int cx0 = rx < 0 ? 0 : rx, cy0 = ry < 0 ? 0 : ry;
            int cx1 = rx + rw > SCR_W ? SCR_W : rx + rw, cy1 = ry + rh > SCR_H ? SCR_H : ry + rh;
            r[0] = (uint32_t)cx0; r[1] = (uint32_t)cy0; r[2] = (uint32_t)(cx1 - cx0); r[3] = (uint32_t)(cy1 - cy0);
            ioctl(fbfd, 0x4680, r);             /* 変わった四角だけ装置へ */
        }
        return;
    }
    if (s != NULL) { s->anim_on = 0; s->anim_started = 0; free(ghost_px); ghost_px = NULL; splash_hold = 0; }
    else if (splash_hold && ghost_px == NULL) return;   /* 窓がまだ無いあいだは、起動画面（桜と Tamazusa）をそのまま残す */
    for (i = 0; i < SCR_W * SCR_H; i++) fb[i] = BG;
    if (s != NULL) copy_surface(s);
    else if (ghost_px != NULL) {                /* 次の窓が出るまで、消えた窓の最後の絵 */
        struct surface g;
        memset(&g, 0, sizeof g);
        g.px = ghost_px; g.w = ghost_w; g.h = ghost_h; g.x = ghost_x; g.y = ghost_y;
        copy_surface(&g);
    }
    draw_cursor();
    ioctl(fbfd, 0x4606, 0);                 /* 画面全体を装置へ */
}

static void notify_frames(void)
{
    struct surface *s;
    uint32_t t = now_ms();
    wl_list_for_each(s, &surfaces, link) {
        struct fcb *f, *tmp;
        wl_list_for_each_safe(f, tmp, &s->ready_frames, link) {
            wl_callback_send_done(f->res, t);
            wl_resource_destroy(f->res);        /* fcb_destroy が link を外す */
        }
    }
}

/* ---- 自己試験 2（ホーム画面 + アプリの起動 + ホームへ戻る）---- */
static int st2, st2_ok, st2_tick;
#define HOME_PIX (606 * SCR_W + 350)        /* ドックのアイコン 1 の左上の内側（数字が描かれない所） */
static int top_is_home(void)
{
    struct surface *s = top_surface();
    return s != NULL && strcmp(s->app_id, HOME_APP_ID) == 0;
}
static void st2_step(void)
{
    struct surface *s;
    switch (st2) {
    case 0:     /* ホームが出ていること → タイル 1 を押す */
        if (top_is_home() && fb[HOME_PIX] == 0x00e06030u) {
            puts("[tzcomp] OK   home screen is shown (front window, tile 1 visible)");
            touch_send(0, 384, 642);
            st2 = 1;
        }
        break;
    case 1: touch_send(2, 384, 642); st2 = 2; break;
    case 2:     /* アプリが前面に出ていること */
        s = top_surface();
        if (s != NULL && !top_is_home() && s->w == SCR_W && fb[300 * SCR_W + 500] == 0x00a03030u) {
            puts("[tzcomp] OK   tile 1 launched the app, it is shown in front of home");
            touch_send(0, 500, 750);        /* 下の端から上へはじく */
            touch_send(1, 500, 690);
            st2 = 3;
        }
        break;
    case 3: touch_send(2, 500, 690); st2 = 4; break;
    case 4:     /* ホームが前に戻っていること */
        if (top_is_home() && fb[HOME_PIX] == 0x00e06030u) {
            puts("[tzcomp] OK   the bottom strip brought home back to the front (swipe up from the bottom edge)");
            st2_ok = 1;
            st2 = 5;
        }
        break;
    default: break;
    }
    st2_tick++;
}

static int on_timer(void *data)
{
    (void)data;
    if (dirty) {
        dirty = 0;
        compose();
        if (selftest == 1 && !verified) {
            /* 窓 (40,40) の中ほどが、クライアントの色になっていて、窓の外は背景であること */
            struct surface *s = top_surface();
            if (s != NULL && s->w == SCR_W && s->h == SCR_H && fb[60 * SCR_W + 100] == 0x00ff8000u
                && fb[300 * SCR_W + 500] == 0x00ff8000u && fb[(SCR_H - 1) * SCR_W + (SCR_W - 1)] == 0x00ff8000u) {
                verified = 1;
                puts("[tzcomp] OK   the xdg-shell window fills the whole screen (PHONE: front window only)");
            }
        }
        notify_frames();
    }
    if (launcher_pid > 0 && waitpid(launcher_pid, NULL, WNOHANG) == launcher_pid) {   /* 起動役が終わった → 窓が無ければ終える */
        launcher_pid = -1;
        terminating = 1;
        wl_display_terminate(dpy);
    }
    if (selftest == 2) st2_step();
    if (selftest == 1 && verified) {                 /* 指を 1 回ぶん、(100,60) に下ろして上げる */
        if (touch_stage == 0) { touch_send(0, 100, 60); touch_stage = 1; }
        else if (touch_stage == 1) { touch_send(2, 100, 60); touch_stage = 2; }
    }
    wl_event_source_timer_update(timer, FRAME_MS);
    return 0;
}

/* ---- 終了: キーボード(/dev/input/event0)の ESC ---- */
static int on_key(int fd, uint32_t mask, void *data)
{
    struct { long sec, usec; uint16_t type, code; int32_t value; } e;
    (void)mask; (void)data;
    while (read(fd, &e, sizeof(e)) == (ssize_t)sizeof(e))
        if (e.type == 1 && e.code == 1 && e.value == 1) { terminating = 1; wl_display_terminate(dpy); }     /* KEY_ESC */
    return 0;
}

/* 各窓へ「閉じる」を送り、窓が無くなるのを待つ（最大 5 秒）。接続の切断には頼らない */
static void close_all_windows(void)
{
    struct surface *s;
    int i;
    wl_list_for_each(s, &surfaces, link)
        if (s->toplevel != NULL) xdg_toplevel_send_close(s->toplevel);
    wl_display_flush_clients(dpy);
    for (i = 0; i < 100 && !wl_list_empty(&surfaces); i++) {
        wl_event_loop_dispatch(wl_display_get_event_loop(dpy), 50);
        wl_display_flush_clients(dpy);
    }
}

/* ---- 入力: /dev/input/event1（マウス・タブレット。位置は画面全体の絶対値）---- */
struct ev { long sec, usec; uint16_t type, code; int32_t value; };
static int on_input(int fd, uint32_t mask, void *data)
{
    struct ev e;
    int moved = 0;
    (void)mask; (void)data;
    while (read(fd, &e, sizeof(e)) == (ssize_t)sizeof(e)) {
        if (e.type == 3 && e.code == 0) { cur_x = e.value; moved = 1; if (touch_active) touch_send(1, cur_x, cur_y); }      /* ABS_X */
        else if (e.type == 3 && e.code == 1) { cur_y = e.value; moved = 1; if (touch_active) touch_send(1, cur_x, cur_y); } /* ABS_Y */
        else if (e.type == 1 && e.code == 0x110) {                               /* BTN_LEFT = 指の接触 */
            if (e.value && !touch_active) { touch_active = 1; touch_send(0, cur_x, cur_y); }
            else if (!e.value && touch_active) { touch_active = 0; touch_send(2, cur_x, cur_y); }
        }
    }
    if (moved) dirty = 1;
    return 0;
}

static int setup_display(void)
{
    struct wl_event_loop *loop;
    wl_list_init(&surfaces);
    wl_list_init(&touches);
    dpy = wl_display_create();
    if (dpy == NULL) { puts("[tzcomp] NG   wl_display_create"); return -1; }
    wl_global_create(dpy, &wl_compositor_interface, 4, NULL, bind_compositor);
    wl_global_create(dpy, &wl_output_interface, 3, NULL, bind_output);
    wl_global_create(dpy, &wl_seat_interface, 5, NULL, bind_seat);
    wl_global_create(dpy, &xdg_wm_base_interface, 2, NULL, bind_wm);
    if (wl_display_init_shm(dpy) != 0) { puts("[tzcomp] NG   wl_display_init_shm"); return -1; }
    loop = wl_display_get_event_loop(dpy);
    timer = wl_event_loop_add_timer(loop, on_timer, NULL);
    if (timer == NULL) { puts("[tzcomp] NG   timer"); return -1; }
    wl_event_source_timer_update(timer, FRAME_MS);
    return 0;
}

static int open_screen(void)
{
    fbfd = open("/dev/fb1", O_RDWR);
    if (fbfd < 0) { printf("[tzcomp] NG   open /dev/fb1: %s\n", strerror(errno)); return -1; }
    fb = mmap(NULL, (size_t)SCR_W * SCR_H * 4, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fb == MAP_FAILED) { puts("[tzcomp] NG   mmap /dev/fb1"); return -1; }
    return 0;
}

/* tzhome を起動して、名前つきの待ち口で受け、ホーム画面・アプリの起動・ホームへ戻る、を確かめる */
static int run_selftest2(void)
{
    pid_t pid;
    int i, status = 0, done = 0;
    puts("[tzcomp] self test 2: home screen + app launch + back to home");
    if (getenv("XDG_RUNTIME_DIR") == NULL) setenv("XDG_RUNTIME_DIR", "/tmp", 1);
    pid = fork();                                       /* 画面を開く前に分ける */
    if (pid == 0) {
        char *argv[] = { "tzhome.elf", NULL };
        execv("tzhome.elf", argv);
        _exit(127);
    }
    if (setup_display() != 0 || open_screen() != 0) return 1;
    if (wl_display_add_socket(dpy, "wayland-0") != 0) { puts("[tzcomp] NG   wl_display_add_socket"); return 1; }
    for (i = 0; i < 1200 && st2 < 5; i++) {
        wl_event_loop_dispatch(wl_display_get_event_loop(dpy), 50);
        wl_display_flush_clients(dpy);
    }
    done = st2_ok;
    {   /* 後始末: 各窓へ「閉じる」を送り、窓が無くなるのを待つ（接続の切断に頼らない）。待つのは時間切れ付き */
        struct surface *s;
        puts("[tzcomp] closing the windows");
        wl_list_for_each(s, &surfaces, link)
            if (s->toplevel != NULL) xdg_toplevel_send_close(s->toplevel);
        wl_display_flush_clients(dpy);
        for (i = 0; i < 100 && !wl_list_empty(&surfaces); i++) {
            wl_event_loop_dispatch(wl_display_get_event_loop(dpy), 50);
            wl_display_flush_clients(dpy);
        }
        printf("[tzcomp] %s windows left: %s\n", wl_list_empty(&surfaces) ? "OK  " : "NG  ", wl_list_empty(&surfaces) ? "none" : "some");
        if (!wl_list_empty(&surfaces)) done = 0;
    }
    wl_display_destroy(dpy);
    munmap(fb, (size_t)SCR_W * SCR_H * 4);
    close(fbfd);
    {   /* tzhome が終わるのを待つ。10 秒で諦めて、止まらずに結果を出す */
        struct timespec ts = { 0, 50 * 1000 * 1000 };
        pid_t w = 0;
        for (i = 0; i < 200; i++) {
            w = waitpid(pid, &status, WNOHANG);
            if (w == pid) break;
            nanosleep(&ts, NULL);
        }
        printf("[tzcomp] %s tzhome exit\n", w == pid ? "OK  " : "NG  ");
        if (w != pid) done = 0;
    }
    puts(done ? "[tzcomp] PASS2" : "[tzcomp] FAIL2");
    return done ? 0 : 1;
}

/* ---- 自己試験 3（Qt の Wayland クライアント）: 指定したアプリを子として起動し、その窓が前面に出て、指で押せることを確かめる ---- */
static int run_selftest3(const char *app)
{
    pid_t pid;
    int i, status = 0, shown = 0, done = 0;
    printf("[tzcomp] self test 3: Qt Wayland client (%s)\n", app);
    if (getenv("XDG_RUNTIME_DIR") == NULL) setenv("XDG_RUNTIME_DIR", "/tmp", 1);
    pid = fork();                                       /* 画面を開く前に分ける */
    if (pid == 0) {
        char *argv[] = { (char *)app, NULL };
        setenv("QT_QPA_PLATFORM", "wayland", 1);
        setenv("WAYLAND_DISPLAY", "wayland-0", 1);
        setenv("QT_QPA_FONTDIR", "/", 1);
        setenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1", 1);
        execv(app, argv);
        _exit(127);
    }
    if (setup_display() != 0 || open_screen() != 0) return 1;
    if (wl_display_add_socket(dpy, "wayland-0") != 0) { puts("[tzcomp] NG   wl_display_add_socket"); return 1; }
    for (i = 0; i < 1200 && done < 3; i++) {
        struct surface *t;
        wl_event_loop_dispatch(wl_display_get_event_loop(dpy), 50);
        wl_display_flush_clients(dpy);
        t = top_surface();
        if (dirty) { dirty = 0; compose(); notify_frames(); }
        if (done == 0 && t != NULL && t->px != NULL && t->w > 0) {
            printf("[tzcomp] OK   the Qt window is shown (%dx%d)\n", t->w, t->h);
            shown = 1; done = 1;
            if (win_w != SCR_W && (t->w != win_w || t->h != win_h)) { printf("[tzcomp] NG   the window is not %dx%d\n", win_w, win_h); shown = 0; }
        } else if (done == 1 && i % 40 == 0) {
            touch_send(0, win_ox + win_w / 2, win_oy + 300); touch_send(2, win_ox + win_w / 2, win_oy + 300);   /* 画面の中ほどを押す */
            done = 2;
        } else if (done == 2 && i % 40 == 20) {
            done = 3;
        }
    }
    for (i = 0; i < hold_s * 20; i++) {
        wl_event_loop_dispatch(wl_display_get_event_loop(dpy), 50);
        wl_display_flush_clients(dpy);
        if (dirty) { dirty = 0; compose(); notify_frames(); }
    }
    {
        struct surface *s;
        puts("[tzcomp] closing the windows");
        wl_list_for_each(s, &surfaces, link)
            if (s->toplevel != NULL) xdg_toplevel_send_close(s->toplevel);
        wl_display_flush_clients(dpy);
        for (i = 0; i < 100 && !wl_list_empty(&surfaces); i++) {
            wl_event_loop_dispatch(wl_display_get_event_loop(dpy), 50);
            wl_display_flush_clients(dpy);
        }
    }
    wl_display_destroy(dpy);
    munmap(fb, (size_t)SCR_W * SCR_H * 4);
    close(fbfd);
    {
        struct timespec ts = { 0, 50 * 1000 * 1000 };
        pid_t w = 0;
        for (i = 0; i < 100; i++) {
            w = waitpid(pid, &status, WNOHANG);
            if (w == pid) break;
            nanosleep(&ts, NULL);
        }
        if (w != pid) { kill(pid, SIGTERM); waitpid(pid, &status, 0); puts("[tzcomp] NG   the app did not end on close"); shown = 0; }
        else printf("[tzcomp] OK   app exit status %d\n", WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    }
    puts(shown ? "[tzcomp] PASS3" : "[tzcomp] FAIL3");
    return shown ? 0 : 1;
}

/* ---- 自己試験 4（ホーム画面から始めて、アプリを起動し、閉じてホームへ戻る）----
 *   起動役 tzlauncher.elf を子として動かす（ホームとアプリは Qt の Wayland クライアント）。子の出力は管でこちらに集め、
 *   「QT home ready」「QT btn 時計 x y」「QT clock ready」を目印に進める。
 *   流れ: ホームの窓 → 時計のタイルを押す → 時計の窓 → 閉じる → ホームの窓がもう一度 → 閉じる → 起動役が終わる */
static int run_selftest4(void)
{
    pid_t pid;
    int i, status = 0, stage = 0, ok = 1, homes = 0, clocks = 0, tx = -1, ty = -1, pfd[2], fill = 0, exited = 0;
    char buf[2048];
    printf("[tzcomp] self test 4: home -> clock -> back to home (launcher %s)\n", "tzlauncher.elf");
    if (getenv("XDG_RUNTIME_DIR") == NULL) setenv("XDG_RUNTIME_DIR", "/tmp", 1);
    if (pipe(pfd) != 0) { puts("[tzcomp] NG   pipe"); return 1; }
    pid = fork();                                       /* 画面を開く前に分ける */
    if (pid == 0) {
        char *argv[] = { "tzlauncher.elf", NULL };
        close(pfd[0]);
        dup2(pfd[1], 1);
        dup2(pfd[1], 2);
        setenv("QT_QPA_PLATFORM", "wayland", 1);
        setenv("WAYLAND_DISPLAY", "wayland-0", 1);
        setenv("QT_QPA_FONTDIR", "/", 1);
        setenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1", 1);
        execv("tzlauncher.elf", argv);
        _exit(127);
    }
    close(pfd[1]);
    fcntl(pfd[0], F_SETFL, fcntl(pfd[0], F_GETFL) | O_NONBLOCK);
    if (setup_display() != 0 || open_screen() != 0) return 1;
    if (wl_display_add_socket(dpy, "wayland-0") != 0) { puts("[tzcomp] NG   wl_display_add_socket"); return 1; }
    for (i = 0; i < 3600 && stage < 5; i++) {
        struct surface *t;
        ssize_t n;
        char *nl;
        wl_event_loop_dispatch(wl_display_get_event_loop(dpy), 50);
        wl_display_flush_clients(dpy);
        if (dirty) { dirty = 0; compose(); notify_frames(); }
        n = read(pfd[0], buf + fill, sizeof buf - 1 - (size_t)fill);
        if (n > 0) fill += (int)n;
        buf[fill] = 0;
        while ((nl = strchr(buf, '\n')) != NULL) {
            char line[256];
            int ln = (int)(nl - buf), x, y;
            if (ln > 255) ln = 255;
            memcpy(line, buf, (size_t)ln); line[ln] = 0;
            fill -= (int)(nl - buf) + 1;
            memmove(buf, nl + 1, (size_t)fill + 1);
            if (ln > 0 && line[ln - 1] == '\r') line[ln - 1] = 0;
            printf("%s\n", line);
            if (strstr(line, "QT btn \xe6\x99\x82\xe8\xa8\x88 ") == line && homes == 0 && sscanf(line + 14, "%d %d", &x, &y) == 2) { tx = x; ty = y; }
            if (strcmp(line, "QT home ready") == 0) homes++;
            if (strcmp(line, "QT clock ready") == 0) clocks++;
        }
        t = top_surface();
        if (stage == 0 && homes >= 1 && t != NULL && t->px != NULL) {
            int good = t->w == win_w && t->h == win_h && tx >= 0;
            printf("[tzcomp] %s the home window is shown (%dx%d), clock tile at %d,%d\n", good ? "OK  " : "NG  ", t->w, t->h, tx, ty);
            if (!good) { ok = 0; break; }
            touch_send(0, win_ox + tx, win_oy + ty); touch_send(2, win_ox + tx, win_oy + ty);
            stage = 1;
        } else if (stage == 1 && clocks >= 1 && t != NULL && t->px != NULL && t->w == win_w && t->h == win_h && homes >= 1) {
            printf("[tzcomp] OK   tapping the tile started the clock window (%dx%d)\n", t->w, t->h);
            stage = 2; i = 0;
        } else if (stage == 2 && i > 40) {          /* 2 秒ほど見せてから閉じる */
            if (t != NULL && t->toplevel != NULL) xdg_toplevel_send_close(t->toplevel);
            wl_display_flush_clients(dpy);
            stage = 3;
        } else if (stage == 3 && homes >= 2 && t != NULL && t->px != NULL && t->w == win_w) {
            puts("[tzcomp] OK   after the clock closed, the home window is back");
            if (t->toplevel != NULL) xdg_toplevel_send_close(t->toplevel);
            wl_display_flush_clients(dpy);
            stage = 4;
        } else if (stage == 4) {
            if (waitpid(pid, &status, WNOHANG) == pid) { exited = 1; stage = 5; }
        }
    }
    if (stage < 5) ok = 0;
    {
        struct surface *s;
        wl_list_for_each(s, &surfaces, link)
            if (s->toplevel != NULL) xdg_toplevel_send_close(s->toplevel);
        wl_display_flush_clients(dpy);
        for (i = 0; i < 60 && !wl_list_empty(&surfaces); i++) {
            wl_event_loop_dispatch(wl_display_get_event_loop(dpy), 50);
            wl_display_flush_clients(dpy);
        }
    }
    wl_display_destroy(dpy);
    munmap(fb, (size_t)SCR_W * SCR_H * 4);
    close(fbfd);
    if (!exited) {
        struct timespec ts = { 0, 50 * 1000 * 1000 };
        pid_t w = 0;
        for (i = 0; i < 100; i++) { w = waitpid(pid, &status, WNOHANG); if (w == pid) break; nanosleep(&ts, NULL); }
        if (w != pid) { kill(pid, SIGTERM); waitpid(pid, &status, 0); puts("[tzcomp] NG   the launcher did not end"); ok = 0; }
    }
    close(pfd[0]);
    printf("[tzcomp] stage %d, home windows %d, clock windows %d\n", stage, homes, clocks);
    puts(ok ? "[tzcomp] PASS4" : "[tzcomp] FAIL4");
    return ok ? 0 : 1;
}
/* ---- 自己試験 5（ホームの 6 つのタイルを順に押して、どの窓も縦長の大きさで出るか確かめる）---- */
static int run_selftest5(void)
{
    pid_t pid;
    int i, status = 0, ok = 1, homes = 0, pfd[2], fill = 0, ntile = 0, tile = 0, stage = 0, wait_i = 0, exited = 0;
    int tx[8], ty[8];
    struct surface *home_s = NULL;
    char buf[2048];
    puts("[tzcomp] self test 5: every tile of the home screen opens a window of the phone size");
    if (getenv("XDG_RUNTIME_DIR") == NULL) setenv("XDG_RUNTIME_DIR", "/tmp", 1);
    if (pipe(pfd) != 0) { puts("[tzcomp] NG   pipe"); return 1; }
    pid = fork();
    if (pid == 0) {
        char *argv[] = { "tzlauncher.elf", NULL };
        close(pfd[0]);
        dup2(pfd[1], 1);
        dup2(pfd[1], 2);
        setenv("QT_QPA_PLATFORM", "wayland", 1);
        setenv("WAYLAND_DISPLAY", "wayland-0", 1);
        setenv("QT_QPA_FONTDIR", "/", 1);
        setenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1", 1);
        execv("tzlauncher.elf", argv);
        _exit(127);
    }
    close(pfd[1]);
    fcntl(pfd[0], F_SETFL, fcntl(pfd[0], F_GETFL) | O_NONBLOCK);
    if (setup_display() != 0 || open_screen() != 0) return 1;
    if (wl_display_add_socket(dpy, "wayland-0") != 0) { puts("[tzcomp] NG   wl_display_add_socket"); return 1; }
    /* stage 0: ホームを待つ  1: タイルを押した → 新しい窓を待つ  2: 見せる  3: 閉じた → ホームの戻りを待つ  9: 終わり */
    for (i = 0; i < 60000 && stage != 9; i++) {
        struct surface *t;
        ssize_t n;
        char *nl;
        wl_event_loop_dispatch(wl_display_get_event_loop(dpy), 50);
        wl_display_flush_clients(dpy);
        if (dirty) { dirty = 0; compose(); notify_frames(); }
        n = read(pfd[0], buf + fill, sizeof buf - 1 - (size_t)fill);
        if (n > 0) fill += (int)n;
        buf[fill] = 0;
        while ((nl = strchr(buf, '\n')) != NULL) {
            char line[256];
            int ln = (int)(nl - buf), x, y;
            if (ln > 255) ln = 255;
            memcpy(line, buf, (size_t)ln); line[ln] = 0;
            fill -= (int)(nl - buf) + 1;
            memmove(buf, nl + 1, (size_t)fill + 1);
            if (ln > 0 && line[ln - 1] == '\r') line[ln - 1] = 0;
            printf("%s\n", line);
            if (strncmp(line, "QT btn ", 7) == 0 && homes == 0 && ntile < 8) {
                char *sp = strchr(line + 7, ' ');
                if (sp != NULL && sscanf(sp + 1, "%d %d", &x, &y) == 2) { tx[ntile] = x; ty[ntile] = y; ntile++; }
            }
            if (strcmp(line, "QT home ready") == 0) homes++;
        }
        t = top_surface();
        if (stage == 0 && homes >= 1 && t != NULL && t->px != NULL && ntile > 0) {
            home_s = t;
            printf("[tzcomp] home window %dx%d, %d tiles\n", t->w, t->h, ntile);
            if (tile >= ntile - 1) {                                           /* 時計(最後)は試験 4 で済み。あとはホームを閉じる */
                if (t->toplevel != NULL) xdg_toplevel_send_close(t->toplevel);
                wl_display_flush_clients(dpy);
                stage = 5;
            }
            else {
                touch_send(0, win_ox + tx[tile], win_oy + ty[tile]); touch_send(2, win_ox + tx[tile], win_oy + ty[tile]);
                stage = 1; wait_i = i;
            }
        } else if (stage == 1) {
            if (t != NULL && t != home_s && t->px != NULL && t->w > 0) {
                int good = t->w == win_w && t->h == win_h;
                printf("[tzcomp] %s tile %d opened a window of %dx%d\n", good ? "OK  " : "NG  ", tile, t->w, t->h);
                if (!good) ok = 0;
                stage = 2; wait_i = i;
            } else if (i - wait_i > 1200) {
                printf("[tzcomp] NG   tile %d: no window within 60 s\n", tile);
                ok = 0; stage = 9;
            }
        } else if (stage == 2 && i - wait_i > 40 + hold_s * 20) {
            if (t != NULL && t->toplevel != NULL) xdg_toplevel_send_close(t->toplevel);
            wl_display_flush_clients(dpy);
            stage = 3; wait_i = i;
            tile++;
        } else if (stage == 3) {
            int before = homes;
            (void)before;
            if (homes >= tile + 1 && t != NULL && t->px != NULL) stage = 0;
            else if (i - wait_i > 1200) { printf("[tzcomp] NG   the home window did not come back after tile %d\n", tile - 1); ok = 0; stage = 9; }
        } else if (stage == 5) {
            if (waitpid(pid, &status, WNOHANG) == pid) { exited = 1; stage = 9; }
        }
    }
    if (stage != 9) ok = 0;
    {
        struct surface *s;
        wl_list_for_each(s, &surfaces, link)
            if (s->toplevel != NULL) xdg_toplevel_send_close(s->toplevel);
        wl_display_flush_clients(dpy);
        for (i = 0; i < 60 && !wl_list_empty(&surfaces); i++) {
            wl_event_loop_dispatch(wl_display_get_event_loop(dpy), 50);
            wl_display_flush_clients(dpy);
        }
    }
    wl_display_destroy(dpy);
    munmap(fb, (size_t)SCR_W * SCR_H * 4);
    close(fbfd);
    if (!exited) {
        struct timespec ts = { 0, 50 * 1000 * 1000 };
        pid_t w = 0;
        for (i = 0; i < 100; i++) { w = waitpid(pid, &status, WNOHANG); if (w == pid) break; nanosleep(&ts, NULL); }
        if (w != pid) { kill(pid, SIGTERM); waitpid(pid, &status, 0); puts("[tzcomp] NG   the launcher did not end"); ok = 0; }
    }
    close(pfd[0]);
    puts(ok ? "[tzcomp] PASS5" : "[tzcomp] FAIL5");
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    {   /* --phone: 縦長 360x640 を真ん中に（引数から取り除く） */
        int i, j;
        for (i = 1; i < argc; i++)
            if (strcmp(argv[i], "--phone") == 0) {
                win_w = 360; win_h = 640; win_ox = (SCR_W - win_w) / 2; win_oy = (SCR_H - win_h) / 2;
                for (j = i; j < argc; j++) argv[j] = argv[j + 1];
                argc--; break;
            }
    }
    if (argc > 1 && strcmp(argv[1], "--launch") == 0) { launch_mode = 1; splash_hold = 1; argc--; argv++; argv[0] = "tzcomp"; }
    if (argc > 3 && strcmp(argv[1], "--hold") == 0) { hold_s = atoi(argv[2]); argv += 2; argc -= 2; argv[0] = "tzcomp"; }
    selftest = argc > 1 ? (strcmp(argv[1], "--selftest") == 0 ? 1 : strcmp(argv[1], "--selftest2") == 0 ? 2 : 0) : 0;
    if (argc > 2 && strcmp(argv[1], "--selftest3") == 0) return run_selftest3(argv[2]);
    if (argc > 1 && strcmp(argv[1], "--selftest4") == 0) return run_selftest4();
    if (argc > 1 && strcmp(argv[1], "--selftest5") == 0) return run_selftest5();
    if (selftest == 2) return run_selftest2();
    if (selftest) {
        int sv[2], status = 0, i;
        pid_t pid;
        struct wl_event_loop *loop;
        puts("[tzcomp] self test: compositor + wlclient over a socketpair");
        if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) { perror("socketpair"); return 1; }
        pid = fork();                                       /* 画面を開く前に分ける（mmap したまま fork はできない） */
        if (pid == 0) {
            close(sv[0]);
            _exit(wlclient_run(wl_display_connect_to_fd(sv[1]), 0x00ff8000u, 200, 120, 3, 3));
        }
        close(sv[1]);
        if (setup_display() != 0 || open_screen() != 0) return 1;
        if (wl_client_create(dpy, sv[0]) == NULL) { puts("[tzcomp] NG   wl_client_create"); return 1; }
        loop = wl_display_get_event_loop(dpy);
        for (i = 0; i < 400; i++) {
            wl_event_loop_dispatch(loop, 50);
            wl_display_flush_clients(dpy);
            if (waitpid(pid, &status, WNOHANG) == pid) break;
        }
        wl_display_destroy(dpy);
        munmap(fb, (size_t)SCR_W * SCR_H * 4);
        close(fbfd);
        if (touch_stage == 2 && touch_got >= 2) puts("[tzcomp] OK   touch down/up reached the client of the front window");
        if (i < 400 && WIFEXITED(status) && WEXITSTATUS(status) == 0 && verified && touch_stage == 2 && touch_got >= 2) {
            puts("[tzcomp] PASS");
            return 0;
        }
        puts("[tzcomp] FAIL");
        return 1;
    } else {
        const char *rt = getenv("XDG_RUNTIME_DIR");
        int ifd;
        pid_t lpid = -1;
        if (rt == NULL) setenv("XDG_RUNTIME_DIR", "/tmp", 1);
        if (launch_mode) {
            lpid = fork();                              /* 画面を開く前に分ける */
            if (lpid == 0) {
                char *largv[] = { "tzlauncher.elf", "--resident", NULL };
                setenv("QT_QPA_PLATFORM", "wayland", 1);
                setenv("WAYLAND_DISPLAY", "wayland-0", 1);
                setenv("QT_QPA_FONTDIR", "/", 1);
                setenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1", 1);
                execv("tzlauncher.elf", largv);
                _exit(127);
            }
        }
        if (setup_display() != 0 || open_screen() != 0) return 1;
        if (wl_display_add_socket(dpy, "wayland-0") != 0) { puts("[tzcomp] NG   wl_display_add_socket"); return 1; }
        int kfd;
        ifd = open("/dev/input/event1", O_RDONLY | O_NONBLOCK);
        if (ifd >= 0) wl_event_loop_add_fd(wl_display_get_event_loop(dpy), ifd, WL_EVENT_READABLE, on_input, NULL);
        kfd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
        if (kfd >= 0) wl_event_loop_add_fd(wl_display_get_event_loop(dpy), kfd, WL_EVENT_READABLE, on_key, NULL);
        printf("[tzcomp] listening on %s/wayland-0 (pointer %s, keyboard %s). Press ESC to quit.\n", getenv("XDG_RUNTIME_DIR"),
               ifd >= 0 ? "on" : "off", kfd >= 0 ? "on" : "off");
        launcher_pid = lpid;
        if (launch_mode) {          /* 待ち時間に上限をつけて回す（無限に待つ wl_display_run は、あとから来た接続を拾えないことがあった） */
            while (!terminating) {
                wl_event_loop_dispatch(wl_display_get_event_loop(dpy), 50);
                wl_display_flush_clients(dpy);
            }
        } else wl_display_run(dpy);
        if (launcher_pid > 0) { kill(launcher_pid, SIGTERM); waitpid(launcher_pid, NULL, 0); }
        close_all_windows();
        wl_display_destroy(dpy);
        munmap(fb, (size_t)SCR_W * SCR_H * 4);
        close(fbfd);                                    /* 画面を閉じる → デスクトップが描き直す */
        puts("[tzcomp] bye");
        return 0;
    }
}
