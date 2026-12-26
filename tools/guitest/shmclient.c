/* shmclient.c — 最小の Wayland クライアント(libwayland を使わず、通信の文字列を自分で組む)
 *   wl_shm で 200x150 の絵(左が緑、右が黄)を作り、xdg_toplevel として gui_server に渡す。
 *   gui_server が共有メモリの中身を読んで画面に出すことの確認用。 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>

#define WIN_W 200
#define WIN_H 150

static void w32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static uint32_t r32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

/* 要求を1つ送る。fd >= 0 なら SCM_RIGHTS で渡す */
static int req(int s, uint32_t obj, uint16_t op, const uint8_t *pl, uint16_t n, int fd)
{
    uint8_t buf[256];
    struct iovec iov = { buf, (size_t)(8 + n) };
    struct msghdr mh;
    union { struct cmsghdr h; char b[CMSG_SPACE(sizeof(int))]; } cu;
    w32(buf, obj);
    w32(buf + 4, ((uint32_t)(8 + n) << 16) | op);
    if (n) memcpy(buf + 8, pl, n);
    memset(&mh, 0, sizeof(mh));
    mh.msg_iov = &iov;
    mh.msg_iovlen = 1;
    if (fd >= 0) {
        memset(&cu, 0, sizeof(cu));
        mh.msg_control = cu.b;
        mh.msg_controllen = sizeof(cu.b);
        cu.h.cmsg_len = CMSG_LEN(sizeof(int));
        cu.h.cmsg_level = SOL_SOCKET;
        cu.h.cmsg_type = SCM_RIGHTS;
        memcpy(CMSG_DATA(&cu.h), &fd, sizeof(int));
    }
    return sendmsg(s, &mh, MSG_NOSIGNAL) == (ssize_t)(8 + n) ? 0 : -1;
}

/* 1つのクライアント(つながり)の状態。入力のイベントも数える */
struct shmc {
    int s;
    uint32_t comp, shm, xdg, seat, seat_ver;
    uint32_t serial;
    int got_configure;
    int cnt[7];          /* 0 ptr_enter 1 ptr_leave 2 ptr_motion 3 ptr_button 4 kb_enter 5 kb_leave 6 key */
    int last_sx, last_sy;
};
#define PTR_OBJ 13
#define KBD_OBJ 14
static void pump_c(struct shmc *c, int ms)
{
    const int s = c->s;
    uint8_t buf[8192];
    struct pollfd pf = { s, POLLIN, 0 };
    while (poll(&pf, 1, ms) > 0) {
        ssize_t n = recv(s, buf, sizeof(buf), MSG_DONTWAIT);
        if (n <= 0) return;
        for (ssize_t o = 0; o + 8 <= n;) {
            uint32_t obj = r32(buf + o), w = r32(buf + o + 4);
            uint16_t op = w & 0xffff, sz = w >> 16;
            if (sz < 8 || o + sz > n) break;
            const uint8_t *p = buf + o + 8;
            if (obj == 2 && op == 0 && sz >= 20) {          /* wl_registry.global */
                uint32_t name = r32(p), len = r32(p + 4);
                const char *iface = (const char *)(p + 8);
                if (len > 0 && len < 64) {
                    if (!strcmp(iface, "wl_compositor")) c->comp = name;
                    else if (!strcmp(iface, "wl_shm")) c->shm = name;
                    else if (!strcmp(iface, "xdg_wm_base")) c->xdg = name;
                    else if (!strcmp(iface, "wl_seat")) { c->seat = name; c->seat_ver = r32(p + 8 + ((len + 3) & ~3u)); }
                }
            } else if (obj == 8 && op == 0 && sz >= 12) {   /* xdg_surface.configure */
                c->serial = r32(p);
                c->got_configure = 1;
            } else if (obj == PTR_OBJ) {                    /* wl_pointer */
                if (op == 0 && sz >= 24) { c->cnt[0]++; c->last_sx = (int)r32(p + 8) >> 8; c->last_sy = (int)r32(p + 12) >> 8; }
                else if (op == 1) c->cnt[1]++;
                else if (op == 2 && sz >= 20) { c->cnt[2]++; c->last_sx = (int)r32(p + 4) >> 8; c->last_sy = (int)r32(p + 8) >> 8; }
                else if (op == 3) c->cnt[3]++;
            } else if (obj == KBD_OBJ) {                    /* wl_keyboard */
                if (op == 1) c->cnt[4]++;
                else if (op == 2) c->cnt[5]++;
                else if (op == 3) c->cnt[6]++;
            }
            o += sz;
        }
    }
}

static int bind_global(int s, uint32_t name, const char *iface, uint32_t ver, uint32_t id)
{
    uint8_t pl[96];
    uint32_t len = (uint32_t)strlen(iface) + 1, pad = (len + 3) & ~3u;
    w32(pl, name);
    w32(pl + 4, len);
    memset(pl + 8, 0, pad);
    memcpy(pl + 8, iface, len);
    w32(pl + 8 + pad, ver);
    w32(pl + 12 + pad, id);
    return req(s, 2, 0, pl, (uint16_t)(16 + pad), -1);
}

/* 窓を出して、つながりを返す(閉じると窓も消える)。失敗は NULL。left・right は窓の左右半分の色(XRGB) */
struct shmc *shmc_show(uint32_t left, uint32_t right)
{
    enum { REG = 2, COMP = 3, SHM = 4, XDG = 5, POOL = 6, BUF = 7, XSURF = 8, SURF = 9, TOP = 10, SEAT = 12 };
    struct shmc *c = calloc(1, sizeof(*c));
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    uint8_t pl[64];
    if (!c) return NULL;
    c->s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (c->s < 0) { free(c); return NULL; }
    const int s = c->s;
    strcpy(a.sun_path, "/tmp/bfree-gui-server");
    if (connect(s, (struct sockaddr *)&a, sizeof(a)) != 0) { close(s); free(c); return NULL; }
    w32(pl, REG);
    req(s, 1, 1, pl, 4, -1);                                /* get_registry */
    w32(pl, 11);
    req(s, 1, 0, pl, 4, -1);                                /* sync */
    pump_c(c, 500);
    if (!c->comp || !c->shm || !c->xdg) { close(s); free(c); return NULL; }
    bind_global(s, c->comp, "wl_compositor", 4, COMP);
    bind_global(s, c->shm, "wl_shm", 1, SHM);
    bind_global(s, c->xdg, "xdg_wm_base", 1, XDG);
    if (c->seat) {
        bind_global(s, c->seat, "wl_seat", c->seat_ver < 5 ? c->seat_ver : 5, SEAT);
        w32(pl, PTR_OBJ);
        req(s, SEAT, 0, pl, 4, -1);                         /* wl_seat.get_pointer */
        w32(pl, KBD_OBJ);
        req(s, SEAT, 1, pl, 4, -1);                         /* wl_seat.get_keyboard */
    }

    /* 共有メモリに絵を描く(形式 XRGB8888) */
    int mfd = (int)syscall(SYS_memfd_create, "shmclient", 1);
    const int stride = WIN_W * 4, size = stride * WIN_H;
    if (mfd < 0 || ftruncate(mfd, size) != 0) { close(s); free(c); return NULL; }
    uint32_t *px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, mfd, 0);
    if (px == MAP_FAILED) { close(s); free(c); return NULL; }
    for (int y = 0; y < WIN_H; ++y)
        for (int x = 0; x < WIN_W; ++x)
            px[y * WIN_W + x] = x < WIN_W / 2 ? left : right;
    munmap(px, size);

    w32(pl, POOL); w32(pl + 4, size);
    req(s, SHM, 0, pl, 8, mfd);                             /* wl_shm.create_pool(id, fd, size) */
    close(mfd);
    w32(pl, BUF); w32(pl + 4, 0); w32(pl + 8, WIN_W); w32(pl + 12, WIN_H); w32(pl + 16, stride); w32(pl + 20, 1);
    req(s, POOL, 0, pl, 24, -1);                            /* wl_shm_pool.create_buffer */
    w32(pl, SURF);
    req(s, COMP, 0, pl, 4, -1);                             /* wl_compositor.create_surface */
    w32(pl, XSURF); w32(pl + 4, SURF);
    req(s, XDG, 2, pl, 8, -1);                              /* xdg_wm_base.get_xdg_surface */
    w32(pl, TOP);
    req(s, XSURF, 1, pl, 4, -1);                            /* xdg_surface.get_toplevel */
    req(s, SURF, 6, NULL, 0, -1);                           /* wl_surface.commit(空): configure を受ける */
    pump_c(c, 500);
    if (c->got_configure) {
        w32(pl, c->serial);
        req(s, XSURF, 4, pl, 4, -1);                        /* xdg_surface.ack_configure */
    }
    w32(pl, BUF); w32(pl + 4, 0); w32(pl + 8, 0);
    req(s, SURF, 1, pl, 12, -1);                            /* wl_surface.attach */
    req(s, SURF, 6, NULL, 0, -1);                           /* wl_surface.commit */
    pump_c(c, 200);
    return c;
}

void shmc_pump(struct shmc *c, int ms) { if (c) pump_c(c, ms); }
int shmc_get(struct shmc *c, int what)
{
    if (!c) return -1;
    if (what >= 0 && what < 7) return c->cnt[what];
    return what == 7 ? c->last_sx : c->last_sy;
}
void shmc_close(struct shmc *c) { if (c) { close(c->s); free(c); } }

/* 窓の置かれる位置(gui_server は窓を 40 ずつずらして置く) */
int shmc_win_x(int n) { return 40 + 40 * n; }
int shmc_win_y(int n) { return 40 + 40 * n; }
int shmc_win_w(void) { return WIN_W; }
int shmc_win_h(void) { return WIN_H; }
