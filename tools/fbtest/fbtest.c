/* fbtest.c — M43 の試験用プログラム: /dev/fb0 を mmap して絵を描く（Qt の linuxfb と同じ手順） */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/wait.h>

static int fails;
static void ok(int c, int n, const char *w)
{
    if (c) {
        printf("FB ok %d: %s\n", n, w);
    } else {
        printf("FB NG %d: %s (errno=%d)\n", n, w, errno);
        fails++;
    }
}

int main(void)
{
    uint32_t var[40], fix[40];
    int fd = open("/dev/fb0", O_RDWR);
    uint32_t *px;
    unsigned long len, ll;
    int w, h, x, y;
    pid_t c;
    struct timespec ts = { 0, 200 * 1000 * 1000 };

    ok(fd >= 0, 1, "open /dev/fb0");
    memset(var, 0, sizeof var);
    memset(fix, 0, sizeof fix);
    ok(ioctl(fd, 0x4600, var) == 0 && ioctl(fd, 0x4602, fix) == 0, 2, "FBIOGET_VSCREENINFO / FSCREENINFO");
    w = (int)var[0];
    h = (int)var[1];
    len = fix[6];            /* smem_len (offset 24) */
    ll = fix[12];            /* line_length (offset 48) */
    ok(w == 640 && h == 400 && var[6] == 32 && len == (unsigned long)w * h * 4 && ll == (unsigned long)w * 4, 3, "640x400x32, smem_len, line_length");
    ok(mmap(0, len, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0) == MAP_FAILED, 4, "MAP_PRIVATE refused");
    ok(mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, len) == MAP_FAILED, 5, "offset past the end refused");
    px = mmap(0, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    ok(px != MAP_FAILED, 6, "mmap shared read/write");
    if (px == MAP_FAILED) {
        printf("FBTEST done fails=%d\n", fails);
        return 1;
    }
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            px[y * w + x] = 0x00102030u + (uint32_t)((x & 255) << 8);
        }
    }
    px[5 * w + 10] = 0x00ff8040u;
    px[(h - 1) * w + (w - 1)] = 0x0012ab34u;       /* 最後の画素 */
    ok(px[5 * w + 10] == 0x00ff8040u && px[7 * w + 1] == 0x00102130u, 7, "read back what was written");
    c = fork();
    if (c == 0) {
        px[6 * w + 20] = 0x00445566u;              /* 子が書く */
        _exit(0);
    }
    {
        int st = 0;
        waitpid(c, &st, 0);
        ok(px[6 * w + 20] == 0x00445566u, 8, "child's write through the shared mapping is visible");
    }
    nanosleep(&ts, 0);                              /* 画面の窓へ出るまで待つ */
    ok(munmap(px, len) == 0, 9, "munmap");
    close(fd);
    printf("FBTEST done fails=%d\n", fails);
    return fails ? 1 : 0;
}
