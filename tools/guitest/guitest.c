/* guitest.c — B-Free gui_server を Tamazusa 互換層で動かす試験(クラウド上の作業用)
 *   親: 合成役のあいだ待ち、wl_conformance_client の確認、wl_shm の絵の表示、2つの窓への入力の振り分けを確かめ、
 *       子を止める
 *   子: gui_server の main(名前を替えてある) */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <stdint.h>

struct shmc;
extern int gui_server_entry(void);
extern int wlc_entry(void);
extern struct shmc *shmc_show(uint32_t left, uint32_t right);
extern void shmc_pump(struct shmc *c, int ms);
extern int shmc_get(struct shmc *c, int what);
extern void shmc_close(struct shmc *c);
extern int shmc_win_x(int n);
extern int shmc_win_y(int n);
extern int shmc_win_w(void);
extern int shmc_win_h(void);

static int ioctl_fb(int fd, uint32_t *v) { return ioctl(fd, 0x4600, v); }
static void sleep_ms(long ms) { struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&ts, 0); }

/* 2つのクライアントの入力のカウンタ: 0 ptr_enter 1 ptr_leave 2 ptr_motion 3 ptr_button 4 kb_enter 5 kb_leave 6 key */
static void show_counts(const char *name, struct shmc *c)
{
    printf("GUITEST evt %s enter=%d leave=%d motion=%d button=%d kbenter=%d kbleave=%d key=%d last=(%d,%d)\n", name,
           shmc_get(c, 0), shmc_get(c, 1), shmc_get(c, 2), shmc_get(c, 3), shmc_get(c, 4), shmc_get(c, 5),
           shmc_get(c, 6), shmc_get(c, 7), shmc_get(c, 8));
}

int main(void)
{
    pid_t pid = fork();
    int st = 0, r;
    if (pid < 0) { printf("GUITEST fork failed\n"); return 1; }
    if (pid == 0) { gui_server_entry(); _exit(0); }
    sleep_ms(400);
    r = wlc_entry();

    /* 画面(/dev/fb0)に合成役の絵が出ているか: 左半分は青(B=FF)、右半分は赤(R=FF) */
    {
        uint32_t v[40] = { 0 };
        int fd = open("/dev/fb0", O_RDWR);
        if (fd < 0) {
            printf("GUITEST fb skip (no /dev/fb0)\n");
        } else if (ioctl_fb(fd, v) != 0) {
            printf("GUITEST fb skip (no geometry)\n");
        } else {
            uint32_t l = 0, rr = 0;
            unsigned w = v[0];
            pread(fd, &l, 4, (off_t)(10 * w + 10) * 4);
            pread(fd, &rr, 4, (off_t)(10 * w + (w - 10)) * 4);
            printf("GUITEST fb left=%08x right=%08x\n", (unsigned)l, (unsigned)rr);
            if ((l & 0xffffff) == 0x0000ff && (rr & 0xffffff) == 0xff0000) {
                printf("GUITEST fb ok\n");
            }
        }
        if (fd >= 0) close(fd);
    }

    /* クライアントの絵(wl_shm)が画面に出るか: 窓Aの左半分は緑、右半分は黄。続けて窓B(赤)を重ねる */
    struct shmc *a = shmc_show(0x0000C000u, 0x00C0C000u);
    struct shmc *b = NULL;
    {
        int fd = open("/dev/fb0", O_RDWR);
        uint32_t v[40] = { 0 };
        if (!a) {
            printf("GUITEST shm client failed to connect\n");
        } else if (fd < 0 || ioctl_fb(fd, v) != 0) {
            printf("GUITEST shm skip (no /dev/fb0)\n");
        } else {
            uint32_t l = 0, rr = 0;
            unsigned w = v[0];
            sleep_ms(300);
            int cy = shmc_win_y(0) + shmc_win_h() / 2;
            pread(fd, &l, 4, (off_t)(cy * w + shmc_win_x(0) + shmc_win_w() / 4) * 4);
            pread(fd, &rr, 4, (off_t)(cy * w + shmc_win_x(0) + shmc_win_w() * 3 / 4) * 4);
            printf("GUITEST shm left=%08x right=%08x\n", (unsigned)l, (unsigned)rr);
            if (l == 0xff00c000u && rr == 0xffc0c000u) printf("GUITEST shm ok\n");
        }
        if (fd >= 0) close(fd);
    }
    b = shmc_show(0x00C00000u, 0x00C00000u);

    /* 入力: テスト側(カーネル)が「input ready」を見て、タブレットとキーのイベントを入れる。
     *   ポインタを窓B(Aに重なる上の窓)の上へ動かしてクリック → キー A、
     *   次に窓Aだけの場所へ動かしてクリック → キー A。 */
    printf("GUITEST input ready\n");
    fflush(stdout);
    for (int i = 0; i < 35; i++) {
        shmc_pump(a, 50);
        shmc_pump(b, 50);
        sleep_ms(50);
    }
    if (a && b) {
        show_counts("A", a);
        show_counts("B", b);
        /* A: 入る1・出る0・動き1・クリック2・キーボードは最初と最後で2回入り1回出る・キー2
         * B: 入る1・出る1・動き0・クリック2・キーボード入る1出る1・キー2 */
        int okA = shmc_get(a, 0) == 1 && shmc_get(a, 1) == 0 && shmc_get(a, 2) == 1 && shmc_get(a, 3) == 2 && shmc_get(a, 4) == 2 &&
                  shmc_get(a, 5) == 1 && shmc_get(a, 6) == 2;
        int okB = shmc_get(b, 0) == 1 && shmc_get(b, 1) == 1 && shmc_get(b, 2) == 0 && shmc_get(b, 3) == 2 &&
                  shmc_get(b, 4) == 1 && shmc_get(b, 5) == 1 && shmc_get(b, 6) == 2;
        if (okA && okB) printf("GUITEST route ok\n");
    } else {
        printf("GUITEST route failed to open two windows\n");
    }
    shmc_close(a);
    shmc_close(b);
    printf("GUITEST client rc=%d\n", r);
    kill(pid, SIGKILL);
    waitpid(pid, &st, 0);
    printf("GUITEST done\n");
    return r == 0 ? 0 : 1;
}
