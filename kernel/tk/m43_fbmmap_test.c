/* kernel/tk/m43_fbmmap_test.c — M43: /dev/fb0 の mmap（Qt の linuxfb が使う手順）
 *
 *   ディスクの fbtest.elf を動かし、
 *   1. 9 項目（開く・情報・MAP_PRIVATE と範囲外の拒否・mmap・書いて読み戻す・fork した子の書き込み・munmap）が "FB ok"
 *   2. mmap への書き込みが、画面の実体 (rv_fb_pixel) と、デスクトップの画面の窓 (desktop_pixel) に現れる
 *      （窓へは、mmap している間の定期の「描き直し」で出る）
 *   3. 終わったあと、mmap の数が 0、プロセスの表が空で、ページ・ソケットが返っている
 *   fbtest.elf がディスクにないときは SKIP。
 *
 * 合格の目印: [M43] PASS
 */
#include <stdint.h>
#include <stddef.h>
#include "../fs/tarfs.h"
#include "../gui/desktop.h"

extern void uart_puts(const char *s);
struct rv_uproc;
extern struct rv_uproc *rv_linux_load_path(const char *path, const char *const argv[],
                                           const char *const envp[], long *err);
extern long rv_linux_run_process(struct rv_uproc *p);
extern int rv_linux_proc_count(void);
extern int rv_page_free_count(void);
extern int rv_usock_count(void);
extern void rv_console_set_test_input(const char *s);
extern void rv_console_capture(int on);
extern const char *rv_console_captured(void);
extern uint32_t rv_fb_pixel(unsigned x, unsigned y);
extern int rv_fb_map_count(void);

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M43] OK   " : "[M43] NG   ");
    uart_puts(what);
    uart_puts("\r\n");
    return ok;
}

static int contains(const char *hay, const char *needle)
{
    const char *h;
    for (h = hay; *h; h++) {
        const char *a = h, *b = needle;
        while (*a && *b && *a == *b) {
            a++;
            b++;
        }
        if (*b == 0) {
            return 1;
        }
    }
    return 0;
}

int m43_run_fbmmap_test(void)
{
    static const char *const argv[] = { "fbtest.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", 0 };
    static const char *const items[] = {
        "FB ok 1:", "FB ok 2:", "FB ok 3:", "FB ok 4:", "FB ok 5:", "FB ok 6:", "FB ok 7:", "FB ok 8:", "FB ok 9:",
    };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count();
    int us0 = rv_usock_count();
    int pass = 1, i, gx = 0, gy = 0, gw = 0, gh = 0;
    long r;

    uart_puts("\r\n[M43] /dev/fb0 mmap test\r\n");
    if (tarfs_find("fbtest.elf", &f) != 1) {
        uart_puts("[M43] SKIP (no fbtest.elf)\r\n");
        return 1;
    }
    p = rv_linux_load_path("fbtest.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M43] load failed\r\n[M43] FAIL\r\n");
        return 0;
    }
    desktop_app_damage(0, 1);               /* 画面の窓を出して、いちばん上にしておく（端末の窓に隠れないように） */
    desktop_raise(1);
    rv_console_set_test_input("");
    rv_console_capture(1);
    r = rv_linux_run_process(p);
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    for (i = 0; i < 9; i++) {
        pass &= check(contains(out, items[i]), items[i]);
    }
    pass &= check(contains(out, "FBTEST done fails=0") && r == 0, "fbtest finished with no failures");
    pass &= check(rv_fb_pixel(10, 5) == 0xff8040 && rv_fb_pixel(20, 6) == 0x445566
                  && rv_fb_pixel(639, 399) == 0x12ab34 && rv_fb_pixel(3, 100) == 0x102330,
                  "pixels written through mmap are in the screen buffer");
    desktop_wait_idle();
    desktop_window_rect(1, &gx, &gy, &gw, &gh);
    pass &= check(desktop_pixel((unsigned)(gx + 10), (unsigned)(gy + 5)) == 0xff8040
                  && desktop_pixel((unsigned)(gx + 20), (unsigned)(gy + 6)) == 0x445566
                  && desktop_pixel((unsigned)(gx + 3), (unsigned)(gy + 100)) == 0x102330,
                  "the drawing shows in the desktop's screen window");
    pass &= check(rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M43] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M43] PASS\r\n" : "[M43] FAIL\r\n");
    return pass;
}
